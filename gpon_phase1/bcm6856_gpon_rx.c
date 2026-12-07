// SPDX-License-Identifier: GPL-2.0-only
/*
 * bcm6856_gpon_rx.c -- BCM6856 (TEWA-1000G) GPON Phase-1 RX-ONLY driver.
 *
 * HARD SAFETY CONTRACT (read this before touching anything):
 *   1. The FIRST hardware write in probe() is the triple laser kill-switch.
 *      It runs before ANY other initialisation.  It is read-back verified.
 *      If verification fails, probe() returns -EIO and the module refuses
 *      to load.  There is NO code path in this file that can emit light.
 *   2. NO TX / ranging / burst / serial-number / PLOAMu transmit code exists.
 *      This driver only reads registers and waits for downstream GTC sync
 *      (O1 Initial -> O2 Standby), entirely read-only on the optical side.
 *   3. debugfs exports are READ-ONLY (mode 0444).  The tx_killswitch node
 *      re-asserts + re-verifies the kill-switch (write of 1) but can never
 *      enable the laser.
 *
 * Register map (from docs/BCM6856_GPON_Blackbox_Recon.md, section 3):
 *   GPON MAC : 0x82db0000, 0x1c00 bytes
 *   WAN TOP  : 0x82db2000, 0x1000 bytes
 *
 * Kill-switch bits:
 *   FORCE_LBE_CONTROL @ WAN+0x009c = 0x82db209c
 *       bit0 CFG_FORCE_LBE | bit1 CFG_FORCE_LBE_VALUE | bit2 CFG_FORCE_LBE_OE
 *       bit3 CFG_FORCE_LBE_OE_VALUE ; write 0x0D => LBE forced low forever.
 *       verify: (v & 0x0D) == 0x0D && (v & 0x02) == 0.
 *   TEN @ GPON+0x0001 = 0x82db0001 : bit0 TXEN, bit7 MISCTXEN -> clear both.
 *   GEARBOX_0 @ WAN+0x0004 = 0x82db2004 : bit0 SW_RESET_TXPG_RESET,
 *       bit1 SW_RESET_TXFIFO_RESET -> set both (hold TX in reset).
 *   EARLY_TXEN_CFG @ WAN+0x0030 = 0x82db2030 : bit26 EARLY_TXEN_BYPASS.
 *
 * RX status (read-only):
 *   RCVR_STATUS @ GPON+0x1057 : bit0 LOF, bit1 FEC_STATE, bit2 LCDG_STATE
 *   RCVR_CONFIG @ GPON+0x1058 : bit2 RX_DISABLE
 *   GRXIER      @ GPON+0x106c : bit4 LOFCHNG, bit2 LCDGCHNG
 *   PM_COUNTER  @ GPON+0x1a00 : 21 counters (read-only)
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/io.h>
#include <linux/err.h>
#include <linux/debugfs.h>
#include <linux/seq_file.h>
#include <linux/uaccess.h>
#include <linux/delay.h>
#include <linux/firmware.h>

#define DRV_NAME "bcm6856-gpon-rx"
#define DRV_VER  "v0.1.0-phase1-rxonly"

/* Physical windows */
#define GPON_MAC_PHYS   0x82db0000UL
#define GPON_MAC_SIZE   0x1c00UL
#define WAN_TOP_PHYS    0x82db2000UL
#define WAN_TOP_SIZE    0x1000UL

/* WAN TOP offsets */
#define WAN_FORCE_LBE   0x009c  /* u32 */
#define WAN_GEARBOX_0   0x0004  /* u32 */
#define WAN_EARLY_TXEN  0x0030  /* u32 */
#define WAN_SERDES_STAT 0x0094  /* u32, SERDES_STATUS_STATUS_REG [11:0] */

/* GPON MAC offsets */
#define GPON_TEN        0x0001  /* u8  */
#define GPON_RCVR_STAT  0x1057  /* u8  */
#define GPON_RCVR_CFG   0x1058  /* u8  */
#define GPON_LOF_PARAMS 0x1059  /* u8  */
#define GPON_GRXISR     0x106b  /* u8  */
#define GPON_GRXIER     0x106c  /* u8  */
#define GPON_GRXITR     0x106d  /* u8  */
#define GPON_PLOAM_ONUID 0x107e /* u8  */
#define GPON_PM_BASE    0x1a00  /* 21 x u32 PM counters */

