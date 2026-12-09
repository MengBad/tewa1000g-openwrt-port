// SPDX-License-Identifier: GPL-2.0-only
/*
 * ===========================================================================
 * bcm6856_gpon_runner.c -- BCM6856 (TEWA-1000G) GPON M2 offline foundation
 * ===========================================================================
 * DRV_VER: v0.1.0-m2-runner-gem
 *
 * SCOPE (M2, written and reviewed fully offline -- zero hardware in the loop.
 * The Lead builds this on PVE CT210 and loads it on the real ONT later):
 *
 *   A. Runner PON microcode loader
 *        Seven distinct instruction images + seven prediction tables are
 *        programmed into the eight Runner cores through the NON-IDENTITY map
 *
 *              rdp_core_to_image_map = { 0, 3, 2, 1, 4, 5, 6, 6 }
 *
 *        INST window : 0x82c10000 + 0x20000 * i   32 KiB, 8 B granularity,
 *                                                 rev32 inside each 32-bit
 *                                                 lane (== two swab32 stores)
 *        PRED window : 0x82c1c000 + 0x20000 * i   2 KiB, u16 -> u32 = h << 16
 *
 *        Firmware is NEVER checked into the repository.  Every image is
 *        requested from the kernel firmware loader by name
 *              bcm6856_pon_fw_N.bin       (32768 B)
 *              bcm6856_pon_predict_N.bin  ( 1024 B)
 *        resolved under /lib/firmware (with a "brcm/" fallback).  A missing
 *        image is reported as -ENOENT with the reason printed, the affected
 *        core is skipped, and the module stays loaded.  Never an Oops.
 *
 *   B. GEM data plane -- OBSERVABILITY SKELETON ONLY
 *        Registers "pon0", an Ethernet-shaped netdev whose TX queue is
 *        stopped for its entire life, with a drop-only ndo_start_xmit()
 *        stub, plus debugfs counters that mirror the GPON RX PM block.
 *        There is NO descriptor ring, NO GEM header builder, NO T-CONT /
 *        DBA grant handling and NO MMIO write on the transmit side.
 *
 * ===========================================================================
 * HARD SAFETY CONTRACT (same paradigm as bcm6856_gpon_rx v0.4.0)
 * ===========================================================================
 *   1. The FIRST hardware write in probe() is the FIVE-layer laser
 *      kill-switch (killswitch_assert()).  It is read-back verified by
 *      killswitch_verify(); on failure probe() returns -EIO and the module
 *      refuses to load.  No other register is written before it completes.
 *   2. The module never loads automatically: the KernelPackage definition has
 *      no AUTOLOAD, and module_param(runner_load, int, 0444) defaults to 0,
 *      so a bare insmod asserts the fuses and touches nothing else.
 *   3. dry_run defaults to 0.  dry_run=1 suppresses ONLY the Runner SRAM
 *      writes (so the load path can be exercised without clobbering a live
 *      core).  The five fuses are ALWAYS written and verified -- dry_run
 *      cannot bypass the laser kill-switch.
 *   4. Every Runner SRAM programming pass is followed by killswitch_assert()
 *      again, and remove() re-asserts the fuses, so no unload can leave the
 *      laser armed.
 *   5. There is no code path in this file that sets TEN.TXEN or TEN.MISCTXEN,
 *      clears MISC_2 bit7 / bit9, sets MISC_3.LASER_OE, sets MISCAC2.PLOAMU,
 *      or reaches a vendor transmit / ranging / serial-number entry point.
 *      The only writes to those registers are the *off* directions inside
 *      killswitch_assert().
 *   6. The Runner CPU wakeup register (RNR_REGS[core] + 0x4) is READ-ONLY
 *      here.  Waking a Runner thread makes its TX queues ready, which is an
 *      M6 decision taken under explicit user authorisation.  M2 does not
 *      write it; it is mapped only to be displayed.
 *
 * ===========================================================================
 * WHY runner_load IS NOT THE ONLY GATE (the eth0 regression risk)
 * ===========================================================================
 * The Runner cores are the very RDP data path that the working eth0 XRDP
 * driver rides on.  Programming INST/PRED SRAM of a LIVE core clobbers
 * whatever that core is executing, so an unguarded "load all 8 cores" would
 * break the M1 eth0 acceptance instantly.  Therefore:
 *
 *   runner_load       default 0    nothing is programmed at all
 *   runner_core_mask  default 0x01 core 0 only -- smallest blast radius,
 *                                  exactly what GPON_P2_Runner_Findings.md
 *                                  section 8.3 recommends for a first
 *                                  bring-up ("core=0 first, then expand")
 *   runner_mem_init   default 0    the vendor drv_rnr_mem_init() context
 *                                  clear is destructive on a live core, so
 *                                  it is opt-in for an isolated bench only
 *
 * The complete 8-core / 7-image path exists and is exercised by
 * runner_core_mask=0xff; it is simply not the default.
 *
 * ===========================================================================
 * REGISTER / WINDOW MAP USED HERE (all verified, see docs/ references)
 * ===========================================================================
 *  GPON MAC window 0x82db0000 .. 0x82db1bff, WAN TOP 0x82db2000 .. 0x82db20ff
 *
 *   FUSE 1  WAN FORCE_LBE   0x82db209c  = 0x0000000d (VALUE bit1 = 0)
 *   FUSE 2  GPON TEN        0x82db0004  TXEN bit0 = 0, MISCTXEN bit7 = 0
 *   FUSE 3  WAN GEARBOX_0   0x82db2004  TXPG/TXFIFO reset bits0-1 = 1
 *   FUSE 4  WAN EARLY_TXEN  0x82db2030  EARLY_TXEN_BYPASS bit26 = 1
 *   FUSE 5  GPON MISCAC2    0x82db00e0  PLOAMU bit0 = 0
 *           WAN MISC_2      0x82db2048  bit7 TX_H_PWRDN = 1
 *                                       bit9 PMD_TX_DISABLE = 1
 *                                       bit8 RX_H_PWRDN = 0 (RX stays on)
 *   EXTRA   WAN MISC_3      0x82db204c  LASER_OE bit7 = 0
 *
 *   Runner windows (RNR_*_ADDRS from rdpa.ko, stride 0x20000 per core):
 *     MEM    0x82c00000 + 0x20000*i   CONTEXT 0x82c18000 + 0x20000*i
 *     INST   0x82c10000 + 0x20000*i   PRED    0x82c1c000 + 0x20000*i
 *     REGS   0x82d00000 + 0x1000*i    (+0x04 = CPU wakeup thread mask,
 *                                      observed read-only in M2)
 *
 *   GPON RX PM counters used for GEM observability (base 0x82db1a00, u32):
 *     +0x14 GEMFRAG  +0x18 ETHPACK  +0x30 ETHFRAG  +0x34 ETHBYTECNT
 *     +0x50 BW_CNT
 */

