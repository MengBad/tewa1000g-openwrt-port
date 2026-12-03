// SPDX-License-Identifier: GPL-2.0+
/*
 * BCM6856 XRDP CPU-TX path, SBPM variant.
 *
 * BCM6856 builds with -DXRDP_SBPM -DGEN45 (CONFIG_BCMBCA_XRDP_PON=y), so the
 * Runner offsets and descriptor layout are the GEN45 ones, not the DSL ones:
 *
 *   RDD_BBH_TX_RING_TABLE_PTR(core)           = core + 0x50
 *   RDD_BBH_TX_BB_DESTINATION_TABLE_PTR(core) = core + 0xdc
 *   RDD_DS_TM_BBH_TX_EGRESS_COUNTER_PTR(core) = core + 0x180
 *   RDD_SRAM_PD_FIFO_PTR(core)                = core + 0x800
 *
 * with rdp_runner_core_addr[0] = RNR_MEM_ADDRS[0] = 0x82c00000.
 *
 * BYTE ORDER — this is the part that bites:
 *   Runner SRAM/TCM is accessed BIG-ENDIAN.  access_macros.h defines
 *     MGET_16(a)      = swap2bytes(readw(a))
 *     MGET_32(a)      = swap4bytes(readl(a))
 *     MWRITE_16(a,r)  = writew(swap2bytes(r), a)
 *     MWRITE_32(a,r)  = *(u32*)(a) = swap4bytes(r)
 *   Only the plain WRITE_32()/writel() form is little-endian, and that is for
 *   ordinary registers such as RNR_CFG_CPU_WAKEUP.  Mixing the two silently
 *   swaps every multi-byte field.
 *
 * Descriptor (32 bytes, big-endian fields):
 *   p+0  bit7        SOF           = 0
 *   p+4  bit7        LAST          = 1
 *   p+4  [20:14]     BN_NUM        = bns_num
 *   p+6  [13:0]      PACKET_LENGTH = len      <- written last, triggers HW
 *   p+8  bit6        TARGET_MEM_1  = 1
 *   p+8  [17:0]      BN1_FIRST     = bn1
 *   p+12 bit7        AGG_PD        = 0
 *   p+12 bit6        TARGET_MEM_0  = 1
 *   p+12 bit5        ABS           = 0        (SBPM addresses via BN)
 *   p+12 [12:2]      SOP           = 0
 *   p+12 [17:0]      BN0_FIRST     = bn0
 *
 * BN0_FIRST overlaps ABS/TM0/AGG in the same word; the vendor writer sets
 * those first, writes BN0_FIRST, then re-sets TARGET_MEM_0.  Same order here.
 *
 * The BB destination entry must carry the BB id for the port, otherwise the
 * Runner drops the frame ("Dropped packets from Invalid port").  For BCM6856
 * only BB_ID_TX_LAN (32) exists and bb_id = 32 + (tx_port << 6).
 *
 * Runner SRAM is Device memory: never memset() it (AArch64 may emit DC ZVA),
 * zero the descriptor with plain 32-bit stores instead.
 */

#include <common.h>
#include <asm/io.h>
#include <linux/delay.h>
#include <linux/errno.h>
#include <linux/byteorder/generic.h>

#include "bcmbca_xrdp_pmc_api.h"

#define RDP_RUNNER_CORE0_ADDR	0x82c00000UL

#define RNR_TX_RING_TABLE	(RDP_RUNNER_CORE0_ADDR + 0x0050UL)
#define RNR_BB_DEST_TABLE	(RDP_RUNNER_CORE0_ADDR + 0x00dcUL)
#define RNR_EGRESS_COUNTER	(RDP_RUNNER_CORE0_ADDR + 0x0180UL)

/* Plain register, little-endian writel. */
#define RNR_CFG_CPU_WAKEUP	0x82d00004UL

#define BB_ID_TX_LAN		32U
#define CPU_TX_DESCRIPTOR_SIZE	32
#define RDD_CPU_TX_MAX_BUF_SIZE	2048
#define ETH_ZLEN		60
#define BBH_TX_FIFO_SIZE	8

/* Runner TX thread that services the CPU-TX queue. */
#define CPU_TX_THREAD_NUMBER	1

static u32 bbh_ingress_counter;

/* ---- Runner SRAM access: BIG-ENDIAN, mirrors access_macros.h ---- */

static u8 mget8(uintptr_t a)
{
	return readb((void *)a);
}

static u16 mget16(uintptr_t a)
{
	return be16_to_cpu(readw((void *)a));
}

static u32 mget32(uintptr_t a)
{
	return be32_to_cpu(readl((void *)a));
}

static void mwrite8(uintptr_t a, u8 v)
{
	writeb(v, (void *)a);
}

static void mwrite16(uintptr_t a, u16 v)
{
	writew(cpu_to_be16(v), (void *)a);
}

static void mwrite32(uintptr_t a, u32 v)
{
	writel(cpu_to_be32(v), (void *)a);
}

/* ---- bit-field helpers on top of the big-endian accessors ---- */

static void fmw8(uintptr_t a, unsigned int bit, unsigned int width, u32 v)
{
	u32 mask = ((1U << width) - 1) << bit;
	u32 cur = mget8(a);

	mwrite8(a, (u8)((cur & ~mask) | ((v << bit) & mask)));
}

static void fmw16(uintptr_t a, unsigned int bit, unsigned int width, u32 v)
{
	u32 mask = ((1U << width) - 1) << bit;
	u32 cur = mget16(a);

	mwrite16(a, (u16)((cur & ~mask) | ((v << bit) & mask)));
}

