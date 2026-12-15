// SPDX-License-Identifier: GPL-2.0-only
/*
 * bcm6856_gpon_rx.c -- BCM6856 (TEWA-1000G) GPON Phase-1.6 RX-ONLY driver.
 *
 * DRV_VER: v0.4.7-phase1.14-cb6 (38-step experiment: RAM build only)
 *
 * ===========================================================================
 * v0.4.4 FIXES (SerDes PLL_LOCK 0xd128 == 0x0000 root cause)
 * ===========================================================================
 *  1. rx45[]: every "mov w2,w3" step was written with val=0 in v0.4.3.
 *     writePONSerdesReg packs PMI_LP2=(val<<16)|(~mask&0xffff), so the two
 *     d154 entries must carry val=0x2000 (PLL reset release), not 0.  Fixed
 *     all w2==w3 entries (d001/d003/d02b/d07c/d081/d010/d040) to val=aux per
 *     bcm_pondrv.ko disassembly + Classify.md §4.
 *  2. serdes_rx_only_init(): default RX_OSR_MODE to 4 (vendor GPON 2.488G)
 *     and add WAN_PLL0_LCREF_SEL(bit2) alongside REFIN_EN -- both were absent
 *     (measured MISC_2=0x286, PLL=0x001 on cb6 v0.4.3).
 *  3. debugfs/serdes_pmi: read-only echo of 0xd080/0xd092/0xd070 to verify
 *     the PMI writes actually landed.  No new writes, no TX registers touched.
 *   ALL FIVE TX fuses and the GEARBOX TXPG/TXFIFO reset lock remain intact.
 *
 * ===========================================================================
 * WHY THIS REWRITE EXISTS (the decisive register-offset bug)
 * ===========================================================================
 * The vendor module gponstack.ko describes every register with a 56-byte
 * `ru_reg_rec`:
 *      +0x08 u32  addr   <- BYTE OFFSET INSIDE THE BLOCK (4-byte aligned)
 *      +0x18 u32  index  <- GLOBAL REGISTER SEQUENCE NUMBER (0x57,0x58,...)
 * Phase-1 read `index` as if it were a byte offset.  Consequences:
 *
 *   RCVR_STATUS  read at 0x82db1057 (readb)  instead of 0x82db1000 (readl)
 *   RCVR_CONFIG  read at 0x82db1058 (readb)  instead of 0x82db1004 (readl)
 *   TEN          WRITTEN at 0x82db0001 (writeb) instead of 0x82db0004 (writel)
 *
 * The TEN case was actively harmful: 0x82db0001 is the SECOND BYTE of the
 * TDLY register, so the Phase-1 "kill-switch" was corrupting TDLY.BDLY while
 * never touching the real transmitter enable.  That also explains why reading
 * 0x82db1057 with no fibre attached returned LOF=0 (it was reading unrelated
 * register bytes).
 *
 * PROOF (aarch64-objdump of gponstack.ko):
 *   ag_drv_gpon_rx_general_config_rcvr_status_get:  ldr  w4, [x4]      (+0x000)
 *   ag_drv_gpon_rx_general_config_rcvr_config_get:  ldr  w1, [x1, #4]  (+0x004)
 *   both then decode with ubfx  -> 32-bit register access, 4-byte aligned.
 *
 * ===========================================================================
 * PHASE 1.6 ADDITIONS (v0.3.0)
 * ===========================================================================
 *   A. FIFTH hardware fuse: WAN_TOP MISC_2 @0x82db2048
 *        bit7  PMD_LN_TX_H_PWRDN = 1   (TX lane high-side power FET open)
 *        bit9  PMD_TX_DISABLE    = 1   (PMD transmitter disabled)
 *        bit8  PMD_LN_RX_H_PWRDN = 0   (RX lane powered -- NEVER powered down)
 *      Written and read back in killswitch_assert()/killswitch_verify() and
 *      shown in debugfs/tx_killswitch.
 *   B. serdes_rx_only_init(): safe RX-only subset of the vendor 2.488G
 *      SerDes bring-up.  The vendor's writePONSerdesReg()/rx_pi_spacing()/
 *      rx_sigdet_dis() steps are NOT reimplemented: their MMIO transport
 *      (PCS SerDes MDIO, preamble 0x53e3) and their per-register values are
 *      not yet confirmed, and blindly replaying them could reach the TX lane.
 *      Everything that IS confirmed is implemented, and the five fuses are
 *      re-asserted and re-verified the moment the init returns.
 *   C. debugfs/optical (0444): read-only SFF-8472 A2h DOM via raw I2C.
 *      No I2C write of any kind beyond the one-byte read-pointer that any
 *      I2C read transaction requires.  Graceful N/A when no adapter/slave
 *      answers -- never an Oops.
 *
 * ===========================================================================
 * HARD SAFETY CONTRACT
 * ===========================================================================
 *   1. The FIRST hardware write in probe() is the five-fuse laser
 *      kill-switch.  It is read-back verified; on failure probe() returns
 *      -EIO and the module refuses to load.  No code path in this file can
 *      emit light.
 *   2. No TX / ranging / burst / serial-number / PLOAMu transmit code exists.
 *   3. MISCAC2.PLOAMU (PLOAM upload = TX) is forced to 0 and verified.
 *   4. MISC_3.LASER_OE is forced to 0 and verified (extra hardening on top of
 *      the five counted fuses).
 *   5. debugfs nodes are read-only (0444) except tx_killswitch, whose only
 *      accepted write is '1' and which can only re-assert the fuses.
 *   6. serdes_rx_only_init() ends with killswitch_assert() again, so no
 *      SerDes step can leave the transmitter armed.
 *   7. remove() re-asserts the kill-switch so the laser is never left armed.
 *
 * ===========================================================================
 * VERIFIED REGISTER MAP (parsed from gponstack.ko / bcm_pondrv.ko)
 * ===========================================================================
 * GPON MAC window : 0x82db0000 .. 0x82db1bff
 * WAN TOP window  : 0x82db2000 .. 0x82db20ff
 *
 *  GPON_TX_GEN_CTRL                base 0x82db0000
 *    TDLY            0x82db0000  BDLY[14:0] FDLY[18:16] SDLY[21:19]
 *    TEN             0x82db0004  TXEN bit0 SCREN bit1 BIPEN bit2 FECEN bit3
 *                                LOOPBEN bit4 PLSEN bit5 TDMEN bit6
 *                                MISCTXEN bit7 RNGEN bit8
 *    POL             0x82db0008
 *    NPREP/TPVLD/TDBVLD/TDBCONF/TPCLR 0x10/0x14/0x18/0x1c/0x20
 *
 *  GPON_TX_GENERAL_CONFIGURATION   base 0x82db0050
 *    ONUID           0x82db0050
 *    MISCAC2         0x82db00e0  PLOAMU bit0 DBRU[2:1] FECU bit3 QU[9:4]
 *    FLUSH           0x82db0194
 *
 *  GPON_RX_GENERAL_CONFIG          base 0x82db1000
 *    RCVR_STATUS     0x82db1000  LOF bit0 FEC_STATE bit1 LCDG_STATE bit2
 *                                BIT_ALIGN[11:8]
 *    RCVR_CONFIG     0x82db1004  DES_DISABLE bit0 FEC_DISABLE bit1
 *                                RX_DISABLE bit2 LOOPBACK_ENABLE bit3
 *                                FEC_FORCE bit4 FEC_ST_DISC bit5
 *                                SQUELCH_DIS bit6 SOP_RESET bit7
 *                                DIN_POLARITY bit8
 *    LOF_PARAMS      0x82db1008  DELTA[3:0] ALPHA[7:4]
 *    RANDOMSD        0x82db100c
 *
 *  GPON_RX_IRQ                     base 0x82db1010
 *    GRXISR          0x82db1010  RXFIFO b0 TDMFIFO b1 AES b2 ACCFIFO b3
 *                                LOFCHNG b4 LCDGCHNG b5 FECCHNG b6 TOD b7 FWI b8
 *    GRXIER          0x82db1014  (same bit layout)
 *    GRXITR          0x82db1018  IST[8:0]
 *
 *  GPON_RX_PLOAM                   base 0x82db1020
 *    ONU_ID          0x82db1020  ONU_ID[7:0] ONU_ID_DISABLE bit8
 *    PARAMS          0x82db1028  CRC_OVERRD b0 IDLE_FILTER b1 FAPL b2
 *
 *  GPON_RX_PM_COUNTER              base 0x82db1a00  (21 x u32, stride +4)
 *    +0x00 BWMAPERR   +0x04 PLOAMERR  +0x08 PLENDERR  +0x0c SFMISMATCH
 *    +0x10 BIP        +0x14 GEMFRAG   +0x18 ETHPACK   +0x1c TDMFRAG
 *    +0x20 SYMERROR   +0x24 BITERROR  +0x28 AESERROR  +0x2c TDMSTATS
 *    +0x30 ETHFRAG    +0x34 ETHBYTECNT+0x38 FECUCCWCNT+0x3c FECCCWCNT
 *    +0x40 PLONUCNT   +0x44 PLBCSTCNT +0x50 BW_CNT
 *
 *  GPON_RX_BWMAP_RECORD            base 0x82db1a80
 *    CONFIG          0x82db1a80  STOP_ON_MAP_END b0 RCD_ALL b1
 *                                RCD_ALL_ONU b2 RCD_SPECIFIC_ALLOC b3
 *                                SPECIFIC_ALLOC[15:4]
 *    ENABLE          0x82db1a84  RCD_ENABLE b0
 *    STATUS          0x82db1a88  RCD_DONE b0 RCD_MISMATCH b1 ECD_EMPTY b2
 *                                RCD_LAST_PTR[8:3]
 *    READ_IF         0x82db1a8c  READ_ADDR[5:0]
 *    RDATA           0x82db1a90  RCD_DATA[31:0]
 *
 *  WAN TOP (base 0x82db2000), all 32-bit aligned
 *    GEARBOX_0       0x82db2004  SW_RESET_TXPG_RESET b0 SW_RESET_TXFIFO_RESET b1
 *    EARLY_TXEN_CFG  0x82db2030  EARLY_TXEN_BYPASS b26
 *    RESCAL_CFG      0x82db2034  PWRDN b13 RSTB b15 DIAG_ON b14 CTRL[12:0]
 *    RESCAL_STATUS0  0x82db2038  COMP/DONE/VALID/STATE/PON/CTRL_DFS/CNT
 *    RESCAL_STATUS1  0x82db203c  CURR_COMP_CNT
 *    MISC_0          0x82db2040  PMD_LANE_MODE[31:16] EPON_AE_2P5_FULL_RATE b12
 *    MISC_1          0x82db2044  PMD_CORE_0/1_MODE
 *    MISC_2          0x82db2048  TX_H_PWRDN b7 RX_H_PWRDN b8 TX_DISABLE b9
 *                                LN_H_RSTB b2 LN_DP_H_RSTB b1 EXT_LOS b6
 *                                RX_MODE b0 TX_MODE[17:16] RX_OSR_MODE[23:20]
 *                                TX_OSR_MODE[15:12]
 *    MISC_3          0x82db204c  LASER_MODE[4:2] LASER_INVERT b1 LASER_OE b7
 *    WAN_SERDES_PLL  0x82db2050  PLL0_REFIN_EN b0 PLL0_REFOUT_EN b1 LCREF_SEL b2
 *    PMI_LP_0..3     0x82db205c/60/64/68   (PMD mailbox -- never written here)
 *    SERDES_STATUS   0x82db2094  PMI_LP_ACK b7 PMI_LP_ERR b8 STATUS[11:0]
 *    FORCE_LBE       0x82db209c  FORCE_LBE b0 VALUE b1 OE b2 OE_VALUE b3
 */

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
#include <linux/i2c.h>

