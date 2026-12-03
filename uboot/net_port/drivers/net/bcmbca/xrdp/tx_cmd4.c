// SPDX-License-Identifier: GPL-2.0+
/*
 * txsend4 — reproduce CFE's own TX path, verified by real capture on the PC.
 *
 * Everything here comes from a before/after dump of the live CFE:
 *
 *   0x82c40000  frame buffer.  CFE builds each outgoing frame here; after a
 *               TFTP load it still held a 42-byte ARP Reply followed by a
 *               75-byte TFTP request, byte-for-byte.
 *   0x82c40780  descriptor ring, 16 bytes per entry, LITTLE-ENDIAN.
 *                  +0  = 0
 *                  +4  = (len << 22) | 0x8041
 *                  +8  = 0x00100014
 *                  +12 = 0x20        (BB_ID_TX_LAN)
 *               The length field really is live: it read 0x2a for the 42-byte
 *               ARP reply and 0x4b for the 75-byte TFTP request.
 *   0x82c00800  handshake word, toggles 0x01000010 <-> 0x01000030 per frame.
 *   0x82d00004  RNR_CFG_CPU_WAKEUP — stays 0 across CFE's own sends, so it is
 *               NOT needed for the CPU-TX path.
 *   0x82c00180  always 0 even while CFE sends thousands of frames: it is not
 *               the egress counter and must not be used as a pass/fail signal.
 *
 * The only trustworthy verdict is whether the frame arrives.  Send an ARP
 * request for the PC and watch the PC's ARP cache / a raw capture.
 */

#include <common.h>
#include <command.h>
#include <asm/io.h>
#include <cpu_func.h>
#include <linux/delay.h>
#include <linux/errno.h>

#include "bcmbca_xrdp_pmc_api.h"

#define TX_FRAME_BUF	0x82c40000UL
#define TX_RING		0x82c40780UL
#define TX_HANDSHAKE	0x82c00800UL
#define TX_WAKEUP	0x82d00004UL

#define BB_ID_TX_LAN	32
#define BN_CONST	0x8041
#define DESC_W2		0x00100014

/* Our own source MAC must match what CFE uses, or the reply goes elsewhere. */
#define OUR_MAC_B0	0xc4
#define OUR_MAC_B1	0xa1
#define OUR_MAC_B2	0x51
#define OUR_MAC_B3	0x0f
#define OUR_MAC_B4	0x16
#define OUR_MAC_B5	0xd2

/* PC address to probe. */
#define PC_IP_B0	192
#define PC_IP_B1	168
#define PC_IP_B2	1
#define PC_IP_B3	100

static u32 handshake_state;

static void wb(uintptr_t a, u8 v)
{
	writeb(v, (void *)a);
}

static void wl(uintptr_t a, u32 v)
{
	writel(v, (void *)a);
}

/*
 * Build a 60-byte ARP request "who has PC_IP? tell OUR_IP" straight into the
 * CFE frame buffer with byte stores (no memset on this Device-mapped SRAM).
 * Returns the frame length.
 */
static u32 build_arp_request(u32 our_ip_last_octet)
{
	uintptr_t f = TX_FRAME_BUF;
	u32 i;
	static const u8 frame[60] = {
		/* dst: broadcast */
		0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
		/* src: OUR_MAC */
		OUR_MAC_B0, OUR_MAC_B1, OUR_MAC_B2, OUR_MAC_B3, OUR_MAC_B4,
		OUR_MAC_B5,
		/* ethertype: ARP */
		0x08, 0x06,
		/* htype 1, ptype 0x0800, hlen 6, plen 4, op 1 = request */
		0x00, 0x01, 0x08, 0x00, 0x06, 0x04, 0x00, 0x01,
		/* sha */
		OUR_MAC_B0, OUR_MAC_B1, OUR_MAC_B2, OUR_MAC_B3, OUR_MAC_B4,
		OUR_MAC_B5,
		/* spa: OUR_IP */
		192, 168, 1, 0,			/* last octet patched below */
		/* tha: zero */
		0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
		/* tpa: PC_IP */
		PC_IP_B0, PC_IP_B1, PC_IP_B2, PC_IP_B3,
		/* pad to 60 */
		0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
		0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	};

	for (i = 0; i < sizeof(frame); i++)
		wb(f + i, frame[i]);

	/* spa last octet */
	wb(f + 31, (u8)our_ip_last_octet);

	flush_dcache_range(TX_FRAME_BUF, TX_FRAME_BUF + 64);

	return sizeof(frame);
}

