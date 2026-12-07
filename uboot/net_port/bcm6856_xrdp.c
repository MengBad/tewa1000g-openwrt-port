// SPDX-License-Identifier: GPL-2.0+
/*
 * Broadcom BCM6856 / BCM96856 (TEWA-1000G) XRDP CPU-TX Ethernet driver.
 *
 * The CFE bootloader leaves the Runner microcode running and has already
 * created the CPU-TX ring, the CPU-RX ring and the SBPM/PSRAM pools.  U-Boot
 * therefore never programs XRDP from scratch: it re-uses exactly what CFE
 * built, which is the only configuration proven to move frames.
 *
 * Windows used (all identity mapped, phys == virt):
 *
 *   core2 @ 0x82c40000   +0x000  2048-byte frame staging buffer
 *                        +0x780  8 x 16-byte PD ring (== 0x82c40780)
 *   core0 @ 0x82c00000   +0x800  handshake word (== 0x82c00800)
 *   GLOBAL @ 0x82d00000  +0x004  RNR_CFG_CPU_WAKEUP (optional poke only)
 *   UNIMAC @ 0x82da0000  +0x800  MIB block, GTPKT at 0x82da80a8
 *   RX pool 0x011aa000, RX ring 0x0127e4c0 (1024 x 16 bytes)
 *
 * The doorbell is the handshake word at 0x82c00800, toggled between
 * 0x01000010 and 0x01000030 for every frame.  0x82d00004 is *not* the CPU-TX
 * doorbell: it stays 0 across CFE's own transmissions and 0x82c00180 is not
 * an egress counter either -- neither may be used as a pass/fail signal.
 *
 * Two descriptor encodings are known for this ring and only a live run can
 * decide which one the loaded Runner build accepts, so the driver probes both
 * (tx_fmt=0), exactly like the Linux driver v0.7.0 does.
 */

#include <cpu_func.h>
#include <dm.h>
#include <dm/device_compat.h>
#include <env.h>
#include <malloc.h>
#include <miiphy.h>
#include <net.h>
#include <vsprintf.h>
#include <asm/io.h>
#include <linux/byteorder/generic.h>
#include <linux/delay.h>
#include <linux/errno.h>
#include <linux/sizes.h>
#include <linux/string.h>

/* ---- XRDP / Runner register map ------------------------------------- */

#define XRDP_CORE0_PHYS		0x82c00000UL
#define XRDP_CORE2_PHYS		0x82c40000UL
#define XRDP_GLOBAL_PHYS	0x82d00000UL
#define XRDP_UNIMAC_PHYS	0x82da0000UL
#define XRDP_MIB_PHYS		0x82da8000UL

#define XRDP_TX_FRAME_OFF	0x000	/* core2 + 0x000 */
#define XRDP_TX_PD_OFF		0x780	/* core2 + 0x780 == 0x82c40780 */
#define XRDP_PD_SLOTS		8
#define XRDP_PD_SZ		16

#define XRDP_HS_OFF		0x800	/* core0 + 0x800 == 0x82c00800 */
#define XRDP_HS_A		0x01000010U
#define XRDP_HS_B		0x01000030U

#define XRDP_GLOBAL_WAKEUP_OFF	0x004	/* 0x82d00004, poke only */
#define XRDP_CPU_TX_THREAD	1U

#define XRDP_MIB_GTPKT_OFF	0x0a8	/* 0x82da80a8 */

/* Little-endian (tx_cmd4) descriptor words. */
#define XRDP_PD4_W2		0x00100014U
#define XRDP_PD4_BB		0x00000020U
#define XRDP_PD4_BN		0x8041U
#define XRDP_PD4_LEN_MAX	0x3ffU

/* Big-endian (CFE staging) descriptor bit fields. */
#define XRDP_PDB_OWN		0x80U
#define XRDP_PDB_ABS		0x20U
#define XRDP_PDB_BB_SHIFT	6
#define XRDP_PDB_BB_BASE	0x30U
#define XRDP_PDB_LEN_MAX	0x3fffU
#define XRDP_PDB_ADDR_HI_MASK	0x003fffffU
#define XRDP_PDB_ADDR_LO_MASK	0xffffc000U

