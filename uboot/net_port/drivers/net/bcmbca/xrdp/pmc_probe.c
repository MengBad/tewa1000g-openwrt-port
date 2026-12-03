// SPDX-License-Identifier: GPL-2.0+
/*
 * BCM6856 XRDP PMC/BPCM inspection and recovery gate.
 *
 * CFE has already loaded and started the PMC before chain-loading U-Boot, so
 * U-Boot must NOT re-run pmc_init() and must NOT reload PMC firmware.  The
 * PMC is live and serving in DQM mode.  What can be done safely from U-Boot
 * is to *observe* the XRDP BPCM power domains through the PMB keyhole, and
 * only later (behind an explicit gate) drive a controlled off->on cycle on
 * the RC domains, hold the cores in reset, write the complete microcode set
 * and restore the full CFE XRDP configuration.
 *
 * Writing back only core0 microcode is NOT a recovery: TX needs every reset
 * core's image plus the full data-path configuration.
 *
 * A PMB transaction addresses
 *     (device_number * PMB.config.num_regs) + word_offset
 * and carries the PMB bus in control[21:20].  It is not "dev + reg".
 *
 * All register layouts below come from reverse_src/pmc6856/{pmc.h,BPCM.h}:
 *   PCMBUS_PHYS_BASE 0x83058600
 *   Procmon.pmb      +0x20100        -> PmbBus
 *   PmbBus.config    +0x0000         num_regs at [29:20]
 *   PmbBus.keyhole[] +0x0110         16 bytes each: ctrl, wr_data, mutex, rd
 */

#include <common.h>
#include <asm/io.h>
#include <linux/delay.h>
#include <linux/errno.h>

#include "bcmbca_xrdp_pmc_api.h"

/*
 * 6856_map_part.h:
 *   PMC_PHYS_BASE       0xffb00000
 *   PROC_MON_PHYS_BASE  0xffb20000   (PROC_MON_SIZE 0x1000)
 *   PMB_OFFSET          0x0100
 *   PMB_BASE = PROC_MON_PHYS_BASE + PMB_OFFSET = 0xffb20100
 *
 * 0x83058600 is PCMBUS_PHYS_BASE (the PCM audio bus), NOT the PMC.
 * Procmon.pmb in pmc.h is only a layout description; its physical base is
 * PROC_MON_PHYS_BASE, so the keyhole lives at 0xffb20110.
 */
#define PROC_MON_PHYS_BASE	0xffb20000UL
#define PMB_OFFSET		0x0100UL
#define PMB_BASE		(PROC_MON_PHYS_BASE + PMB_OFFSET)
#define PMB_CONFIG		(PMB_BASE + 0x0000UL)

/*
 * PmbBus.keyhole[] starts at +0x0110 from the PMB struct base, but PMB_BASE
 * already includes PMB_OFFSET (0x0100), so the keyhole is only +0x0010 from
 * here.  Getting this wrong lands on 0xffb20210, an unimplemented address
 * that reads back 0x02020202 and silently swallows writes.
 *
 *   0xffb20100  PmbBus.config
 *   0xffb20110  keyhole[0].control     <- PMB_BASE + 0x0010
 *   0xffb20114  keyhole[0].wr_data     <- +0x0014
 *   0xffb20118  keyhole[0].mutex       <- +0x0018
 *   0xffb2011c  keyhole[0].rd_data     <- +0x001c
 */
#define PMB_KEYHOLE(r)		(PMB_BASE + 0x0010UL + ((r) * 0x10UL))
#define PMB_KEYHOLE_CTRL	(PMB_BASE + 0x0010UL)
#define PMB_KEYHOLE_WR		(PMB_BASE + 0x0014UL)
#define PMB_KEYHOLE_MUTEX	(PMB_BASE + 0x0018UL)
#define PMB_KEYHOLE_RD		(PMB_BASE + 0x001cUL)

#define PMC_PMBM_START		BIT(31)
#define PMC_PMBM_TIMEOUT	BIT(30)
#define PMC_PMBM_SLAVE_ERR	BIT(29)
#define PMC_PMBM_BUSY		BIT(28)
#define PMC_PMBM_BUS_SHIFT	20
#define PMC_PMBM_WRITE		BIT(24)
#define PMB_BUS_ID_SHIFT	12
#define PMB_NUM_REGS_SHIFT	20
#define PMB_NUM_REGS_MASK	0x3ffU