/* Kill-switch bit masks */
#define FORCE_LBE_ON_MASK   0x0000000du  /* bits 0,2,3: CFG_FORCE_LBE|OE|OE_VALUE */
#define FORCE_LBE_VAL_BIT   0x00000002u  /* bit1 CFG_FORCE_LBE_VALUE must be 0 */
#define FORCE_LBE_SAFE_VAL  0x0000000du  /* bits 0,2,3 set, bit1 clear */
#define TEN_TX_DISABLE_MASK 0x81u        /* bit0 TXEN | bit7 MISCTXEN */
#define GEARBOX_TX_RESET    0x00000003u  /* bits 0,1 */
#define EARLY_TXEN_BYPASS   0x04000000u  /* bit26 */

/* module params */
static int dry_run;
module_param(dry_run, int, 0444);
MODULE_PARM_DESC(dry_run, "1 = do not touch hardware (dry run), default 0");

/* device-global register windows (one board, one GPON MAC) */
static void __iomem *gpon;
static void __iomem *wan;
static struct dentry *gpon_dbg_root;

/*
 * killswitch_verify -- read back all three hardware laser fuses.
 * Returns true only when the laser is physically incapable of emitting.
 */
static bool killswitch_verify(void)
{
    u32 lbe, gbx, early;
    u8  ten;

    lbe   = readl(wan + WAN_FORCE_LBE);
    ten   = readb(gpon + GPON_TEN);
    gbx   = readl(wan + WAN_GEARBOX_0);
    early = readl(wan + WAN_EARLY_TXEN);

    return ((lbe & FORCE_LBE_ON_MASK) == FORCE_LBE_ON_MASK) &&
           ((lbe & FORCE_LBE_VAL_BIT) == 0) &&
           ((ten & TEN_TX_DISABLE_MASK) == 0) &&
           ((gbx & GEARBOX_TX_RESET) == GEARBOX_TX_RESET) &&
           ((early & EARLY_TXEN_BYPASS) != 0);
}

/*
 * killswitch_assert -- THE first hardware write in probe().
 * No other register is written before this completes and verifies.
 */
static int killswitch_assert(void)
{
    u8 v;
    u32 g, e;

    if (dry_run) {
        pr_info("%s: DRY-RUN: skipping kill-switch writes\n", DRV_NAME);
        return 0;
    }

    /* Fuse 1 (strongest): force LBE low, permanently. */
    writel(FORCE_LBE_SAFE_VAL, wan + WAN_FORCE_LBE);

    /* Fuse 2: GPON MAC transmitter master gate off. */
    v = readb(gpon + GPON_TEN);
    writeb(v & ~TEN_TX_DISABLE_MASK, gpon + GPON_TEN);

    /* Fuse 3: hold the Gearbox TX path in reset. */
    g = readl(wan + WAN_GEARBOX_0);
    writel(g | GEARBOX_TX_RESET, wan + WAN_GEARBOX_0);

    /* Extra: bypass Early-TXEN so no early laser assert can ever happen. */
    e = readl(wan + WAN_EARLY_TXEN);
    writel(e | EARLY_TXEN_BYPASS, wan + WAN_EARLY_TXEN);

    /* Settle then verify.  A single retry covers posted-write latency. */
    udelay(10);
    if (!killswitch_verify()) {
        udelay(100);
        if (!killswitch_verify()) {
            pr_err("%s: FATAL: TX kill-switch verification FAILED -- refusing to load\n",
                   DRV_NAME);
            return -EIO;
        }
    }
    pr_info("%s: TX laser HARD-DISABLED (FORCE_LBE=%08x TEN=%02x GEARBOX=%08x EARLY=%08x)\n",
            DRV_NAME, readl(wan + WAN_FORCE_LBE), readb(gpon + GPON_TEN),
            readl(wan + WAN_GEARBOX_0), readl(wan + WAN_EARLY_TXEN));
    return 0;
}