/* ---- CPU-RX ring left behind by CFE -------------------------------- */

#define XRDP_RX_RING_PHYS	0x0127e4c0UL
#define XRDP_RX_ENTRIES		1024
#define XRDP_RX_ENTRY_SZ	16
#define XRDP_RX_LEN_MAX		1600
#define XRDP_RX_POOL_PHYS	0x011aa000UL
#define XRDP_RX_POOL_SIZE	0x216000UL
#define XRDP_FPM_POOL_PHYS	0x0e000000UL
#define XRDP_FPM_POOL_SIZE	0x02000000UL
#define XRDP_FPM_BUF_SIZE	2048

/* ---- TX formats ---------------------------------------------------- */

#define XRDP_FMT_AUTOPROBE	0
#define XRDP_FMT_LE		1
#define XRDP_FMT_BE		2

#define XRDP_TX_LEN_MAX		1600
#define XRDP_TX_LEN_MIN		60
#define XRDP_TX_BUF_SZ		2048

struct bcm6856_xrdp_priv {
	u32 tx_fmt;
	bool tx_probe_done;
	bool tx_dumped;
	u32 tx_hs_state;
	u32 tx_slot_idx;
	u32 tx_ingress;

	/* RX rest fingerprint: the triple a slot shows when it is empty. */
	bool rx_have_rest;
	u32 rx_rest_w1, rx_rest_w2, rx_rest_w3;
	u32 rx_idx;
	u32 rx_dumped;
	uchar rx_pkt[XRDP_RX_LEN_MAX + 32] __aligned(ARCH_DMA_MINALIGN);
};

static void __iomem *xrdp_core0(void) { return (void __iomem *)XRDP_CORE0_PHYS; }
static void __iomem *xrdp_core2(void) { return (void __iomem *)XRDP_CORE2_PHYS; }
static void __iomem *xrdp_global(void) { return (void __iomem *)XRDP_GLOBAL_PHYS; }
static void __iomem *xrdp_mib(void) { return (void __iomem *)XRDP_MIB_PHYS; }

static u32 xrdp_gtpkt(void)
{
	return readl(xrdp_mib() + XRDP_MIB_GTPKT_OFF);
}

static u32 xrdp_hs_read(void)
{
	return readl(xrdp_core0() + XRDP_HS_OFF);
}

/* Flip the handshake word: this is the CPU-TX doorbell. */
static void xrdp_hs_flip(struct bcm6856_xrdp_priv *priv)
{
	u32 cur = xrdp_hs_read();
	u32 nv = (cur == XRDP_HS_A) ? XRDP_HS_B : XRDP_HS_A;

	writel(nv, xrdp_core0() + XRDP_HS_OFF);
	/* Keep DMA coherent: the Runner reads what we just wrote. */
	mb();
	priv->tx_hs_state = nv;
}

static void xrdp_dump_raw_slots(void)
{
	void __iomem *pd = xrdp_core2() + XRDP_TX_PD_OFF;
	int i;

	printf("XRDP RAW ring@82c40780 (readl, no byteswap): handshake@82c00800=%08x GTPKT=%08x\n",
	       xrdp_hs_read(), xrdp_gtpkt());
	for (i = 0; i < XRDP_PD_SLOTS; i++) {
		void __iomem *e = pd + i * XRDP_PD_SZ;

		printf("XRDP RAW slot%d: %08x %08x %08x %08x\n", i,
		       readl(e + 0), readl(e + 4), readl(e + 8), readl(e + 12));
	}
}

/* ---- TX ------------------------------------------------------------ */

/*
 * tx_cmd4 encoding: four little-endian words, the frame already sitting in
 * the CFE staging buffer at core2+0x000.
 */
