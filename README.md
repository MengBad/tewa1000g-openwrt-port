# TEWA-1000G (Broadcom BCM6856) 原生 OpenWrt 21.02.7 移植工程

> **设备**：天邑 TEWA-1000G（`TY968560D9CT`，Broadcom BCM6856 双核 Cortex-A53 @ 1.5GHz + 512MB RAM + 256MB NAND）  
> **当前状态**：🎉 **OpenWrt `21.02.7` 全硬件（4 口千兆 LAN + 双频 WiFi + USB Host/存储/共享网络 + NAT 防火墙 + 中文 LuCI + JFFS2 真持久化）双次无干预冷启动 100% 验证通过**｜⏳ **下一阶段**：XGPON1/GPON 光口直连推进中

---

## 一、核心硬件与功能支持矩阵（实机冷启动实测）

| 模块 / 功能 | 状态 | 技术方案与实测证据 |
| :--- | :---: | :--- |
| **原生 OpenWrt 用户态** | ✅ 已通 | 官方 **OpenWrt `21.02.7`** (`armvirt/64`，现代 JS LuCI 简体中文 + `firewall3` + `dnsmasq 2.85` + `opkg`) |
| **4 口千兆有线 LAN (`eth0..3`)** | ✅ 已通 | 修复 `brctl addif`、`bcmsw down`、8×RDPA `ingress_filter`、`cpu int_enabled[3]=yes`、`tmctl` 8 发送队列；双向 `ping` 0% 丢包 / ≤1ms |
| **可选电口 WAN (`eth3` DHCP/PPPoE)** | ✅ 已通 | `/usr/sbin/set-eth-wan.sh` 一键将 `eth3` 拆出 `br0` 作为独立千兆 WAN 口（含 `fw3 MASQUERADE` NAT） |
| **双频 WiFi (`wl0` 5G + `wl1` 2.4G)** | ✅ 已通 | 静态 64 位 [`taskset.c`](openwrt/src/taskset/taskset.c) + `/etc/wlan/` 固件 + `wlemf/wl/wlct`，零 panic 自动拉起并桥接进 `br0` |
| **USB Host + 存储 + USB 共享网络** | ✅ 已通 | 6 组 USB 控制器 + `uas`/`usb-storage` + 交叉编译 GPL `4.1.51` 模块（`mii`/`usbnet`/`cdc_ether`/`rndis_host`/`cdc_ncm`），预置 `wan_usb` (`usb0`) |
| **NAT 防火墙 (`fw3`)** | ✅ 已通 | 交叉编译并实测 **28 个 Linux `4.1.51` Netfilter/NAT 模块**，`iptables -t nat` `MASQUERADE` 全通 |
| **JFFS2 真持久化** | ✅ 已通 | 挂载 `/dev/mtdblock2` (`jffs2`) 至 `/data` 并 `mount --bind /data/owrt/etc_config /etc/config`，UCI 修改及 Dropbear/HTTPS 密钥跨冷重启保留 |
| **去运营商后门 + 安全回退** | ✅ 已通 | 零 `/bin/smd` / TR069 / SAF；`mtd4`（原厂）与 `mtd0` 全程只读未改写，CFE 改回 `Boot image = 0` 秒回原厂 |
| **光口 PON (`XGPON1`)** | 🚧 攻关中 | 已查明 `XGPON1` 驱动链（`pmd`+`laser_dev`+`ngponstack`+`bcmgpon`+`wanconf`+`omcid`），下一步重点剥离 `smd` 联调 |

---

## 二、关键技术突破总结

1. **有线 LAN 零包收发破解**：OpenWrt `ip link set ethX master br0` 会静默失效，且缺少 `bdmf_shell` 的 8 项 `ingress_filter[...]=host` 与 `tmctl 8-queue` 配置时，XRDP/Runner 会将所有 ARP 与数据包直接丢弃或触发 `tx_stat.invalid_queue`。
2. **双频 WiFi (`wl.ko`) 启动崩溃定位**：内核通过 `call_usermodehelper` 硬编码调用 `/usr/bin/taskset` 绑定无线 `kthread` 核亲和性；缺失该程序导致 `-ENOENT` → `wl_attach` 失败清理 → `wfd_unbind` 空指针崩溃。补齐 64 位静态 `/usr/bin/taskset` 与 `/etc/wlan` 后零崩溃。
3. **Linux `4.1.51` 模块生态补齐**：基于原厂完整配置（[hardware/kernel_config.txt](hardware/kernel_config.txt)，`CONFIG_MODVERSIONS=n`），用 `gcc-11-aarch64-linux-gnu` + `HOSTCFLAGS=-fcommon` 成功为 `4.1.51` 补全 33 个 `usbnet` 与 Netfilter/NAT 模块，使原生 `firewall3` 完全工作。
4. **`overlayfs` 下层不可见绕行**：针对 Broadcom `4.1.51` 下 `overlayfs + JFFS2` 挂载后无法读取下层文件的问题，改用 `S05bcm-data-mount` 执行 `mount --bind /data/owrt/etc_config /etc/config`，实测跨冷重启 100% 可靠持久化。

---

## 三、快速复现与刷机

请阅读完整分步教程：👉 **[TEWA-1000G 原生 OpenWrt 编译与刷机指南](docs/OPENWRT_FLASH_GUIDE.md)**

### 仓库核心目录
```text
├── README.md
├── docs/
│   ├── OPENWRT_FLASH_GUIDE.md         # 面向所有用户的提取/构建/刷机/回退完整教程
│   ├── FINAL_REPORT_owrt_v12.md       # 21.02.7 双次冷启动与持久化实测报告
│   └── FINAL_REPORT_owrt_v13.md       # 中文发布基线实测验收报告
├── openwrt/
│   ├── src/taskset/taskset.c          # 原生 64 位静态 taskset 源码
│   ├── kmods-4.1.51/
│   │   ├── build_usbnet.sh            # 5 个 USB 共享网络驱动复现脚本
│   │   ├── build_netfilter.sh         # 28 个 Netfilter/NAT 模块复现脚本
│   │   └── prebuilt/*.ko              # 33 个 GPL-2.0 预编译 4.1.51 .ko（不含任何原厂闭源驱动）
│   ├── rootfs-overlay/                # bcm-data-mount、bcm-drivers、start-wifi.sh、set-eth-wan.sh、中文 UCI 配置
│   └── scripts/
│       ├── extract_from_stock.py      # 从用户自己的原厂机器提取闭源模块与固件
│       ├── build_owrt_image.sh        # 自动合成 OpenWrt 21.02.7 中文 RootFS
│       ├── inject_ubi_image.py        # 注入 mtd4 底座生成安全 mtd5 刷机包
│       ├── flash_mtd5.py              # 只刷 mtd5 并强校验 100% 读回 MD5
│       └── cfe_switch_boot.py         # CFE 启动槽位切换工具（1=OpenWrt / 0=原厂）
└── hardware/                          # 原厂内核 .config、vermagic、MTD/UBI、设备树档案
```

---

## 四、免责声明

本项目所有代码与文档仅用于**个人合法自有设备**的技术研究与学习。刷写嵌入式固件存在一定风险，请务必先完整备份自己的 `mtd2`/`mtd3`/`mtd4` 分区再操作。