/* ---- debugfs: all nodes are read-only ---- */
static int status_show(struct seq_file *m, void *v)
{
    u8 st = readb(gpon + GPON_RCVR_STAT);
    u8 cfg = readb(gpon + GPON_RCVR_CFG);
    bool lof = st & 0x01;
    bool fec = st & 0x02;
    bool lcdg = st & 0x04;
    const char *state = lof ? "O1-Initial(unlocked)" :
                    (lcdg ? "O2-Standby(synced)" : "O?-synced-no-LCDG");

    seq_printf(m,
        "vermagic_state: %s\n"
        "TX_DISABLED: %s (killswitch_verify=%d)\n"
        "rx_state: %s\n"
        "  LOF=%d FEC_STATE=%d LCDG_STATE=%d\n"
        "  RX_DISABLE=%d (0=receiver on)\n"
        "  SERDES_STATUS=0x%03x\n"
        "PM counters (GPON+0x1a00, 21 x u32):\n",
        DRV_VER, killswitch_verify() ? "YES" : "NO", killswitch_verify(),
        state, lof, fec, lcdg, !!(cfg & 0x04),
        readl(wan + WAN_SERDES_STAT) & 0xfff);
    {
        int i;
        for (i = 0; i < 21; i++)
            seq_printf(m, "  pm[%02d]=0x%08x\n", i,
                       readl(gpon + GPON_PM_BASE + i * 4));
    }
    return 0;
}

static int regs_show(struct seq_file *m, void *v)
{
    seq_printf(m,
        "WAN TOP @0x82db2000:\n"
        "  FORCE_LBE  (0x009c) = 0x%08x\n"
        "  GEARBOX_0  (0x0004) = 0x%08x\n"
        "  EARLY_TXEN (0x0030) = 0x%08x\n"
        "  SERDES_STAT(0x0094) = 0x%08x\n"
        "GPON MAC @0x82db0000:\n"
        "  TEN        (0x0001) = 0x%02x\n"
        "  RCVR_STAT  (0x1057) = 0x%02x\n"
        "  RCVR_CFG   (0x1058) = 0x%02x\n"
        "  LOF_PARAMS (0x1059) = 0x%02x\n"
        "  GRXISR     (0x106b) = 0x%02x\n"
        "  GRXIER     (0x106c) = 0x%02x\n"
        "  GRXITR     (0x106d) = 0x%02x\n"
        "  PLOAM_ONUID(0x107e) = 0x%02x\n",
        readl(wan + WAN_FORCE_LBE), readl(wan + WAN_GEARBOX_0),
        readl(wan + WAN_EARLY_TXEN), readl(wan + WAN_SERDES_STAT),
        readb(gpon + GPON_TEN), readb(gpon + GPON_RCVR_STAT),
        readb(gpon + GPON_RCVR_CFG), readb(gpon + GPON_LOF_PARAMS),
        readb(gpon + GPON_GRXISR), readb(gpon + GPON_GRXIER),
        readb(gpon + GPON_GRXITR), readb(gpon + GPON_PLOAM_ONUID));
    return 0;
}

static int tx_killswitch_show(struct seq_file *m, void *v)
{
    u32 lbe = readl(wan + WAN_FORCE_LBE);
    u8  ten = readb(gpon + GPON_TEN);
    seq_printf(m,
        "TX_DISABLED: %s\n"
        "  FORCE_LBE @0x82db209c = 0x%08x  (need (v&0x0d)==0x0d && (v&0x02)==0)\n"
        "    CFG_FORCE_LBE=%d CFG_FORCE_LBE_VALUE=%d CFG_FORCE_LBE_OE=%d CFG_FORCE_LBE_OE_VALUE=%d\n"
        "  TEN       @0x82db0001 = 0x%02x    (need TXEN=0 MISCTXEN=0)\n"
        "  GEARBOX_0 @0x82db2004 = 0x%08x  (need TX FIFO/PG reset bits set)\n"
        "  EARLY_TXEN@0x82db2030 = 0x%08x  (need BYPASS bit26 set)\n"
        "  overall killswitch_verify=%d\n",
        killswitch_verify() ? "YES" : "NO", lbe,
        !!(lbe & 0x1), !!(lbe & 0x2), !!(lbe & 0x4), !!(lbe & 0x8),
        ten, readl(wan + WAN_GEARBOX_0), readl(wan + WAN_EARLY_TXEN),
        killswitch_verify());
    return 0;
}