/* Program descriptor slot 0 the way CFE does. */
static void program_desc(u32 len, u32 bn)
{
	uintptr_t d = TX_RING;

	wl(d + 0, 0);
	wl(d + 4, (len << 22) | (bn & 0x3ffff));
	wl(d + 8, DESC_W2);
	wl(d + 12, BB_ID_TX_LAN);
	mb();
}

/*
 * Toggle the handshake word the way CFE does, and optionally poke wakeup.
 * CFE leaves wakeup at 0, so it defaults off here too.
 */
static void commit(int flip, int poke_wakeup, u32 wake_val)
{
	if (flip) {
		handshake_state = (handshake_state == 0x01000010) ?
				  0x01000030 : 0x01000010;
		wl(TX_HANDSHAKE, handshake_state);
		mb();
	}
	if (poke_wakeup) {
		wl(TX_WAKEUP, wake_val);
		mb();
	}
}

static void report(void)
{
	u32 i;

	printf("  ring:");
	for (i = 0; i < 8; i++)
		printf(" %08x", readl((void *)(TX_RING + i * 4)));
	printf("\n");

	printf("  handshake=%08x wakeup=%08x\n",
	       readl((void *)TX_HANDSHAKE), readl((void *)TX_WAKEUP));

	printf("  frame:");
	for (i = 0; i < 32; i++) {
		if (i % 16 == 0)
			printf("\n    +%02x:", i);
		printf(" %02x", readb((void *)(TX_FRAME_BUF + i)));
	}
	printf("\n");
}

static int do_txsend4(struct cmd_tbl *cmdtp, int flag, int argc,
		      char *const argv[])
{
	u32 our_ip = 2;
	int poke_wakeup = 0;
	u32 wake_val = 1;
	u32 len;

	if (argc >= 2)
		our_ip = simple_strtoul(argv[1], NULL, 10);
	if (argc >= 3)
		poke_wakeup = simple_strtoul(argv[2], NULL, 10);
	if (argc >= 4)
		wake_val = simple_strtoul(argv[3], NULL, 16);

	handshake_state = readl((void *)TX_HANDSHAKE);

	printf("txsend4: our_ip=192.168.1.%u pc=192.168.1.%u poke_wakeup=%d\n",
	       our_ip, PC_IP_B3, poke_wakeup);
	printf("txsend4: handshake before=%08x\n", handshake_state);

	len = build_arp_request(our_ip);
	printf("txsend4: built %u-byte ARP request at %08lx\n",
	       len, (unsigned long)TX_FRAME_BUF);

	program_desc(len, BN_CONST);
	printf("txsend4: descriptor programmed\n");

	/* Send it several times, flipping the handshake each round. */
	{
		int i;

		for (i = 0; i < 6; i++) {
			commit(1, poke_wakeup, wake_val);
			udelay(20000);
			printf("  round %d: handshake=%08x d0+4=%08x\n", i,
			       readl((void *)TX_HANDSHAKE),
			       readl((void *)(TX_RING + 4)));
		}
	}

	printf("txsend4: final state\n");
	report();
	printf("txsend4: verdict must come from the PC side (ARP cache / capture)\n");

	return CMD_RET_SUCCESS;
}

/* Dump the area right after the descriptor ring, looking for a BD table. */
static int do_txbdt(struct cmd_tbl *cmdtp, int flag, int argc,
		    char *const argv[])
{
	uintptr_t base = 0x82c40800UL;
	u32 words = 64;
	u32 i;

	if (argc >= 2)
		base = simple_strtoul(argv[1], NULL, 16);
	if (argc >= 3)
		words = simple_strtoul(argv[2], NULL, 16);

	printf("txbdt: dump %08lx..%08lx (BE view)\n",
	       (unsigned long)base, (unsigned long)(base + words * 4));
	for (i = 0; i < words; i++) {
		u32 v = __builtin_bswap32(readl((void *)(base + i * 4)));

		if (i % 6 == 0)
			printf("  %08lx:", (unsigned long)(base + i * 4));
		printf(" %08x", v);
		if (i % 6 == 5)
			printf("\n");
	}
	if (words % 6)
		printf("\n");

	return CMD_RET_SUCCESS;
}

U_BOOT_CMD(txsend4, 4, 1, do_txsend4,
	   "reproduce CFE's TX: frame at 0x82c40000, desc at 0x82c40780",
	   "[our-ip-last-octet] [poke-wakeup] [wake-val-hex]");

U_BOOT_CMD(txbdt, 3, 1, do_txbdt,
	   "dump the buffer after the descriptor ring (BD table hunt)",
	   "[addr-hex] [words-hex]");
