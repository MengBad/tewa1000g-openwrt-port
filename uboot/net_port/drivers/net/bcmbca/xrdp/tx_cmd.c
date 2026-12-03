// SPDX-License-Identifier: GPL-2.0+
/*
 * Runner CPU-TX diagnostics for BCM6856 (GEN45 + SBPM layout).
 *
 *   txinfo              read-only dump of ring/bb_dest/egress/wakeup
 *   txbb <bbid>         write the BB destination entry (big-endian)
 *   txsend [bn0] [len] [port]
 *                       allocate a BN from SBPM when bn0 is omitted, build a
 *                       descriptor and watch the egress counter
 *
 * All Runner SRAM fields are big-endian; only plain registers such as
 * RNR_CFG_CPU_WAKEUP are little-endian.
 */

#include <common.h>
#include <command.h>
#include <asm/io.h>
#include <linux/errno.h>
#include <linux/byteorder/generic.h>

#include "bcmbca_xrdp_pmc_api.h"

#define TX_RING_TABLE	0x82c00050UL
#define TX_BB_DEST	0x82c000dcUL
#define TX_EGRESS	0x82c00180UL
#define TX_CPU_WAKEUP	0x82d00004UL
#define TX_CFE_RING	0x82c40780UL

/* SBPM hardware allocator. */
#define SBPM_BASE	0x82d99000UL
#define SBPM_BN_ALLOC	(SBPM_BASE + 0x04)
#define SBPM_BN_RPLY	(SBPM_BASE + 0x08)
#define SBPM_BN_MASK	0x3ffffU

static int sbpm_alloc_bn(u16 *bn)
{
	int i;

	for (i = 0; i < 100; i++) {
		u32 rply = readl((void *)SBPM_BN_RPLY);

		if (rply & 0x80000000) {	/* valid reply */
			*bn = (u16)(rply & SBPM_BN_MASK);
			return 0;
		}
		/* Single-byte write triggers one allocation. */
		writeb(1, (void *)SBPM_BN_ALLOC);
		udelay(50);
	}

	return -EAGAIN;
}

static int do_txinfo(struct cmd_tbl *cmdtp, int flag, int argc,
		     char *const argv[])
{
	u32 words[8];
	u32 pkt_len, last, bn_num, bn0, bn1, bb_dest, wakeup;
	u8 egress[8];
	int i;

	bcmbca_xrdp_tx_dump_words(words, 8);
	printf("TX: ring table @%08lx (big-endian view)\n",
	       (unsigned long)TX_RING_TABLE);
	for (i = 0; i < 8; i++)
		printf("  w%d = %08x\n", i, words[i]);

	bcmbca_xrdp_tx_dump(&pkt_len, &last, &bn_num, &bn0, &bn1,
			    &bb_dest, &wakeup, egress);

	printf("TX: desc pkt_len=%u last=%u bn_num=%u bn0=%05x bn1=%05x\n",
	       pkt_len, last, bn_num, bn0, bn1);
	printf("TX: bb_dest=%08x (expect %08x for port 0)\n",
	       bb_dest, 32U);
	printf("TX: wakeup=%08x (plain reg, LE)\n", wakeup);
	for (i = 0; i < 8; i++)
		printf("  egress port%u = %u\n", i, egress[i]);

	/*
	 * CFE's own layout: 16-byte descriptors at 0x82c40780, BN in w1[17:0],
	 * length in w1[31:22], BB id in w3.  This is what the hardware
	 * actually consumes on this part; the GEN45 ring table above is the
	 * rdpa software path and reads as zero here.
	 */
	printf("TX: CFE ring @%08lx (16B descriptors, BE)\n",
	       (unsigned long)TX_CFE_RING);
	for (i = 0; i < 5; i++) {
		u32 w0 = be32_to_cpu(readl((void *)(TX_CFE_RING + i * 16)));
		u32 w1 = be32_to_cpu(readl((void *)(TX_CFE_RING + i * 16 + 4)));
		u32 w2 = be32_to_cpu(readl((void *)(TX_CFE_RING + i * 16 + 8)));
		u32 w3 = be32_to_cpu(readl((void *)(TX_CFE_RING + i * 16 + 12)));

		printf("  d%u: %08x %08x %08x %08x  bn=%05x len=%u bb=%u\n",
		       i, w0, w1, w2, w3, w1 & 0x3ffff, (w1 >> 22) & 0x3ff, w3);
	}

	return CMD_RET_SUCCESS;
}