static void xrdp_tx_publish_le(struct bcm6856_xrdp_priv *priv, const void *data,
			       u32 data_len, u32 len)
{
	void __iomem *pd = xrdp_core2() + XRDP_TX_PD_OFF +
			   (priv->tx_slot_idx & (XRDP_PD_SLOTS - 1)) * XRDP_PD_SZ;
	void __iomem *fb = xrdp_core2() + XRDP_TX_FRAME_OFF;
	u32 w1;

	if (len > XRDP_PD4_LEN_MAX)
		len = XRDP_PD4_LEN_MAX;

	/* The staging buffer is normal cacheable DRAM: clean it before the
	 * Runner reads it, otherwise it may fetch stale lines. */
	memcpy((void *)(uintptr_t)fb, data, data_len);
	if (len > data_len)
		memset((void *)(uintptr_t)fb + data_len, 0, len - data_len);
	flush_dcache_range((unsigned long)(uintptr_t)fb,
			   (unsigned long)(uintptr_t)fb + XRDP_TX_BUF_SZ);

	w1 = (len << 22) | (XRDP_PD4_BN & 0x3ffff);

	writel(0, pd + 0);
	writel(w1, pd + 4);
	writel(XRDP_PD4_W2, pd + 8);
	writel(XRDP_PD4_BB, pd + 12);
	mb();

	xrdp_hs_flip(priv);

	priv->tx_slot_idx = (priv->tx_slot_idx + 1) & (XRDP_PD_SLOTS - 1);
	priv->tx_ingress++;
}

/* Big-endian staging helpers: work on a local byte image, then one write. */
static void xrdp_put_be16(u8 *p, u16 v)
{
	p[0] = (u8)(v >> 8);
	p[1] = (u8)v;
}

static void xrdp_put_be32(u8 *p, u32 v)
{
	p[0] = (u8)(v >> 24);
	p[1] = (u8)(v >> 16);
	p[2] = (u8)(v >> 8);
	p[3] = (u8)v;
}

static u16 xrdp_get_be16(const u8 *p)
{
	return (u16)((p[0] << 8) | p[1]);
}

static u32 xrdp_get_be32(const u8 *p)
{
	return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
}

static void xrdp_rmw16(u8 *p, u16 mask, u16 val)
{
	xrdp_put_be16(p, (u16)((xrdp_get_be16(p) & mask) | val));
}

static void xrdp_rmw32(u8 *p, u32 mask, u32 val)
{
	xrdp_put_be32(p, (xrdp_get_be32(p) & mask) | val);
}

/*
 * CFE encoding, recovered instruction by instruction from the live
 * cpu_tx_send() at 0x01046bb4: sixteen byte slots, the frame in our own
 * DMA-safe buffer and its physical address split across two fields.  The
 * OWN bit is the last byte written.
 */
static void xrdp_tx_publish_be(struct bcm6856_xrdp_priv *priv, const void *data,
			       u32 data_len, u32 len)
{
	void __iomem *pd = xrdp_core2() + XRDP_TX_PD_OFF +
			   (priv->tx_slot_idx & (XRDP_PD_SLOTS - 1)) * XRDP_PD_SZ;
	static u8 frame[XRDP_TX_BUF_SZ] __aligned(ARCH_DMA_MINALIGN);
	u32 phys = (u32)(uintptr_t)frame;
	u8 b[XRDP_PD_SZ];
	int i;

	if (len > XRDP_PDB_LEN_MAX)
		len = XRDP_PDB_LEN_MAX;

	memcpy(frame, data, data_len);
	if (len > data_len)
		memset(frame + data_len, 0, len - data_len);
	flush_dcache_range((unsigned long)(uintptr_t)frame,
			   (unsigned long)(uintptr_t)frame + XRDP_TX_BUF_SZ);

	memset(b, 0, sizeof(b));
	b[12] |= XRDP_PDB_ABS;
	xrdp_rmw16(b + 6, (u16)0xc000, len & XRDP_PDB_LEN_MAX);
	xrdp_rmw16(b + 0, ~(u16)0x7fc0, (u16)((XRDP_PDB_BB_BASE + 0) << XRDP_PDB_BB_SHIFT));
	b[8] |= 0x10;
	b[8] |= 0x04;
	xrdp_rmw32(b + 4, ~XRDP_PDB_ADDR_LO_MASK, phys << 14);
	xrdp_rmw32(b + 0, ~XRDP_PDB_ADDR_HI_MASK, (phys >> 18) & XRDP_PDB_ADDR_HI_MASK);
	b[10] &= ~0x20;
	b[10] |= 0x10;
	b[0] &= ~XRDP_PDB_OWN;

	/* Everything but the OWN bit first, then OWN on its own. */
	for (i = 1; i < XRDP_PD_SZ; i++)
		writeb(b[i], pd + i);
	mb();
	writeb(b[0] | XRDP_PDB_OWN, pd);
	mb();

	xrdp_hs_flip(priv);

	priv->tx_slot_idx = (priv->tx_slot_idx + 1) & (XRDP_PD_SLOTS - 1);
	priv->tx_ingress++;
}

