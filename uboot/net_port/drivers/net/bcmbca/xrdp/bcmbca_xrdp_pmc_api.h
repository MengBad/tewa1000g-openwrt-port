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

/*
 * Controlled pwr_up_req probe on one domain's zone 0.
 *
 * Reads the current zone control, raises only pwr_up_req (plus the DPG/mem
 * enables if they are somehow clear), leaves blk_reset_assert asserted, and
 * polls pwr_on_state / pwr_good.  The original value is journalled so
 * bcmbca_pmc_restore_last() can undo it.
 *
 * Returns 0 when the domain reports powered, -EAGAIN when nothing changed,
 * or a negative errno on transfer failure.
 */
int bcmbca_pmc_powerup_probe(u32 dev, int verify_cycles);

/* Same, but release_reset!=0 also clears blk_reset_assert. */
int bcmbca_pmc_powerup_probe_ex(u32 dev, int verify_cycles, int release_reset);

/* Undo the most recent bcmbca_pmc_powerup_probe(). */
int bcmbca_pmc_restore_last(void);

/* Enable verbose per-transaction PMB tracing. */
void bcmbca_pmc_set_trace(int on);

/* Read a BPCM register by absolute offset (0=ID 1=CAPS 4=CONTROL 32+z=zone). */
int bcmbca_pmc_read_reg(u32 dev, u32 offset, u32 *out);

/* Convenience wrapper: read zone N control. */
int bcmbca_pmc_read_zone(u32 dev, u32 zone, u32 *out);

/*
 * Build a CPU-TX descriptor for SBPM buffer numbers and hand it to the BBH.
 * Uses the GEN45 layout that BCM6856 is built with.
 */
int bcmbca_xrdp_tx_raw(const void *data, u32 length, u16 bn0, u16 bn1,
		       u8 bns_num, u32 tx_port);

/*
 * Decode the TX descriptor and BB destination the way the hardware sees them
 * (Runner SRAM is big-endian).  Any pointer may be NULL.
 */
void bcmbca_xrdp_tx_dump(u32 *pkt_len, u32 *last, u32 *bn_num, u32 *bn0,
			 u32 *bn1, u32 *bb_dest, u32 *wakeup, u8 *egress);

/* Big-endian dump of the TX ring table words. */
void bcmbca_xrdp_tx_dump_words(u32 *out, int words);

#endif /* __BCMBCA_XRDP_PMC_API_H__ */