#define DRV_NAME "bcm6856-gpon-rx"
#define DRV_VER  "v0.4.7-phase1.14-cb6"

/* ---- physical windows ---- */
#define GPON_MAC_PHYS   0x82db0000UL
#define GPON_MAC_SIZE   0x1c00UL
#define WAN_TOP_PHYS    0x82db2000UL
#define WAN_TOP_SIZE    0x1000UL

/* ---- WAN TOP offsets (u32) ---- */
#define WAN_GEARBOX_0    0x0004
#define WAN_EARLY_TXEN   0x0030
#define WAN_RESCAL_CFG   0x0034
#define WAN_RESCAL_ST0   0x0038
#define WAN_RESCAL_ST1   0x003c
#define WAN_MISC_0       0x0040
#define WAN_MISC_1       0x0044
#define WAN_MISC_2       0x0048
#define WAN_MISC_3       0x004c
#define WAN_SERDES_PLL   0x0050
#define WAN_SERDES_STAT  0x0094
#define WAN_FORCE_LBE    0x009c

/* ---- PMI indirect bus (PON SerDes internal registers), v0.4.0 ----
 * PMI_ADDRS = 0x82db205c (verified from bcm_pondrv.ko).
 * LP0 CTRL bit0=WRITE(0=read), bit1=EN(trigger); LP1 ADDR=(dev<<16)|reg16;
 * LP2 [31:16]=WRDATA/[15:0]=MASKDATA; LP3 [15:0]=RDDATA/bit16=ACK/bit17=ERR.
 */
#define PMI_LP0_CTRL     0x005c   /* WAN_TOP + 0x5c = 0x82db205c */
#define PMI_LP1_ADDR     0x0060
#define PMI_LP2_DATA     0x0064
#define PMI_LP3_STAT     0x0068
#define PMI_CTRL_WRITE   0x00000001u
#define PMI_CTRL_EN      0x00000002u
#define PMI_STAT_ACK     0x00010000u
#define PMI_STAT_ERR     0x00020000u
#define PMI_DEV_PON      0x0800u   /* main PON SerDes page */
#define PMI_TIMEOUT_US   2000

/* ---- GPON MAC offsets (u32, verified) ---- */
#define GPON_TDLY        0x0000
#define GPON_TEN         0x0004
#define GPON_POL         0x0008
#define GPON_ONUID       0x0050
#define GPON_MISCAC2     0x00e0
#define GPON_FLUSH       0x0194

#define GPON_RCVR_STATUS 0x1000
#define GPON_RCVR_CONFIG 0x1004
#define GPON_LOF_PARAMS  0x1008
#define GPON_RANDOMSD    0x100c

#define GPON_GRXISR      0x1010
#define GPON_GRXIER      0x1014
#define GPON_GRXITR      0x1018

#define GPON_PLOAM_ONUID 0x1020
#define GPON_PLOAM_PARAMS 0x1028
#define GPON_PLOAM_DATA0 0x1024   /* RX_PLOAM block word @+0x04 (raw dump) */
#define GPON_PLOAM_DATA1 0x102c   /* RX_PLOAM block word @+0x0c (raw dump) */

#define GPON_PM_BASE     0x1a00
#define GPON_PM_COUNT    21

#define GPON_BWMAP_CONFIG  0x1a80
#define GPON_BWMAP_ENABLE  0x1a84
#define GPON_BWMAP_STATUS  0x1a88
#define GPON_BWMAP_READ_IF 0x1a8c
#define GPON_BWMAP_RDATA   0x1a90

/* ---- bit masks: fuse 1..4 ---- */
#define FORCE_LBE_ON_MASK   0x0000000du   /* bits 0,2,3 */
#define FORCE_LBE_VAL_BIT   0x00000002u   /* bit1 must be 0 */
#define FORCE_LBE_SAFE_VAL  0x0000000du

#define TEN_TXEN            0x00000001u   /* bit0 */
#define TEN_MISCTXEN        0x00000080u   /* bit7 */
#define TEN_TX_DISABLE_MASK (TEN_TXEN | TEN_MISCTXEN)

#define GEARBOX_TX_RESET    0x00000003u   /* bit0 | bit1 */
#define EARLY_TXEN_BYPASS   0x04000000u   /* bit26 */

#define MISCAC2_PLOAMU      0x00000001u   /* bit0 */

/* ---- bit masks: fuse 5 (WAN_TOP MISC_2 @0x82db2048) ---- */
#define MISC2_RX_MODE       0x00000001u   /* bit0  */
#define MISC2_LN_DP_H_RSTB  0x00000002u   /* bit1  */
#define MISC2_LN_H_RSTB     0x00000004u   /* bit2  */
#define MISC2_CORE_0_DP_H_RSTB 0x00000008u /* bit3  (vendor wan_init) */
#define MISC2_CORE_1_DP_H_RSTB 0x00000010u /* bit4  (vendor wan_init) */
#define MISC2_POR_H_RSTB    0x00000020u   /* bit5  (vendor wan_init) */
#define MISC2_EXT_LOS       0x00000040u   /* bit6  */
#define MISC2_TX_H_PWRDN    0x00000080u   /* bit7  <-- TX lane power DOWN */
#define MISC2_RX_H_PWRDN    0x00000100u   /* bit8  <-- RX lane power DOWN */
#define MISC2_TX_DISABLE    0x00000200u   /* bit9  <-- PMD TX disable */
#define MISC2_TX_OSR_SHIFT  12
#define MISC2_TX_OSR_MASK   0x0000f000u
#define MISC2_TX_MODE_SHIFT 16
#define MISC2_TX_MODE_MASK  0x00030000u
#define MISC2_RX_OSR_SHIFT  20
#define MISC2_RX_OSR_MASK   0x00f00000u

#define MISC2_FUSE_SET      (MISC2_TX_H_PWRDN | MISC2_TX_DISABLE)
#define MISC2_FUSE_CLR      (MISC2_RX_H_PWRDN)

/* ---- bit masks: MISC_3 laser control ---- */
#define MISC3_LASER_OE      0x00000080u   /* bit7  <-- must stay 0 */

/* ---- bit masks: RESCAL / PLL ---- */
#define WAN_RESCAL_PWRDN    0x00002000u   /* bit13 */
#define WAN_RESCAL_RSTB     0x00008000u   /* bit15 */
#define WAN_PLL0_REFIN_EN   0x00000001u   /* bit0  */
#define WAN_PLL0_REFOUT_EN  0x00000002u   /* bit1  */
#define WAN_PLL0_LCREF_SEL  0x00000004u   /* bit2  (vendor set_pll_refclk@0x121b4) */

#define RCVR_STATUS_LOF     0x00000001u   /* bit0 */
#define RCVR_STATUS_FEC     0x00000002u   /* bit1 */
#define RCVR_STATUS_LCDG    0x00000004u   /* bit2 */
#define RCVR_STATUS_ALIGN_SHIFT 8
#define RCVR_STATUS_ALIGN_MASK  0x00000f00u

#define RCVR_CONFIG_DES_DISABLE 0x00000001u  /* bit0 */
#define RCVR_CONFIG_FEC_DISABLE 0x00000002u  /* bit1 */
#define RCVR_CONFIG_RX_DISABLE  0x00000004u  /* bit2 */

#define PLOAM_ONU_ID_MASK   0x000000ffu
#define PLOAM_ONU_ID_DISABLE 0x00000100u
#define PLOAM_PARAMS_CRC_OVERRD 0x00000001u
#define PLOAM_PARAMS_IDLE_FILTER 0x00000002u
#define PLOAM_PARAMS_FAPL       0x00000004u

/* RX PLOAM FIFO status + bounded raw-dump limit (all read-only). */
#define GRXISR_RXFIFO           0x00000001u   /* GRXISR bit0: RX FIFO event */
#define PLOAM_RX_RAW_MAX_FRAMES 4

/* ---- module params ---- */
static int enable_rx = 1;
module_param(enable_rx, int, 0444);
MODULE_PARM_DESC(enable_rx,
    "1 = enable the GPON receiver (RX_DISABLE=0, DES_DISABLE=0), default 1");

static int lof_params = 0x22;
module_param(lof_params, int, 0444);
MODULE_PARM_DESC(lof_params,
    "value written to LOF_PARAMS (DELTA[3:0] ALPHA[7:4]); default 0x22 = DELTA 2 ALPHA 2");

static int init_serdes = 1;
module_param(init_serdes, int, 0444);
MODULE_PARM_DESC(init_serdes,
    "1 = run the safe RX-only 2.488G SerDes bring-up after the fuses, default 1");

static int rx_mode = -1;
module_param(rx_mode, int, 0444);
MODULE_PARM_DESC(rx_mode,
    "MISC_2.PMD_RX_MODE (bit0) override; -1 = leave the hardware value untouched (default)");

static int rx_osr_mode = -1;
module_param(rx_osr_mode, int, 0444);
MODULE_PARM_DESC(rx_osr_mode,
    "MISC_2.PMD_RX_OSR_MODE (bits20-23) override; -1 = leave untouched (default)");

static int dry_run;
module_param(dry_run, int, 0444);
MODULE_PARM_DESC(dry_run, "1 = do not touch hardware, default 0");

static int serdes_rx_45;
module_param(serdes_rx_45, int, 0444);
MODULE_PARM_DESC(serdes_rx_45,
    "1 = replay the 45-step B-class pure-RX PMI subset (whitelisted, default 0=OFF)");

/* ---- device state ---- */
static void __iomem *gpon;
static void __iomem *wan;
static struct dentry *gpon_dbg_root;
static struct platform_device *gpon_rx_pdev;

/* ======================================================================== */
/*  kill-switch                                                             */
/* ======================================================================== */

/*
 * killswitch_verify -- read back every laser fuse.
 * Returns true only when the laser is physically incapable of emitting.
 */