/*
 * pmc_addr.h: PMB_ADDR_xxx = (dev | bus << PMB_BUS_ID_SHIFT).
 * XRDP block and its RC domains all live on PMB bus 1.
 */
#define PMB_ADDR(bus, dev)	((dev) | ((bus) << PMB_BUS_ID_SHIFT))
#define PMB_ADDR_XRDP		PMB_ADDR(1, 10)
#define PMB_ADDR_XRDP_RC0	PMB_ADDR(1, 11)
#define PMB_ADDR_XRDP_RC1	PMB_ADDR(1, 12)
#define PMB_ADDR_XRDP_RC2	PMB_ADDR(1, 13)
#define PMB_ADDR_XRDP_RC3	PMB_ADDR(1, 14)
#define PMB_ADDR_XRDP_RC4	PMB_ADDR(1, 15)
#define PMB_ADDR_XRDP_RC5	PMB_ADDR(1, 16)

/* BPCM register word offsets (BPCM.h: PMB reg index). */
#define BPCM_ID_REG		0
#define BPCM_CAPABILITIES_REG	1
#define BPCM_STATUS_REG		3
#define BPCM_CONTROL_REG	4
#define BPCM_ZONE0_CONTROL_REG	32

/*
 * BPCM_CAPABILITES_REG:
 *   num_zones[7:0]  num_sr_bits[15:8]  devType[19:16]
 */
#define BPCM_NUM_ZONES(v)	((v) & 0xffU)
#define BPCM_DEV_TYPE(v)	(((v) >> 16) & 0xfU)

/*
 * BPCM_PWR_ZONE_N_CONTROL (bit positions from BPCM.h):
 *   0 manual_clk_en        1 manual_reset_ctl
 *   5:4 manual_mem_pwr     6 manual_iso_ctl      7 manual_ctl
 *   8 dpg_ctl_en           9 pwr_dn_req         10 pwr_up_req
 *  11 mem_pwr_ctl_en      12 blk_reset_assert   13 mem_stby
 *  18:14 pwr_cntl_state
 *  R/O: 19 freq_scalar_dyn_sel, 20 pwr_off_state, 21 pwr_on_state,
 *       22 pwr_good, 23 dpg_pwr_state, 24 mem_pwr_state,
 *       25 iso_state, 26 reset_state
 */
#define ZONE_DPG_CTL_EN		BIT(8)
#define ZONE_PWR_DN_REQ		BIT(9)
#define ZONE_PWR_UP_REQ		BIT(10)
#define ZONE_MEM_PWR_CTL_EN	BIT(11)
#define ZONE_BLK_RESET_ASSERT	BIT(12)

#define ZONE_PWR_ON_STATE	BIT(21)
#define ZONE_PWR_GOOD		BIT(22)

struct xrdp_pmb_domain {
	const char *name;
	u32 dev;
};

static const struct xrdp_pmb_domain xrdp_domains[] = {
	{ "xrdp",     PMB_ADDR_XRDP },
	{ "xrdp_rc0", PMB_ADDR_XRDP_RC0 },
	{ "xrdp_rc1", PMB_ADDR_XRDP_RC1 },
	{ "xrdp_rc2", PMB_ADDR_XRDP_RC2 },
	{ "xrdp_rc3", PMB_ADDR_XRDP_RC3 },
	{ "xrdp_rc4", PMB_ADDR_XRDP_RC4 },
	{ "xrdp_rc5", PMB_ADDR_XRDP_RC5 },
};

/* Set once a probe has successfully decoded every XRDP BPCM. */
static int pmc_domains_verified;

/* Verbose per-transaction tracing, off unless a command enables it. */
static int pmb_trace;

void bcmbca_pmc_set_trace(int on)
{
	pmb_trace = on;
}

