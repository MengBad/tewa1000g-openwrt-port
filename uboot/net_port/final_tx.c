// SPDX-License-Identifier: GPL-2.0+
/*
 * BCM6856 U-Boot CPU-TX via CFE's live feed ring.
 *
 * Measured on the live board (CFE after a successful loadb):
 *
 *   CPU-TX ring table  : DRAM 0x01175b80, 512 entries x 8 bytes
 *                        entry = { phys ptr to a 0x840-byte block,
 *                                  0x00000100 }
 *                        blocks step 0x840 bytes, first = 0x01176bc0
 *   CPU-RX ring table  : DRAM 0x0127e4c0, 1024 entries x 16 bytes
 *   Ring magic         : 0xfaafa123 (seen in the RX ring metadata)
 *
 * The Runner firmware (already loaded and running by CFE) polls the feed
 * ring, takes the descriptor, copies the packet through SBPM into BBH_TX
 * and hands it to UNIMAC.  So from U-Boot the TX path is: fill one of the
 * pre-allocated blocks with the packet, then publish its pointer in the
 * ring entry that the Runner has not read yet.
 *
 * The ring write index is tracked by CFE's ring descriptor structure; since
 * CFE is not running any more while U-Boot owns the CPU, the ring read index
 * on the Runner side only advances when a new valid entry appears.  Reusing
 * entry 0 repeatedly is safe because the Runner drains it every time.
 */

#include <common.h>
#include <asm/io.h>
#include <linux/delay.h>
#include <linux/errno.h>

#include "bcmbca_xrdp_api.h"

/* live ring state left by CFE */
#define TX_RING_TABLE		0x01175b80UL
#define TX_BLOCK0		0x01176bc0UL
#define TX_BLOCK_STEP		0x840UL
#define TX_RING_ENTRIES		512UL

#define RX_RING_TABLE		0x0127e4c0UL
#define RX_RING_ENTRIES		1024UL

/* Runner side */
#define RNR_REGS_BASE		0x82d00000UL
#define RNR_CPU_WAKEUP		(RNR_REGS_BASE + 0x0004)
#define BBH_TX_EG_CNT		0x82c02a78UL

#define TX_MAX_ITERS		1000
#define TX_ITER_DELAY		50

static u32 eg_baseline;

int bcmbca_xrdp_tx_probe(void)
{
	u32 e0 = readl((void *)TX_RING_TABLE);
	u32 e1 = readl((void *)(TX_RING_TABLE + 4));
	u32 b0 = readl((void *)TX_BLOCK0);
	u32 b1 = readl((void *)(TX_BLOCK0 + 4));

	printf("XRDP: TX ring[0] = %08x %08x\n", e0, e1);
	printf("XRDP: block0 head = %08x %08x\n", b0, b1);
	printf("XRDP: egress counter = %08x\n", readl((void *)BBH_TX_EG_CNT));

	eg_baseline = readl((void *)BBH_TX_EG_CNT);
	return 0;
}

/*
 * Publish a packet into the feed ring.
 *
 * The block layout at 0x01176bc0 (captured after CFE sent an ARP request):
 *   +0x00 00c28001 7c100e00   <- RX descriptor / feed header
 *   +0x08 packet payload
 * The feed header is what the Runner consumes; it is byte-swapped
 * (MWRITE_32 big-endian stores) exactly like every other XRDP structure.
 */
static void tx_publish(const u8 *pkt, u32 len, u32 slot)
{
	volatile u32 *ent = (volatile u32 *)(TX_RING_TABLE + slot * 8);
	u8 *blk = (u8 *)(TX_BLOCK0 + slot * TX_BLOCK_STEP);
	u32 phys = TX_BLOCK0 + slot * TX_BLOCK_STEP;

	/* header word 0/1 as seen in CFE's live ring */
	writel(__builtin_bswap32(0x01c28000 | (len & 0x3FFF)),
	       (void *)(blk + 0));
	writel(__builtin_bswap32(0x000e1000 | ((len >> 14) & 0x3)),
	       (void *)(blk + 4));

	/* payload follows the 8-byte feed header */
	memcpy(blk + 8, pkt, len);
	if (len < 60) {
		memset(blk + 8 + len, 0, 60 - len);
		len = 60;
	}
	flush_dcache_range((unsigned long)blk,
			   (unsigned long)(blk + 8 + ((len + 63) & ~63)));

	/* publish: pointer first, then the tag with length */
	writel(phys, (void *)ent);
	writel(0x00000100 | ((len & 0x3FFF) << 16), (void *)(ent + 1));
	wmb();

	/* wake the Runner CPU-TX thread */
	writel(1, (void *)RNR_CPU_WAKEUP);
	mb();
}

int bcmbca_xrdp_send(void *buffer, uint16_t length, uint8_t tx_port)
{
	u32 len = length;
	int i;

	if (len > 1600)
		return -1;

	tx_publish(buffer, len, 0);

	for (i = 0; i < TX_MAX_ITERS; i++) {
		if (readl((void *)BBH_TX_EG_CNT) != eg_baseline) {
			eg_baseline = readl((void *)BBH_TX_EG_CNT);
			return 0;
		}
		udelay(TX_ITER_DELAY);
	}
	printf("XRDP: tx no-drain eg=%08x ring0=%08x %08x\n",
	       readl((void *)BBH_TX_EG_CNT),
	       readl((void *)TX_RING_TABLE),
	       readl((void *)(TX_RING_TABLE + 4)));
	return -1;
}

int bcmbca_xrdp_recv(uint8_t **buffer, uint16_t *length, uint8_t *rx_port)
{
	static int idx;
	volatile u32 *fifo = (volatile u32 *)RX_RING_TABLE;
	u32 w0, w1;
	u8 *pkt;

	fifo += idx * 4;
	w0 = readl((void *)(fifo + 0));
	w1 = readl((void *)(fifo + 2));

	if (w0 == 0x80000014 || w0 == 0)
		return -EAGAIN;

	/* consumed entry: reset to CFE's empty marker */
	writel(0x80000014, (void *)(fifo + 0));
	writel(0x80000000, (void *)(fifo + 1));
	idx = (idx + 2) % RX_RING_ENTRIES;

	pkt = (u8 *)(uintptr_t)w0;
	if ((uintptr_t)pkt < 0x00010000UL || (uintptr_t)pkt >= 0x20000000UL)
		return -EAGAIN;

	/* packet length is in the tag word, bits[29:16] */
	{
		u32 plen = (w1 >> 16) & 0x3FFF;
		if (!plen || plen > 1600)
			return -EAGAIN;
		invalidate_dcache_range((unsigned long)pkt,
					(unsigned long)(pkt + plen));
		memcpy(*buffer, pkt, plen);
		*length = plen;
		*rx_port = 0;
	}
	return 0;
}
