// SPDX-License-Identifier: GPL-2.0+
/*
 * Runner CPU-TX enumeration probe for BCM6856 (GEN45 + SBPM layout).
 *
 * Everything here was derived by observation, not by reading CFE code:
 *
 *   0x82c40780   16-byte descriptor ring, LITTLE-ENDIAN (md.b verified:
 *                d1 bytes "43 90 00 2e" read as 0x2e009043)
 *   0x82c00800   PD FIFO producer index, observed toggling 0x01000010 <->
 *                0x01000030 between sends
 *   0x82c0063e   PD FIFO entry offset table: 0,8,0x10,0x18,0x20,0x28
 *                (last 6 tuples of data_path_6856.c)
 *   0x82c00180   egress counters, one byte per port
 *   0x82d00004   RNR_CFG_CPU_WAKEUP, plain LITTLE-ENDIAN register
 *
 * Descriptor words (little-endian stores):
 *   +0  = 0
 *   +4  = (len << 22) | BN
 *   +8  = 0x00100014      data offset 20, headroom
 *   +12 = 32              BB_ID_TX_LAN
 *
 * BN layout: BN[18:11] = FPM pool, BN[10:0] = index
 *            buffer = 0x1e000000 + (BN & 0x7ff) * 2048
 * The frame goes at buffer + 20 (that is what data offset 20 means).
 *
 * Three things have to be right before the BBH consumes a descriptor, and we
 * do not yet know the last one, so txenum varies them together and reports
 * every observable: egress delta, descriptor mutation, FIFO mutation.
 */

#include <common.h>
#include <command.h>
#include <asm/io.h>
#include <cpu_func.h>
#include <linux/delay.h>
#include <linux/errno.h>
#include <linux/byteorder/generic.h>

#include "bcmbca_xrdp_pmc_api.h"

#define TX_RING		0x82c40780UL
#define TX_PD_FIFO	0x82c00800UL
#define TX_EGRESS	0x82c00180UL
#define TX_WAKEUP	0x82d00004UL
#define TX_RNR_CTRL	0x82d00000UL

#define FPM_BASE	0x1e000000UL
#define FPM_BUF_SIZE	2048
#define DATA_OFFSET	20
#define BB_ID_TX_LAN	32

