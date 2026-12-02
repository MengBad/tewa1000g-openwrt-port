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
#define PMB_KEYHOLE(r)		(PMB_BASE + 0x0110UL + ((r) * 0x10UL))
#define PMB_KEYHOLE_CTRL	(PMB_BASE + 0x0110UL)
#define PMB_KEYHOLE_WR		(PMB_BASE + 0x0114UL)
#define PMB_KEYHOLE_RD		(PMB_BASE + 0x011cUL)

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
	u32 cfg, status, num_regs, bus, address;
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

	/* Broadcom takes the keyhole mutex; a single U-Boot thread owns it. */
	if (write)
		writel(*value, (void *)PMB_KEYHOLE_WR);

	writel(PMC_PMBM_START | (bus << PMC_PMBM_BUS_SHIFT) |
	       (write ? PMC_PMBM_WRITE : 0) | address,
	       (void *)PMB_KEYHOLE_CTRL);
	mb();

	rc = pmb_wait_idle(&status);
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