static int do_txbb(struct cmd_tbl *cmdtp, int flag, int argc,
		   char *const argv[])
{
	u32 bb;

	if (argc < 2)
		return CMD_RET_USAGE;

	bb = simple_strtoul(argv[1], NULL, 16);

	/* Runner SRAM is big-endian. */
	writel(cpu_to_be32(bb), (void *)TX_BB_DEST);

	printf("txbb: wrote %08x, read back %08x\n", bb,
	       be32_to_cpu(readl((void *)TX_BB_DEST)));
	return CMD_RET_SUCCESS;
}

static int do_txsend(struct cmd_tbl *cmdtp, int flag, int argc,
		     char *const argv[])
{
	u32 len = 60, port = 0;
	u16 bn0 = 0;
	u8 before, after;
	int rc, i, allocated = 0;

	if (argc >= 2) {
		bn0 = (u16)simple_strtoul(argv[1], NULL, 16);
	} else {
		rc = sbpm_alloc_bn(&bn0);
		if (rc) {
			printf("txsend: SBPM alloc failed rc=%d\n", rc);
			return CMD_RET_FAILURE;
		}
		allocated = 1;
	}

	if (argc >= 3)
		len = simple_strtoul(argv[2], NULL, 10);
	if (argc >= 4)
		port = simple_strtoul(argv[3], NULL, 10);

	if (bn0 > SBPM_BN_MASK) {
		printf("txsend: bn0=%04x out of range (max %05x)\n",
		       bn0, SBPM_BN_MASK);
		return CMD_RET_FAILURE;
	}

	before = readb((void *)(TX_EGRESS + port));
	printf("txsend: bn0=%05x%s len=%u port=%u egress_before=%u\n",
	       bn0, allocated ? " (allocated)" : "", len, port, before);

	rc = bcmbca_xrdp_tx_raw(NULL, len, bn0, 0, 1, port);
	if (rc) {
		printf("txsend: failed rc=%d\n", rc);
		return CMD_RET_FAILURE;
	}

	for (i = 0; i < 20; i++) {
		udelay(1000);
		after = readb((void *)(TX_EGRESS + port));
		if (after != before)
			break;
	}
	after = readb((void *)(TX_EGRESS + port));

	{
		u32 pkt_len;

		bcmbca_xrdp_tx_dump(&pkt_len, NULL, NULL, NULL, NULL,
				    NULL, NULL, NULL);
		printf("txsend: egress_after=%u delta=%u pkt_len_now=%u\n",
		       after, (u8)(after - before), pkt_len);
	}

	if (after != before) {
		printf("txsend: RESULT=consumed\n");
		return CMD_RET_SUCCESS;
	}

	printf("txsend: RESULT=not-consumed\n");
	return CMD_RET_FAILURE;
}

U_BOOT_CMD(txinfo, 1, 1, do_txinfo,
	   "dump Runner CPU-TX state (read-only, big-endian decode)",
	   "\n    - ring table, bb destination, egress counters");

U_BOOT_CMD(txbb, 2, 1, do_txbb,
	   "write the BB destination entry (big-endian)",
	   "<bbid>    (32 = BB_ID_TX_LAN for port 0)");

U_BOOT_CMD(txsend, 4, 1, do_txsend,
	   "hand one descriptor to the BBH and watch the egress counter",
	   "[bn0-hex] [len] [port]   (omitting bn0 allocates one from SBPM)");