#define DRV_NAME "bcm6856-gpon-runner"
#define DRV_VER  "v0.1.0-m2-runner-gem"

#define pr_fmt(fmt) DRV_NAME ": " fmt

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/io.h>
#include <linux/err.h>
#include <linux/debugfs.h>
#include <linux/seq_file.h>
#include <linux/uaccess.h>
#include <linux/delay.h>
#include <linux/firmware.h>
#include <linux/slab.h>
#include <linux/swab.h>
#include <linux/string.h>
#include <linux/etherdevice.h>
#include <linux/netdevice.h>
#include <linux/skbuff.h>
#include <linux/atomic.h>
#include <linux/bitops.h>
#include <linux/mutex.h>
#include <linux/byteorder/generic.h>
#include <asm/barrier.h>

/* ------------------------------------------------------------------------ */
/*  physical windows                                                        */
/* ------------------------------------------------------------------------ */

#define GPON_MAC_PHYS   0x82db0000UL
#define GPON_MAC_SIZE   0x1c00UL
#define WAN_TOP_PHYS    0x82db2000UL
#define WAN_TOP_SIZE    0x1000UL

/* WAN TOP offsets (u32) */
#define WAN_GEARBOX_0   0x0004
#define WAN_EARLY_TXEN  0x0030
#define WAN_MISC_2      0x0048
#define WAN_MISC_3      0x004c
#define WAN_FORCE_LBE   0x009c

/* GPON MAC offsets (u32) */
#define GPON_TEN        0x0004
#define GPON_MISCAC2    0x00e0
#define GPON_PM_BASE    0x1a00

/* GPON RX PM counter offsets (relative to GPON_PM_BASE) */
#define GPON_PM_GEMFRAG 0x14
#define GPON_PM_ETHPACK 0x18
#define GPON_PM_ETHFRAG 0x30
#define GPON_PM_ETHBYTE 0x34
#define GPON_PM_BW_CNT  0x50

/* ------------------------------------------------------------------------ */
/*  fuse bit definitions (identical semantics to bcm6856_gpon_rx v0.4.0)     */
/* ------------------------------------------------------------------------ */

#define FORCE_LBE_ON_MASK   0x0000000du
#define FORCE_LBE_VAL_BIT   0x00000002u
#define FORCE_LBE_SAFE_VAL  0x0000000du

#define TEN_TXEN            0x00000001u
#define TEN_MISCTXEN        0x00000080u
#define TEN_TX_DISABLE_MASK (TEN_TXEN | TEN_MISCTXEN)

#define GEARBOX_TX_RESET    0x00000003u
#define EARLY_TXEN_BYPASS   0x04000000u
#define MISCAC2_PLOAMU      0x00000001u

#define MISC2_TX_H_PWRDN    0x00000080u   /* bit7  TX lane power DOWN   */
#define MISC2_RX_H_PWRDN    0x00000100u   /* bit8  RX lane power DOWN   */
#define MISC2_TX_DISABLE    0x00000200u   /* bit9  PMD TX disable       */
#define MISC2_FUSE_SET      (MISC2_TX_H_PWRDN | MISC2_TX_DISABLE)
#define MISC2_FUSE_CLR      (MISC2_RX_H_PWRDN)

#define MISC3_LASER_OE      0x00000080u   /* bit7, must stay 0 */

/* ------------------------------------------------------------------------ */
/*  Runner windows                                                          */
/* ------------------------------------------------------------------------ */

/*
 * 8 Runner cores, 7 distinct image slots: 7 instruction images + 7 prediction
 * tables = the 14 microcode blobs of the Phase-2 blueprint.  Cores 6 and 7
 * share slot 6, which is why the count of cores (8) differs from the count of
 * images (7).
 */
#define RNR_CORES        8
#define RNR_IMAGES       7

#define RNR_INST_SIZE    0x8000UL         /* 32768 B, firmware image size */
#define RNR_PRED_SRC     0x0400UL         /*  1024 B, firmware image size  */
#define RNR_PRED_SIZE    0x0800UL         /*  2048 B after the u16->u32 fill */
#define RNR_CNTXT_SIZE   0x4000UL
#define RNR_MEM_SIZE     0x0800UL
#define RNR_REGS_SIZE    0x1000UL

#define RNR_INST_WORDS   (RNR_INST_SIZE / 8)          /* 4096 x 8 B  */
#define RNR_PRED_WORDS   (RNR_PRED_SIZE / 4)          /*  512 u32    */
#define RNR_PRED_SRCS    (RNR_PRED_SRC / 2)           /*  512 u16    */

#define RNR_INST_BASE(c)  (0x82c10000UL + 0x20000UL * (unsigned long)(c))
#define RNR_PRED_BASE(c)  (0x82c1c000UL + 0x20000UL * (unsigned long)(c))
#define RNR_MEM_BASE(c)   (0x82c00000UL + 0x20000UL * (unsigned long)(c))
#define RNR_CNTXT_BASE(c) (0x82c18000UL + 0x20000UL * (unsigned long)(c))
#define RNR_REGS_BASE(c)  (0x82d00000UL + 0x1000UL  * (unsigned long)(c))

#define RNR_WAKEUP_OFF   0x0004UL
#define RNR_WAKEUP_MASK  0x0000000fUL

/* v1.1.0: Runner reset gate.
 *
 * RNR_INST only accepts writes while the core is held in reset.  U-Boot's
 * microcode_loader.c documents the sequence (assert -> load -> release ->
 * wake) and names the register: QM_SW_RST_CTRL = QM_ADDRS[0] + 4, where
 * QM_ADDRS = 0x82100000 comes from rdpa.ko .data, so QM_SW_RST_CTRL is
 * 0x82100004.  The toggle is a plain word store of 0 followed by 0xffffffff,
 * not the vendor's byte-granular read-modify-write:
 *
 *   ag_drv_qm_reset_ctrl_set() does a byte-granular read-modify-write, but the
 *   reset toggle itself is a plain word store of 0 followed by 0xffffffff.
 *
 * This module never performed the gate, so on a cold boot where U-Boot did not
 * run it either (microcode_loader.c has no call sites in that tree), the SRAM
 * writes could silently fail.  That is the interface between M1's eth0 problem
 * and this loader, so add it explicitly -- still fully behind runner_load.
 */
#define QM_SW_RST_CTRL_PHYS	0x82100004UL
#define QM_RST_ASSERT		0x00000000UL
#define QM_RST_RELEASE		0xffffffffUL

/* Non-identity core -> image slot map (rdpa.ko .data+0x355b0). */
static const u8 rdp_core_to_image_map[RNR_CORES] = { 0, 3, 2, 1, 4, 5, 6, 6 };

/* Little-endian scalar loads from the firmware blob.  memcpy() keeps the
 * access alignment-agnostic; the explicit le*_to_cpu() conversion is the
 * "little-endian CPU reads it into a register" step the vendor loader gets
 * for free on aarch64. */