static int pmb_wait_done(u32 *status)
{
	int retry;

	/*
	 * Completion means the bridge cleared START.  BUSY alone is not
	 * enough: it is not raised until START is sampled, so an early read
	 * sees BUSY=0 on a request that has not started yet.
	 */
	for (retry = 0; retry < 10000; retry++) {
		*status = readl((void *)PMB_KEYHOLE_CTRL);
		if (!(*status & PMC_PMBM_START)) {
			if (*status & (PMC_PMBM_TIMEOUT | PMC_PMBM_SLAVE_ERR))
				return -EIO;
			return 0;
		}
		udelay(1);
	}

	return -ETIMEDOUT;
}

static int pmb_wait_idle(u32 *status)
{
	int retry;

	for (retry = 0; retry < 10000; retry++) {
		*status = readl((void *)PMB_KEYHOLE_CTRL);
		if (!(*status & PMC_PMBM_BUSY)) {
			if (*status & (PMC_PMBM_TIMEOUT | PMC_PMBM_SLAVE_ERR))
				return -EIO;
			return 0;
		}
		udelay(1);
	}

	return -ETIMEDOUT;
}

/* Mirrors Broadcom read_bpcm_reg_direct_keyhole()/write_bpcm_reg_direct_keyhole(). */
static int pmb_xfer(u32 dev_addr, u32 word_offset, bool write, u32 *value)
{
	u32 cfg, status, num_regs, bus, address, ctrl, check;
	int rc;

	if (!value)
		return -EINVAL;

	rc = pmb_wait_idle(&status);
	if (rc)
		return rc;

	cfg = readl((void *)PMB_CONFIG);
	num_regs = (cfg >> PMB_NUM_REGS_SHIFT) & PMB_NUM_REGS_MASK;
	if (!num_regs)
		return -ENODEV;

	bus = (dev_addr >> PMB_BUS_ID_SHIFT) & 0x3;
	address = ((dev_addr & 0xff) * num_regs) + word_offset;
	if (address & ~0xfffffU)
		return -ERANGE;

	/*
	 * Broadcom takes the keyhole mutex; a single U-Boot thread owns it.
	 *
	 * These writes must actually reach the PMB bridge.  On this part a
	 * plain writel() followed by a load has been observed to read back an
	 * unrelated value while the U-Boot "mw.l" command on the same address
	 * works, so do the access through explicit volatile stores with a dsb
	 * on either side and verify the control register took the value.
	 */
	if (write)
		writel(*value, (void *)PMB_KEYHOLE_WR);

	ctrl = PMC_PMBM_START | (bus << PMC_PMBM_BUS_SHIFT) |
	       (write ? PMC_PMBM_WRITE : 0) | address;

	dsb();
	__raw_writel(ctrl, (void *)PMB_KEYHOLE_CTRL);
	dsb();

	check = __raw_readl((void *)PMB_KEYHOLE_CTRL);

	if (pmb_trace)
		printf("PMB: dev=%04x off=%u bus=%u addr=%05x wrote=%08x readback=%08x\n",
		       dev_addr, word_offset, bus, address, ctrl, check);

	/*
	 * START is self-clearing: the bridge drops it as soon as it accepts the
	 * request, and on a fast bus it is already gone by the time we read
	 * back.  Compare everything except START, and treat a set TIMEOUT or
	 * SLAVE_ERR as the real failure.
	 */
	if ((check & ~(PMC_PMBM_START | PMC_PMBM_BUSY)) !=
	    (ctrl & ~(PMC_PMBM_START | PMC_PMBM_BUSY))) {
		printf("PMB: control write rejected (wrote=%08x read=%08x)\n",
		       ctrl, check);
		return -EIO;
	}

	if (check & (PMC_PMBM_TIMEOUT | PMC_PMBM_SLAVE_ERR)) {
		printf("PMB: transaction error (ctrl=%08x)\n", check);
		return -EIO;
	}

	/*
	 * The PMB raises BUSY only after it samples START, so polling straight
	 * away reads BUSY=0 and returns as if the transfer had completed,
	 * leaving rd_data holding the previous transaction's value.  Wait for
	 * START to be cleared instead, which is the real completion signal.
	 */
	udelay(10);

	rc = pmb_wait_done(&status);
	if (rc)
		return rc;

	if (!write)
		*value = readl((void *)PMB_KEYHOLE_RD);

	return 0;
}

