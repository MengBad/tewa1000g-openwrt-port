// SPDX-License-Identifier: GPL-2.0+
/*
 * BCM6856 Runner bring-up: reset toggle + microcode load.
 *
 * CFE boot log sequence:
 *     Toggle reset of XRDP core...
 *     failed Toggle reset of XRDP core to zero...
 *     failed Toggle reset of XRDP core to 0xffffffff...
 *
 * The register behind that is QM_SW_RST_CTRL = QM_ADDRS[0] + 4
 * (QM_ADDRS = 0x82100000 from rdpa.ko .data), i.e. 0x82100004.
 *
 * ag_drv_qm_reset_ctrl_set() does a byte-granular read-modify-write, but the
 * reset toggle itself is a plain word store of 0 followed by 0xffffffff.
 *
 * RNR_INST (0x82c10000) only accepts writes while the core is in reset, so:
 *   1. assert reset        (writel 0)
 *   2. load 8192 words     (MWRITE_I_32 = big-endian store)
 *   3. release reset       (writel 0xffffffff)
 *   4. wake the CPU-TX thread
 */

#include <common.h>
#include <asm/io.h>
#include <linux/delay.h>

#define QM_SW_RST_CTRL		0x82100004UL
#define RNR_INST_CORE0		0x82c10000UL
#define RNR_INST_WORDS		8192
#define RNR_NOP			0xFC000000UL
#define RNR_REGS_BASE		0x82d00000UL
#define RNR_CPU_WAKEUP		(RNR_REGS_BASE + 0x0004)
#define RNR_GLOBAL_CTRL		(RNR_REGS_BASE + 0x0000)

extern const uint32_t rnr_fw_core0[RNR_INST_WORDS];

/* MWRITE_I_32(): big-endian store, matches the Broadcom accessor */
static inline void rnr_inst_put(int i, uint32_t v)
{
	writel(__builtin_bswap32(v), (void *)(RNR_INST_CORE0 + i * 4));
}

static inline uint32_t rnr_inst_get(int i)
{
	return __builtin_bswap32(readl((void *)(RNR_INST_CORE0 + i * 4)));
}

int bcmbca_xrdp_rnr_bringup(void)
{
	int i, wr_ok = 0;
	uint32_t w0, w1;

	printf("XRDP: --- Runner bring-up (reset toggle + microcode) ---\n");
	printf("XRDP: before: GLOBAL_CTRL=%08x QM_RST=%08x\n",
	       readl((void *)RNR_GLOBAL_CTRL),
	       readl((void *)QM_SW_RST_CTRL));
	printf("XRDP: before: inst[0..1]=%08x %08x\n",
	       rnr_inst_get(0), rnr_inst_get(1));

	/* 1. assert reset */
	writel(0, (void *)QM_SW_RST_CTRL);
	mb();
	udelay(1000);

	/* 2. load microcode */
	for (i = 0; i < RNR_INST_WORDS; i++) {
		uint32_t v = rnr_fw_core0[i];
		if (v == RNR_NOP)
			rnr_inst_put(i, RNR_NOP);
		else {
			rnr_inst_put(i, v);
			wr_ok++;
		}
	}
	printf("XRDP: microcode written, %d non-NOP words\n", wr_ok);

	w0 = rnr_inst_get(0);
	w1 = rnr_inst_get(1);
	printf("XRDP: readback inst[0..1]=%08x %08x (fw %08x %08x)\n",
	       w0, w1, rnr_fw_core0[0], rnr_fw_core0[1]);
	printf("XRDP: inst write %s\n",
	       (w0 == rnr_fw_core0[0]) ? "STUCK" : "VERIFIED");

	/* 3. release reset */
	writel(0xffffffffUL, (void *)QM_SW_RST_CTRL);
	mb();
	udelay(2000);
	printf("XRDP: after release: QM_RST=%08x GLOBAL_CTRL=%08x\n",
	       readl((void *)QM_SW_RST_CTRL),
	       readl((void *)RNR_GLOBAL_CTRL));

	/* 4. wake the CPU-TX thread */
	writel(1, (void *)RNR_CPU_WAKEUP);
	mb();
	udelay(500);
	printf("XRDP: wakeup=%08x\n", readl((void *)RNR_CPU_WAKEUP));
	printf("XRDP: --- bring-up done ---\n");
	return 0;
}