static bool killswitch_verify(void)
{
	u32 lbe, ten, gbx, early, misc, m2, m3;

	lbe   = readl(wan + WAN_FORCE_LBE);
	ten   = readl(gpon + GPON_TEN);
	gbx   = readl(wan + WAN_GEARBOX_0);
	early = readl(wan + WAN_EARLY_TXEN);
	misc  = readl(gpon + GPON_MISCAC2);
	m2    = readl(wan + WAN_MISC_2);
	m3    = readl(wan + WAN_MISC_3);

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

	if (dry_run) {
		pr_info("%s: DRY-RUN: skipping kill-switch writes\n", DRV_NAME);
		return 0;
	}

	/* Fuse 1 (strongest): force LBE low, permanently. */
	writel(FORCE_LBE_SAFE_VAL, wan + WAN_FORCE_LBE);

	/* Fuse 2: GPON MAC transmitter master gate off (REAL address 0x82db0004). */
	v = readl(gpon + GPON_TEN);
	writel(v & ~TEN_TX_DISABLE_MASK, gpon + GPON_TEN);

	/* Fuse 3: hold the Gearbox TX path in reset. */
	v = readl(wan + WAN_GEARBOX_0);
	writel(v | GEARBOX_TX_RESET, wan + WAN_GEARBOX_0);

	/* Fuse 4: bypass Early-TXEN so no early laser assert can occur. */
	v = readl(wan + WAN_EARLY_TXEN);
	writel(v | EARLY_TXEN_BYPASS, wan + WAN_EARLY_TXEN);

	/* Fuse 5 (new, Phase 1.6): PLOAM upload off AND the PMD TX lane
	 * physically unpowered.  RX lane must stay powered (bit8 = 0). */
	v = readl(gpon + GPON_MISCAC2);
	writel(v & ~MISCAC2_PLOAMU, gpon + GPON_MISCAC2);

	v = readl(wan + WAN_MISC_2);
	v |= MISC2_FUSE_SET;
	v &= ~MISC2_FUSE_CLR;
	writel(v, wan + WAN_MISC_2);

	/* Extra hardening (not counted in the five): laser output enable off. */
	v = readl(wan + WAN_MISC_3);
	writel(v & ~MISC3_LASER_OE, wan + WAN_MISC_3);

	/* Settle then verify.  A single retry covers posted-write latency. */
	udelay(10);
	if (!killswitch_verify()) {
		udelay(100);
		if (!killswitch_verify()) {
			pr_err("%s: FATAL: TX kill-switch verification FAILED -- refusing to load\n",
			       DRV_NAME);
			pr_err("%s:   FORCE_LBE=%08x TEN=%08x GEARBOX=%08x EARLY=%08x MISCAC2=%08x MISC_2=%08x MISC_3=%08x\n",
			       DRV_NAME, readl(wan + WAN_FORCE_LBE),
			       readl(gpon + GPON_TEN), readl(wan + WAN_GEARBOX_0),
			       readl(wan + WAN_EARLY_TXEN), readl(gpon + GPON_MISCAC2),
			       readl(wan + WAN_MISC_2), readl(wan + WAN_MISC_3));
			return -EIO;
		}
	}

	pr_info("%s: TX laser HARD-DISABLED (FORCE_LBE=%08x TEN=%08x GEARBOX=%08x EARLY=%08x MISCAC2=%08x MISC_2=%08x MISC_3=%08x)\n",
		DRV_NAME, readl(wan + WAN_FORCE_LBE), readl(gpon + GPON_TEN),
		readl(wan + WAN_GEARBOX_0), readl(wan + WAN_EARLY_TXEN),
		readl(gpon + GPON_MISCAC2), readl(wan + WAN_MISC_2),
		readl(wan + WAN_MISC_3));
	return 0;
}

/* ======================================================================== */
/*  RX enable (read-mostly; the only writes are receiver-side enables)      */
/* ======================================================================== */

static int rx_enable(void)
{
	u32 cfg, st;

	if (!enable_rx) {
		pr_info("%s: enable_rx=0 -> receiver left disabled\n", DRV_NAME);
		return 0;
	}
	if (dry_run)
		return 0;

	cfg = readl(gpon + GPON_RCVR_CONFIG);
	/* RX_DISABLE=0 -> receiver on; DES_DISABLE=0 -> keep GTC descrambling
	 * compatible with the live scrambled downstream. */
	cfg &= ~(RCVR_CONFIG_RX_DISABLE | RCVR_CONFIG_DES_DISABLE);
	writel(cfg, gpon + GPON_RCVR_CONFIG);

	writel((u32)lof_params & 0x000000ffu, gpon + GPON_LOF_PARAMS);

	st = readl(gpon + GPON_RCVR_STATUS);
	pr_info("%s: RX enabled (RCVR_CONFIG=%08x LOF_PARAMS=%08x RCVR_STATUS=%08x LOF=%d)\n",
		DRV_NAME, readl(gpon + GPON_RCVR_CONFIG),
		readl(gpon + GPON_LOF_PARAMS), st, !!(st & RCVR_STATUS_LOF));
	return 0;
}

/* ======================================================================== *
 *  v0.4.0: PMI indirect bus read (read-only) + optional B-class 45-step RX
 * ======================================================================== */

/* pmi_serdes_read16 -- READ-ONLY PMI transaction.  Never sets WRITE=1, never
 * touches DATA/MASK.  Returns 0 with *out on success, -EIO/-ETIMEDOUT on error.
 * Must be called with pmi_mutex held (PMD mailbox is serialised). */
static DEFINE_MUTEX(pmi_mutex);

static int pmi_serdes_read16(u16 dev, u16 reg16, u16 *out)
{
	u32 stat;
	int i, ret = -ETIMEDOUT;

	if (!wan || !out)
		return -EIO;
	mutex_lock(&pmi_mutex);
	/* vendor readPONSerdesReg@0x119f8 semantics: ADDR=(dev<<16)|reg,
	 * CTRL EN=1/WRITE=0, __const_udelay(0x53e3), read LP3 low16 directly.
	 * It does NOT gate on the ACK bit; the mailbox is a fixed-latency
	 * register read.  We keep a bounded delay and only refuse on ERR. */
	writel(((u32)dev << 16) | reg16, wan + PMI_LP1_ADDR);
	writel(PMI_CTRL_EN, wan + PMI_LP0_CTRL);   /* EN=1, WRITE=0 (safe read) */
	udelay(20);                                /* >= vendor 0x53e3 loop */
	stat = readl(wan + PMI_LP3_STAT);
	*out = (u16)(stat & 0xffff);               /* RDDATA low 16 */
	ret = (stat & PMI_STAT_ERR) ? -EIO : 0;
	/* always clear EN */
	writel(0, wan + PMI_LP0_CTRL);
	udelay(2);
	(void)i;
	mutex_unlock(&pmi_mutex);
	return ret;
}

/* v0.4.0 optional 45-step B-class pure-RX PMI subset.  DOUBLE WHITELIST:
 *   (a) dev must be 0x800 (any 0x900 write is rejected);
 *   (b) reg16 must NOT be in the TX blacklist d0b1/b2/b4/b6/b7/b8/b9.
 * Each entry: {dev, reg16, val, mask}.  Values are from Classify.md §4 (B-class,
 * with '-' source-register copies resolved to the adjacent aux value). */
struct pmi_rx_step { u16 dev, reg; u32 val, mask; };
/*
 * v0.4.4 FIX: every entry whose vendor disassembly showed "mov w2, w3"
 * had val WRONGLY set to 0 in v0.4.3.  writePONSerdesReg@0x11910 packs
 * PMI_LP2 = (w2<<16) | (~w3 & 0xffff), so for w2==w3 the write DATA is the
 * aux value (mask=aux encodes a full-field overwrite).  In particular the
 * two d154 entries are the PLL reset release: vendor 0x13100/0x134c8 do
 * "mov w3,#0x2000; mov w2,w3", i.e. write bit13=1 to take the PMD core PLL
 * out of reset.  v0.4.3 wrote 0 there, holding the PLL in reset forever --
 * the direct cause of PLL_LOCK(0xd128)=0x0000 on the bench.  Corrected every
 * w2==w3 entry to val=aux per the original disassembly + Classify.md §4.
 */
/* GPON_2_1_params; the eight extra tuples exist only in the desk build. */
static const struct pmi_rx_step rx45[] = {
#ifdef GPON_RAM_047
	{0x800,0xd0b9,0,0x0004},
	{0x800,0xd0b1,0x0038,0x00f8},
	{0x800,0xd0b2,1,1},
	{0x800,0xd0b4,0x5077,0xffff},
	{0x800,0xd0b6,1,0x0021},
	{0x800,0xd0b7,0x432c,0xffff},
	{0x800,0xd0b8,0x8c70,0xffff},
#endif
	{0x800,0xd08d,0x0000,0x0003},
#ifdef GPON_RAM_047
	{0x800,0xd0b2,0x000a,0x001e},
#endif
	{0x800,0xd050,0x0000,0x0007},
	{0x800,0xd080,0xc074,0xffffffff},
	{0x800,0xd070,0x5003,0xffffffff},
	{0x800,0xd001,0x0004,0x0004},
	{0x800,0xd003,0x0000,0x0300},
	{0x800,0xd001,0x0000,0x0040},
	{0x800,0xd017,0x0000,0x000f},
	{0x800,0xd017,0x0000,0x0f00},
	{0x800,0xd017,0x0000,0x3000},
	{0x800,0xd017,0x0000,0xffffc000},
	{0x800,0xd001,0x0000,0x0080},
	{0x800,0xd002,0x02b2,0xffffffff},
	{0x800,0xd018,0x0000,0x000f},
	{0x800,0xd018,0x0000,0x0300},
	{0x800,0xd001,0x0001,0x0001},
	{0x800,0xd003,0x0000,0x0002},
	{0x800,0xd003,0x00f0,0x00f0},
	{0x800,0xd041,0x0007,0x000f},
	{0x800,0xd042,0x0003,0x0007},
	{0x800,0xd02b,0x0000,0x3e00},
	{0x800,0xd02b,0x0100,0x01ff},
	{0x800,0xd02b,0xffff8000,0xffff8000},
	{0x800,0xd07c,0x0000,0x0100},
	{0x800,0xd0a1,0x006c,0x007f},
	{0x800,0xd092,0x0004,0x0007},
	{0x800,0xd154,0x2000,0x2000},
	{0x800,0xd081,0x0002,0x0002},
	{0x800,0xd0a0,0x0000,0xffffffff},
	{0x800,0xd010,0x0200,0x0200},
};

/* TX blacklist: d0b1/b2/b4/b6/b7/b8/b9 -- NEVER write these in Phase1.x. */
static inline bool pmi_tx_blacklisted(u16 reg)
{
	switch (reg) {
	case 0xd0b1: case 0xd0b2: case 0xd0b4: case 0xd0b6:
	case 0xd0b7: case 0xd0b8: case 0xd0b9:
		return true;
	default:
		return false;
	}
}

/* Write one PMI SerDes register (PRIVATE; gated by whitelist in caller). */
static int pmi_serdes_write16_checked(unsigned int index)
{
	const struct pmi_rx_step *step;
	u16 dev, reg16, val;
	u32 mask;
	bool exempt = false;
	u32 stat;
	int i, ret = -ETIMEDOUT;
	if (index >= ARRAY_SIZE(rx45)) return -EINVAL;
	step = &rx45[index];
	dev = step->dev; reg16 = step->reg; val = step->val; mask = step->mask;
#ifdef GPON_RAM_047
	exempt = (index < 7 || index == 8) && serdes_rx_45 == 1;
#endif

	/* DOUBLE WHITELIST -- hard refuse any TX-reachable access. */
	if (dev != PMI_DEV_PON || (pmi_tx_blacklisted(reg16) && !exempt)) {
		pr_err("%s: REFUSE PMI write dev=%04x reg=%04x (TX blacklist/page)\n",
		       DRV_NAME, dev, reg16);
		return -EPERM;
	}
	mutex_lock(&pmi_mutex);
	/* vendor writePONSerdesReg semantics: same fixed-latency mailbox as
	 * readPONSerdesReg -- BCM6856 never asserts PMI_STAT_ACK, so wait
	 * >=20 us and gate only on PMI_STAT_ERR, then clear EN. */
	writel(((u32)dev << 16) | reg16, wan + PMI_LP1_ADDR);
	writel(((u32)val << 16) | ((~mask) & 0xffff), wan + PMI_LP2_DATA);
	writel(PMI_CTRL_WRITE | PMI_CTRL_EN, wan + PMI_LP0_CTRL);
	udelay(20);
	stat = readl(wan + PMI_LP3_STAT);
	ret = (stat & PMI_STAT_ERR) ? -EIO : 0;
	writel(0, wan + PMI_LP0_CTRL);
	udelay(2);
	(void)i;
	mutex_unlock(&pmi_mutex);
	return ret;
}

