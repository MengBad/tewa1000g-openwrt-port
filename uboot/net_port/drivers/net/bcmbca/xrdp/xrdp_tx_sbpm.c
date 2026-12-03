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
 * with rdp_runner_core_addr[0] = RNR_MEM_ADDRS[0] = 0x82c00000, giving
 *   0x82c00050, 0x82c000dc, 0x82c00180, 0x82c00800.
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
 * those first and then writes BN0_FIRST, then re-sets TARGET_MEM_0.  The
 * same order is kept here.
 *
 * The BB destination entry must carry the BB id for the port, otherwise the
 * Runner drops the frame ("Dropped packets from Invalid port").  For BCM6856
 * only BB_ID_TX_LAN (32) exists and bb_id = 32 + (tx_port << 6).
 */

#include <common.h>
#include <asm/io.h>
#include <linux/delay.h>
#include <linux/errno.h>

#include "bcmbca_xrdp_pmc_api.h"

#define RDP_RUNNER_CORE0_ADDR	0x82c00000UL

#define RNR_TX_RING_TABLE	(RDP_RUNNER_CORE0_ADDR + 0x0050UL)
#define RNR_BB_DEST_TABLE	(RDP_RUNNER_CORE0_ADDR + 0x00dcUL)
#define RNR_EGRESS_COUNTER	(RDP_RUNNER_CORE0_ADDR + 0x0180UL)

#define RNR_CFG_CPU_WAKEUP	0x82d00004UL

#define BB_ID_TX_LAN		32U
#define CPU_TX_DESCRIPTOR_SIZE	32
#define RDD_CPU_TX_MAX_BUF_SIZE	2048
#define ETH_ZLEN		60
#define BBH_TX_FIFO_SIZE	8

/* Runner TX thread that services the CPU-TX queue. */
#define CPU_TX_THREAD_NUMBER	1

static u32 bbh_ingress_counter;

/*
 * Field helpers matching Broadcom's FIELD_MWRITE_* semantics: big-endian
 * word access, LSB-numbered bit positions.
 */
static void wr8(uintptr_t p, unsigned int bit, unsigned int width, u32 v)
{
	u8 cur = readb((void *)p);
	u32 mask = ((1U << width) - 1) << bit;

	writeb((cur & ~mask) | ((v << bit) & mask), (void *)p);
}

static void wr16(uintptr_t p, unsigned int bit, unsigned int width, u32 v)
{
	u16 cur = readw((void *)p);
	u32 mask = ((1U << width) - 1) << bit;

	writew((cur & ~mask) | ((v << bit) & mask), (void *)p);
}

static u16 rd16(uintptr_t p)
{
	return readw((void *)p);
}

static void wr32(uintptr_t p, unsigned int bit, unsigned int width, u32 v)
{
	u32 cur = readl((void *)p);
	u32 mask = ((1U << width) - 1) << bit;

	writel((cur & ~mask) | ((v << bit) & mask), (void *)p);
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
	u32 len;
	int i;

	for (i = 0; i < iters; i++) {
		len = rd16(RNR_TX_RING_TABLE + 6) & 0x3fff;
		if (len == 0) {
			u8 egress = readb((void *)(RNR_EGRESS_COUNTER + tx_port));

			if ((bbh_ingress_counter - egress) < BBH_TX_FIFO_SIZE)
				return 0;
		}
		udelay(1000);
	}

	return -EAGAIN;
}

int bcmbca_xrdp_tx_raw(const void *data, u32 length, u16 bn0, u16 bn1,
		       u8 bns_num, u32 tx_port)
{
	uintptr_t pd = RNR_TX_RING_TABLE;
	uintptr_t bb = RNR_BB_DEST_TABLE;
	int rc;

	if (length >= RDD_CPU_TX_MAX_BUF_SIZE) {
		printf("XRDP-TX: length %u too large\n", length);
		return -EINVAL;
	}

	rc = tx_wait_room(tx_port, 2);
	if (rc) {
		printf("XRDP-TX: bbh full (ingress=%u egress=%u)\n",
		       bbh_ingress_counter,
		       readb((void *)(RNR_EGRESS_COUNTER + tx_port)));
		return rc;
	}

	/* Clear the 32-byte descriptor, then fill it in vendor order. */
	memset((void *)pd, 0, CPU_TX_DESCRIPTOR_SIZE);

	wr8(pd, 7, 1, 0);		/* SOF = 0 */
	wr8(pd + 4, 7, 1, 1);		/* LAST = 1 */
	wr8(pd + 12, 7, 1, 0);		/* AGG_PD = 0 */
	wr8(pd + 12, 5, 1, 0);		/* ABS = 0 (BN addressing) */
	wr16(pd + 12, 2, 11, 0);	/* SOP = 0 */
	wr32(pd + 12, 0, 18, bn0);	/* BN0_FIRST */
	wr32(pd + 8, 0, 18, bn1);	/* BN1_FIRST */
	wr8(pd + 8, 6, 1, 1);		/* TARGET_MEM_1 = 1 */
	wr8(pd + 12, 6, 1, 1);		/* TARGET_MEM_0 = 1 */
	wr32(pd + 4, 14, 7, bns_num);	/* BN_NUM */

	/* BB destination: without this the Runner drops the frame. */
	writel(tx_bb_id(tx_port), (void *)bb);

	/* Length must be the last write; it hands the descriptor to the HW. */
	wr16(pd + 6, 0, 14, (length < ETH_ZLEN) ? ETH_ZLEN : length);

	mb();

	bbh_ingress_counter++;

	/* Wake the CPU-TX thread on Runner core0. */
	writel(CPU_TX_THREAD_NUMBER, (void *)RNR_CFG_CPU_WAKEUP);

	return 0;
}

/*
 * Frame-oriented wrapper using the fixed TX buffer.
 *
 * SBPM needs a buffer number, not a DDR pointer, so the buffer has to live in
 * the FPM pool.  Until the allocator hands one out, report the state instead
 * of silently dropping the frame.
 */
int bcmbca_xrdp_tx_frame(const void *data, u32 length, u32 tx_port)
{
	return -ENOSYS;
}