static void xrdp_tx_send_one(struct bcm6856_xrdp_priv *priv, const void *data,
			     u32 data_len, u32 len)
{
	if (priv->tx_fmt == XRDP_FMT_BE)
		xrdp_tx_publish_be(priv, data, data_len, len);
	else
		xrdp_tx_publish_le(priv, data, data_len, len);
}

/*
 * Send one frame with each encoding and keep the one that actually moved
 * UNIMAC GTPKT.  A frame that never reached the wire still bumps nothing,
 * so the counter is an honest oracle.
 */
static void xrdp_probe_format(struct bcm6856_xrdp_priv *priv, const void *data,
			      u32 data_len, u32 len)
{
	u32 g0, g1, g2;
	int forced = env_get_ulong("txfmt", 10, XRDP_FMT_AUTOPROBE);

	if (forced == XRDP_FMT_LE || forced == XRDP_FMT_BE) {
		priv->tx_fmt = (u32)forced;
		priv->tx_probe_done = true;
		printf("XRDP tx_fmt forced to %u by env txfmt\n", priv->tx_fmt);
		return;
	}

	g0 = xrdp_gtpkt();

	priv->tx_fmt = XRDP_FMT_LE;
	xrdp_tx_publish_le(priv, data, data_len, len);
	udelay(300);
	g1 = xrdp_gtpkt();
	printf("XRDP PROBE A (tx_cmd4 LE, (len<<22)|0x8041): GTPKT %08x -> %08x delta=%d\n",
	       g0, g1, (int)(g1 - g0));
	if (g1 != g0) {
		priv->tx_fmt = XRDP_FMT_LE;
		priv->tx_probe_done = true;
		printf("XRDP PROBE: LOCKED format A (tx_cmd4 little-endian)\n");
		goto out;
	}

	priv->tx_fmt = XRDP_FMT_BE;
	xrdp_tx_publish_be(priv, data, data_len, len);
	udelay(300);
	g2 = xrdp_gtpkt();
	printf("XRDP PROBE B (CFE BE staging + frame physaddr): GTPKT %08x -> %08x delta=%d\n",
	       g1, g2, (int)(g2 - g1));
	if (g2 != g1) {
		priv->tx_fmt = XRDP_FMT_BE;
		priv->tx_probe_done = true;
		printf("XRDP PROBE: LOCKED format B (CFE big-endian)\n");
		goto out;
	}

	priv->tx_fmt = XRDP_FMT_LE;
	priv->tx_probe_done = true;
	printf("XRDP PROBE: neither format moved GTPKT (stuck at %08x); the descriptor, the doorbell or the CPU-TX thread polling this ring is still wrong\n",
	       g2);

out:
	printf("XRDP PROBE result: tx_fmt=%u handshake=%08x\n",
	       priv->tx_fmt, xrdp_hs_read());
	xrdp_dump_raw_slots();
}

/* ---- RX ------------------------------------------------------------ */

static u32 xrdp_rx_entry_off(u32 i)
{
	return XRDP_RX_RING_PHYS + i * XRDP_RX_ENTRY_SZ;
}