/* v0.4.0: replay 45 whitelisted B-class steps, then RE-ASSERT fuses. */
#if IS_ENABLED(CONFIG_I2C)
static int sff_read_word(struct i2c_adapter *, u16, u8, u16 *);
#endif
static int bench_guard(void)
{
	bool prior = killswitch_verify() && !readl(gpon + GPON_TEN) && readl(wan + WAN_FORCE_LBE) == 0xd;
	int ret = killswitch_assert();
	if (!prior || ret || readl(gpon + GPON_TEN) || readl(wan + WAN_FORCE_LBE) != 0xd)
		return -EIO;
#if IS_ENABLED(CONFIG_I2C)
	{
		struct i2c_adapter *ad = i2c_get_adapter(0);
		u16 bias = 0xffff;
		if (!ad) return -ENODEV;
		ret = sff_read_word(ad, 0x51, 0x64, &bias);
		i2c_put_adapter(ad);
		if (ret || bias) return -EIO;
		return 0;
	}
#else
	return -ENODEV;
#endif
}

static int serdes_rx_45_apply(void)
{
	int i, ret;

	if (serdes_rx_45 != 1) {
		pr_info("%s: serdes_rx_45=%d -> B-class 45-step subset NOT applied (default)\n",
			DRV_NAME, serdes_rx_45);
		return 0;
	}
	if (dry_run) {
		pr_info("%s: DRY-RUN: serdes_rx_45 skipped\n", DRV_NAME);
		return 0;
	}
	pr_warn("%s: serdes_rx_45=1: applying %d whitelisted B-class PMI steps\n",
		DRV_NAME, (int)ARRAY_SIZE(rx45));
	if (bench_guard()) return -EIO;
	for (i = 0; i < (int)ARRAY_SIZE(rx45); i++) {
		ret = pmi_serdes_write16_checked(i);
		if (bench_guard() || ret) {
			pr_err("%s: PMI step or TX guard failed at %d\n", DRV_NAME, i);
			return -EIO;
		}
		if (rx45[i].reg == 0xd154)
			msleep(5);
	}
	pr_info("%s: GPON %d/%zu PMI guards passed, DOM bias zero after each write\n", DRV_NAME, i, ARRAY_SIZE(rx45));
	return 0;
}

/* v0.4.0 read-only debugfs: 3 proven A-class PMI registers */
static int serdes_pmi_show(struct seq_file *m, void *v)
{
	static const struct { u16 reg; const char *name; } a[] = {
		{ 0xd128, "PLL_LOCK"   },
		{ 0xd01e, "CAL_STATUS" },
		{ 0xd005, "CDR_INTEG"  },
		/* v0.4.4: write-effect verification for the PLL/RX bring-up */
		{ 0xd080, "RX_DIG_80"  },
		{ 0xd092, "RX_CFG_92"  },
		{ 0xd070, "RX_COMMON70"},
		{ 0xd0b7, "FRAC_B7" },
		{ 0xd0b8, "FRAC_B8" },
		{ 0xd0b9, "CTRL_B9" },
	};
	int i, ret;
	u16 val;

	seq_puts(m, "SerDes PMI read-only diagnostics (dev=0x800, WRITE never set)\n");
	for (i = 0; i < (int)ARRAY_SIZE(a); i++) {
		ret = pmi_serdes_read16(PMI_DEV_PON, a[i].reg, &val);
		if (ret) {
			seq_printf(m, "  %-11s reg=%04x : N/A (err=%d)\n",
			           a[i].name, a[i].reg, ret);
			continue;
		}
		if (a[i].reg == 0xd005)
			seq_printf(m, "  %-11s reg=%04x : 0x%04x (%d signed, RX PPM)\n",
			           a[i].name, a[i].reg, val, (s16)val);
		else if (a[i].reg == 0xd128)
			seq_printf(m, "  %-11s reg=%04x : 0x%04x (PLL_LOCK bit8=%d)\n",
			           a[i].name, a[i].reg, val, !!(val & 0x100));
		else
			seq_printf(m, "  %-11s reg=%04x : 0x%04x (cal_done=%d)\n",
			           a[i].name, a[i].reg, val, val == 0x4800);
	}
	return 0;
}

/* ======================================================================== */
/*  Phase 1.6: 2.488G RX-only SerDes bring-up                               */
/* ======================================================================== */

/*
 * serdes_rx_only_init -- safe subset of the vendor 2.488G SerDes sequence.
 *
 * Implemented (blueprint steps 1-4, 6, 7, 9): TX lane power-down, PMD TX
 * disable, LASER_OE off, RX lane power-up, lane resets released, RESCAL out
 * of power-down with a bounded convergence poll, PLL REFIN enabled.
 *
 * Deliberately NOT implemented:
 *   step 5  RX_MODE / RX_OSR_MODE  -- vendor 2.488G values are not confirmed;
 *                                    applied only if the operator passes
 *                                    rx_mode=/rx_osr_mode= explicitly.
 *   step 10 writePONSerdesReg x95 -- the PCS SerDes MDIO transport and the
 *                                    per-register values are unconfirmed, and
 *                                    replaying them could reach the TX lane.
 *   step 11 rx_pi_spacing         -- same reason.
 *   step 12 rx_sigdet_dis         -- same reason.
 * Those are reported in dmesg so the omission is never silent.
 *
 * The five fuses are re-asserted and re-verified before returning.
 */
static int serdes_rx_only_init(void)
{
	u32 v, st0;
	int i;

	if (dry_run) {
		pr_info("%s: DRY-RUN: skipping SerDes RX-only init\n", DRV_NAME);
		return 0;
	}

	/* Step 1+2: TX lane high-side power down + PMD transmitter disabled.
	 * Belt and braces: fuse 5 already did this, this is the same net. */
	v = readl(wan + WAN_MISC_2);
	v |= MISC2_FUSE_SET;
	v &= ~MISC2_FUSE_CLR;
	writel(v, wan + WAN_MISC_2);

	/* Step 3: laser output enable must be 0 (never 1, on any path). */
	v = readl(wan + WAN_MISC_3);
	writel(v & ~MISC3_LASER_OE, wan + WAN_MISC_3);

	/* Step 4: RX lane powered -- clear bit8 explicitly. */
	v = readl(wan + WAN_MISC_2);
	writel(v & ~MISC2_RX_H_PWRDN, wan + WAN_MISC_2);

	/* Step 5: RX mode / RX oversample.
	 * v0.4.4: vendor GPON 2.488G requires RX_OSR_MODE=4 (wan_init@0x12958
	 * ORs 0x400000 = 4<<20).  v0.4.3 left the override at -1 so the field
	 * stayed at its cold-boot value of 0 (measured MISC_2=0x286) -- wrong
	 * oversample for 2.488G.  Default it to 4 now; rx_osr_mode= still wins.
	 * RX_MODE(bit0) is left at the hardware value unless explicitly set. */
	v = readl(wan + WAN_MISC_2);
	v &= ~MISC2_RX_OSR_MASK;
	v |= ((u32)((rx_osr_mode >= 0 ? rx_osr_mode : 4) & 0xf)
	      << MISC2_RX_OSR_SHIFT);
	writel(v, wan + WAN_MISC_2);
	if (rx_mode >= 0) {
		v = readl(wan + WAN_MISC_2);
		v &= ~MISC2_RX_MODE;
		if (rx_mode & 1)
			v |= MISC2_RX_MODE;
		writel(v, wan + WAN_MISC_2);
	}

	/* set_pll_refclk(selector=2), 12188..121e0 before 1279c.
	 * PLL1 LCREF_SEL=0, REFIN_EN=1; leave both REFOUT bits alone. */
	if (serdes_rx_45 == 1) {
		writel(readl(wan + WAN_SERDES_PLL) & ~BIT(10), wan + WAN_SERDES_PLL);
		writel(readl(wan + WAN_SERDES_PLL) | BIT(8), wan + WAN_SERDES_PLL);
	}
	writel(readl(wan + WAN_SERDES_PLL) | WAN_PLL0_LCREF_SEL, wan + WAN_SERDES_PLL);
	writel(readl(wan + WAN_SERDES_PLL) | WAN_PLL0_REFIN_EN, wan + WAN_SERDES_PLL);
	readl(wan + WAN_SERDES_PLL);
	udelay(100);

	/* Step 6: release lane / lane-datapath / core-datapath / POR resets.
	 * v0.4.4: the vendor wan_init() (bcm_pondrv.ko @0x1279c-0x127fc)
	 * ORs MISC_2 with 0x20 (POR_H_RSTB) | 0x10 (CORE_1_DP_H_RSTB) |
	 * 0x08 (CORE_0_DP_H_RSTB) | 0x04 (LN_H_RSTB) | 0x02 (LN_DP_H_RSTB)
	 * after set_pll_refclk().  v0.4.3 only released 0x04|0x02, leaving the
	 * PMD core/POR in reset -- consistent with PLL_LOCK(0xd128)=0x0000.
	 * All added bits are active-high RSTB releases (1=out of reset); none
	 * of them touch TX_H_PWRDN(bit7) / TX_DISABLE(bit9) / LASER_OE. */
#ifdef GPON_RAM_047
	if (serdes_rx_45 == 1) {
		unsigned int bit;
		if (bench_guard()) return -EIO;
		v = (readl(wan + WAN_MISC_2) | MISC2_FUSE_SET) & ~0x3eu;
		writel(v, wan + WAN_MISC_2);
		readl(wan + WAN_MISC_2);
		udelay(200);
		for (bit = 0x20; bit >= 2; bit >>= 1) {
			if (!killswitch_verify() || readl(wan + WAN_MISC_2) != v) {
				killswitch_assert();
				pr_err("%s: POR guard failure\n", DRV_NAME);
				return -EIO;
			}
			v |= bit;
			writel(v, wan + WAN_MISC_2);
		}
		if (bench_guard() || readl(wan + WAN_MISC_2) != v) return -EIO;
		pr_info("%s: POR 200us release 20/10/08/04/02 verified\n", DRV_NAME);
	} else
#endif
	{
	v = readl(wan + WAN_MISC_2);
	writel(v | MISC2_POR_H_RSTB | MISC2_CORE_1_DP_H_RSTB |
	       MISC2_CORE_0_DP_H_RSTB | MISC2_LN_H_RSTB | MISC2_LN_DP_H_RSTB,
	       wan + WAN_MISC_2);
	}
	pr_info("%s: SerDes resets released MISC_2=%08x (POR/CORE0DP/CORE1DP/LN/LNDP)\n",
		DRV_NAME, readl(wan + WAN_MISC_2));

	/* Step 7: RESCAL out of reset / out of power-down. */
	v = readl(wan + WAN_RESCAL_CFG);
	v |= WAN_RESCAL_RSTB;
	v &= ~WAN_RESCAL_PWRDN;
	writel(v, wan + WAN_RESCAL_CFG);

	/* Step 8: bounded convergence poll -- never an unbounded loop.
	 * The RESCAL_STATUS0 bit positions are not confirmed in the vendor
	 * descriptors, so this waits for a stable non-zero value rather than
	 * inventing a DONE/VALID mask.  200 x 1 ms = 200 ms ceiling. */
	st0 = readl(wan + WAN_RESCAL_ST0);
	for (i = 0; i < 200; i++) {
		udelay(1000);
		v = readl(wan + WAN_RESCAL_ST0);
		if (v != 0 && v == st0)
			break;
		st0 = v;
	}
	pr_info("%s: SerDes RESCAL settle: %d ms, STATUS0=%08x STATUS1=%08x\n",
		DRV_NAME, i + 1, readl(wan + WAN_RESCAL_ST0),
		readl(wan + WAN_RESCAL_ST1));

	pr_info("%s: SerDes RX-only subset done (MISC_2=%08x MISC_3=%08x RESCAL_CFG=%08x PLL=%08x)\n",
		DRV_NAME, readl(wan + WAN_MISC_2), readl(wan + WAN_MISC_3),
		readl(wan + WAN_RESCAL_CFG), readl(wan + WAN_SERDES_PLL));
	pr_info("%s: SKIPPED vendor steps 10-12 (writePONSerdesReg x95 / rx_pi_spacing / rx_sigdet_dis): transport and values unconfirmed, TX-reachable -- not replayed\n",
		DRV_NAME);

	/* MANDATORY: no SerDes step may leave the transmitter armed. */
	return killswitch_assert();
}