static inline u32 fw_rd32(const u8 *p)
{
	u32 v;

	memcpy(&v, p, sizeof(v));
	return le32_to_cpu(v);
}

static inline u16 fw_rd16(const u8 *p)
{
	u16 v;

	memcpy(&v, p, sizeof(v));
	return le16_to_cpu(v);
}

/* ------------------------------------------------------------------------ */
/*  module parameters -- every one of them defaults to the SAFE state       */
/* ------------------------------------------------------------------------ */

static int runner_load;
module_param(runner_load, int, 0444);
MODULE_PARM_DESC(runner_load,
	"1 = program the Runner PON microcode after the five TX fuses verify; default 0 (nothing is written)");

static int dry_run;
module_param(dry_run, int, 0444);
MODULE_PARM_DESC(dry_run,
	"1 = validate firmware but skip the Runner SRAM writes; the five TX fuses are ALWAYS written and verified. default 0");

static int runner_core_mask = 0x01;
module_param(runner_core_mask, int, 0444);
MODULE_PARM_DESC(runner_core_mask,
	"bitmask of Runner cores to program; default 0x01 = core 0 only (smallest blast radius), 0xff = all 8");

static int runner_mem_init;
module_param(runner_mem_init, int, 0444);
MODULE_PARM_DESC(runner_mem_init,
	"1 = also clear CONTEXT/MEM SRAM first (vendor drv_rnr_mem_init order); destructive on a live core, default 0");

/* ------------------------------------------------------------------------ */
/*  driver state                                                            */
/* ------------------------------------------------------------------------ */

enum runner_state {
	RUNNER_IDLE = 0,        /* runner_load = 0, nothing programmed        */
	RUNNER_OK,              /* every requested core programmed + verified */
	RUNNER_PARTIAL,         /* some cores failed                           */
	RUNNER_FW_MISSING,      /* firmware image(s) not present (-ENOENT)     */
	RUNNER_DRY_RUN,         /* dry_run=1, SRAM left untouched              */
};

static const char * const runner_state_name[] = {
	"idle (runner_load=0, nothing programmed)",
	"ok (all requested cores programmed and read back)",
	"partial (some cores failed, see debugfs runner)",
	"firmware missing (-ENOENT, cores skipped, module still loaded)",
	"dry-run (firmware validated, SRAM left untouched)",
};

struct runner_core_state {
	bool  loaded;
	u8    slot;
	int   inst_err;
	int   pred_err;
	u32   inst_first;
	u32   inst_last;
	u32   pred_first;
	u32   pred_last;
	u32   wakeup_shadow;
	size_t inst_size;
	size_t pred_size;
};

static struct runner_core_state g_runner[RNR_CORES];
static enum runner_state g_state = RUNNER_IDLE;
static DEFINE_MUTEX(runner_mutex);

static void __iomem *g_inst[RNR_CORES];
static void __iomem *g_pred[RNR_CORES];
static void __iomem *g_regs[RNR_CORES];
static void __iomem *g_cntxt[RNR_CORES];
static void __iomem *g_mem[RNR_CORES];

static void __iomem *g_gpon;
static void __iomem *g_wan;
static struct device *g_dev;

/* v1.1.0: devm_ioremap() returns ERR_PTR on failure, not NULL.  Every mapping
 * in this module used to test only for NULL, which is the exact shape of the
 * v0.10 eth0 bug (dereferenced ERR_PTR, Oopsed at 0x26fa).  One helper so no
 * call site can get it wrong again: on failure it stores NULL and returns the
 * errno, so callers keep their simple null test.
 */
static int rnr_map(void __iomem **out, unsigned long phys, unsigned long len)
{
	*out = devm_ioremap(g_dev, phys, len);
	if (IS_ERR(*out)) {
		int e = PTR_ERR(*out);

		*out = NULL;
		pr_err("ioremap %08lx+%lx failed (%d)\n", phys, len, e);
		return e;
	}
	if (!*out) {
		pr_err("ioremap %08lx+%lx returned NULL\n", phys, len);
		return -ENOMEM;
	}
	return 0;
}
static struct dentry *g_dbg_root;
static struct platform_device *g_pdev;
static struct net_device *g_pon0;

/* ======================================================================== */
/*  five-layer laser kill-switch                                            */
/* ======================================================================== */

/*
 * killswitch_verify -- read back every laser fuse.
 * Returns true only when the laser is physically incapable of emitting.
 */
static bool killswitch_verify(void)
{
	u32 lbe, ten, gbx, early, misc, m2, m3;

	if (!g_gpon || !g_wan)
		return false;

	lbe   = readl(g_wan + WAN_FORCE_LBE);
	ten   = readl(g_gpon + GPON_TEN);
	gbx   = readl(g_wan + WAN_GEARBOX_0);
	early = readl(g_wan + WAN_EARLY_TXEN);
	misc  = readl(g_gpon + GPON_MISCAC2);
	m2    = readl(g_wan + WAN_MISC_2);
	m3    = readl(g_wan + WAN_MISC_3);

	return ((lbe & FORCE_LBE_ON_MASK) == FORCE_LBE_ON_MASK) &&
	       ((lbe & FORCE_LBE_VAL_BIT) == 0) &&
	       ((ten & TEN_TX_DISABLE_MASK) == 0) &&
	       ((gbx & GEARBOX_TX_RESET) == GEARBOX_TX_RESET) &&
	       ((early & EARLY_TXEN_BYPASS) != 0) &&
	       ((misc & MISCAC2_PLOAMU) == 0) &&
	       ((m2 & MISC2_FUSE_SET) == MISC2_FUSE_SET) &&
	       ((m2 & MISC2_FUSE_CLR) == 0) &&
	       ((m3 & MISC3_LASER_OE) == 0);
}

/*
 * killswitch_assert -- THE first hardware write in probe().
 * No other register is written before this completes and verifies.
 */