/*
 * Writing '1' to tx_killswitch RE-ASSERTS the fuses (never de-asserts).
 * This is deliberately the only writable node, and it can only make the
 * laser safer.  Any other value is rejected.
 */
static ssize_t tx_killswitch_write(struct file *f, const char __user *ubuf,
                                   size_t cnt, loff_t *ppos)
{
    char buf[8];
    int ret;

    if (cnt >= sizeof(buf))
        return -EINVAL;
    if (copy_from_user(buf, ubuf, cnt))
        return -EFAULT;
    buf[cnt] = 0;
    if (buf[0] != '1')
        return -EPERM;
    ret = killswitch_assert();
    if (ret)
        return ret;
    pr_info("%s: tx_killswitch re-asserted via debugfs\n", DRV_NAME);
    return cnt;
}

static int rx_sync_show(struct seq_file *m, void *v)
{
    u8 st = readb(gpon + GPON_RCVR_STAT);
    bool lof = st & 0x01;
    bool lcdg = st & 0x04;
    bool fec = st & 0x02;

    seq_printf(m,
        "Phase-1 RX-only sync monitor (no upstream ever transmitted)\n"
        "  GTC PSync/Superframe: %s\n"
        "  LOF=%d  LCDG=%d  FEC=%d\n"
        "  state: %s\n"
        "  PM_COUNTER[0..3] (PLOAMERR/BIP/BITERROR/AESERROR): 0x%08x 0x%08x 0x%08x 0x%08x\n"
        "  PM_COUNTER[14..17] (PLONUCNT/PLBCSTCNT/PLENDERR/SFMISMATCH): 0x%08x 0x%08x 0x%08x 0x%08x\n",
        lof ? "NOT-SYNCED (O1)" : "SYNCED (O2+)",
        lof, lcdg, fec,
        lof ? "O1-Initial" : (lcdg ? "O2-Standby" : "O2-synced"),
        readl(gpon + GPON_PM_BASE + 0 * 4), readl(gpon + GPON_PM_BASE + 1 * 4),
        readl(gpon + GPON_PM_BASE + 2 * 4), readl(gpon + GPON_PM_BASE + 3 * 4),
        readl(gpon + GPON_PM_BASE + 14 * 4), readl(gpon + GPON_PM_BASE + 15 * 4),
        readl(gpon + GPON_PM_BASE + 16 * 4), readl(gpon + GPON_PM_BASE + 17 * 4));
    return 0;
}