static void fmw32(uintptr_t a, unsigned int bit, unsigned int width, u32 v)
{
	u32 mask = ((1U << width) - 1) << bit;
	u32 cur = mget32(a);

	mwrite32(a, (cur & ~mask) | ((v << bit) & mask));
}

/* BB id for a CPU TX port. */
static u32 tx_bb_id(u32 tx_port)
{
	return BB_ID_TX_LAN + (tx_port << 6);
}

/*
 * Wait until the BBH accepts another descriptor.
 * Replacing the vendor's 2x1ms poll with a bounded wait keeps boot time sane
 * while still refusing to write into a full FIFO.
 */
static int tx_wait_room(u32 tx_port, int iters)
{
	int i;

	for (i = 0; i < iters; i++) {
		u32 len = mget16(RNR_TX_RING_TABLE + 6) & 0x3fff;

		if (len == 0) {
			u8 egress = mget8(RNR_EGRESS_COUNTER + tx_port);

			if ((bbh_ingress_counter - egress) < BBH_TX_FIFO_SIZE)
				return 0;
		}
		udelay(1000);
	}

	return -EAGAIN;
}

/* Zero the descriptor with plain stores; never memset() Device memory. */
static void tx_desc_clear(uintptr_t pd)
{
	int i;

	for (i = 0; i < CPU_TX_DESCRIPTOR_SIZE; i += 4)
		mwrite32(pd + i, 0);
}

int bcmbca_xrdp_tx_raw(const void *data, u32 length, u16 bn0, u16 bn1,
		       u8 bns_num, u32 tx_port)
{
	uintptr_t pd = RNR_TX_RING_TABLE;
	uintptr_t bb = RNR_BB_DEST_TABLE;
	int rc;

	(void)data;

	if (length >= RDD_CPU_TX_MAX_BUF_SIZE) {
		printf("XRDP-TX: length %u too large\n", length);
		return -EINVAL;
	}

	rc = tx_wait_room(tx_port, 2);
	if (rc) {
		printf("XRDP-TX: bbh full (ingress=%u egress=%u)\n",
		       bbh_ingress_counter,
		       mget8(RNR_EGRESS_COUNTER + tx_port));
		return rc;
	}

	tx_desc_clear(pd);

	fmw8(pd, 7, 1, 0);			/* SOF = 0 */
	fmw8(pd + 4, 7, 1, 1);			/* LAST = 1 */
	fmw8(pd + 12, 7, 1, 0);			/* AGG_PD = 0 */
	fmw8(pd + 12, 5, 1, 0);			/* ABS = 0 (BN addressing) */
	fmw16(pd + 12, 2, 11, 0);		/* SOP = 0 */
	fmw32(pd + 12, 0, 18, bn0);		/* BN0_FIRST */
	fmw32(pd + 8, 0, 18, bn1);		/* BN1_FIRST */
	fmw8(pd + 8, 6, 1, 1);			/* TARGET_MEM_1 = 1 */
	fmw8(pd + 12, 6, 1, 1);			/* TARGET_MEM_0 = 1 */
	fmw32(pd + 4, 14, 7, bns_num);		/* BN_NUM */

	/* BB destination: big-endian, and without it the Runner drops the frame. */
	mwrite32(bb, tx_bb_id(tx_port));

	/* Length must be the last write; it hands the descriptor to the HW. */
	fmw16(pd + 6, 0, 14, (length < ETH_ZLEN) ? ETH_ZLEN : length);

	mb();

	bbh_ingress_counter++;

	/* Wake the CPU-TX thread on Runner core0 (plain register, LE). */
	writel(CPU_TX_THREAD_NUMBER, (void *)RNR_CFG_CPU_WAKEUP);

	return 0;
}

/* Read back the descriptor fields the way the hardware sees them. */
void bcmbca_xrdp_tx_dump(u32 *pkt_len, u32 *last, u32 *bn_num, u32 *bn0,
			 u32 *bn1, u32 *bb_dest, u32 *wakeup, u8 *egress)
{
	uintptr_t pd = RNR_TX_RING_TABLE;
	int i;

	if (pkt_len)
		*pkt_len = mget16(pd + 6) & 0x3fff;
	if (last)
		*last = (mget8(pd + 4) >> 7) & 1;
	if (bn_num)
		*bn_num = (mget32(pd + 4) >> 14) & 0x7f;
	if (bn0)
		*bn0 = mget32(pd + 12) & 0x3ffff;
	if (bn1)
		*bn1 = mget32(pd + 8) & 0x3ffff;
	if (bb_dest)
		*bb_dest = mget32(RNR_BB_DEST_TABLE);
	if (wakeup)
		*wakeup = readl((void *)RNR_CFG_CPU_WAKEUP);
	if (egress) {
		for (i = 0; i < 8; i++)
			egress[i] = mget8(RNR_EGRESS_COUNTER + i);
	}
}

/* Big-endian dump of the ring table words, for txinfo. */
void bcmbca_xrdp_tx_dump_words(u32 *out, int words)
{
	int i;

	for (i = 0; i < words; i++)
		out[i] = mget32(RNR_TX_RING_TABLE + i * 4);
}

/*
 * Frame-oriented wrapper using the fixed TX buffer.
 *
 * SBPM needs a buffer number, not a DDR pointer, so the buffer has to live in
 * the FPM pool.  Until the caller supplies a valid BN this reports instead of
 * silently dropping the frame.
 */
int bcmbca_xrdp_tx_frame(const void *data, u32 length, u32 tx_port)
{
	return -ENOSYS;
}