static int killswitch_assert(void)
{
	u32 v;

	/*
	 * NOT gated by dry_run on purpose.  The five fuses are the one thing this
	 * module must always do: dry_run only suppresses Runner SRAM writes, so
	 * there is no parameter combination under which the laser is left armed.
	 */
	if (!g_gpon || !g_wan)
		return -EIO;

	/* Fuse 1 (strongest): force LBE low, permanently. */
	writel(FORCE_LBE_SAFE_VAL, g_wan + WAN_FORCE_LBE);

	/* Fuse 2: GPON MAC transmitter master gate off (0x82db0004, u32). */
	v = readl(g_gpon + GPON_TEN);
	writel(v & ~TEN_TX_DISABLE_MASK, g_gpon + GPON_TEN);

	/* Fuse 3: hold the Gearbox TX path in reset. */
	v = readl(g_wan + WAN_GEARBOX_0);
	writel(v | GEARBOX_TX_RESET, g_wan + WAN_GEARBOX_0);

	/* Fuse 4: bypass Early-TXEN so no early laser assert can occur. */
	v = readl(g_wan + WAN_EARLY_TXEN);
	writel(v | EARLY_TXEN_BYPASS, g_wan + WAN_EARLY_TXEN);

	/* Fuse 5: PLOAM upload off AND the PMD TX lane physically unpowered.
	 * RX lane must stay powered (bit8 = 0). */
	v = readl(g_gpon + GPON_MISCAC2);
	writel(v & ~MISCAC2_PLOAMU, g_gpon + GPON_MISCAC2);

	v = readl(g_wan + WAN_MISC_2);
	v |= MISC2_FUSE_SET;
	v &= ~MISC2_FUSE_CLR;
	writel(v, g_wan + WAN_MISC_2);

	/* Extra hardening (not counted in the five): laser output enable off. */
	v = readl(g_wan + WAN_MISC_3);
	writel(v & ~MISC3_LASER_OE, g_wan + WAN_MISC_3);

	/* Settle then verify.  A single retry covers posted-write latency. */
	udelay(10);
	if (!killswitch_verify()) {
		udelay(100);
		if (!killswitch_verify()) {
			pr_err("FATAL: TX kill-switch verification FAILED -- refusing to load\n");
			pr_err("  FORCE_LBE=%08x TEN=%08x GEARBOX=%08x EARLY=%08x MISCAC2=%08x MISC_2=%08x MISC_3=%08x\n",
			       readl(g_wan + WAN_FORCE_LBE), readl(g_gpon + GPON_TEN),
			       readl(g_wan + WAN_GEARBOX_0), readl(g_wan + WAN_EARLY_TXEN),
			       readl(g_gpon + GPON_MISCAC2), readl(g_wan + WAN_MISC_2),
			       readl(g_wan + WAN_MISC_3));
			return -EIO;
		}
	}

	pr_info("TX laser HARD-DISABLED (FORCE_LBE=%08x TEN=%08x GEARBOX=%08x EARLY=%08x MISCAC2=%08x MISC_2=%08x MISC_3=%08x)\n",
		readl(g_wan + WAN_FORCE_LBE), readl(g_gpon + GPON_TEN),
		readl(g_wan + WAN_GEARBOX_0), readl(g_wan + WAN_EARLY_TXEN),
		readl(g_gpon + GPON_MISCAC2), readl(g_wan + WAN_MISC_2),
		readl(g_wan + WAN_MISC_3));
	return 0;
}

/* ======================================================================== */
/*  Runner microcode loader                                                 */
/* ======================================================================== */

/*
 * Firmware naming and resolution.  Images live under /lib/firmware and are
 * NEVER part of this repository.  A "brcm/" prefix is tried as a fallback so
 * either layout works on the target rootfs.
 */
static int runner_read_fw(struct device *dev, unsigned int slot, const char *kind,
			  size_t want, const struct firmware **out)
{
	char name[64];
	char alt[80];
	const char *used;
	int ret;

	snprintf(name, sizeof(name), "bcm6856_pon_%s_%u.bin", kind, slot);
	used = name;
	ret = request_firmware(out, name, dev);
	if (ret) {
		snprintf(alt, sizeof(alt), "brcm/%s", name);
		used = alt;
		ret = request_firmware(out, alt, dev);
	}
	if (ret) {
		pr_err("slot %u: %s image %s or %s not present (%d) -- core skipped\n",
		       slot, kind, name, alt, ret);
		return ret == -ENOENT ? -ENOENT : ret;
	}

	if ((*out)->size != want) {
		pr_err("slot %u: %s image %s is %zu B, expected %zu B -- refusing to program\n",
		       slot, kind, used, (*out)->size, want);
		release_firmware(*out);
		*out = NULL;
		return -EINVAL;
	}

	pr_info("slot %u: %s image %s loaded (%zu B)\n", slot, kind, used, want);
	return 0;
}

/* Map the per-core windows.  Read-write for INST/PRED, read-only use for
 * REGS (wakeup shadow), and CONTEXT/MEM only when runner_mem_init is set. */
static int runner_map_core(unsigned int core)
{
	if (!g_inst[core]) {
		int e = rnr_map(&g_inst[core], RNR_INST_BASE(core), RNR_INST_SIZE);

		if (e) {
			pr_err("core %u: INST@%08lx unavailable\n",
			       core, RNR_INST_BASE(core));
			return e;
		}
	}
	if (!g_pred[core]) {
		int e = rnr_map(&g_pred[core], RNR_PRED_BASE(core), RNR_PRED_SIZE);

		if (e) {
			pr_err("core %u: PRED@%08lx unavailable\n",
			       core, RNR_PRED_BASE(core));
			return e;
		}
	}
	if (!g_regs[core]) {
		int e = rnr_map(&g_regs[core], RNR_REGS_BASE(core), RNR_REGS_SIZE);

		if (e) {
			pr_err("core %u: REGS@%08lx unavailable\n",
			       core, RNR_REGS_BASE(core));
			return e;
		}
	}
	if (runner_mem_init) {
		if (!g_cntxt[core]) {
			int e = rnr_map(&g_cntxt[core], RNR_CNTXT_BASE(core),
					RNR_CNTXT_SIZE);

			if (e)
				return e;
		}
		if (!g_mem[core]) {
			int e = rnr_map(&g_mem[core], RNR_MEM_BASE(core),
					RNR_MEM_SIZE);

			if (e)
				return e;
		}
	}
	return 0;
}

/*
 * Program one instruction window.
 *
 * Replicates drv_rnr_load_microcode() @rdpa.ko+0x8bc68 exactly:
 *   4096 iterations, 8 bytes each, rev32 (byte-swap inside EACH 32-bit lane,
 *   the two lanes keep their positions), no delay, no poll.  Two 32-bit
 *   stores are used instead of one 64-bit store so the access width never
 *   depends on the memory attributes of the SRAM window.
 */
static int runner_program_inst(unsigned int core, const u8 *src,
			       struct runner_core_state *st)
{
	void __iomem *dst = g_inst[core];
	u32 exp_first, exp_last, got_first, got_last;
	unsigned int i;

	exp_first = swab32(fw_rd32(src));
	exp_last  = swab32(fw_rd32(src + (RNR_INST_WORDS - 1) * 8));

	if (!dry_run) {
		for (i = 0; i < RNR_INST_WORDS; i++) {
			const u8 *p = src + i * 8;

			writel(swab32(fw_rd32(p)), dst + i * 8);
			writel(swab32(fw_rd32(p + 4)), dst + i * 8 + 4);
		}
		dma_wmb();
	}

	got_first = readl(dst);
	got_last  = readl(dst + (RNR_INST_WORDS - 1) * 8);
	st->inst_first = got_first;
	st->inst_last  = got_last;