/* Record what an empty slot looks like, so live slots can be told apart. */
static void xrdp_rx_fingerprint(struct bcm6856_xrdp_priv *priv)
{
	u32 matches = 0;
	u32 i;

	priv->rx_rest_w1 = readl((void __iomem *)(uintptr_t)xrdp_rx_entry_off(0) + 4);
	priv->rx_rest_w2 = readl((void __iomem *)(uintptr_t)xrdp_rx_entry_off(0) + 8);
	priv->rx_rest_w3 = readl((void __iomem *)(uintptr_t)xrdp_rx_entry_off(0) + 12);

	for (i = 0; i < XRDP_RX_ENTRIES; i++) {
		void __iomem *e = (void __iomem *)(uintptr_t)xrdp_rx_entry_off(i);

		if (readl(e + 4) == priv->rx_rest_w1 &&
		    readl(e + 8) == priv->rx_rest_w2 &&
		    readl(e + 12) == priv->rx_rest_w3)
			matches++;
	}

	priv->rx_have_rest = (matches * 2 > XRDP_RX_ENTRIES);
	priv->rx_idx = 0;

	printf("XRDP RX ring@0127e4c0: %u/%u empty, fingerprint=%s (%08x %08x %08x)\n",
	       matches, XRDP_RX_ENTRIES, priv->rx_have_rest ? "yes" : "no",
	       priv->rx_rest_w1, priv->rx_rest_w2, priv->rx_rest_w3);
}

/*
 * Turn a descriptor word 0 into a CPU pointer.  CFE sources frames either
 * from its own RX pool or from the Runner FPM pool, and the FPM variant
 * carries tag bits in the high nibble, so try the plain address first and
 * the masked FPM offset second.
 */
static const u8 *xrdp_rx_resolve(u32 paddr, u32 need)
{
	u32 mask;

	if (paddr >= XRDP_RX_POOL_PHYS &&
	    paddr + need <= XRDP_RX_POOL_PHYS + XRDP_RX_POOL_SIZE)
		return (const u8 *)(uintptr_t)paddr;

	/* FPM pool: 0x0e000000 .. 0x10000000, 2 KiB buffers. */
	for (mask = 0x0fffffffu; ; mask >>= 4) {
		u32 c = paddr & mask;

		if (c >= XRDP_FPM_POOL_PHYS &&
		    c + need <= XRDP_FPM_POOL_PHYS + XRDP_FPM_POOL_SIZE)
			return (const u8 *)(uintptr_t)c;
		if (!mask)
			break;
	}

	return NULL;
}

/* ---- DM eth ops ---------------------------------------------------- */

static int bcm6856_xrdp_start(struct udevice *dev)
{
	struct bcm6856_xrdp_priv *priv = dev_get_priv(dev);

	priv->tx_slot_idx = 0;
	priv->tx_ingress = 0;
	priv->tx_probe_done = false;

	printf("XRDP: reusing the CFE CPU-TX ring (no re-init, no Flash access)\n");
	xrdp_dump_raw_slots();
	printf("XRDP MIB GTPKT=%08x handshake=%08x wakeup@82d00004=%08x\n",
	       xrdp_gtpkt(), xrdp_hs_read(),
	       readl(xrdp_global() + XRDP_GLOBAL_WAKEUP_OFF));
	xrdp_rx_fingerprint(priv);

	return 0;
}

static void bcm6856_xrdp_stop(struct udevice *dev)
{
	(void)dev;
}

static int bcm6856_xrdp_send(struct udevice *dev, void *packet, int length)
{
	struct bcm6856_xrdp_priv *priv = dev_get_priv(dev);
	u32 len;

	if (length <= 0 || length > XRDP_TX_LEN_MAX) {
		printf("XRDP: refusing to send %d bytes (limit %u)\n",
		       length, (u32)XRDP_TX_LEN_MAX);
		return -EINVAL;
	}

	len = (u32)length < XRDP_TX_LEN_MIN ? XRDP_TX_LEN_MIN : (u32)length;

	if (!priv->tx_probe_done) {
		xrdp_probe_format(priv, packet, (u32)length, len);
		return 0;
	}

	xrdp_tx_send_one(priv, packet, (u32)length, len);

	if (!priv->tx_dumped) {
		priv->tx_dumped = true;
		udelay(100);
		printf("XRDP TX: len=%u slot=%u fmt=%u handshake=%08x GTPKT=%08x\n",
		       len, (priv->tx_slot_idx + XRDP_PD_SLOTS - 1) & (XRDP_PD_SLOTS - 1),
		       priv->tx_fmt, xrdp_hs_read(), xrdp_gtpkt());
		xrdp_dump_raw_slots();
	}

	return 0;
}