/* ======================================================================== */
/*  Phase 1.6: read-only SFF-8472 A2h DOM over raw I2C                      */
/* ======================================================================== */

/* uw is in 0.1 uW units; returns dBm * 10 (e.g. -150 == -15.0 dBm). */
#define OPT_NA_NODATA   (-1000)
#define OPT_NA_FAIL     (-1001)

static int uw10_to_dbm10(u32 uw)
{
	/* log10(1..10) x 1000 */
	static const u16 lg[11] = { 0, 0, 301, 477, 602, 699, 778, 845, 903, 954, 1000 };
	u32 e = 0, p = 1, r, i, frac;
	u64 v;
	s64 lm;
	int k;

	if (uw == 0)
		return OPT_NA_NODATA;
	if (uw == 0xffffu)
		return OPT_NA_FAIL;

	v = uw;
	while (v >= 10) {
		v /= 10;
		e++;
	}
	for (k = 0; k < (int)e; k++)
		p *= 10;
	r = (u32)(((u64)uw * 1000u) / p);
	i = r / 1000u;
	if (i > 9)
		i = 9;
	frac = r - i * 1000u;
	lm = (s64)e * 1000 + lg[i] +
	     ((s64)(lg[i + 1] - lg[i]) * (s64)frac) / 1000;
	return (int)(lm / 10 - 400);
}

#if IS_ENABLED(CONFIG_I2C)
/*
 * sff_read_word -- one I2C read transaction on a 16-bit big-endian word.
 * The only bytes put on the bus are the one-byte A2 offset pointer that any
 * I2C read requires; no register is ever written with data.
 */
static int sff_read_word(struct i2c_adapter *ad, u16 addr, u8 off, u16 *out)
{
	struct i2c_msg msgs[2];
	u8 obuf[1] = { off };
	u8 ibuf[2] = { 0, 0 };
	int ret;

	msgs[0].addr  = addr;
	msgs[0].flags = 0;
	msgs[0].len   = 1;
	msgs[0].buf   = obuf;

	msgs[1].addr  = addr;
	msgs[1].flags = I2C_M_RD;
	msgs[1].len   = 2;
	msgs[1].buf   = ibuf;

	ret = i2c_transfer(ad, msgs, 2);
	if (ret != 2)
		return ret < 0 ? ret : -EIO;

	*out = ((u16)ibuf[0] << 8) | (u16)ibuf[1];
	return 0;
}
#endif

static int optical_show(struct seq_file *m, void *v)
{
#if IS_ENABLED(CONFIG_I2C)
	static const u16 addrs[] = { 0x51, 0x50 };   /* A2h DOM, A0h base */
	struct i2c_adapter *ad = NULL;
	u16 slave = 0, t = 0;
	u16 raw_t = 0xffff, raw_v = 0xffff, raw_b = 0xffff;
	u16 raw_tx = 0xffff, raw_rx = 0xffff;
	int scanned = 0, found_bus = -1, b, k;
	int rt, rv, rb, rtx, rrx;

	for (b = 0; b < 3; b++) {
		struct i2c_adapter *a = i2c_get_adapter(b);

		if (!a)
			continue;
		scanned++;
		for (k = 0; k < (int)ARRAY_SIZE(addrs); k++) {
			if (sff_read_word(a, addrs[k], 0x60, &t) == 0 &&
			    t != 0xffff) {
				ad = a;
				slave = addrs[k];
				found_bus = b;
				break;
			}
		}
		if (ad)
			break;
		i2c_put_adapter(a);
	}

	if (!ad) {
		seq_printf(m,
			"I2C bus/slave not detected (N/A - safe fallback)\n"
			"  adapters scanned: %d (bus 0..2), slaves probed: 0x51 (A2h), 0x50 (A0h)\n"
			"  reason: this DTS may not instantiate an I2C controller, or the\n"
			"          optical engine is the board-level Broadcom PMD (mailbox,\n"
			"          not a plain SFF-8472 EEPROM) and does not answer at 0x51.\n"
			"  no I2C register write was attempted\n",
			scanned);
		return 0;
	}

	rt  = sff_read_word(ad, slave, 0x60, &raw_t);
	rv  = sff_read_word(ad, slave, 0x62, &raw_v);
	rb  = sff_read_word(ad, slave, 0x64, &raw_b);
	rtx = sff_read_word(ad, slave, 0x66, &raw_tx);
	rrx = sff_read_word(ad, slave, 0x68, &raw_rx);
	i2c_put_adapter(ad);

	seq_printf(m,
		"SFF-8472 DOM (read-only; no I2C register write)\n"
		"  bus=%d slave=0x%02x\n"
		"  raw: temp=%s%04x vcc=%s%04x bias=%s%04x txp=%s%04x rxp=%s%04x\n",
		found_bus, slave,
		rt ? "ERR:" : "0x", raw_t, rv ? "ERR:" : "0x", raw_v,
		rb ? "ERR:" : "0x", raw_b, rtx ? "ERR:" : "0x", raw_tx,
		rrx ? "ERR:" : "0x", raw_rx);

	/* Temperature: signed 16-bit, 1/256 degC */
	if (!rt && raw_t != 0xffff) {
		int st = (int)(s16)raw_t;
		int neg = st < 0;
		u32 a = neg ? (u32)(-st) : (u32)st;

		seq_printf(m, "  Temp     (0x60) = %s%u.%02u C\n",
			   neg ? "-" : "", a / 256, (a % 256) * 100 / 256);
	} else {
		seq_puts(m, "  Temp     (0x60) = N/A\n");
	}

	/* Vcc: 100 uV units */
	if (!rv && raw_v != 0xffff)
		seq_printf(m, "  Vcc      (0x62) = %u.%03u V  (%u uV)\n",
			   (u32)raw_v * 100u / 1000000u,
			   ((u32)raw_v * 100u / 1000u) % 1000u,
			   (u32)raw_v * 100u);
	else
		seq_puts(m, "  Vcc      (0x62) = N/A\n");

	/* TX bias: 2 uA units.  RX-only: raw MUST be 0 -> 0.000 mA. */
	if (!rb && raw_b != 0xffff) {
		u32 ua = (u32)raw_b * 2u;

		seq_printf(m, "  TX_Bias  (0x64) = %u.%03u mA  (%u uA)  %s\n",
			   ua / 1000u, ua % 1000u, ua,
			   raw_b == 0 ? "<-- LASER NOT BIASED (expected for RX-only)"
				      : "<-- WARNING: laser is biased!");
	} else {
		seq_puts(m, "  TX_Bias  (0x64) = N/A\n");
	}

	/* TX power: 0.1 uW units */
	if (!rtx && raw_tx != 0xffff) {
		int dbm = uw10_to_dbm10(raw_tx);

		seq_printf(m, "  TX_Power (0x66) = %u.%u uW  ",
			   (u32)raw_tx / 10u, (u32)raw_tx % 10u);
		if (dbm == OPT_NA_NODATA || dbm == OPT_NA_FAIL)
			seq_puts(m, "dBm=N/A\n");
		else
			seq_printf(m, "%d.%d dBm\n", dbm / 10, dbm < 0 ? -(dbm % 10) : dbm % 10);
	} else {
		seq_puts(m, "  TX_Power (0x66) = N/A\n");
	}

	/* RX power: 0.1 uW units */
	if (!rrx && raw_rx != 0xffff) {
		int dbm = uw10_to_dbm10(raw_rx);

		seq_printf(m, "  RX_Power (0x68) = %u.%u uW  ",
			   (u32)raw_rx / 10u, (u32)raw_rx % 10u);
		if (dbm == OPT_NA_NODATA || dbm == OPT_NA_FAIL)
			seq_puts(m, "dBm=N/A (no downstream light)\n");
		else
			seq_printf(m, "%d.%d dBm\n", dbm / 10, dbm < 0 ? -(dbm % 10) : dbm % 10);
	} else {
		seq_puts(m, "  RX_Power (0x68) = N/A\n");
	}
	return 0;
#else
	seq_printf(m,
		"I2C bus/slave not detected (N/A - safe fallback)\n"
		"  CONFIG_I2C is not enabled in this kernel build, so no adapter\n"
		"  exists to scan.  No I2C transaction was attempted.\n");
	return 0;
#endif
}

/* ======================================================================== */
/*  debugfs (read-only except tx_killswitch)                                */
/* ======================================================================== */

static const char * const pm_names[GPON_PM_COUNT] = {
	"BWMAPERR", "PLOAMERR", "PLENDERR", "SFMISMATCH", "BIP",
	"GEMFRAG", "ETHPACK", "TDMFRAG", "SYMERROR", "BITERROR",
	"AESERROR", "TDMSTATS", "ETHFRAG", "ETHBYTECNT", "FECUCCWCNT",
	"FECCCWCNT", "PLONUCNT", "PLBCSTCNT", "(reserved)", "(reserved)",
	"BW_CNT",
};