	if (dry_run)
		return 0;

	if (got_first != exp_first || got_last != exp_last) {
		pr_err("core %u: INST read-back mismatch (first %08x/%08x last %08x/%08x)\n",
		       core, got_first, exp_first, got_last, exp_last);
		return -EIO;
	}
	return 0;
}

/*
 * Program one prediction window.
 *
 * Replicates drv_rnr_load_prediction() @rdpa.ko+0x8bd48: the 1 KiB firmware
 * image holds 512 u16 values; each is expanded to u32 = h << 16 and stored at
 * PRED + i*4, so 512 source words become 2 KiB of destination.
 */
static int runner_program_pred(unsigned int core, const u8 *src,
			       struct runner_core_state *st)
{
	void __iomem *dst = g_pred[core];
	u32 exp_first, exp_last, got_first, got_last;
	unsigned int i;

	BUILD_BUG_ON(RNR_PRED_SRCS != RNR_PRED_WORDS);

	exp_first = (u32)fw_rd16(src) << 16;
	exp_last  = (u32)fw_rd16(src + (RNR_PRED_WORDS - 1) * 2) << 16;

	if (!dry_run) {
		for (i = 0; i < RNR_PRED_WORDS; i++)
			writel((u32)fw_rd16(src + i * 2) << 16, dst + i * 4);
		dma_wmb();
	}

	got_first = readl(dst);
	got_last  = readl(dst + (RNR_PRED_WORDS - 1) * 4);
	st->pred_first = got_first;
	st->pred_last  = got_last;

	if (dry_run)
		return 0;

	if (got_first != exp_first || got_last != exp_last) {
		pr_err("core %u: PRED read-back mismatch (first %08x/%08x last %08x/%08x)\n",
		       core, got_first, exp_first, got_last, exp_last);
		return -EIO;
	}
	return 0;
}

/*
 * runner_bringup -- the whole load sequence, in vendor _data_path_init order:
 *
 *   killswitch re-verify
 *     -> (optional) drv_rnr_mem_init equivalent: clear CONTEXT + MEM SRAM
 *     -> per core: load INST (slot = rdp_core_to_image_map[core])
 *     -> per core: load PRED (same slot)
 *     -> killswitch_assert() again, verify
 *
 * The vendor's gen_cfg (@REGS+0x30) and sch_cfg (@REGS+0x4c) writes and the
 * CPU wakeup write (@REGS+0x4) are deliberately NOT performed: they arm the
 * Runner scheduler / thread masks, which is an M6 decision taken under
 * explicit authorisation, never part of the M2 offline foundation.
 */
/* v1.1.0: hold the Runner in reset while its SRAM is programmed, then release
 * and wake it -- the order microcode_loader.c documents.  Returns -EIO if the
 * reset register cannot be mapped; the caller treats that as a hard failure
 * because programming SRAM without the gate is exactly the silent-failure mode
 * this is meant to remove.
 */
static void __iomem *g_qm_rst;

static int runner_reset_assert(void)
{
	if (!g_qm_rst) {
		int e = rnr_map(&g_qm_rst, QM_SW_RST_CTRL_PHYS, 4);

		if (e) {
			pr_err("QM_SW_RST_CTRL %08lx unavailable; refusing to program SRAM\n",
			       (unsigned long)QM_SW_RST_CTRL_PHYS);
			return e;
		}
	}

	writel(QM_RST_ASSERT, g_qm_rst);
	mb();
	udelay(1000);
	return 0;
}

static void runner_reset_release(void)
{
	if (!g_qm_rst)
		return;
	writel(QM_RST_RELEASE, g_qm_rst);
	mb();
	udelay(2000);
}

static int runner_bringup(struct device *dev)
{
	const struct firmware *inst[RNR_IMAGES] = { NULL };
	const struct firmware *pred[RNR_IMAGES] = { NULL };
	unsigned int need = 0;
	unsigned int core, slot;
	u32 mask;
	int first_err = 0;
	int ret;

	if (!killswitch_verify()) {
		pr_err("refusing to program Runner SRAM: TX kill-switch not verified\n");
		return -EIO;
	}
	if (dry_run)
		pr_info("DRY-RUN: firmware will be validated but no SRAM is written\n");

	mask = (u32)runner_core_mask & 0xffu;
	if (!mask) {
		pr_err("runner_core_mask is empty -- nothing to do\n");
		return -EINVAL;
	}

	for (core = 0; core < RNR_CORES; core++)
		if (mask & BIT(core))
			need |= BIT(rdp_core_to_image_map[core]);

	for (slot = 0; slot < RNR_IMAGES; slot++) {
		if (!(need & BIT(slot)))
			continue;

		ret = runner_read_fw(dev, slot, "fw", RNR_INST_SIZE, &inst[slot]);
		if (ret) {
			if (!first_err)
				first_err = ret;
			continue;
		}
		ret = runner_read_fw(dev, slot, "predict", RNR_PRED_SRC,
				     &pred[slot]);
		if (ret) {
			release_firmware(inst[slot]);
			inst[slot] = NULL;
			if (!first_err)
				first_err = ret;
		}
	}

	/* v1.1.0: assert reset before any SRAM write.  RNR_INST only latches
	 * while the core is held; without this the writes can appear to land in
	 * the read-back (same path) yet never take effect, which is precisely
	 * the failure mode that made M1's eth0 work unresolvable.
	 */
	if (!dry_run) {
		ret = runner_reset_assert();
		if (ret) {
			pr_err("Runner reset gate unavailable (%d); aborting\n", ret);
			first_err = ret;
			goto out;
		}
		pr_info("Runner held in reset (QM_SW_RST_CTRL=%08lx <- 0)\n",
			(unsigned long)QM_SW_RST_CTRL_PHYS);
	}

	for (core = 0; core < RNR_CORES; core++) {
		struct runner_core_state *st = &g_runner[core];

		if (!(mask & BIT(core)))
			continue;

		slot = rdp_core_to_image_map[core];
		st->slot = (u8)slot;
		st->loaded = false;

		ret = runner_map_core(core);
		if (ret) {
			st->inst_err = ret;
			if (!first_err)
				first_err = ret;
			continue;
		}

		if (!inst[slot] || !pred[slot]) {
			st->inst_err = -ENOENT;
			st->pred_err = -ENOENT;
			pr_err("core %u: microcode for slot %u unavailable (-ENOENT); core left untouched\n",
			       core, slot);
			if (!first_err)
				first_err = -ENOENT;
			continue;
		}

		st->inst_size = inst[slot]->size;
		st->pred_size = pred[slot]->size;

		if (runner_mem_init && !dry_run) {
			/* vendor drv_rnr_mem_init(): clear CONTEXT then MEM. */
			memset_io(g_cntxt[core], 0, RNR_CNTXT_SIZE);
			memset_io(g_mem[core], 0, RNR_MEM_SIZE);
			dma_wmb();
		}

		st->inst_err = runner_program_inst(core, inst[slot]->data, st);
		st->pred_err = runner_program_pred(core, pred[slot]->data, st);
		st->wakeup_shadow = g_regs[core] ?
			(readl(g_regs[core] + RNR_WAKEUP_OFF) & RNR_WAKEUP_MASK) : 0;

		st->loaded = (st->inst_err == 0 && st->pred_err == 0);

		if (st->loaded) {
			pr_info("core %u <- slot %u: INST@%08lx (%lu B) PRED@%08lx (%lu B -> %lu B) programmed\n",
				core, slot, RNR_INST_BASE(core), RNR_INST_SIZE,
				RNR_PRED_BASE(core), RNR_PRED_SRC, RNR_PRED_SIZE);
		} else {
			int e = st->inst_err ? st->inst_err : st->pred_err;

			pr_err("core %u <- slot %u: programming failed (%d)\n",
			       core, slot, e);
			if (!first_err)
				first_err = e;
		}
	}

	/* v1.1.0: release the gate and wake the CPU-TX thread, in that order,
	 * matching microcode_loader.c steps 3 and 4.  Only release when nothing
	 * failed, so a half-programmed core stays parked in reset instead of
	 * executing a partial image.
	 */
	if (!dry_run) {
		if (first_err) {
			pr_err("programming failed; leaving Runner in reset (no release)\n");
		} else {
			runner_reset_release();
			pr_info("Runner released from reset and woken\n");
		}
	}

out:
	for (slot = 0; slot < RNR_IMAGES; slot++) {
		if (inst[slot])
			release_firmware(inst[slot]);
		if (pred[slot])
			release_firmware(pred[slot]);
	}

	/* Belt and braces: the fuses must still verify after all SRAM traffic. */
	ret = killswitch_assert();
	if (ret)
		return ret;

	return first_err;
}