#define DEFINE_RO(name)                                                    \
    static int name##_open(struct inode *i, struct file *f)                \
    { return single_open(f, name##_show, NULL); }                           \
    static const struct file_operations name##_fops = {                     \
        .open = name##_open, .read = seq_read, .llseek = seq_lseek,         \
        .release = single_release,                                          \
    }

DEFINE_RO(status);
DEFINE_RO(regs);
DEFINE_RO(rx_sync);
/* tx_killswitch uses a separate fops with a write() that re-asserts only. */

/* writable wrapper for tx_killswitch (write-1 re-assert only) */
static int txks_open(struct inode *i, struct file *f)
{ return single_open(f, tx_killswitch_show, NULL); }
static const struct file_operations txks_fops = {
    .open = txks_open, .read = seq_read, .llseek = seq_lseek,
    .release = single_release, .write = tx_killswitch_write,
};

static void dbgfs_init(void)
{
    gpon_dbg_root = debugfs_create_dir("bcm6856_gpon_rx", NULL);
    if (IS_ERR(gpon_dbg_root) || !gpon_dbg_root)
        return;
    debugfs_create_file("status", 0444, gpon_dbg_root, NULL, &status_fops);
    debugfs_create_file("regs", 0444, gpon_dbg_root, NULL, &regs_fops);
    debugfs_create_file("tx_killswitch", 0644, gpon_dbg_root, NULL, &txks_fops);
    debugfs_create_file("rx_sync", 0444, gpon_dbg_root, NULL, &rx_sync_fops);
}

/* Firmware presence check ONLY -- no blind loading into the Runner. */
static void check_firmware(void)
{
    const struct firmware *fw = NULL;
    int r = request_firmware(&fw, "brcm/bcm6856_pon_fw_0.bin", NULL);
    if (r == 0) {
        pr_info("%s: firmware brcm/bcm6856_pon_fw_0.bin present (%zu B); NOT loading (RX-only)\n",
                DRV_NAME, fw->size);
        release_firmware(fw);
    } else {
        pr_info("%s: firmware brcm/bcm6856_pon_fw_0.bin not present (r=%d); RX-only needs no FW\n",
                DRV_NAME, r);
    }
}

static int gpon_rx_probe(struct platform_device *pdev)
{
    int ret;

    pr_info("%s: probe begin (%s)\n", DRV_NAME, DRV_VER);

    gpon = devm_ioremap(&pdev->dev, GPON_MAC_PHYS, GPON_MAC_SIZE);
    wan  = devm_ioremap(&pdev->dev, WAN_TOP_PHYS, WAN_TOP_SIZE);
    if (!gpon || !wan) {
        pr_err("%s: ioremap failed (gpon=%p wan=%p)\n", DRV_NAME, gpon, wan);
        return -ENOMEM;
    }

    /* === THE FIRST HARDWARE WRITE: kill the laser, then verify. === */
    ret = killswitch_assert();
    if (ret)
        return ret;  /* refuses to load if any fuse fails */

    dbgfs_init();
    check_firmware();
    pr_info("%s: loaded RX-ONLY (TX physically disabled; no upstream code)\n",
            DRV_NAME);
    return 0;
}

static void gpon_rx_remove(struct platform_device *pdev)
{
    if (gpon_dbg_root) {
        debugfs_remove_recursive(gpon_dbg_root);
        gpon_dbg_root = NULL;
    }
    /* Re-assert on unload: never leave the laser armed. */
    if (gpon && wan && !dry_run)
        killswitch_assert();
    pr_info("%s: removed (TX remains hard-disabled)\n", DRV_NAME);
}

static const struct of_device_id gpon_rx_of_match[] = {
    { .compatible = "brcm,bcm6856-gpon-rx" },
    { },
};
MODULE_DEVICE_TABLE(of, gpon_rx_of_match);

static struct platform_driver gpon_rx_driver = {
    .probe  = gpon_rx_probe,
    .remove = gpon_rx_remove,
    .driver = {
        .name = DRV_NAME,
        .of_match_table = gpon_rx_of_match,
    },
};

/*
 * The mainline DTB has no "brcm,bcm6856-gpon-rx" node yet, so a plain
 * module_platform_driver() would load the module but NEVER call probe()
 * -- leaving the laser kill-switch un-asserted.  Register a minimal
 * platform device ourselves so probe() always runs on insmod, which is
 * the whole safety point of this Phase-1 driver.
 */
static struct platform_device *gpon_rx_pdev;

static int __init gpon_rx_init(void)
{
    int ret = platform_driver_register(&gpon_rx_driver);
    if (ret)
        return ret;

    gpon_rx_pdev = platform_device_register_simple(DRV_NAME, -1, NULL, 0);
    if (IS_ERR(gpon_rx_pdev)) {
        ret = PTR_ERR(gpon_rx_pdev);
        platform_driver_unregister(&gpon_rx_driver);
        pr_err("%s: platform_device_register_simple failed (%d)\n", DRV_NAME, ret);
        return ret;
    }
    return 0;
}

static void __exit gpon_rx_exit(void)
{
    platform_device_unregister(gpon_rx_pdev);
    platform_driver_unregister(&gpon_rx_driver);
}

module_init(gpon_rx_init);
module_exit(gpon_rx_exit);

MODULE_AUTHOR("TEWA-1000G mainline port -- Phase 1 RX-only");
MODULE_DESCRIPTION("BCM6856 GPON Phase-1 RX-ONLY monitor with hardware laser kill-switch (no TX code)");
MODULE_LICENSE("GPL");
MODULE_VERSION(DRV_VER);