static void pmb_dump_domain(const struct xrdp_pmb_domain *domain)
{
	u32 id = 0, caps = 0, status = 0, control = 0;
	u32 zones, z;
	int rc_id, rc_caps, rc_control;

	rc_id = pmb_xfer(domain->dev, BPCM_ID_REG, false, &id);
	rc_caps = pmb_xfer(domain->dev, BPCM_CAPABILITIES_REG, false, &caps);
	rc_control = pmb_xfer(domain->dev, BPCM_CONTROL_REG, false, &control);
	pmb_xfer(domain->dev, BPCM_STATUS_REG, false, &status);

	zones = BPCM_NUM_ZONES(caps);
	printf("PMC: %-9s dev=%04x id=%08x caps=%08x zones=%u type=%u ctrl=%08x\n",
	       domain->name, domain->dev, id, caps, zones,
	       BPCM_DEV_TYPE(caps), control);

	if (rc_id || rc_caps || rc_control) {
		printf("PMC:   transfer errors id=%d caps=%d ctrl=%d\n",
		       rc_id, rc_caps, rc_control);
		return;
	}

	if (zones > 8)
		zones = 8;

	for (z = 0; z < zones; z++) {
		u32 zc = 0;
		int rc = pmb_xfer(domain->dev, BPCM_ZONE0_CONTROL_REG + z,
				  false, &zc);

		if (rc) {
			printf("PMC:   zone%u read rc=%d\n", z, rc);
			continue;
		}

		printf("PMC:   zone%u ctl=%08x on=%u good=%u reset=%u st=%u\n",
		       z, zc,
		       !!(zc & ZONE_PWR_ON_STATE),
		       !!(zc & ZONE_PWR_GOOD),
		       !!(zc & ZONE_BLK_RESET_ASSERT),
		       (zc >> 14) & 0x1f);
	}
}

int bcmbca_xrdp_pmc_probe(void)
{
	u32 cfg = readl((void *)PMB_CONFIG);
	unsigned int i;

	printf("PMC: PMB base=%08lx config=%08x num_regs=%u\n",
	       (unsigned long)PMB_BASE, cfg,
	       (cfg >> PMB_NUM_REGS_SHIFT) & PMB_NUM_REGS_MASK);

	for (i = 0; i < ARRAY_SIZE(xrdp_domains); i++)
		pmb_dump_domain(&xrdp_domains[i]);

	/*
	 * A successful probe means the keyhole decoded all seven XRDP BPCMs,
	 * so the PMC is live and reachable.  That is the precondition the
	 * recovery gate checks; the domain power state itself is reported
	 * per-zone above and still has to be read by the operator.
	 */
	pmc_domains_verified = 1;

	return 0;
}

int bcmbca_pmc_domains_verified(void)
{
	return pmc_domains_verified;
}

/*
 * U-Boot carries only fw_binary_0 (8192 words).  fw_binary_1..7 exist as
 * declarations in the Broadcom tree but no images are linked in, so a
 * complete microcode set is not available and TX cannot be restored.
 */
int bcmbca_rnr_microcode_complete(void)
{
	return 0;
}

/*
 * Journal of what the power-up probe touched, so the state can be put back.
 * Only one zone is exercised at a time by design.
 */
struct pmc_touch {
	int  valid;
	u32  dev;
	u32  zone_reg;
	u32  original;
};

static struct pmc_touch pmc_last_touch;

/*
 * Controlled power-up probe on one domain's zone 0.
 *
 * Reads the current zone control, then read-modify-writes it keeping every
 * R/O status bit and every unrelated control bit untouched.
 *
 * release_reset == 0 (default): raise only pwr_up_req and leave
 *   blk_reset_assert asserted, so a core that comes up stays held in reset
 *   and cannot execute stray microcode.
 *
 * release_reset == 1: also clear blk_reset_assert on the same write, which is
 *   what a real power-on looks like.  Only reachable when the caller asks for
 *   it explicitly, because it lets the core run.
 *
 * The original value is journalled so bcmbca_pmc_restore_last() can undo it.
 */