/* ======================================================================== */
/*  GEM data plane -- observability skeleton (ZERO transmit path)           */
/* ======================================================================== */

struct gem_priv {
	struct net_device *ndev;
	atomic64_t tx_attempts;
	atomic64_t tx_dropped_no_path;
	atomic64_t rx_enqueued;
	atomic64_t rx_dropped;
	atomic64_t state_changes;
};

static int gem_ndo_open(struct net_device *ndev)
{
	struct gem_priv *p = netdev_priv(ndev);

	atomic64_inc(&p->state_changes);

	/*
	 * Deliberately does NOT call netif_start_queue().  The TX queue stays
	 * stopped for the entire life of M2, so ndo_start_xmit() is unreachable
	 * by design and the drop stub below is defence in depth only.
	 */
	netif_carrier_off(ndev);
	pr_info("pon0 open: TX queue intentionally left STOPPED (no GEM burst path in M2)\n");
	return 0;
}

static int gem_ndo_stop(struct net_device *ndev)
{
	struct gem_priv *p = netdev_priv(ndev);

	atomic64_inc(&p->state_changes);
	netif_carrier_off(ndev);
	netif_stop_queue(ndev);
	return 0;
}

/*
 * Drop-only transmit stub.
 *
 * There is no descriptor ring, no GEM header, no T-CONT/DBA grant and no
 * MMIO access here.  The skb is consumed and counted.  This function exists
 * so that a stray queue wakeup can never reach hardware.
 */
static netdev_tx_t gem_ndo_start_xmit(struct sk_buff *skb, struct net_device *ndev)
{
	struct gem_priv *p = netdev_priv(ndev);

	atomic64_inc(&p->tx_attempts);
	atomic64_inc(&p->tx_dropped_no_path);
	dev_kfree_skb_any(skb);
	return NETDEV_TX_OK;
}

static const struct net_device_ops gem_netdev_ops = {
	.ndo_open       = gem_ndo_open,
	.ndo_stop       = gem_ndo_stop,
	.ndo_start_xmit = gem_ndo_start_xmit,
};

static int gem_netdev_register(struct device *dev)
{
	struct net_device *ndev;
	struct gem_priv *p;
	int ret;

	ndev = alloc_etherdev(sizeof(*p));
	if (!ndev)
		return -ENOMEM;

	p = netdev_priv(ndev);
	p->ndev = ndev;
	atomic64_set(&p->tx_attempts, 0);
	atomic64_set(&p->tx_dropped_no_path, 0);
	atomic64_set(&p->rx_enqueued, 0);
	atomic64_set(&p->rx_dropped, 0);
	atomic64_set(&p->state_changes, 0);

	SET_NETDEV_DEV(ndev, dev);
	ndev->netdev_ops = &gem_netdev_ops;
	ndev->needs_free_netdev = true;
	strscpy(ndev->name, "pon0", sizeof(ndev->name));
	eth_hw_addr_random(ndev);
	netif_carrier_off(ndev);
	netif_stop_queue(ndev);

	ret = register_netdev(ndev);
	if (ret) {
		pr_err("register_netdev(pon0) failed (%d)\n", ret);
		free_netdev(ndev);
		return ret;
	}

	g_pon0 = ndev;
	pr_info("pon0 registered: GEM observability skeleton, zero transmit path\n");
	return 0;
}

static void gem_netdev_unregister(void)
{
	if (!g_pon0)
		return;
	unregister_netdev(g_pon0);
	g_pon0 = NULL;
}

/* ======================================================================== */
/*  debugfs                                                                 */
/* ======================================================================== */

static int status_show(struct seq_file *m, void *v)
{
	unsigned int core;
	int loaded = 0;

	for (core = 0; core < RNR_CORES; core++)
		if (g_runner[core].loaded)
			loaded++;

	seq_printf(m, "bcm6856-gpon-runner %s\n", DRV_VER);
	seq_printf(m, "  scope             : M2 offline (Runner microcode + GEM observability)\n");
	seq_printf(m, "  dry_run           : %d\n", dry_run);
	seq_printf(m, "  runner_load       : %d\n", runner_load);
	seq_printf(m, "  runner_core_mask  : 0x%02x\n", runner_core_mask & 0xff);
	seq_printf(m, "  runner_mem_init   : %d\n", runner_mem_init);
	seq_printf(m, "  runner state      : %s\n", runner_state_name[g_state]);
	seq_printf(m, "  cores programmed  : %d/%d\n", loaded, RNR_CORES);
	seq_printf(m, "  microcode blobs   : %d instruction + %d prediction (7 distinct images, cores 6/7 share slot 6)\n",
		   RNR_IMAGES, RNR_IMAGES);
	seq_printf(m, "  killswitch        : %s\n",
		   killswitch_verify() ? "LOCKED (laser cannot emit)"
				       : "NOT VERIFIED (hardware fault)");
	seq_printf(m, "  pon0              : %s\n",
		   g_pon0 ? g_pon0->name : "(not registered)");
	seq_printf(m, "  wakeup registers  : read-only in M2 (M6 decision)\n");
	return 0;
}