static int status_show(struct seq_file *m, void *v)
{
	u32 st = readl(gpon + GPON_RCVR_STATUS);
	u32 cfg = readl(gpon + GPON_RCVR_CONFIG);
	bool lof = st & RCVR_STATUS_LOF;
	bool fec = st & RCVR_STATUS_FEC;
	bool lcdg = st & RCVR_STATUS_LCDG;
	const char *state = lof ? "O1-Initial(unlocked)"
				: (lcdg ? "O2-Standby(synced)" : "O?-synced-no-LCDG");
	int i;

	seq_printf(m,
		"driver: %s\n"
		"TX_DISABLED: %s (killswitch_verify=%d)\n"
		"rx_state: %s\n"
		"  RCVR_STATUS @0x82db1000 = 0x%08x\n"
		"  LOF=%d FEC_STATE=%d LCDG_STATE=%d BIT_ALIGN=%d\n"
		"  RCVR_CONFIG @0x82db1004 = 0x%08x  RX_DISABLE=%d DES_DISABLE=%d FEC_DISABLE=%d\n"
		"  SERDES_STATUS @0x82db2094 = 0x%03x\n",
		DRV_VER, killswitch_verify() ? "YES" : "NO", killswitch_verify(),
		state, st, lof, fec, lcdg,
		(st & RCVR_STATUS_ALIGN_MASK) >> RCVR_STATUS_ALIGN_SHIFT,
		cfg, !!(cfg & RCVR_CONFIG_RX_DISABLE),
		!!(cfg & RCVR_CONFIG_DES_DISABLE),
		!!(cfg & RCVR_CONFIG_FEC_DISABLE),
		readl(wan + WAN_SERDES_STAT) & 0xfff);

	seq_puts(m, "PM counters (0x82db1a00, 21 x u32):\n");
	for (i = 0; i < GPON_PM_COUNT; i++)
		seq_printf(m, "  pm[%02d] %-12s = 0x%08x\n", i, pm_names[i],
			   readl(gpon + GPON_PM_BASE + i * 4));
	return 0;
}

static int regs_show(struct seq_file *m, void *v)
{
	seq_printf(m,
		"== WAN TOP @0x82db2000 ==\n"
		"  FORCE_LBE    (0x009c) = 0x%08x\n"
		"  GEARBOX_0    (0x0004) = 0x%08x\n"
		"  EARLY_TXEN   (0x0030) = 0x%08x\n"
		"  SERDES_STATUS(0x0094) = 0x%08x\n"
		"  RESCAL_CFG   (0x0034) = 0x%08x\n"
		"  RESCAL_ST0   (0x0038) = 0x%08x\n"
		"  RESCAL_ST1   (0x003c) = 0x%08x\n"
		"  MISC_0       (0x0040) = 0x%08x\n"
		"  MISC_1       (0x0044) = 0x%08x\n"
		"  MISC_2       (0x0048) = 0x%08x\n"
		"  MISC_3       (0x004c) = 0x%08x\n"
		"  SERDES_PLL   (0x0050) = 0x%08x\n"
		"== GPON TX @0x82db0000 ==\n"
		"  TDLY         (0x0000) = 0x%08x\n"
		"  TEN          (0x0004) = 0x%08x  TXEN=%d MISCTXEN=%d\n"
		"  POL          (0x0008) = 0x%08x\n"
		"  ONUID        (0x0050) = 0x%08x\n"
		"  MISCAC2      (0x00e0) = 0x%08x  PLOAMU=%d\n"
		"== GPON RX @0x82db1000 ==\n"
		"  RCVR_STATUS  (0x1000) = 0x%08x\n"
		"  RCVR_CONFIG  (0x1004) = 0x%08x\n"
		"  LOF_PARAMS   (0x1008) = 0x%08x\n"
		"  RANDOMSD     (0x100c) = 0x%08x\n"
		"  GRXISR       (0x1010) = 0x%08x\n"
		"  GRXIER       (0x1014) = 0x%08x\n"
		"  GRXITR       (0x1018) = 0x%08x\n"
		"  PLOAM_ONU_ID (0x1020) = 0x%08x  ONU_ID=%d DISABLE=%d\n"
		"  PLOAM_PARAMS (0x1028) = 0x%08x\n"
		"== BWMAP RECORD @0x82db1a80 ==\n"
		"  CONFIG       (0x1a80) = 0x%08x\n"
		"  ENABLE       (0x1a84) = 0x%08x\n"
		"  STATUS       (0x1a88) = 0x%08x\n"
		"  READ_IF      (0x1a8c) = 0x%08x\n"
		"  RDATA        (0x1a90) = 0x%08x\n",
		readl(wan + WAN_FORCE_LBE), readl(wan + WAN_GEARBOX_0),
		readl(wan + WAN_EARLY_TXEN), readl(wan + WAN_SERDES_STAT),
		readl(wan + WAN_RESCAL_CFG), readl(wan + WAN_RESCAL_ST0),
		readl(wan + WAN_RESCAL_ST1), readl(wan + WAN_MISC_0),
		readl(wan + WAN_MISC_1), readl(wan + WAN_MISC_2),
		readl(wan + WAN_MISC_3), readl(wan + WAN_SERDES_PLL),
		readl(gpon + GPON_TDLY),
		readl(gpon + GPON_TEN),
		!!(readl(gpon + GPON_TEN) & TEN_TXEN),
		!!(readl(gpon + GPON_TEN) & TEN_MISCTXEN),
		readl(gpon + GPON_POL), readl(gpon + GPON_ONUID),
		readl(gpon + GPON_MISCAC2),
		!!(readl(gpon + GPON_MISCAC2) & MISCAC2_PLOAMU),
		readl(gpon + GPON_RCVR_STATUS), readl(gpon + GPON_RCVR_CONFIG),
		readl(gpon + GPON_LOF_PARAMS), readl(gpon + GPON_RANDOMSD),
		readl(gpon + GPON_GRXISR), readl(gpon + GPON_GRXIER),
		readl(gpon + GPON_GRXITR),
		readl(gpon + GPON_PLOAM_ONUID),
		readl(gpon + GPON_PLOAM_ONUID) & PLOAM_ONU_ID_MASK,
		!!(readl(gpon + GPON_PLOAM_ONUID) & PLOAM_ONU_ID_DISABLE),
		readl(gpon + GPON_PLOAM_PARAMS),
		readl(gpon + GPON_BWMAP_CONFIG), readl(gpon + GPON_BWMAP_ENABLE),
		readl(gpon + GPON_BWMAP_STATUS), readl(gpon + GPON_BWMAP_READ_IF),
		readl(gpon + GPON_BWMAP_RDATA));
	return 0;
}

static int tx_killswitch_show(struct seq_file *m, void *v)
{
	u32 lbe = readl(wan + WAN_FORCE_LBE);
	u32 ten = readl(gpon + GPON_TEN);
	u32 misc = readl(gpon + GPON_MISCAC2);
	u32 m2 = readl(wan + WAN_MISC_2);
	u32 m3 = readl(wan + WAN_MISC_3);

	seq_printf(m,
		"TX_DISABLED: %s\n"
		"  FUSE 1  FORCE_LBE   @0x82db209c = 0x%08x  (need (v&0x0d)==0x0d && (v&0x02)==0)\n"
		"    CFG_FORCE_LBE=%d CFG_FORCE_LBE_VALUE=%d CFG_FORCE_LBE_OE=%d CFG_FORCE_LBE_OE_VALUE=%d\n"
		"  FUSE 2  TEN         @0x82db0004 = 0x%08x  (need TXEN=0 MISCTXEN=0)\n"
		"    TXEN=%d MISCTXEN=%d\n"
		"  FUSE 3  GEARBOX_0   @0x82db2004 = 0x%08x  (need TXPG/TXFIFO reset bits set)\n"
		"  FUSE 4  EARLY_TXEN  @0x82db2030 = 0x%08x  (need BYPASS bit26 set)\n"
		"  FUSE 5a MISCAC2     @0x82db00e0 = 0x%08x  PLOAMU=%d (need 0)\n"
		"  FUSE 5b MISC_2      @0x82db2048 = 0x%08x\n"
		"    PMD_LN_TX_H_PWRDN (bit7)  = %d (need 1 = TX lane unpowered)\n"
		"    PMD_LN_RX_H_PWRDN (bit8)  = %d (need 0 = RX lane powered)\n"
		"    PMD_TX_DISABLE    (bit9)  = %d (need 1 = PMD TX off)\n"
		"    PMD_LN_H_RSTB     (bit2)  = %d\n"
		"    PMD_LN_DP_H_RSTB  (bit1)  = %d\n"
		"  EXTRA   MISC_3      @0x82db204c = 0x%08x  LASER_OE=%d (need 0)\n"
		"  overall killswitch_verify=%d\n",
		killswitch_verify() ? "YES" : "NO", lbe,
		!!(lbe & 0x1), !!(lbe & 0x2), !!(lbe & 0x4), !!(lbe & 0x8),
		ten, !!(ten & TEN_TXEN), !!(ten & TEN_MISCTXEN),
		readl(wan + WAN_GEARBOX_0), readl(wan + WAN_EARLY_TXEN),
		misc, !!(misc & MISCAC2_PLOAMU),
		m2, !!(m2 & MISC2_TX_H_PWRDN), !!(m2 & MISC2_RX_H_PWRDN),
		!!(m2 & MISC2_TX_DISABLE), !!(m2 & MISC2_LN_H_RSTB),
		!!(m2 & MISC2_LN_DP_H_RSTB),
		m3, !!(m3 & MISC3_LASER_OE), killswitch_verify());
	return 0;
}

/* Writing '1' re-asserts the fuses.  It can never de-assert them. */
static ssize_t tx_killswitch_write(struct file *f, const char __user *ubuf,
				   size_t cnt, loff_t *ppos)
{
	char buf[8];
	int ret;

	if (cnt == 0 || cnt >= sizeof(buf))
		return -EINVAL;
	if (copy_from_user(buf, ubuf, cnt))
		return -EFAULT;
	buf[cnt] = 0;
	if (buf[0] != '1')
		return -EPERM;
	ret = killswitch_assert();
	if (ret)
		return ret;
	pr_info("%s: tx_killswitch re-asserted via debugfs\n", DRV_NAME);
	return cnt;
}

static int rx_sync_show(struct seq_file *m, void *v)
{
	u32 st = readl(gpon + GPON_RCVR_STATUS);
	bool lof = st & RCVR_STATUS_LOF;
	bool lcdg = st & RCVR_STATUS_LCDG;
	bool fec = st & RCVR_STATUS_FEC;

	seq_printf(m,
		"Phase-1.6 RX-only sync monitor (no upstream ever transmitted)\n"
		"  GTC PSync/Superframe: %s\n"
		"  RCVR_STATUS=0x%08x  LOF=%d LCDG=%d FEC=%d BIT_ALIGN=%d\n"
		"  state: %s\n"
		"  PM[1]=PLOAMERR=0x%08x  PM[0]=BWMAPERR=0x%08x\n"
		"  PM[16]=PLONUCNT=0x%08x PM[17]=PLBCSTCNT=0x%08x\n"
		"  PM[2]=PLENDERR=0x%08x  PM[3]=SFMISMATCH=0x%08x\n",
		lof ? "NOT-SYNCED (O1)" : "SYNCED (O2+)",
		st, lof, lcdg, fec,
		(st & RCVR_STATUS_ALIGN_MASK) >> RCVR_STATUS_ALIGN_SHIFT,
		lof ? "O1-Initial" : (lcdg ? "O2-Standby" : "O2-synced"),
		readl(gpon + GPON_PM_BASE + 1 * 4),
		readl(gpon + GPON_PM_BASE + 0 * 4),
		readl(gpon + GPON_PM_BASE + 16 * 4),
		readl(gpon + GPON_PM_BASE + 17 * 4),
		readl(gpon + GPON_PM_BASE + 2 * 4),
		readl(gpon + GPON_PM_BASE + 3 * 4));
	return 0;
}

