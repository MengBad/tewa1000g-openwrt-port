// SPDX-License-Identifier: GPL-2.0+
/*
 * BCMBCA XRDP Ethernet driver for U-Boot
 * BCM6856 / BCM96856
 */

#include <common.h>
#include <bcm_compat.h>
#include <dm.h>
#include <net.h>
#include <asm/io.h>

#include "xrdp/bcmbca_xrdp_api.h"

struct bcmbca_xrdp_priv {
    uint8_t tx_port;
    uint8_t rx_port;
    uchar   rxbuf[PKTSIZE_ALIGN + 64];
};

static int bcmbca_xrdp_eth_start(struct udevice *dev)
{
    struct bcmbca_xrdp_priv *priv = dev_get_priv(dev);
    int ret;

    ret = bcmbca_xrdp_init();
    if (ret) {
        printf("xrdp_init failed: %d\n", ret);
        return ret;
    }
    priv->tx_port = 0;
    priv->rx_port = 0;
    printf("XRDP eth started\n");
    return 0;
}

static void bcmbca_xrdp_eth_stop(struct udevice *dev)
{
}

static int bcmbca_xrdp_eth_send(struct udevice *dev, void *packet, int length)
{
    struct bcmbca_xrdp_priv *priv = dev_get_priv(dev);
    return bcmbca_xrdp_send(packet, length, priv->tx_port);
}

static int bcmbca_xrdp_eth_recv(struct udevice *dev, int flags, uchar **packetp)
{
    struct bcmbca_xrdp_priv *priv = dev_get_priv(dev);
    uint8_t *buf = NULL;
    uint16_t len = 0;
    uint8_t port = 0;
    int ret;

    ret = bcmbca_xrdp_recv(&buf, &len, &port);
    if (ret || !buf || !len)
        return -EAGAIN;

    *packetp = buf;
    priv->rx_port = port;
    return len;
}

static int bcmbca_xrdp_eth_free_pkt(struct udevice *dev, uchar *packet, int length)
{
    return 0;
}

static int bcmbca_xrdp_eth_write_hwaddr(struct udevice *dev)
{
    return 0;
}

static const struct eth_ops bcmbca_xrdp_eth_ops = {
    .start         = bcmbca_xrdp_eth_start,
    .send          = bcmbca_xrdp_eth_send,
    .recv          = bcmbca_xrdp_eth_recv,
    .free_pkt      = bcmbca_xrdp_eth_free_pkt,
    .stop          = bcmbca_xrdp_eth_stop,
    .write_hwaddr  = bcmbca_xrdp_eth_write_hwaddr,
};

static int bcmbca_xrdp_eth_probe(struct udevice *dev)
{
    return 0;
}

static const struct udevice_id bcmbca_xrdp_eth_ids[] = {
    { .compatible = "brcm,bca-enet" },
    { }
};

U_BOOT_DRIVER(eth_bcmbca_xrdp) = {
    .name     = "bcmbca_xrdp_eth",
    .id       = UCLASS_ETH,
    .of_match = bcmbca_xrdp_eth_ids,
    .probe    = bcmbca_xrdp_eth_probe,
    .ops      = &bcmbca_xrdp_eth_ops,
    .priv_auto = sizeof(struct bcmbca_xrdp_priv),
};