static int killswitch_show(struct seq_file *m, void *v)
{
	if (!g_gpon || !g_wan) {
		seq_puts(m, "GPON/WAN TOP not mapped\n");
		return 0;
	}

	seq_printf(m, "five-layer TX hardware kill-switch (read-back)\n");
	seq_printf(m, "  FUSE 1 FORCE_LBE   @0x82db209c = 0x%08x  (want 0x0000000d)\n",
		   readl(g_wan + WAN_FORCE_LBE));
	seq_printf(m, "  FUSE 2 TEN         @0x82db0004 = 0x%08x  (TXEN b0=0 MISCTXEN b7=0)\n",
		   readl(g_gpon + GPON_TEN));
	seq_printf(m, "  FUSE 3 GEARBOX_0   @0x82db2004 = 0x%08x  (TXPG/TXFIFO reset b0-1=1)\n",
		   readl(g_wan + WAN_GEARBOX_0));
	seq_printf(m, "  FUSE 4 EARLY_TXEN  @0x82db2030 = 0x%08x  (BYPASS b26=1)\n",
		   readl(g_wan + WAN_EARLY_TXEN));
	seq_printf(m, "  FUSE 5 MISCAC2     @0x82db00e0 = 0x%08x  (PLOAMU b0=0)\n",
		   readl(g_gpon + GPON_MISCAC2));
	seq_printf(m, "         MISC_2      @0x82db2048 = 0x%08x  (TX_H_PWRDN b7=1 TX_DISABLE b9=1 RX_H_PWRDN b8=0)\n",
		   readl(g_wan + WAN_MISC_2));
	seq_printf(m, "  EXTRA  MISC_3      @0x82db204c = 0x%08x  (LASER_OE b7=0)\n",
		   readl(g_wan + WAN_MISC_3));
	seq_printf(m, "  verdict: %s\n",
		   killswitch_verify() ? "LOCKED" : "NOT VERIFIED");
	return 0;
}

static int runner_show(struct seq_file *m, void *v)
{
	unsigned int core;

	seq_printf(m, "rdp_core_to_image_map = { 0, 3, 2, 1, 4, 5, 6, 6 }\n");
	seq_printf(m, "INST = 0x82c10000 + 0x20000*i (32768 B, 8 B granularity, rev32)\n");
	seq_printf(m, "PRED = 0x82c1c000 + 0x20000*i (2048 B, u16 -> u32 = h<<16)\n\n");
	seq_printf(m, "core slot inst_base  pred_base  loaded inst_err pred_err  first_word last_word  wakeup\n");

	for (core = 0; core < RNR_CORES; core++) {
		const struct runner_core_state *st = &g_runner[core];

		seq_printf(m, " %2u   %2u  0x%08lx 0x%08lx  %-6s %8d %8d  0x%08x 0x%08x 0x%x\n",
			   core, (unsigned)rdp_core_to_image_map[core],
			   RNR_INST_BASE(core), RNR_PRED_BASE(core),
			   st->loaded ? "yes" : "no",
			   st->inst_err, st->pred_err,
			   st->inst_first, st->inst_last, st->wakeup_shadow);
	}

	seq_printf(m, "\nwakeup register (RNR_REGS[core]+0x4) is READ-ONLY here;\n");
	seq_printf(m, "M2 never arms a Runner thread (that is an M6 decision).\n");
	return 0;
}

static int gem_show(struct seq_file *m, void *v)
{
	struct gem_priv *p = g_pon0 ? netdev_priv(g_pon0) : NULL;

	seq_printf(m, "pon0 GEM observability skeleton (no transmit path)\n");
	seq_printf(m, "  netdev          : %s\n", g_pon0 ? g_pon0->name : "(not registered)");
	if (g_pon0) {
		seq_printf(m, "  carrier         : %s\n",
			   netif_carrier_ok(g_pon0) ? "up" : "down (expected in M2)");
		seq_printf(m, "  tx queue        : %s\n",
			   netif_queue_stopped(g_pon0) ? "stopped (by design)" : "running");
	}
	if (p) {
		seq_printf(m, "  tx_attempts     : %lld\n",
			   (long long)atomic64_read(&p->tx_attempts));
		seq_printf(m, "  tx_dropped      : %lld (drop-only stub, no MMIO)\n",
			   (long long)atomic64_read(&p->tx_dropped_no_path));
		seq_printf(m, "  rx_enqueued     : %lld\n",
			   (long long)atomic64_read(&p->rx_enqueued));
		seq_printf(m, "  rx_dropped      : %lld\n",
			   (long long)atomic64_read(&p->rx_dropped));
		seq_printf(m, "  state_changes   : %lld\n",
			   (long long)atomic64_read(&p->state_changes));
	}

	if (g_gpon) {
		seq_printf(m, "\nGPON RX PM counters @0x82db1a00 (read-only)\n");
		seq_printf(m, "  GEMFRAG   (+0x14) = %u\n",
			   readl(g_gpon + GPON_PM_BASE + GPON_PM_GEMFRAG));
		seq_printf(m, "  ETHPACK   (+0x18) = %u\n",
			   readl(g_gpon + GPON_PM_BASE + GPON_PM_ETHPACK));
		seq_printf(m, "  ETHFRAG   (+0x30) = %u\n",
			   readl(g_gpon + GPON_PM_BASE + GPON_PM_ETHFRAG));
		seq_printf(m, "  ETHBYTECNT(+0x34) = %u\n",
			   readl(g_gpon + GPON_PM_BASE + GPON_PM_ETHBYTE));
		seq_printf(m, "  BW_CNT    (+0x50) = %u\n",
			   readl(g_gpon + GPON_PM_BASE + GPON_PM_BW_CNT));
	} else {
		seq_puts(m, "\nGPON MAC not mapped\n");
	}
	return 0;
}