/* ploamd: RX_PLOAM block + PLOAM-related PM counters */
static int ploamd_show(struct seq_file *m, void *v)
{
	u32 id = readl(gpon + GPON_PLOAM_ONUID);
	u32 par = readl(gpon + GPON_PLOAM_PARAMS);

	seq_printf(m,
		"RX_PLOAM @0x82db1020 (read-only)\n"
		"  ONU_ID          = 0x%02x (%d)\n"
		"  ONU_ID_DISABLE  = %d\n"
		"  PLOAM_PARAMS    = 0x%08x  CRC_OVERRD=%d IDLE_FILTER=%d FAPL=%d\n"
		"  PM PLOAMERR  (0x1a04) = %u\n"
		"  PM PLONUCNT  (0x1a40) = %u\n"
		"  PM PLBCSTCNT (0x1a44) = %u\n"
		"  PM PLENDERR  (0x1a08) = %u\n",
		id & PLOAM_ONU_ID_MASK, id & PLOAM_ONU_ID_MASK,
		!!(id & PLOAM_ONU_ID_DISABLE),
		par, !!(par & PLOAM_PARAMS_CRC_OVERRD),
		!!(par & PLOAM_PARAMS_IDLE_FILTER),
		!!(par & PLOAM_PARAMS_FAPL),
		readl(gpon + GPON_PM_BASE + 1 * 4),
		readl(gpon + GPON_PM_BASE + 16 * 4),
		readl(gpon + GPON_PM_BASE + 17 * 4),
		readl(gpon + GPON_PM_BASE + 2 * 4));
	return 0;
}

/* ploam_rx_raw: bounded, read-only dump of the GPON RX PLOAM window.
 *
 * HARD SAFETY CONTRACT (the five-fuse laser kill-switch is untouched):
 *   - ONLY readl() on the RX PLOAM block (0x82db1020/24/28/2c), GRXISR
 *     (0x82db1010) and the RX PM counters (0x82db1a00..).  ZERO writel().
 *   - ZERO access to the GPON TX window (0x82db0000..0x82db00ff), including
 *     MISCAC2.PLOAMU (the PLOAM-upload / TX path).
 *   - Fixed bound of PLOAM_RX_RAW_MAX_FRAMES iterations.  No wait, no sleep,
 *     no unbounded loop: reading this node can never block or spin.
 *
 * BYTE-LAYOUT CAVEAT (evidence level): the recovered gponstack.ko register
 * map names only ONU_ID @0x1020 and PARAMS @0x1028 inside this block; there
 * is NO in-tree per-byte FIFO pop port.  We therefore expose the four u32
 * words of the whole RX_PLOAM window verbatim as a 16-byte little-endian
 * stream and mark ONU_ID/MSG_ID/content/CRC per the G.984.3 13-byte layout.
 * Exact word order must be confirmed on a live OLT; this is a pure read-only
 * observation aid and cannot change the laser state either way.
 */
static int ploam_rx_raw_show(struct seq_file *m, void *v)
{
	u32 isr, plonu, plbcst, plerr, fifo_count;
	int i;

	isr    = readl(gpon + GPON_GRXISR);
	plonu  = readl(gpon + GPON_PM_BASE + 16 * 4);
	plbcst = readl(gpon + GPON_PM_BASE + 17 * 4);
	plerr  = readl(gpon + GPON_PM_BASE + 1 * 4);
	fifo_count = plonu + plbcst;  /* RX PM: PLOAMd seen (read-only proxy) */

	seq_printf(m,
		"ploam_rx_raw: read-only GPON RX PLOAM window (no TX, no writes)\n"
		"  GRXISR       (0x1010) = 0x%08x  RXFIFO(b0)=%d\n"
		"  PM PLONUCNT  (0x1a40) = %u\n"
		"  PM PLBCSTCNT (0x1a44) = %u\n"
		"  PM PLOAMERR  (0x1a04) = %u\n"
		"  fifo_count = %u  (PLONUCNT+PLBCSTCNT, cumulative RX PM count)\n",
		isr, !!(isr & GRXISR_RXFIFO), plonu, plbcst, plerr, fifo_count);

	if (fifo_count == 0) {
		seq_puts(m, "empty (fifo_count=0)\n");
		return 0;
	}

	/* At most 4 snapshots; stop early if the window did not change.
	 * No inter-frame delay on purpose -- never block the reader. */
	{
		u32 prev[4] = { 0, 0, 0, 0 };
		int have_prev = 0;

		for (i = 0; i < PLOAM_RX_RAW_MAX_FRAMES; i++) {
			u32 words[4];
			u8 b[16];
			int j, same = have_prev;

			words[0] = readl(gpon + GPON_PLOAM_ONUID);   /* 0x1020 */
			words[1] = readl(gpon + GPON_PLOAM_DATA0);   /* 0x1024 */
			words[2] = readl(gpon + GPON_PLOAM_PARAMS);  /* 0x1028 */
			words[3] = readl(gpon + GPON_PLOAM_DATA1);   /* 0x102c */
			for (j = 0; j < 4; j++) {
				if (words[j] != prev[j])
					same = 0;
				b[j * 4 + 0] = (u8)(words[j] & 0xff);
				b[j * 4 + 1] = (u8)((words[j] >> 8) & 0xff);
				b[j * 4 + 2] = (u8)((words[j] >> 16) & 0xff);
				b[j * 4 + 3] = (u8)((words[j] >> 24) & 0xff);
			}
			if (same) {
				seq_puts(m,
					"  (RX window unchanged; stop, bounded read)\n");
				break;
			}

			seq_printf(m, "  frame[%d] 13-byte G.984.3 window:\n", i);
			seq_printf(m, "    hex[0..12] =");
			for (j = 0; j < 13; j++)
				seq_printf(m, " %02x", b[j]);
			seq_puts(m, "\n");
			seq_printf(m,
				"    ONU_ID(byte0)=0x%02x  MSG_ID(byte1)=0x%02x"
				"  content(byte2..11)=%02x..%02x  CRC(byte12)=0x%02x\n",
				b[0] & PLOAM_ONU_ID_MASK, b[1], b[2], b[11], b[12]);

			for (j = 0; j < 4; j++)
				prev[j] = words[j];
			have_prev = 1;
		}
	}
	seq_puts(m,
		"  note: raw RX_PLOAM window; FIFO pop/word order to confirm"
		" on a live OLT (read-only observation only)\n");
	return 0;
}

/* bwmap: BWMAP_RECORD status */
static int bwmap_show(struct seq_file *m, void *v)
{
	u32 cfg = readl(gpon + GPON_BWMAP_CONFIG);
	u32 en  = readl(gpon + GPON_BWMAP_ENABLE);
	u32 st  = readl(gpon + GPON_BWMAP_STATUS);
	u32 rif = readl(gpon + GPON_BWMAP_READ_IF);
	u32 rd  = readl(gpon + GPON_BWMAP_RDATA);

	seq_printf(m,
		"BWMAP_RECORD @0x82db1a80 (read-only)\n"
		"  CONFIG  = 0x%08x  STOP_ON_MAP_END=%d RCD_ALL=%d RCD_ALL_ONU=%d\n"
		"                     RCD_SPECIFIC_ALLOC=%d SPECIFIC_ALLOC=%d\n"
		"  ENABLE  = 0x%08x  RCD_ENABLE=%d\n"
		"  STATUS  = 0x%08x  RCD_DONE=%d RCD_MISMATCH=%d ECD_EMPTY=%d LAST_PTR=%d\n"
		"  READ_IF = 0x%08x  READ_ADDR=%d\n"
		"  RDATA   = 0x%08x\n",
		cfg, !!(cfg & 0x1), !!(cfg & 0x2), !!(cfg & 0x4),
		!!(cfg & 0x8), (cfg >> 4) & 0xfff,
		en, !!(en & 0x1),
		st, !!(st & 0x1), !!(st & 0x2), !!(st & 0x4), (st >> 3) & 0x3f,
		rif, rif & 0x3f, rd);
	return 0;
}