static int bcm6856_xrdp_recv(struct udevice *dev, int flags, uchar **packetp)
{
	struct bcm6856_xrdp_priv *priv = dev_get_priv(dev);
	u32 scanned;

	(void)flags;

	for (scanned = 0; scanned < XRDP_RX_ENTRIES; scanned++) {
		u32 i = priv->rx_idx;
		void __iomem *e = (void __iomem *)(uintptr_t)xrdp_rx_entry_off(i);
		u32 r1, r2, r3, w1, w2, paddr, plen, off;
		const u8 *src;

		priv->rx_idx = (priv->rx_idx + 1) & (XRDP_RX_ENTRIES - 1);

		r1 = readl(e + 4);
		r2 = readl(e + 8);
		r3 = readl(e + 12);

		if (priv->rx_have_rest && r1 == priv->rx_rest_w1 &&
		    r2 == priv->rx_rest_w2 && r3 == priv->rx_rest_w3)
			continue;

		w1 = be32_to_cpu(r1);
		w2 = be32_to_cpu(r2);
		plen = (w1 >> 2) & 0x3fff;
		off = (w2 >> 6) & 0x7f;

		if (!(w2 & 0x80000000U))
			continue;
		if (!plen || plen > XRDP_RX_LEN_MAX)
			continue;

		paddr = be32_to_cpu(readl(e + 0));
		src = xrdp_rx_resolve(paddr, off + plen);
		if (!src)
			continue;

		invalidate_dcache_range((unsigned long)(uintptr_t)(src + off),
					(unsigned long)(uintptr_t)(src + off) + plen);
		memcpy(priv->rx_pkt, src + off, plen);

		if (!priv->rx_dumped) {
			priv->rx_dumped = 1;
			printf("XRDP RX: len=%u off=%u phys=%08x dst=%pM src=%pM type=%04x\n",
			       plen, off, paddr, priv->rx_pkt, priv->rx_pkt + 6,
			       plen >= 14 ?
			       ((u16)priv->rx_pkt[12] << 8) | priv->rx_pkt[13] : 0);
		}

		/* Hand the same buffer back to the Runner (rest_desc). */
		if (priv->rx_have_rest) {
			writel(priv->rx_rest_w1, e + 4);
			writel(priv->rx_rest_w2, e + 8);
			writel(priv->rx_rest_w3, e + 12);
		}

		*packetp = priv->rx_pkt;
		return (int)plen;
	}

	return -EAGAIN;
}

static int bcm6856_xrdp_write_hwaddr(struct udevice *dev)
{
	(void)dev;
	return -ENOSYS;
}

static const struct eth_ops bcm6856_xrdp_eth_ops = {
	.start		= bcm6856_xrdp_start,
	.stop		= bcm6856_xrdp_stop,
	.send		= bcm6856_xrdp_send,
	.recv		= bcm6856_xrdp_recv,
	.write_hwaddr	= bcm6856_xrdp_write_hwaddr,
};

static int bcm6856_xrdp_probe(struct udevice *dev)
{
	struct eth_pdata *pdata = dev_get_plat(dev);
	static const u8 mac[ARP_HLEN] = { 0xc4, 0xa1, 0x51, 0x0f, 0x16, 0xd2 };

	if (!pdata)
		return -ENOMEM;

	if (!is_valid_ethaddr(pdata->enetaddr))
		memcpy(pdata->enetaddr, mac, ARP_HLEN);

	printf("XRDP eth: BCM6856 CPU-TX ring probe (doorbell 0x82c00800)\n");

	return 0;
}

static const struct udevice_id bcm6856_xrdp_ids[] = {
	{ .compatible = "brcm,bcm6856-xrdp-eth" },
	{ /* sentinel */ }
};

U_BOOT_DRIVER(bcm6856_xrdp) = {
	.name		= "bcm6856_xrdp",
	.id		= UCLASS_ETH,
	.of_match	= bcm6856_xrdp_ids,
	.probe		= bcm6856_xrdp_probe,
	.ops		= &bcm6856_xrdp_eth_ops,
	.priv_auto	= sizeof(struct bcm6856_xrdp_priv),
	.plat_auto	= sizeof(struct eth_pdata),
	.flags		= DM_FLAG_ALLOC_PRIV_DMA,
};