/*
 * Hand a descriptor to the CFE-style ring (16 bytes/entry, big-endian),
 * which is what this part actually consumes.  Only w1 carries the length, and
 * it is written last so the hardware sees a complete descriptor.
 */
static int do_txsend2(struct cmd_tbl *cmdtp, int flag, int argc,
		      char *const argv[])
{
	uintptr_t d = TX_CFE_RING;
	u32 bn = 0x08041, len = 184, bb = 32;
	u32 w2 = 0x00100014;
	int i, rc;

	if (argc < 2) {
		u16 got;

		rc = sbpm_alloc_bn(&got);
		if (rc) {
			printf("txsend2: SBPM alloc failed rc=%d\n", rc);
			return CMD_RET_FAILURE;
		}
		bn = got;
		printf("txsend2: allocated bn=%05x\n", bn);
	}

	if (argc >= 3)
		len = simple_strtoul(argv[2], NULL, 10);
	if (argc >= 4)
		bb = simple_strtoul(argv[3], NULL, 16);
	if (argc >= 5)
		w2 = simple_strtoul(argv[4], NULL, 16);

	printf("txsend2: desc0 bn=%05x len=%u bb=%u w2=%08x\n",
	       bn, len, bb, w2);

	/* Clear the entry, then fill non-trigger words. */
	for (i = 0; i < 16; i += 4)
		writel(0, (void *)(d + i));
	writel(cpu_to_be32(0),               (void *)(d + 0));
	writel(cpu_to_be32(w2),              (void *)(d + 8));
	writel(cpu_to_be32(bb),              (void *)(d + 12));

	/* w1 last: length in [31:22], BN in [17:0]. */
	writel(cpu_to_be32(((len & 0x3ff) << 22) | (bn & 0x3ffff)),
	       (void *)(d + 4));

	mb();

	printf("txsend2: wrote %08x %08x %08x %08x\n",
	       be32_to_cpu(readl((void *)(d + 0))),
	       be32_to_cpu(readl((void *)(d + 4))),
	       be32_to_cpu(readl((void *)(d + 8))),
	       be32_to_cpu(readl((void *)(d + 12))));

	/*
	 * Hand the descriptor over: plain little-endian register write, exactly
	 * as rnr_regs_cfg_cpu_wakeup_set() does.  Without this the Runner never
	 * looks at the ring.
	 */
	writel(1, (void *)TX_CPU_WAKEUP);
	printf("txsend2: wakeup <- 1 (read back %08x)\n",
	       readl((void *)TX_CPU_WAKEUP));

	/* Give the Runner a chance to consume it. */
	for (i = 0; i < 30; i++) {
		u32 w1now;

		udelay(1000);
		w1now = be32_to_cpu(readl((void *)(d + 4)));
		if (w1now != (((len & 0x3ff) << 22) | (bn & 0x3ffff)))
			break;
	}

	printf("txsend2: after %d ms -> d0 = %08x %08x %08x %08x\n",
	       i,
	       be32_to_cpu(readl((void *)(d + 0))),
	       be32_to_cpu(readl((void *)(d + 4))),
	       be32_to_cpu(readl((void *)(d + 8))),
	       be32_to_cpu(readl((void *)(d + 12))));

	printf("txsend2: egress ports 0..3 = %u %u %u %u\n",
	       readb((void *)(TX_EGRESS + 0)), readb((void *)(TX_EGRESS + 1)),
	       readb((void *)(TX_EGRESS + 2)), readb((void *)(TX_EGRESS + 3)));

	return CMD_RET_SUCCESS;
}

U_BOOT_CMD(txsend2, 5, 1, do_txsend2,
	   "write a CFE-format descriptor into the 0x82c40780 ring",
	   "[bn-hex] [len] [bb-hex] [w2-hex]");