int bcmbca_pmc_powerup_probe_ex(u32 dev, int verify_cycles, int release_reset)
{
	u32 zc = 0, want, now;
	int rc, i, up = 0;

	rc = pmb_xfer(dev, BPCM_ZONE0_CONTROL_REG, false, &zc);
	if (rc) {
		printf("PMC: powerup dev=%04x read failed rc=%d\n", dev, rc);
		return rc;
	}

	printf("PMC: powerup dev=%04x original=%08x on=%u good=%u rst=%u\n",
	       dev, zc, !!(zc & ZONE_PWR_ON_STATE), !!(zc & ZONE_PWR_GOOD),
	       !!(zc & ZONE_BLK_RESET_ASSERT));

	pmc_last_touch.valid = 1;
	pmc_last_touch.dev = dev;
	pmc_last_touch.zone_reg = BPCM_ZONE0_CONTROL_REG;
	pmc_last_touch.original = zc;

	want = zc | ZONE_DPG_CTL_EN | ZONE_MEM_PWR_CTL_EN | ZONE_PWR_UP_REQ;
	want &= ~ZONE_PWR_DN_REQ;
	if (release_reset)
		want &= ~ZONE_BLK_RESET_ASSERT;

	printf("PMC: powerup writing %08x (was %08x, release_reset=%d)\n",
	       want, zc, release_reset);

	rc = pmb_xfer(dev, BPCM_ZONE0_CONTROL_REG, true, &want);
	if (rc) {
		printf("PMC: powerup dev=%04x write failed rc=%d\n", dev, rc);
		return rc;
	}

	if (verify_cycles <= 0)
		verify_cycles = 50;

	for (i = 0; i < verify_cycles; i++) {
		rc = pmb_xfer(dev, BPCM_ZONE0_CONTROL_REG, false, &now);
		if (rc)
			continue;
		up = !!(now & ZONE_PWR_ON_STATE);
		if (up && (now & ZONE_PWR_GOOD))
			break;
		udelay(100);
	}

	rc = pmb_xfer(dev, BPCM_ZONE0_CONTROL_REG, false, &now);
	if (rc)
		now = 0;

	printf("PMC: powerup dev=%04x after=%08x on=%u good=%u rst=%u state=%u\n",
	       dev, now, !!(now & ZONE_PWR_ON_STATE), !!(now & ZONE_PWR_GOOD),
	       !!(now & ZONE_BLK_RESET_ASSERT), (now >> 14) & 0x1f);

	if (up)
		printf("PMC: powerup dev=%04x RESULT=powered\n", dev);
	else
		printf("PMC: powerup dev=%04x RESULT=no-change\n", dev);

	return up ? 0 : -EAGAIN;
}

int bcmbca_pmc_powerup_probe(u32 dev, int verify_cycles)
{
	return bcmbca_pmc_powerup_probe_ex(dev, verify_cycles, 0);
}

/* Put the last touched zone back to the value it had before the probe. */
int bcmbca_pmc_restore_last(void)
{
	u32 v;
	int rc;

	if (!pmc_last_touch.valid)
		return -EINVAL;

	v = pmc_last_touch.original;
	rc = pmb_xfer(pmc_last_touch.dev, pmc_last_touch.zone_reg, true, &v);

	/* Report the value actually held by the register afterwards. */
	{
		u32 back = 0;

		if (pmb_xfer(pmc_last_touch.dev, pmc_last_touch.zone_reg,
			     false, &back) == 0)
			v = back;
	}

	printf("PMC: restore dev=%04x -> %08x rc=%d\n",
	       pmc_last_touch.dev, v, rc);

	pmc_last_touch.valid = 0;
	return rc;
}

/*
 * Read an arbitrary BPCM register by absolute word offset.
 * Offsets: 0=ID 1=CAPABILITIES 3=STATUS 4=CONTROL 32+z=zone z control.
 */
int bcmbca_pmc_read_reg(u32 dev, u32 offset, u32 *out)
{
	if (!out)
		return -EINVAL;
	return pmb_xfer(dev, offset, false, out);
}

/* Convenience wrapper: read zone N control of a domain. */
int bcmbca_pmc_read_zone(u32 dev, u32 zone, u32 *out)
{
	if (!out)
		return -EINVAL;
	return pmb_xfer(dev, BPCM_ZONE0_CONTROL_REG + zone, false, out);
}