/* A 60-byte ARP request: who-has 192.168.1.1 tell 192.168.1.2 */
static const u8 test_frame[60] = {
	/* dst: broadcast */
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
	/* src: 02:00:00:00:00:01 */
	0x02, 0x00, 0x00, 0x00, 0x00, 0x01,
	/* ethertype: ARP */
	0x08, 0x06,
	/* ARP: htype 1, ptype 0x0800, hlen 6, plen 4, op 1 (request) */
	0x00, 0x01, 0x08, 0x00, 0x06, 0x04, 0x00, 0x01,
	/* sha: 02:00:00:00:00:01 */
	0x02, 0x00, 0x00, 0x00, 0x00, 0x01,
	/* spa: 192.168.1.2 */
	0xc0, 0xa8, 0x01, 0x02,
	/* tha: 00:00:00:00:00:00 */
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	/* tpa: 192.168.1.1 */
	0xc0, 0xa8, 0x01, 0x01,
	/* pad to 60 */
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

static uintptr_t bn_to_buf(u32 bn)
{
	return FPM_BASE + (bn & 0x7ff) * FPM_BUF_SIZE;
}

static void dump_desc(const char *tag)
{
	u32 i;

	printf("  %s ring:", tag);
	for (i = 0; i < 16; i++)
		printf(" %08x", readl((void *)(TX_RING + i * 4)));
	printf("\n");
}

static void dump_state(const char *tag)
{
	printf("  %s fifo=%08x/%08x egress=%02x/%02x/%02x/%02x wakeup=%08x\n",
	       tag,
	       readl((void *)TX_PD_FIFO),
	       readl((void *)(TX_PD_FIFO + 4)),
	       readb((void *)(TX_EGRESS + 0)),
	       readb((void *)(TX_EGRESS + 1)),
	       readb((void *)(TX_EGRESS + 2)),
	       readb((void *)(TX_EGRESS + 3)),
	       readl((void *)TX_WAKEUP));
}

/*
 * Write the descriptor for one slot and, when frame != NULL, put a real ARP
 * frame into the BN buffer first (with a dcache flush so the Runner sees it).
 */
static int prep_slot(u32 slot, u32 bn, u32 len, int write_frame)
{
	uintptr_t d = TX_RING + slot * 16;
	uintptr_t buf;

	if (write_frame) {
		buf = bn_to_buf(bn);
		memcpy((void *)(buf + DATA_OFFSET), test_frame, sizeof(test_frame));
		flush_dcache_range(buf + DATA_OFFSET,
				   buf + DATA_OFFSET + sizeof(test_frame));
	}

	writel(0, (void *)(d + 0));
	writel((len << 22) | (bn & 0x3ffff), (void *)(d + 4));
	writel(0x00100014, (void *)(d + 8));
	writel(BB_ID_TX_LAN, (void *)(d + 12));
	mb();

	return 0;
}

static int do_txdesc(struct cmd_tbl *cmdtp, int flag, int argc,
		     char *const argv[])
{
	u32 slot = 0, bn = 0x8041, len = 60;
	int rc;

	if (argc >= 2)
		slot = simple_strtoul(argv[1], NULL, 10);
	if (argc >= 3)
		bn = simple_strtoul(argv[2], NULL, 16);
	if (argc >= 4)
		len = simple_strtoul(argv[3], NULL, 10);

	dump_state("before");
	rc = prep_slot(slot, bn, len, 1);
	printf("txdesc: slot=%u bn=%05x len=%u buf=%08lx frame@%08lx\n",
	       slot, bn, len, (unsigned long)bn_to_buf(bn),
	       (unsigned long)(bn_to_buf(bn) + DATA_OFFSET));
	dump_desc("after ");
	dump_state("after ");

	return rc ? CMD_RET_FAILURE : CMD_RET_SUCCESS;
}

static int do_txread(struct cmd_tbl *cmdtp, int flag, int argc,
		     char *const argv[])
{
	u32 bn = 0x8041;
	uintptr_t buf;
	int i;

	if (argc >= 2)
		bn = simple_strtoul(argv[1], NULL, 16);

	buf = bn_to_buf(bn);
	printf("txread: bn=%05x buf=%08lx frame@%08lx\n",
	       bn, (unsigned long)buf, (unsigned long)(buf + DATA_OFFSET));
	printf("  bytes:");
	for (i = 0; i < 32; i++) {
		if (i % 16 == 0)
			printf("\n   +%02x:", i);
		printf(" %02x", readb((void *)(buf + DATA_OFFSET + i)));
	}
	printf("\n");

	return CMD_RET_SUCCESS;
}

/*
 * Sweep wakeup thread id 0..15 and report any observable change.
 */
static int do_txwake(struct cmd_tbl *cmdtp, int flag, int argc,
		     char *const argv[])
{
	u32 tid;
	int i;

	printf("txwake: RNR ctrl=%08x wakeup=%08x\n",
	       readl((void *)TX_RNR_CTRL), readl((void *)TX_WAKEUP));

	for (tid = 0; tid < 16; tid++) {
		u8 eg_before = readb((void *)TX_EGRESS);
		u32 fifo_before = readl((void *)TX_PD_FIFO);
		u32 d0_before = readl((void *)(TX_RING + 4));

		writel(1U << tid, (void *)TX_WAKEUP);
		mb();
		udelay(3000);

		printf("  tid%2u: wakeup=%08x egress %02x->%02x fifo %08x->%08x d0+4 %08x->%08x\n",
		       tid, readl((void *)TX_WAKEUP),
		       eg_before, readb((void *)TX_EGRESS),
		       fifo_before, readl((void *)TX_PD_FIFO),
		       d0_before, readl((void *)(TX_RING + 4)));

		(void)i;
	}

	return CMD_RET_SUCCESS;
}

/*
 * The real enumeration: for each (slot, fifo-value, wakeup-id) candidate,
 * rewrite the descriptor + frame, poke, and report whether ANYTHING moved.
 */
static int do_txenum(struct cmd_tbl *cmdtp, int flag, int argc,
		     char *const argv[])
{
	static const u32 fifo_vals[] = {
		0x01000000, 0x01000008, 0x01000010, 0x01000018,
		0x01000020, 0x01000028, 0x01000030,
		0x00000010, 0x81000010, 0x80000000,
	};
	static const u32 wake_ids[] = { 0, 1, 2, 3 };
	u32 slots[] = { 0, 1, 3 };
	u32 bn_base = 0x8041;
	int s, f, w;
	int tried = 0, hit = 0;

	printf("txenum: %d slots x %d fifo x %d wake = %d combos\n",
	       (int)ARRAY_SIZE(slots), (int)ARRAY_SIZE(fifo_vals),
	       (int)ARRAY_SIZE(wake_ids),
	       (int)(ARRAY_SIZE(slots) * ARRAY_SIZE(fifo_vals) *
		     ARRAY_SIZE(wake_ids)));

	for (s = 0; s < (int)ARRAY_SIZE(slots); s++) {
		/* Each slot uses the BN that CFE had there originally. */
		u32 bn = bn_base + slots[s] * 0x1002;

		for (f = 0; f < (int)ARRAY_SIZE(fifo_vals); f++) {
			for (w = 0; w < (int)ARRAY_SIZE(wake_ids); w++) {
				u8 eg0 = readb((void *)TX_EGRESS);
				u32 d4_0 = readl((void *)(TX_RING + 4));

				prep_slot(slots[s], bn, 60, 1);
				writel(fifo_vals[f], (void *)TX_PD_FIFO);
				mb();
				writel(1U << wake_ids[w], (void *)TX_WAKEUP);
				mb();
				udelay(4000);

				{
					u8 eg1 = readb((void *)TX_EGRESS);
					u32 fifo1 = readl((void *)TX_PD_FIFO);
					u32 d4_1 = readl((void *)(TX_RING + 4));
					int moved = (eg1 != eg0) ||
						    (fifo1 != fifo_vals[f]) ||
						    (d4_1 != d4_0);

					tried++;
					if (moved) {
						hit++;
						printf("HIT slot=%u bn=%05x fifo=%08x wake=%u :"
						       " egress %02x->%02x fifo->%08x d0+4 %08x->%08x\n",
						       slots[s], bn, fifo_vals[f],
						       wake_ids[w], eg0, eg1,
						       fifo1, d4_0, d4_1);
					}
				}
			}
		}
		printf("  slot %u done (tried=%d hit=%d)\n", slots[s], tried, hit);
	}

	printf("txenum: tried=%d hits=%d\n", tried, hit);
	return hit ? CMD_RET_SUCCESS : CMD_RET_FAILURE;
}

U_BOOT_CMD(txdesc, 4, 1, do_txdesc,
	   "write one TX descriptor (+ real ARP frame) without poking the FIFO",
	   "[slot] [bn-hex] [len]");

U_BOOT_CMD(txread, 2, 1, do_txread,
	   "dump the frame bytes currently in a BN buffer",
	   "[bn-hex]");

U_BOOT_CMD(txwake, 1, 1, do_txwake,
	   "sweep RNR_CFG_CPU_WAKEUP thread ids 0..15 and report changes", "");

U_BOOT_CMD(txenum, 1, 1, do_txenum,
	   "enumerate slot x PD-FIFO value x wakeup-id, report any change",
	   "\n    - rewrites a real ARP frame and flushes dcache each round");
