# TEWA-1000G Mainline OpenWrt 25.12 (`cb6`) Pre-Fiber Release Verification

- **Date**: 2026-12-15
- **Target**: Tianyi TEWA-1000G (Broadcom BCM6856 / `TY968560D9CT`)
- **Slot**: `/dev/mtd1` (`rootfs_update`, CFE `Boot image = 0`); stock `/dev/mtd2` (`rootfs`) & `/dev/mtd0` (`nvram`) untouched
- **Image**: `cfe.ubi.cb6.bin` — 13,238,272 bytes (101 PEBs, 20-byte `BRCM` kernel header + 4 MB LZMA dict, `vol 3` unmapped)
- **SHA256**: `73ac661502cb3f4fc59a0a53f11b5668c0753be1ababdeb19ec857783d340b59`

## 1. Desk Foundation Closed in `cb6` (Real-Silicon Cold-Boot Verified)

| Subsystem | Status | Real-Silicon Evidence |
| :--- | :--- | :--- |
| **Unattended NAND Cold-Boot** | **PASS** | `ubi0: attached mtd1 (rootfs_update)` → `Linux 6.12.120`, **0 Kernel Panic, 0 External Abort** |
| **First-Boot `/overlay` UBIFS** | **PASS** | `/dev/ubi0_3` auto-formatted & mounted on `/overlay` with **0 UBIFS errors** (`vol 3` unmapped guard in `tewa-cfe-pack.py`) |
| **Dual-Domain PMC Bring-Up** | **PASS** | `0x100a..0x1012` (XRDP) + `0x1013` (WAN/GPON) powered cleanly without CFE TFTP |
| **10x Board GPIO LEDs** | **PASS** | 3x 32-bit `brcm,bcm6345-gpio` banks (`gpio0/1/2` @ `0xff800500..0x528`); all 10 LEDs live in `/sys/class/leds/` (`tewa:green:power`, `pon`, `internet`, `usb`, `voip`, `lan1..4`, `tewa:red:los`) |
| **GPON RX-Only `v0.4.2-phase1.9-cb6`** | **PASS** | Auto-loaded; 5-layer hardware TX kill-switch **`LOCKED`** (`TX_Bias = 0.000 mA`); live DOM (`Temp = 28.62 C`, `Vcc = 3.261 V`); new read-only `ploam_rx_raw` debugfs node (`empty (fifo_count=0)`) |
| **M2 + M3 Built into NAND Rootfs** | **PASS** | M3 `/usr/sbin/gpon-ploamd` auto-running in `rx_only` (`tx_path_compiled_in=0`, `tx_gate_verdict=DENIED`); M2 `/lib/modules/6.12.120/bcm6856_gpon_runner.ko` baked in (`NO AUTOLOAD`) |
| **2.4G Wi-Fi AP (`b43-phy1` BCM43217)** | **PASS** | `OpenWrt-TEWA1000G` (`phy1-ap0`, 20 dBm) + `hostapd` + `dropbear` (22) + `uhttpd` (80) auto-started |
| **LED-Wired Fiber Auto-Logger** | **PASS** | `procd` service `/etc/init.d/gpon-fiber-logger` (`S99`, `respawn`): logs every 5 s to `/root/fiber_test.log` + `ploam_rx_raw`; drives front-panel `tewa:red:los` (ON when no light) & `tewa:green:pon` (blink on light/`O1`, solid ON on `O2` `LOF=0`); auto-switches once to `serdes_rx_45=1` if light present & `LOF=1` for 30 s |

## 2. Known Boundaries Documented Honestly
- **5G Wi-Fi (`14e4:4360`, BCM4352 AC PHY)**: Mainline Linux 6.12 upstream driver limit (`b43` AC PHY is `BROKEN`, `brcmfmac` is FullMAC-only). See `docs/P3_WIFI5G_AND_GPON_PACK_AUDIT.md`.
- **Cold-Boot `eth0` Data Plane**: CFE already brings up EGPHY/UNIMAC, while clean Linux Runner/SBPM data-plane requires architecture-level work (`docs/P2_ETH0_COLDBOOT_DISASM.md`). Bypassed cleanly for fiber testing via 2.4G Wi-Fi AP `OpenWrt-TEWA1000G` + persistent `/root/fiber_test.log`.
- **Reset Key (`gpio-keys-polled` GPIO 82)**: Declared in DTS; `/proc/bus/input/devices` was empty on boot (likely `kmod-input-polldev` / `gpio-keys-polled` probe order or missing `CONFIG_KEYBOARD_GPIO_POLLED` builtin — non-blocking for fiber test).

## 3. Next & Only Remaining Step: 1-Trip Live Fiber Acceptance (`O1 -> O2`)
1. Carry ONLY the ONT + power adapter to the fiber room, plug in fiber + power, wait 60–90 s.
2. Watch front-panel LEDs (`LOS` red OFF → `PON` green blinking on downstream light → **`PON` green SOLID ON = `O2` locked!**), or connect phone to Wi-Fi `OpenWrt-TEWA1000G` (`192.168.1.1`) for live `gpon-watch -w`.
3. Return ONT to desk and read `/root/fiber_test.log` for complete `RX_Power dBm`, `PLL_LOCK`, `LOF`, and `ploam_rx_raw` OLT data.
