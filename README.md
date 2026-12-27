<div align="center">

# TEWA-1000G（BCM6856）原生 OpenWrt 21.02.7（Linux 4.1.51）移植工程

**天邑 TEWA-1000G（`TY968560D9CT` · Broadcom BCM6856 · Semtech GN28L95 XG-PON1 BoB）**

![Status](https://img.shields.io/badge/status-All_Hardware_%2B_XGPON1_PPPoE_Verified-brightgreen?style=flat-square)
![OpenWrt](https://img.shields.io/badge/OpenWrt-21.02.7_(Linux_4.1.51)-00B5E2?style=flat-square&logo=openwrt&logoColor=white)
![U-Boot](https://img.shields.io/badge/U--Boot-2025.10_Experimental_(Untested_on_Hardware)-yellow?style=flat-square)
![Hardware](https://img.shields.io/badge/SoC-BCM6856_XG--PON1-blue?style=flat-square)
![License](https://img.shields.io/badge/license-GPL--2.0--only-green?style=flat-square)

**简体中文** · [English](README_EN.md) · [U-Boot 链式引导指南](docs/UBOOT_CHAINLOAD_GUIDE.md) · [编译与刷机指南](docs/OPENWRT_FLASH_GUIDE.md) · [XG-PON1 拨号修正](docs/XGPON1_4.1.51_PPPOE_FIX.md) · [验收报告](docs/FINAL_REPORT_owrt_v13.md)

</div>

---

## ☕ 支持与赞赏（Support）

如果本项目的 OpenWrt `21.02.7`（Linux `4.1.51`）移植脚本与指南对你有帮助，欢迎请作者喝杯咖啡：

<table align="center">
  <tr>
    <td align="center" width="50%">
      <strong>海外 / 国际赞助（Ko-fi）</strong><br /><br />
      <a href="https://ko-fi.com/mengwuy">
        <img src="https://ko-fi.com/img/githubbutton_sm.svg" alt="Support on Ko-fi" height="40" />
      </a><br /><br />
      <a href="https://ko-fi.com/mengwuy"><code>ko-fi.com/mengwuy</code></a>
    </td>
    <td align="center" width="50%">
      <strong>微信赞赏码（WeChat Tip）</strong><br /><br />
      <img src="docs/assets/wechat-tip.jpg" alt="微信赞赏码" width="168" />
    </td>
  </tr>
</table>

---

> [!IMPORTANT]
> **🎉 最新修正：Linux `4.1.51` + OpenWrt `21.02.7` 全硬件与 XG-PON1 光口真拨号上网均已实测打通！**
> **我有一个最新Linux主线，最新openwrt主线的版本，欢迎赞助获取！**
> - **全硬件冷启动基线（`owrt_v13`）**：4 口千兆 LAN（支持一键拆出 `eth3` 作为电口 WAN）+ 双频 WiFi（`wl0` 5G / `wl1` 2.4G）+ USB Host / 存储 / USB 共享网络 + 28 个 GPL `4.1.51` Netfilter/NAT 模块 + 简体中文 LuCI + `mtd2` JFFS2 配置真持久化，双次无干预冷启动 100% 通过。
> - **XG-PON1 光口拨号修正（零改 SN / 零写 `mtd4`）**：定位到 `scratchpad` 中 `RdpaWanType` 误设为 `GPON` 导致 `omcid` 上报 `ME 5/6=248` 的根因；纠正为 **`XGPON1`** 后（保留原机 `SCTY` SN），`ME 5/6=237` 正确下发业务 `Alloc ID 1034` / `GEM 1034` / `VLAN 41`（`432/432` 事务 `0` 拒收），`veip0.41 → ppp0` 实测 `ping 119.29.29.29` 平均 **`7.80 ms`、`0%` 丢包**！详见 [docs/XGPON1_4.1.51_PPPOE_FIX.md](docs/XGPON1_4.1.51_PPPOE_FIX.md)。

---

## 一、核心硬件与功能支持矩阵（实机冷启动实测）

| 模块 / 功能 | 状态 | 技术方案与实测证据 |
| :--- | :---: | :--- |
| **原生 OpenWrt 用户态** | ✅ 已通 | 官方 **OpenWrt `21.02.7`**（`armvirt/64`，现代 JS LuCI 简体中文 + `firewall3` + `dnsmasq 2.85` + `opkg`） |
| **4 口千兆有线 LAN (`eth0..3`)** | ✅ 已通 | `brctl addif`、`bcmsw down`、8×RDPA `ingress_filter`、`cpu int_enabled[3]=yes`、`tmctl` 8 发送队列；双向 `ping` 0% 丢包 / ≤1ms |
| **可选电口 WAN (`eth3` DHCP/PPPoE)** | ✅ 已通 | `/usr/sbin/set-eth-wan.sh` 一键将 `eth3` 拆出 `br0` 作为独立千兆 WAN 口（含 `fw3 MASQUERADE` NAT） |
| **双频 WiFi (`wl0` 5G + `wl1` 2.4G)** | ✅ 已通 | 静态 64 位 [`taskset.c`](openwrt/src/taskset/taskset.c) + `/etc/wlan/` 固件 + `wl.ko`，零 panic 自动拉起并桥接进 `br0` |
| **USB Host + 存储 + USB 共享网络** | ✅ 已通 | 6 组 USB 控制器 + `uas`/`usb-storage` + GPL `4.1.51` 模块（`mii`/`usbnet`/`cdc_ether`/`rndis_host`/`cdc_ncm`），预置 `wan_usb` (`usb0`) |
| **NAT 防火墙 (`fw3`)** | ✅ 已通 | 交叉编译并实测 **28 个 Linux `4.1.51` Netfilter/NAT 模块**，`iptables -t nat` `MASQUERADE` 全通 |
| **JFFS2 真持久化** | ✅ 已通 | 挂载 `/dev/mtdblock2` (`jffs2`) 至 `/data` 并 `mount --bind /data/owrt/etc_config /etc/config`，UCI 与 Dropbear/HTTPS 密钥重启不丢 |
| **XG-PON1 光口 O5 + OMCI + PPPoE** | ✅ 已通 | 纠正 `RdpaWanType=XGPON1`（`ME 5/6=237`）→ 下发 `Alloc ID 1034` / `GEM 1034` & `VLAN 41` → `veip0.41 → ppp0` **`7.80 ms` / `0%` 丢包** |
| **U-Boot `2025.10` 链式引导（不动 CFE）** | 🧪 实验性（未实机验证） | 纯上游 GPL `u-boot-2025.10`（`TEXT_BASE=0x10000000`、512MB RAM、`ENV_IS_NOWHERE`）与 FIT 脚本**目前仅通过离线编译与打包校验，尚未在真机串口实测**；生产刷机请使用已实机验证的原厂 CFE + `mtd5` 双槽方案 |

---

## 二、安全红线与 A/B 双槽零变砖设计

1. **严禁覆写原厂 CFE（`mtd0` / `mtd3`）及 `Vol 10`（`cferam.000`）**：BCM6856 的 DDR3 初始化由原厂 CFE-ROM 完成，**禁止把 U-Boot 刷入 `mtd0`/`mtd3`，也禁止用 `ubiupdatevol` 单独覆写 `Vol 10`**。U-Boot 仅通过 `uboot_chainload.py`（`loadb n 0x10000000` → `go 0x10000000`）纯内存链式启动，断电重启即无损回到原厂 CFE。
2. **绝不覆写原厂 `mtd4`（`Boot image = 0`）**：所有刷写仅针对第二系统槽位 **`/dev/mtd5`**，刷后自动 `dd | md5sum` 100% 校验；随时可通过 CFE 切回 `Boot image = 0` 一键回退原厂固件。
3. **闭源驱动本地提取**：原厂 `wl.ko` / `rdpa.ko` / `/lib32` / `/etc/wlan` 校准参数不以镜像成品分发，全部由脚本从**您自己的原厂设备**安全提取后本地组装。
4. **保留原厂 `SCTY` 身份**：光口业务已实测在原机 `SCTY` SN 下直接跑通，无需篡改出厂 SN。

---

## 三、快速构建与刷机（OpenWrt `21.02.7` / Linux `4.1.51`）

完整步骤请参阅 **[docs/OPENWRT_FLASH_GUIDE.md](docs/OPENWRT_FLASH_GUIDE.md)**：

```bash
# 1. 从自己的原厂光猫提取硬件驱动与校准文件（生成 extracted/vendor_extract.tar 并备份 mtd4_full.bin）
python openwrt/scripts/extract_from_stock.py --host 192.168.1.1 --pc-ip 192.168.1.2

# 2. 在 WSL2 / Linux 下自动组装 owrt_v13.squashfs（官方 21.02.7 + 中文 LuCI + 33 个 GPL 4.1.51 kmod）
bash openwrt/scripts/build_owrt_image.sh

# 3. 封装为 UBI 镜像并安全刷入备槽 /dev/mtd5（带 100% 读回 MD5 校验）
python openwrt/scripts/inject_ubi_image.py --base backups/mtd4_full.bin --squashfs work/owrt_v13.squashfs --out work/owrt_mtd5_image.bin
python openwrt/scripts/flash_mtd5.py --image work/owrt_mtd5_image.bin --host 192.168.1.1 --pc-ip 192.168.1.2

# 4. CFE 切换至 Boot image = 1 启动 OpenWrt（随时可 --slot 0 回退原厂）
python openwrt/scripts/cfe_switch_boot.py --port COM3 --slot 1

# 5.（完整 U-Boot 流程，零触碰 CFE）离线提取内核 → 打包 FIT → 一键经 U-Boot 拉起 OpenWrt
python uboot/scripts/extract_kernel_from_mtd4.py --mtd4 backups/mtd4_full.bin --out-dir work/uboot_boot
bash uboot/scripts/build_fit_image.sh work/uboot_boot work/uboot_boot/tewa1000g-4.1.51-openwrt.itb
python openwrt/scripts/uboot_full_boot.py --port COM3 --pc-ip 192.168.1.100 --fit work/uboot_boot/tewa1000g-4.1.51-openwrt.itb --rootfs-mtd 5
```

---

## 四、仓库结构

```text
├── README.md                          # 简体中文主页（本文件）
├── README_EN.md                       # English README
├── LICENSE                            # GPL-2.0-only
├── uboot/
│   ├── prebuilt/                      # 纯上游 GPL U-Boot 2025.10 链式镜像（512MB RAM, 0x10000000）
│   ├── configs/                       # bcm96856_tewa1000g_defconfig（ENV_IS_NOWHERE，永不写 CFE）
│   ├── patches/                       # 512MB 内存与板型补丁
│   └── build_uboot.sh                 # 从上游 u-boot-2025.10 一键复现编译脚本
├── openwrt/
│   ├── kmods-4.1.51/                  # 33 个 GPL Linux 4.1.51 预编译模块与编译脚本（usbnet + netfilter/NAT）
│   ├── rootfs-overlay/                # OpenWrt 21.02.7 启动脚本（bcm-drivers / bcm-data-mount）、UCI 配置与电口 WAN 切换脚本
│   ├── scripts/                       # 驱动提取、镜像打包、UBI 注入、mtd5 安全刷写、CFE 切槽与 U-Boot 链式启动脚本
│   └── src/taskset/                   # 静态 64 位 taskset.c（修复 wl.ko call_usermodehelper panic）
└── docs/
    ├── UBOOT_CHAINLOAD_GUIDE.md       # U-Boot 链式引导与禁止碰 CFE 安全规范
    ├── OPENWRT_FLASH_GUIDE.md         # 完整编译与安全刷机指南
    ├── XGPON1_4.1.51_PPPOE_FIX.md     # Linux 4.1.51 XG-PON1 光口拨号修正说明
    ├── FINAL_REPORT_owrt_v13.md       # owrt_v13 最终冷启动验收报告
    └── FINAL_REPORT_owrt_v12.md       # owrt_v12 详细架构与验收报告
```

---

## 五、免责声明与许可证

- 本项目开源脚本、工具与内核模块编译配置采用 **[GPL-2.0-only](LICENSE)** 协议开源；相关商标与原厂代码版权归各自所有者所有。
- 所有操作仅限**个人合法自有设备**。刷写嵌入式设备存在风险，操作前请务必完整备份 `mtd2` / `mtd3` / `mtd4`。
