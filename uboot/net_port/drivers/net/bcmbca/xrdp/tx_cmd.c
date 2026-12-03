// SPDX-License-Identifier: GPL-2.0+
/*
 * Runner CPU-TX diagnostics for BCM6856 (GEN45 + SBPM layout).
 *
 *   txinfo             dump TX ring table, BB dest, egress counter
 *   txsend <bn0> [len]  build a descriptor for bn0 and hand it to the BBH
 *   txbb <bbid>        write the BB destination entry only
 *
 * txinfo is read-only.  txsend writes a descriptor, so it needs a valid BN
 * from the SBPM pool; it reports what the egress counter did afterwards.
 */

#include <common.h>
#include <command.h>
#include <asm/io.h>
#include <linux/errno.h>

#include "bcmbca_xrdp_pmc_api.h"

#define TX_RING_TABLE	0x82c00050UL
#define TX_BB_DEST	0x82c000dcUL
#define TX_EGRESS	0x82c00180UL
#define TX_CPU_WAKEUP	0x82d00004UL

static void dump_tx(void)
{
	u32 i;

	printf("TX: ring table @%08lx\n", (unsigned long)TX_RING_TABLE);
	for (i = 0; i < 32; i += 8) {
		printf("  +%02x: %08x %08x %08x %08x\n", i,
		       readl((void *)(TX_RING_TABLE + i)),
		       readl((void *)(TX_RING_TABLE + i + 4)),
		       readl((void *)(TX_RING_TABLE + i + 8)),
		       readl((void *)(TX_RING_TABLE + i + 12)));
	}

	printf("TX: bb_dest @%08lx = %08x (expect %u for port 0)\n",
	       (unsigned long)TX_BB_DEST, readl((void *)TX_BB_DEST),
	       (u32)(32 + (0 << 6)));

	printf("TX: egress counter @%08lx:\n", (unsigned long)TX_EGRESS);
	for (i = 0; i < 8; i++)
		printf("  port%u = %u\n", i, readb((void *)(TX_EGRESS + i)));

	printf("TX: cpu_wakeup @%08lx = %08x\n",
	       (unsigned long)TX_CPU_WAKEUP, readl((void *)TX_CPU_WAKEUP));

	/* Packet length field of the descriptor in flight. */
	printf("TX: desc pkt_len = %u, last=%u, bn_num=%u, bn0=%05x, bn1=%05x\n",
	       readw((void *)(TX_RING_TABLE + 6)) & 0x3fff,
	       (readb((void *)(TX_RING_TABLE + 4)) >> 7) & 1,
	       (readl((void *)(TX_RING_TABLE + 4)) >> 14) & 0x7f,
	       readl((void *)(TX_RING_TABLE + 12)) & 0x3ffff,
	       readl((void *)(TX_RING_TABLE + 8)) & 0x3ffff);
}

static int do_txinfo(struct cmd_tbl *cmdtp, int flag, int argc,
		     char *const argv[])
{
	dump_tx();
	return CMD_RET_SUCCESS;
}

static int do_txbb(struct cmd_tbl *cmdtp, int flag, int argc,
		   char *const argv[])
{
	u32 bb;

	if (argc < 2)
		return CMD_RET_USAGE;

	bb = simple_strtoul(argv[1], NULL, 0);
	writel(bb, (void *)TX_BB_DEST);
	printf("txbb: bb_dest = %08x (read back %08x)\n", bb,
	       readl((void *)TX_BB_DEST));
	return CMD_RET_SUCCESS;
}

static int do_txsend(struct cmd_tbl *cmdtp, int flag, int argc,
		     char *const argv[])
{
	u32 bn0, len = 60, port = 0;
	u8 egress_before, egress_after;
	int rc, i;

	if (argc < 2)
		return CMD_RET_USAGE;

	bn0 = simple_strtoul(argv[1], NULL, 16);
	if (argc >= 3)
		len = simple_strtoul(argv[2], NULL, 10);
	if (argc >= 4)
		port = simple_strtoul(argv[3], NULL, 10);

	egress_before = readb((void *)(TX_EGRESS + port));
	printf("txsend: bn0=%05x len=%u port=%u egress_before=%u\n",
	       bn0, len, port, egress_before);

	rc = bcmbca_xrdp_tx_raw(NULL, len, (u16)bn0, 0, 1, port);
	if (rc) {
		printf("txsend: failed rc=%d\n", rc);
		return CMD_RET_FAILURE;
	}

	/* Give the Runner a moment to consume the descriptor. */
	for (i = 0; i < 20; i++) {
		udelay(1000);
		egress_after = readb((void *)(TX_EGRESS + port));
		if (egress_after != egress_before)
			break;
	}
	egress_after = readb((void *)(TX_EGRESS + port));

	printf("txsend: egress_after=%u delta=%u pkt_len_now=%u\n",
	       egress_after, (u8)(egress_after - egress_before),
	       readw((void *)(TX_RING_TABLE + 6)) & 0x3fff);

	if (egress_after != egress_before) {
		printf("txsend: RESULT=consumed\n");
		return CMD_RET_SUCCESS;
	}

	printf("txsend: RESULT=not-consumed\n");
	return CMD_RET_FAILURE;
}

U_BOOT_CMD(txinfo, 1, 1, do_txinfo,
	   "dump Runner CPU-TX state (read-only)",
	   "\n    - ring table, BB destination, egress counters");

U_BOOT_CMD(txbb, 2, 1, do_txbb,
	   "write the BB destination entry",
	   "<bbid>    (32 = BB_ID_TX_LAN for port 0)");

U_BOOT_CMD(txsend, 4, 1, do_txsend,
	   "hand one descriptor to the BBH and watch the egress counter",
	   "<bn0-hex> [len] [port]");
