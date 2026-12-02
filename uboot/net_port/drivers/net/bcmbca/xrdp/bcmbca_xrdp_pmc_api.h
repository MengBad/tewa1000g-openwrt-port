/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * BCM6856 XRDP PMC / Runner recovery interface.
 *
 * Two halves, deliberately separated:
 *   - PMC/BPCM inspection (read-only, always safe)
 *   - Runner recovery (gated, refuses until preconditions hold)
 */

#ifndef __BCMBCA_XRDP_PMC_API_H__
#define __BCMBCA_XRDP_PMC_API_H__

/*
 * Read-only PMC/BPCM probe.  Reads ID/capabilities/control plus every zone
 * control register of the XRDP block and its RC domains.  Performs no writes.
 * Returns 0 always; diagnostic output goes to the console.
 */
int bcmbca_xrdp_pmc_probe(void);

/*
 * Read-only Runner audit.  Reports per-core mapped/writable state and NOP
 * fill, plus GLOBAL_CTRL/CPU_WAKEUP/PC_STS.  Performs no writes.
 */
void bcmbca_xrdp_rnr_audit(void);

/*
 * True only when the complete per-core microcode set (fw_binary_0..7) is
 * linked in.  U-Boot currently carries core0 only, so this returns 0.
 */
int bcmbca_rnr_microcode_complete(void);

/*
 * True only after a PMC probe has confirmed every XRDP RC domain is powered
 * and out of reset.  Set by the probe once it has valid data.
 */
int bcmbca_pmc_domains_verified(void);

/*
 * Gate for the destructive path.  Returns 0 only when recovery may proceed.
 * Otherwise prints the first blocker and returns an error.
 */
int bcmbca_xrdp_rnr_recovery_precheck(void);

/*
 * Destructive recovery.  Refuses unless the precheck passes; the sequence
 * itself is intentionally unimplemented until a complete microcode set and a
 * validated PMC off->on sequence exist.
 */
int bcmbca_xrdp_rnr_recover(void);

#endif /* __BCMBCA_XRDP_PMC_API_H__ */
