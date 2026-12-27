<div align="center">

# TEWA-1000G (BCM6856) Native OpenWrt 21.02.7 (Linux 4.1.51) Port

**Tianyi TEWA-1000G (`TY968560D9CT` · Broadcom BCM6856 · Semtech GN28L95 XG-PON1 BoB)**

![Status](https://img.shields.io/badge/status-All_Hardware_%2B_XGPON1_PPPoE_Verified-brightgreen?style=flat-square)
![OpenWrt](https://img.shields.io/badge/OpenWrt-21.02.7_(Linux_4.1.51)-00B5E2?style=flat-square&logo=openwrt&logoColor=white)
![U-Boot](https://img.shields.io/badge/U--Boot-2025.10_Experimental_(Untested_on_Hardware)-yellow?style=flat-square)
![Hardware](https://img.shields.io/badge/SoC-BCM6856_XG--PON1-blue?style=flat-square)
![License](https://img.shields.io/badge/license-GPL--2.0--only-green?style=flat-square)

[简体中文](README.md) · **English** · [U-Boot Chainload Guide](docs/UBOOT_CHAINLOAD_GUIDE.md) · [Flashing Guide](docs/OPENWRT_FLASH_GUIDE.md) · [XG-PON1 PPPoE Fix](docs/XGPON1_4.1.51_PPPOE_FIX.md) · [Verification Report](docs/FINAL_REPORT_owrt_v13.md)

</div>

---

## ☕ Support

If this reverse-engineering work, OpenWrt `21.02.7` (Linux `4.1.51`) porting tooling, or hardware documentation helped you, consider buying the author a coffee:

<table align="center">
  <tr>
    <td align="center" width="50%">
      <strong>Ko-fi (International)</strong><br /><br />
      <a href="https://ko-fi.com/mengwuy">
        <img src="https://ko-fi.com/img/githubbutton_sm.svg" alt="Support on Ko-fi" height="40" />
      </a><br /><br />
      <a href="https://ko-fi.com/mengwuy"><code>ko-fi.com/mengwuy</code></a>
    </td>
    <td align="center" width="50%">
      <strong>WeChat Tip</strong><br /><br />
      <img src="docs/assets/wechat-tip.jpg" alt="WeChat Tip" width="168" />
    </td>
  </tr>
</table>

---

## Highlights

- **Full-Hardware OpenWrt `21.02.7` (`armvirt/64`) on Broadcom Linux `4.1.51`**:
  - **4× Gigabit LAN (`eth0..3`)** with optional one-command `eth3` Gigabit Ethernet WAN split (`/usr/sbin/set-eth-wan.sh`)
  - **Dual-band WiFi (`wl0` 5GHz + `wl1` 2.4GHz)** bridged into `br0` with zero kernel panic (via static 64-bit `taskset`)
  - **USB Host, Storage & USB Tethering** (`uas`, `usb-storage`, plus GPL `4.1.51` `mii`/`usbnet`/`cdc_ether`/`rndis_host`/`cdc_ncm`)
  - **Full `fw3` / `iptables` NAT Firewall** (28 cross-compiled GPL Linux `4.1.51` Netfilter/NAT kernel modules)
  - **True JFFS2 Persistence** (`/dev/mtdblock2` mounted on `/data`, bind-mounting `/etc/config`, Dropbear & HTTPS certs)
  - **Modern JS LuCI (zh-cn / en)** + working `opkg` user-space feeds
- **XG-PON1 Live-Fiber PPPoE Verified (`RdpaWanType=XGPON1` Fix)**:
  - Root cause identified: `scratchpad` `RdpaWanType` defaulted to `GPON`, causing `omcid` to report `ME 5/6 = 248` and blocking unicast GEM provisioning.
  - Fixing `RdpaWanType=XGPON1` (preserving factory `SCTY` SN, zero Flash overwrite of `mtd4`) restores `ME 5/6 = 237`, full OMCI provisioning (`Alloc ID 1034` / `GEM 1034`, `432/432` transactions with `0` rejects), and `veip0.41 → ppp0` PPPoE internet (`7.80 ms` avg, `0%` loss). See [docs/XGPON1_4.1.51_PPPOE_FIX.md](docs/XGPON1_4.1.51_PPPOE_FIX.md).
- **Upstream GPL U-Boot `2025.10` Chainload Bundle (🧪 Experimental / Not Yet Hardware-Verified, Strictly No-CFE-Touch)**:
  - Includes prebuilt [`uboot/prebuilt/u-boot-tewa1000g-512M-0x10000000.bin`](uboot/prebuilt/u-boot-tewa1000g-512M-0x10000000.bin), reproducible builder [`uboot/build_uboot.sh`](uboot/build_uboot.sh), and RAM-only chainloader scripts (`512MB RAM`, `NAND/MTD/UBI/FIT/booti/bootm`, `CONFIG_ENV_IS_NOWHERE=y`).
  - **Current verification status**: Only verified offline (upstream build + FIT `mkimage` + script syntax). It has **not yet been tested on live TEWA-1000G hardware** (CFE load command syntax, U-Boot entry state, and stock `4.1.51` kernel DTB/reserved-memory handoff remain to be verified). For production flashing, use the hardware-verified stock CFE + `/dev/mtd5` dual-slot workflow (`v1.0.0`).
  - **NEVER overwrites stock CFE (`mtd0`/`mtd3`) or `Vol 10` (`cferam.000`)**.
- **Safe A/B Dual-Slot Flashing**:
  - Never touches stock `mtd4` (`Boot image = 0`) or `mtd0`. Only flashes secondary slot `/dev/mtd5` with 100% read-back MD5 verification, allowing instant rollback to stock via CFE at any time.

---

## Quick Start

See [docs/OPENWRT_FLASH_GUIDE.md](docs/OPENWRT_FLASH_GUIDE.md) for the complete walkthrough:

```bash
# 1. Extract proprietary drivers & calibration files from your own stock unit
python openwrt/scripts/extract_from_stock.py --host 192.168.1.1 --pc-ip 192.168.1.2

# 2. Build OpenWrt 21.02.7 SquashFS (owrt_v13) on WSL2 / Linux
bash openwrt/scripts/build_owrt_image.sh

# 3. Inject into your mtd4 backup base and flash only /dev/mtd5 with MD5 verification
python openwrt/scripts/inject_ubi_image.py --base backups/mtd4_full.bin --squashfs work/owrt_v13.squashfs --out work/owrt_mtd5_image.bin
python openwrt/scripts/flash_mtd5.py --image work/owrt_mtd5_image.bin --host 192.168.1.1 --pc-ip 192.168.1.2

# 4. Switch CFE boot slot to 1 (use --slot 0 to revert to stock anytime)
python openwrt/scripts/cfe_switch_boot.py --port COM3 --slot 1
```

---

## License & Disclaimer

- Open-source scripts, tooling, and kernel module build definitions in this repository are licensed under **[GPL-2.0-only](LICENSE)**. All trademarks and proprietary vendor binaries belong to their respective owners.
- For personal, legally owned hardware only. Always back up `mtd2`, `mtd3`, and `mtd4` before flashing.
