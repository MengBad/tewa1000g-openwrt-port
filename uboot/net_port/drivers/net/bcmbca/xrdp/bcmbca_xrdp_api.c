// SPDX-License-Identifier: GPL-2.0+
/*
 *	Copyright 2020 Broadcom Ltd.
 *	Ido Brezel <ido.brezel@broadcom.com>
 *
 * BCM6856 XRDP init for U-Boot, chained from CFE.
 *
 * CFE has ALREADY brought the whole XRDP data path up before it hands
 * control to U-Boot:
 *   - PMD/PMC started, PMC serving in DQM mode
 *   - RC0..RC5 powered, cores out of reset, every core image loaded
 *   - 10021 access_log tuples replayed
 *   - CPU rings created (queue 16 and queue 0)
 *
 * There is nothing for U-Boot to initialise here, and re-running the XRDP
 * data-path restore would overwrite RNR_INST/RNR_MEM and break the working
 * Runner.  What U-Boot can do is *observe*: the PMC/BPCM probe and the Runner
 * audit are read-only, so they are safe to run and tell an operator whether a
 * later, explicitly gated recovery is even possible.
 *
 * TX/RX remain unavailable until a complete microcode set exists; that is
 * reported by bcmbca_rnr_microcode_complete() and is out of scope for this
 * path.  See bcmbca_xrdp_rnr_recover.c for the gate.
 */

#include <common.h>
#include <asm/io.h>
#include <linux/errno.h>

#include "rdd_data_structures.h"
#include "bcmbca_xrdp_api.h"
#include "bcmbca_xrdp_pmc_api.h"

int bcmbca_xrdp_init(void)
{
	printf("%s: XRDP already initialised by CFE; U-Boot stays read-only\n",
	       __func__);

	/* Read-only PMC/BPCM state: proves the keyhole decodes the XRDP BPCMs. */
	bcmbca_xrdp_pmc_probe();

	/* Read-only Runner audit: per-core mapped/writable and NOP fill. */
	bcmbca_xrdp_rnr_audit();

	printf("%s: microcode_complete=%d domain_verified=%d\n", __func__,
	       bcmbca_rnr_microcode_complete(),
	       bcmbca_pmc_domains_verified());

	return 0;
}

/*
 * TX/RX stubs.
 *
 * Returning "not available" is deliberate: the Runner cannot be driven until
 * the full per-core microcode set is loaded behind the recovery gate.  Faking
 * success here would silently drop every frame and hide the real state from
 * the network stack.
 */
int bcmbca_xrdp_send(void *buffer, int length, uint8_t tx_port)
{
	return -ENOSYS;
}

int bcmbca_xrdp_recv(uint8_t **buffer, uint16_t *length, uint8_t *rx_port)
{
	return -ENOSYS;
}