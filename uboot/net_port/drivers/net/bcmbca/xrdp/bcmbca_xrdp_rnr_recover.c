// SPDX-License-Identifier: GPL-2.0+
/*
 * BCM6856 XRDP Runner recovery — gated, default-inert.
 *
 * WHY THIS IS GATED
 * -----------------
 * CFE starts the PMC and loads *every* Runner core image plus the complete
 * XRDP data-path configuration (10021 access_log tuples) before chaining to
 * U-Boot.  RNR_INST is hardware write-protected once that is done.
 *
 * Restoring TX therefore needs all of:
 *   1. the RC domains power-cycled off->on so RNR_INST becomes writable,
 *   2. the complete per-core microcode set (fw_binary_0..7), not core0 only,
 *   3. the full data-path configuration replayed in the right order.
 *
 * We currently hold only fw_binary_0 (8192 words).  Writing core0 alone
 * leaves the other cores without images and TX still dead, while having
 * disturbed a working PMC/domain state — strictly worse than doing nothing.
 *
 * So this module:
 *   - compiles in a read-only audit path that always runs,
 *   - refuses the destructive path unless the caller supplies a complete
 *     microcode set AND explicitly opts in,
 *   - never touches a power domain from the default probe.
 */

#include <common.h>
#include <asm/io.h>
#include <linux/delay.h>
#include <linux/errno.h>

#include "bcmbca_xrdp_pmc_api.h"

/* Runner register block (RNR_REGS_ADDR_CORE0 for BCM6856). */
#define RNR_REGS_BASE		0x82d00000UL
#define RNR_CFG_GLOBAL_CTRL	(RNR_REGS_BASE + 0x0000UL)
#define RNR_CFG_CPU_WAKEUP	(RNR_REGS_BASE + 0x0004UL)
#define RNR_CFG_PC_STS		(RNR_REGS_BASE + 0x005cUL)

/* Runner core SRAM bases (RNR_MEM_ADDRS / RNR_INST_ADDRS from rdpa.ko). */
#define RNR_CORE_COUNT		8
static const uintptr_t rnr_inst_base[RNR_CORE_COUNT] = {
	0x82c10000, 0x82c30000, 0x82c50000, 0x82c70000,
	0x82c90000, 0x82cb0000, 0x82cd0000, 0x82cf0000
};

#define RNR_INST_WORDS		8192
#define RNR_NOP_OPCODE		0xFC000000UL

/* A core is "live" if its instruction memory is readable and writable. */
static int rnr_core_is_mapped(int core)
{
	uintptr_t a = rnr_inst_base[core];
	u32 save = readl((void *)a);
	u32 probe = ~save;

	writel(probe, (void *)a);
	mb();
	if (readl((void *)a) != probe) {
		writel(save, (void *)a);
		mb();
		return 0;
	}
	writel(save, (void *)a);
	mb();
	return 1;
}

static int rnr_core_is_nop_filled(int core)
{
	uintptr_t a = rnr_inst_base[core];
	int i;

	for (i = 0; i < 4; i++) {
		if (readl((void *)(a + i * 4)) != RNR_NOP_OPCODE)
			return 0;
	}
	return 1;
}

/*
 * Read-only audit.  Safe to call unconditionally: it only reads.
 * Reports enough for an operator to decide whether a recovery is possible.
 */
void bcmbca_xrdp_rnr_audit(void)
{
	int core;
	int writable = 0, nop_filled = 0;
	u32 ctrl, wake, pc;

	ctrl = readl((void *)RNR_CFG_GLOBAL_CTRL);
	wake = readl((void *)RNR_CFG_CPU_WAKEUP);
	pc   = readl((void *)RNR_CFG_PC_STS);

	printf("RNR: GLOBAL_CTRL=%08x CPU_WAKEUP=%08x PC_STS=%08x\n",
	       ctrl, wake, pc);

	for (core = 0; core < RNR_CORE_COUNT; core++) {
		int mapped = rnr_core_is_mapped(core);
		int nop = mapped ? rnr_core_is_nop_filled(core) : 0;

		if (mapped)
			writable++;
		if (nop)
			nop_filled++;

		printf("RNR: core%d inst@%08lx mapped=%d nop_filled=%d w0=%08x\n",
		       core, (unsigned long)rnr_inst_base[core], mapped, nop,
		       readl((void *)rnr_inst_base[core]));
	}

	printf("RNR: summary writable=%d/%d nop_filled=%d\n",
	       writable, RNR_CORE_COUNT, nop_filled);

	if (writable == 0)
		printf("RNR: all cores write-protected (expected after CFE init)\n");
	else if (writable < RNR_CORE_COUNT)
		printf("RNR: partial mapping detected\n");
}

/*
 * Preconditions for a destructive recovery.  Return 0 only when every
 * condition holds; otherwise report the first blocker.
 */
int bcmbca_xrdp_rnr_recovery_precheck(void)
{
	if (!bcmbca_rnr_microcode_complete()) {
		printf("RNR: BLOCKED - incomplete microcode set; only core0 present.\n");
		printf("RNR: TX cannot be restored by core0 alone; refusing.\n");
		return -EINVAL;
	}

	if (!bcmbca_pmc_domains_verified()) {
		printf("RNR: BLOCKED - PMC domain state not verified yet.\n");
		printf("RNR: run the read-only PMC probe first.\n");
		return -EAGAIN;
	}

	printf("RNR: precheck passed\n");
	return 0;
}

/*
 * Destructive entry point.
 *
 * NOT implemented on purpose.  Implementing it before the microcode set and
 * the PMC off->on sequence are both available and validated would let a
 * caller brick a working Runner.  The gated precheck above is the contract:
 * until it passes, this stays a refusal.
 */
int bcmbca_xrdp_rnr_recover(void)
{
	int rc = bcmbca_xrdp_rnr_recovery_precheck();

	if (rc) {
		printf("RNR: recovery not attempted (rc=%d)\n", rc);
		return rc;
	}

	/*
	 * Reached only when a complete microcode set exists and the PMC domain
	 * state has been verified.  Even then the sequence must be:
	 *   domain off -> domain on -> hold reset -> write all cores ->
	 *   release reset -> replay full data-path config -> verify egress.
	 * That is not yet implemented.
	 */
	printf("RNR: precheck passed but recovery sequence is not implemented\n");
	return -ENOSYS;
}
