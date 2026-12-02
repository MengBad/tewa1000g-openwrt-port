// SPDX-License-Identifier: GPL-2.0+
/*
 * BCM6856 XRDP power-domain (BPCM) access via the PMC PMB keyhole.
 *
 * Source: reverse_src/pmc6856/{pmc.h,pmc_addr.h,BPCM.h}
 *
 *   PCMBUS_PHYS_BASE = 0x83058600
 *   Procmon.pmb      @ +0x20100
 *   PmbBus.keyhole[] @ +0x0110 (4 keyholes: control/wr_data/mutex/rd_data)
 *
 *   keyhole.control = PMC_PMBM_START | BUS<<20 | Write<<24 | addr
 *   addr = (dev | bus<<12) + reg_index, dev = PMB_ADDR_XRDP_RCn
 *
 *   xrdp_pmb[] reset values: XRDP=0xfffffff8, RC0..RC7=0xffffffff
 *   => writing 0xffffffff to the zone reset register powers the domain on.
 *
 * CFE sequence "PowerOnDevice XRDP_RC0..RC5" maps to this table.
 */

#include <common.h>
#include <asm/io.h>
#include <linux/delay.h>

#define PCMBUS_PHYS_BASE	0x83058600UL
#define PMB_BASE		(PCMBUS_PHYS_BASE + 0x20100UL)
#define PMB_KEYHOLE_CTRL	(PMB_BASE + 0x0110)
#define PMB_KEYHOLE_WR		(PMB_BASE + 0x0114)
#define PMB_KEYHOLE_MUTEX	(PMB_BASE + 0x0118)
#define PMB_KEYHOLE_RD		(PMB_BASE + 0x011c)

#define PMC_PMBM_START		(1UL << 31)
#define PMC_PMBM_TIMEOUT	(1UL << 30)
#define PMC_PMBM_SLAVE_ERR	(1UL << 29)
#define PMC_PMBM_BUSY		(1UL << 28)
#define PMC_PMBM_BUS_SHIFT	20
#define PMC_PMBM_Read		(0UL << 24)
#define PMC_PMBM_Write		(1UL << 24)

/* pmc_addr.h: dev | bus<<12 */
#define PMB_ADDR(bus, dev)	((dev) | ((bus) << 12))
#define PMB_ADDR_XRDP		PMB_ADDR(1, 10)
#define PMB_ADDR_XRDP_RC0	PMB_ADDR(1, 11)
#define PMB_ADDR_XRDP_RC1	PMB_ADDR(1, 12)
#define PMB_ADDR_XRDP_RC2	PMB_ADDR(1, 13)
#define PMB_ADDR_XRDP_RC3	PMB_ADDR(1, 14)
#define PMB_ADDR_XRDP_RC4	PMB_ADDR(1, 15)
#define PMB_ADDR_XRDP_RC5	PMB_ADDR(1, 16)
#define PMB_ADDR_WAN		PMB_ADDR(1, 19)

/* BPCM register indices (BPCM.h) */
#define BPCM_REG_ID		0
#define BPCM_REG_CONTROL	4
#define BPCM_REG_SR_CONTROL	5
#define BPCM_REG_ZONE_FIRST	32	/* zones[] start at PMB reg index 32 */

static int pmb_xfer(uint32_t dev, uint32_t reg, int write, uint32_t *val)
{
	uint32_t cmd = PMC_PMBM_START | (1UL << PMC_PMBM_BUS_SHIFT) |
		       (write ? PMC_PMBM_Write : PMC_PMBM_Read) |
		       (dev + reg);
	int i;

	writel(*val, (void *)PMB_KEYHOLE_WR);
	writel(cmd, (void *)PMB_KEYHOLE_CTRL);
	mb();

	for (i = 0; i < 10000; i++) {
		uint32_t st = readl((void *)PMB_KEYHOLE_CTRL);
		if (!(st & PMC_PMBM_START)) {
			*val = readl((void *)PMB_KEYHOLE_RD);
			return 0;
		}
		udelay(10);
	}
	return -1;
}

static void xrdp_power_on(void)
{
	static const struct { const char *name; uint32_t dev; uint32_t val; } t[] = {
		{ "xrdp",    PMB_ADDR_XRDP,    0xfffffff8UL },
		{ "xrdp_rc0", PMB_ADDR_XRDP_RC0, 0xffffffffUL },
		{ "xrdp_rc1", PMB_ADDR_XRDP_RC1, 0xffffffffUL },
		{ "xrdp_rc2", PMB_ADDR_XRDP_RC2, 0xffffffffUL },
		{ "xrdp_rc3", PMB_ADDR_XRDP_RC3, 0xffffffffUL },
		{ "xrdp_rc4", PMB_ADDR_XRDP_RC4, 0xffffffffUL },
		{ "xrdp_rc5", PMB_ADDR_XRDP_RC5, 0xffffffffUL },
	};
	int i, j;

	printf("PMC: PMB keyhole @%08lx\n", (unsigned long)PMB_KEYHOLE_CTRL);

	for (i = 0; i < (int)(sizeof(t) / sizeof(t[0])); i++) {
		uint32_t id = 0, ctrl = 0, z0 = 0;

		pmb_xfer(t[i].dev, BPCM_REG_ID, 0, &id);
		pmb_xfer(t[i].dev, BPCM_REG_CONTROL, 0, &ctrl);
		pmb_xfer(t[i].dev, BPCM_REG_ZONE_FIRST, 0, &z0);
		printf("PMC: %-9s dev=%04x id=%08x ctrl=%08x zone0=%08x\n",
		       t[i].name, t[i].dev, id, ctrl, z0);
	}

	/* power the zones on: zone control register, all bits */
	for (i = 0; i < (int)(sizeof(t) / sizeof(t[0])); i++) {
		for (j = 0; j < 4; j++) {
			uint32_t v = 0xffffffffUL;
			pmb_xfer(t[i].dev, BPCM_REG_ZONE_FIRST + j, 1, &v);
		}
	}
	printf("PMC: power-on sequence issued\n");
}

int bcmbca_xrdp_rnr_bringup(void)
{
	printf("XRDP: --- PMC power-domain probe ---\n");
	xrdp_power_on();
	printf("XRDP: --- probe done ---\n");
	return 0;
}