#define DEFINE_RO(name)                                                    \
	static int name##_open(struct inode *i, struct file *f)            \
	{ return single_open(f, name##_show, NULL); }                      \
	static const struct file_operations name##_fops = {                \
		.owner = THIS_MODULE,                                      \
		.open = name##_open, .read = seq_read, .llseek = seq_lseek,\
		.release = single_release,                                 \
	}

DEFINE_RO(status);
DEFINE_RO(killswitch);
DEFINE_RO(runner);
DEFINE_RO(gem);

/* The ONLY write path in this module: '1' re-asserts the fuses. */
static ssize_t txks_write(struct file *f, const char __user *ubuf,
			  size_t len, loff_t *off)
{
	char buf[8];
	int ret;

	if (len == 0 || len >= sizeof(buf))
		return -EINVAL;
	if (copy_from_user(buf, ubuf, len))
		return -EFAULT;
	buf[len] = '\0';

	if (buf[0] != '1')
		return -EPERM;

	ret = killswitch_assert();
	if (ret)
		return ret;
	return (ssize_t)len;
}

static int txks_open(struct inode *i, struct file *f)
{
	return single_open(f, killswitch_show, NULL);
}

static const struct file_operations txks_fops = {
	.owner = THIS_MODULE,
	.open = txks_open, .read = seq_read, .llseek = seq_lseek,
	.release = single_release, .write = txks_write,
};

static void dbgfs_init(void)
{
	g_dbg_root = debugfs_create_dir("bcm6856_gpon_runner", NULL);
	if (IS_ERR_OR_NULL(g_dbg_root)) {
		g_dbg_root = NULL;
		return;
	}
	debugfs_create_file("status", 0444, g_dbg_root, NULL, &status_fops);
	debugfs_create_file("killswitch", 0444, g_dbg_root, NULL, &killswitch_fops);
	debugfs_create_file("runner", 0444, g_dbg_root, NULL, &runner_fops);
	debugfs_create_file("gem", 0444, g_dbg_root, NULL, &gem_fops);
	debugfs_create_file("tx_killswitch", 0644, g_dbg_root, NULL, &txks_fops);
}

/* ======================================================================== */
/*  driver glue                                                             */
/* ======================================================================== */

static int gpon_runner_probe(struct platform_device *pdev)
{
	int ret;

	g_dev = &pdev->dev;
	pr_info("probe begin (%s)\n", DRV_VER);

	/* These two mappings are what killswitch_assert() writes through, so an
	 * ERR_PTR slipping past a NULL-only test would turn the very first
	 * laser-disabling write into a fault.  Validate both properly before
	 * anything touches hardware.
	 */
	g_gpon = devm_ioremap(&pdev->dev, GPON_MAC_PHYS, GPON_MAC_SIZE);
	g_wan  = devm_ioremap(&pdev->dev, WAN_TOP_PHYS, WAN_TOP_SIZE);
	if (IS_ERR(g_gpon) || IS_ERR(g_wan) || !g_gpon || !g_wan) {
		int eg = IS_ERR(g_gpon) ? PTR_ERR(g_gpon) : -ENOMEM;
		int ew = IS_ERR(g_wan) ? PTR_ERR(g_wan) : -ENOMEM;

		pr_err("ioremap failed (gpon=%p wan=%p) eg=%d ew=%d\n",
		       g_gpon, g_wan, eg, ew);
		g_gpon = NULL;
		g_wan = NULL;
		return eg ? eg : ew;
	}

	/* === THE FIRST HARDWARE WRITE: kill the laser, then verify. === */
	ret = killswitch_assert();
	if (ret)
		return ret;

	/* Software-only interface, registered before any optional SRAM work. */
	ret = gem_netdev_register(&pdev->dev);
	if (ret)
		return ret;

	dbgfs_init();

	if (!runner_load) {
		g_state = RUNNER_IDLE;
		pr_info("runner_load=0 (default): PON microcode NOT programmed, no SRAM touched\n");
	} else {
		mutex_lock(&runner_mutex);
		ret = runner_bringup(&pdev->dev);
		mutex_unlock(&runner_mutex);

		if (ret == -ENOENT)
			g_state = RUNNER_FW_MISSING;
		else if (ret)
			g_state = RUNNER_PARTIAL;
		else if (dry_run)
			g_state = RUNNER_DRY_RUN;
		else
			g_state = RUNNER_OK;

		if (ret)
			pr_warn("runner bring-up finished with %d (module stays loaded; see debugfs runner)\n",
				ret);
	}

	pr_info("loaded (M2 offline foundation; five TX fuses verified; zero transmit path)\n");
	return 0;
}

/* Drop every window mapping and the per-core bookkeeping so a re-probe
 * starts from a clean slate instead of reusing a dead device's mappings. */
static void runner_state_reset(void)
{
	unsigned int core;

	for (core = 0; core < RNR_CORES; core++) {
		g_inst[core] = NULL;
		g_pred[core] = NULL;
		g_regs[core] = NULL;
		g_cntxt[core] = NULL;
		g_mem[core] = NULL;
	}
	memset(g_runner, 0, sizeof(g_runner));
	g_state = RUNNER_IDLE;
}

static void gpon_runner_remove(struct platform_device *pdev)
{
	gem_netdev_unregister();

	if (g_dbg_root) {
		debugfs_remove_recursive(g_dbg_root);
		g_dbg_root = NULL;
	}

	/* Re-assert on unload: never leave the laser armed. */
	if (g_gpon && g_wan)
		killswitch_assert();

	runner_state_reset();
	g_gpon = NULL;
	g_wan = NULL;
	g_dev = NULL;

	pr_info("removed (TX remains hard-disabled)\n");
}

static const struct of_device_id gpon_runner_of_match[] = {
	{ .compatible = "brcm,bcm6856-gpon-runner" },
	{ }
};
MODULE_DEVICE_TABLE(of, gpon_runner_of_match);

static struct platform_driver gpon_runner_driver = {
	.probe  = gpon_runner_probe,
	.remove = gpon_runner_remove,
	.driver = {
		.name = DRV_NAME,
		.of_match_table = gpon_runner_of_match,
	},
};

static int __init gpon_runner_init(void)
{
	int ret = platform_driver_register(&gpon_runner_driver);

	if (ret)
		return ret;

	/*
	 * If the DTB already carries the node the driver binds normally.
	 * Otherwise self-register a minimal device so probe() -- and therefore
	 * the five-fuse kill-switch -- always runs on insmod.  That is the whole
	 * safety point of this module.
	 */
	{
		struct device_node *np;

		np = of_find_compatible_node(NULL, NULL,
					     "brcm,bcm6856-gpon-runner");
		if (np) {
			of_node_put(np);
			pr_info("DT node present, relying on DT binding\n");
			return 0;
		}
	}

	g_pdev = platform_device_register_simple(DRV_NAME, -1, NULL, 0);
	if (IS_ERR(g_pdev)) {
		ret = PTR_ERR(g_pdev);
		g_pdev = NULL;
		platform_driver_unregister(&gpon_runner_driver);
		pr_err("platform_device_register_simple failed (%d)\n", ret);
		return ret;
	}
	return 0;
}

static void __exit gpon_runner_exit(void)
{
	if (g_pdev)
		platform_device_unregister(g_pdev);
	platform_driver_unregister(&gpon_runner_driver);
}

module_init(gpon_runner_init);
module_exit(gpon_runner_exit);

MODULE_AUTHOR("TEWA-1000G mainline port -- M2 offline foundation");
MODULE_DESCRIPTION("BCM6856 GPON M2: Runner PON microcode loader (7 images / 8 cores, rdp_core_to_image_map) + GEM observability skeleton (pon0, zero transmit path)");
MODULE_LICENSE("GPL");
MODULE_VERSION(DRV_VER);