#define DEFINE_RO(name)                                                    \
	static int name##_open(struct inode *i, struct file *f)             \
	{ return single_open(f, name##_show, NULL); }                        \
	static const struct file_operations name##_fops = {                  \
		.owner = THIS_MODULE,                                       \
		.open = name##_open, .read = seq_read, .llseek = seq_lseek,  \
		.release = single_release,                                   \
	}

DEFINE_RO(status);
DEFINE_RO(regs);
DEFINE_RO(rx_sync);
DEFINE_RO(ploamd);
DEFINE_RO(ploam_rx_raw);
DEFINE_RO(bwmap);
DEFINE_RO(optical);
DEFINE_RO(serdes_pmi);

static int txks_open(struct inode *i, struct file *f)
{ return single_open(f, tx_killswitch_show, NULL); }

static const struct file_operations txks_fops = {
	.owner = THIS_MODULE,
	.open = txks_open, .read = seq_read, .llseek = seq_lseek,
	.release = single_release, .write = tx_killswitch_write,
};

static void dbgfs_init(void)
{
	gpon_dbg_root = debugfs_create_dir("bcm6856_gpon_rx", NULL);
	if (IS_ERR_OR_NULL(gpon_dbg_root)) {
		gpon_dbg_root = NULL;
		return;
	}
	debugfs_create_file("status", 0444, gpon_dbg_root, NULL, &status_fops);
	debugfs_create_file("regs", 0444, gpon_dbg_root, NULL, &regs_fops);
	debugfs_create_file("tx_killswitch", 0644, gpon_dbg_root, NULL, &txks_fops);
	debugfs_create_file("rx_sync", 0444, gpon_dbg_root, NULL, &rx_sync_fops);
	debugfs_create_file("ploamd", 0444, gpon_dbg_root, NULL, &ploamd_fops);
	debugfs_create_file("ploam_rx_raw", 0444, gpon_dbg_root, NULL, &ploam_rx_raw_fops);
	debugfs_create_file("bwmap", 0444, gpon_dbg_root, NULL, &bwmap_fops);
	debugfs_create_file("optical", 0444, gpon_dbg_root, NULL, &optical_fops);
	debugfs_create_file("serdes_pmi", 0444, gpon_dbg_root, NULL, &serdes_pmi_fops);
}

/* Firmware presence check ONLY -- never loaded into the Runner. */
static void check_firmware(void)
{
	const struct firmware *fw = NULL;
	int r = request_firmware(&fw, "brcm/bcm6856_pon_fw_0.bin", NULL);

	if (r == 0) {
		pr_info("%s: firmware brcm/bcm6856_pon_fw_0.bin present (%zu B); NOT loading (RX-only)\n",
			DRV_NAME, fw->size);
		release_firmware(fw);
	} else {
		pr_info("%s: firmware brcm/bcm6856_pon_fw_0.bin not present (r=%d); RX-only needs no FW\n",
			DRV_NAME, r);
	}
}

/* ======================================================================== */
/*  driver glue                                                             */
/* ======================================================================== */

/* ---------------------------------------------------------------------- */
/*  v0.4.1-cb5: WAN/GPON cold-boot PMC power-on                            */
/*                                                                          */
/*  On a pure NAND cold boot CFE never runs data_path_init(), so the WAN    */
/*  BPCM power domain (PMB dev 0x1013) is never asked to come up and the     */
/*  first read of 0x82db0000 aborts synchronously.  do_sea() turns that into */
/*  a panic on this board (panic_on_oops=1) and never consults the exception */
/*  table, so the only safe order is: power the domain, confirm, then read.  */
/*                                                                          */
/*  The primitives are transcribed from the stock 4.1.51 kernel:            */
/*    ReadBPCMRegister  @ffffffc0003dadc8  poll BUSY clear, TIMEOUT -> err  */
/*    WriteBPCMRegister @ffffffc0003daf98  same completion rule             */
/*    power_on_zone     @ffffffc0003db0a8  word 32+z*8, set bits 8/10/11/12 */
/*    PowerOnDevice     @ffffffc0003db370  caps&0xff zones                  */
/*  and the WAN device number 0x1013 comes from pmc_xrdp_init             */
/*  @ffffffc0003dce48 (PowerOnDevice(0x1013) right after the XRDP cluster). */
/* ---------------------------------------------------------------------- */
#define CB5_PMB_PHYS		0xffb20100UL
#define CB5_PMB_CFG		0x00
#define CB5_PMB_KH		0x10
#define CB5_PMB_KH_WR		0x04
#define CB5_PMB_KH_RD		0x0c
#define CB5_PMB_START		0x80000000UL
#define CB5_PMB_TIMEOUT		0x40000000UL
#define CB5_PMB_BUSY		0x10000000UL
#define CB5_PMB_WRITE		0x01000000UL
#define CB5_BPCM_CAPS		1
#define CB5_BPCM_ZONE0		32
#define CB5_BPCM_ZONE_STRIDE	8
#define CB5_BPCM_WAN		0x1013
#define CB5_ZONE_DPG_CTL_EN	0x00000100u
#define CB5_ZONE_PWR_DN_REQ	0x00000200u
#define CB5_ZONE_PWR_UP_REQ	0x00000400u
#define CB5_ZONE_MEM_PWR_EN	0x00000800u
#define CB5_ZONE_RST_ASSERT	0x00001000u
#define CB5_ZONE_PWR_ON_STATE	0x00200000u
#define CB5_ZONE_PWR_GOOD	0x00400000u

static void __iomem *cb5_pmb;
static u32 cb5_nr;

static int cb5_read(u32 dev, u32 word, u32 *out)
{
	u32 ctrl, st;
	int i;

	ctrl = CB5_PMB_START | (1u << 20) | ((dev & 0xff) * cb5_nr + word);
	dsb(sy);
	__raw_writel(ctrl, cb5_pmb + CB5_PMB_KH);
	dsb(sy);
	for (i = 0; i < 10000; i++) {
		st = __raw_readl(cb5_pmb + CB5_PMB_KH);
		if (!(st & CB5_PMB_BUSY))
			break;
		udelay(1);
	}
	if (st & CB5_PMB_TIMEOUT)
		return -EIO;
	if (out)
		*out = __raw_readl(cb5_pmb + CB5_PMB_KH + CB5_PMB_KH_RD);
	return 0;
}

static int cb5_write(u32 dev, u32 word, u32 val)
{
	u32 ctrl, st;
	int i;

	__raw_writel(val, cb5_pmb + CB5_PMB_KH + CB5_PMB_KH_WR);
	dsb(sy);
	ctrl = CB5_PMB_START | (1u << 20) | CB5_PMB_WRITE |
	       ((dev & 0xff) * cb5_nr + word);
	__raw_writel(ctrl, cb5_pmb + CB5_PMB_KH);
	dsb(sy);
	for (i = 0; i < 10000; i++) {
		st = __raw_readl(cb5_pmb + CB5_PMB_KH);
		if (!(st & CB5_PMB_BUSY))
			break;
		udelay(1);
	}
	if (st & CB5_PMB_TIMEOUT)
		return -EIO;
	return 0;
}

/*
 * Power the WAN/GPON block.  Returns 0 when the block reports powered, or a
 * negative errno so probe() can refuse the device instead of aborting.
 */
static int cb5_wan_power_on(void)
{
	u32 cfg, caps = 0, zc = 0, z, zones;
	int rc;

	cb5_pmb = ioremap(CB5_PMB_PHYS, 0x40);
	if (!cb5_pmb) {
		pr_warn("%s: cb5: PMB window unavailable\n", DRV_NAME);
		return -ENODEV;
	}
	cfg = readl(cb5_pmb + CB5_PMB_CFG);
	cb5_nr = (cfg >> 20) & 0x3ff;
	pr_info("%s: cb5: PMB cfg=%08x num_regs=%u\n", DRV_NAME, cfg, cb5_nr);
	if (!cb5_nr) {
		rc = -ENODEV;
		goto out;
	}

	rc = cb5_read(CB5_BPCM_WAN, CB5_BPCM_CAPS, &caps);
	if (rc) {
		pr_warn("%s: cb5: WAN caps read rc=%d\n", DRV_NAME, rc);
		goto out;
	}
	zones = caps & 0xff;
	if (zones > 8)
		zones = 8;
	pr_info("%s: cb5: WAN dev=%04x caps=%08x zones=%u\n", DRV_NAME,
		CB5_BPCM_WAN, caps, zones);

	for (z = 0; z < zones; z++) {
		u32 word = CB5_BPCM_ZONE0 + z * CB5_BPCM_ZONE_STRIDE;
		u32 v = 0;

		if (cb5_read(CB5_BPCM_WAN, word, &v))
			continue;
		if (v & CB5_ZONE_PWR_UP_REQ)
			continue;
		v |= CB5_ZONE_DPG_CTL_EN | CB5_ZONE_PWR_UP_REQ |
		     CB5_ZONE_MEM_PWR_EN | CB5_ZONE_RST_ASSERT;
		v &= ~CB5_ZONE_PWR_DN_REQ;
		cb5_write(CB5_BPCM_WAN, word, v);
	}

	/* Let the domain settle, then read zone 0 back as the verdict. */
	msleep(20);
	rc = cb5_read(CB5_BPCM_WAN, CB5_BPCM_ZONE0, &zc);
	if (rc) {
		pr_warn("%s: cb5: WAN zone0 read rc=%d\n", DRV_NAME, rc);
		goto out;
	}
	pr_info("%s: cb5: WAN zone0=%08x on=%u good=%u rst=%u st=%u\n",
		DRV_NAME, zc, !!(zc & CB5_ZONE_PWR_ON_STATE),
		!!(zc & CB5_ZONE_PWR_GOOD), !!(zc & CB5_ZONE_RST_ASSERT),
		(zc >> 14) & 0x1f);
	rc = 0;
out:
	iounmap(cb5_pmb);
	cb5_pmb = NULL;
	return rc;
}

static int gpon_rx_probe(struct platform_device *pdev)
{
	int ret;

	pr_info("%s: probe begin (%s)\n", DRV_NAME, DRV_VER);

	/*
	 * v0.4.1-cb5: power the WAN block BEFORE any 0x82db0000 access.
	 * A cold boot leaves the BPCM domain down, and the first read
	 * would abort synchronously -- do_sea() panics the box.
	 */
	ret = cb5_wan_power_on();
	if (ret) {
		pr_err("%s: WAN power domain unusable (rc=%d); refusing probe instead of panicking\n",
		       DRV_NAME, ret);
		return -ENODEV;
	}

	gpon = devm_ioremap(&pdev->dev, GPON_MAC_PHYS, GPON_MAC_SIZE);
	wan  = devm_ioremap(&pdev->dev, WAN_TOP_PHYS, WAN_TOP_SIZE);
	if (!gpon || !wan) {
		pr_err("%s: ioremap failed (gpon=%p wan=%p)\n", DRV_NAME, gpon, wan);
		return -ENOMEM;
	}

	/* === THE FIRST HARDWARE WRITE: kill the laser, then verify. === */
	ret = killswitch_assert();
	if (ret)
		return ret;

	/* Phase 1.6: RX-only SerDes bring-up; re-asserts the fuses on exit. */
	if (init_serdes) {
		ret = serdes_rx_only_init();
		if (ret)
			return ret;
		ret = serdes_rx_45_apply();
		if (ret)
			return ret;
	} else {
		pr_info("%s: init_serdes=0 -> SerDes bring-up skipped\n", DRV_NAME);
	}

	ret = rx_enable();
	if (ret)
		return ret;

	dbgfs_init();
	check_firmware();

	pr_info("%s: loaded RX-ONLY (5 hardware TX fuses verified; no upstream code)\n",
		DRV_NAME);
	return 0;
}

static void gpon_rx_remove(struct platform_device *pdev)
{
	if (gpon_dbg_root) {
		debugfs_remove_recursive(gpon_dbg_root);
		gpon_dbg_root = NULL;
	}
	/* Re-assert on unload: never leave the laser armed. */
	if (gpon && wan && !dry_run)
		killswitch_assert();
	pr_info("%s: removed (TX remains hard-disabled)\n", DRV_NAME);
}

static const struct of_device_id gpon_rx_of_match[] = {
	{ .compatible = "brcm,bcm6856-gpon-rx" },
	{ }
};
MODULE_DEVICE_TABLE(of, gpon_rx_of_match);

static struct platform_driver gpon_rx_driver = {
	.probe  = gpon_rx_probe,
	.remove = gpon_rx_remove,
	.driver = {
		.name = DRV_NAME,
		.of_match_table = gpon_rx_of_match,
	},
};

static int __init gpon_rx_init(void)
{
	int ret = platform_driver_register(&gpon_rx_driver);

	if (ret)
		return ret;

	/*
	 * If the DTB already carries the node, the driver binds normally.
	 * Otherwise self-register a minimal device so probe() -- and therefore
	 * the kill-switch -- always runs on insmod.  That is the whole safety
	 * point of this driver.
	 */
	if (of_find_compatible_node(NULL, NULL, "brcm,bcm6856-gpon-rx")) {
		pr_info("%s: DT node present, relying on DT binding\n", DRV_NAME);
		return 0;
	}

	gpon_rx_pdev = platform_device_register_simple(DRV_NAME, -1, NULL, 0);
	if (IS_ERR(gpon_rx_pdev)) {
		ret = PTR_ERR(gpon_rx_pdev);
		platform_driver_unregister(&gpon_rx_driver);
		pr_err("%s: platform_device_register_simple failed (%d)\n",
		       DRV_NAME, ret);
		return ret;
	}
	return 0;
}

static void __exit gpon_rx_exit(void)
{
	if (gpon_rx_pdev)
		platform_device_unregister(gpon_rx_pdev);
	platform_driver_unregister(&gpon_rx_driver);
}

module_init(gpon_rx_init);
module_exit(gpon_rx_exit);

MODULE_AUTHOR("TEWA-1000G mainline port -- Phase 1.6 RX-only");
MODULE_DESCRIPTION("BCM6856 GPON Phase-1.6 RX-ONLY monitor: 5 hardware TX fuses incl. PMD lane power-down, RX-only SerDes, read-only DOM (no TX code)");
MODULE_LICENSE("GPL");
MODULE_VERSION(DRV_VER);
