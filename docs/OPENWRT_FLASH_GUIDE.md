# 天邑 TEWA-1000G (BCM6856) 原生 OpenWrt 21.02.7 编译与刷机指南

本指南适用于基于 **Broadcom BCM6856 (`TY968560D9CT`)** 方案的 TEWA-1000G 光猫，利用机器自带的 **A/B 双系统槽位（`mtd4` 原厂 / `mtd5` 第二系统）** 运行完整原生 **OpenWrt `21.02.7`（简体中文 LuCI + NAT 防火墙 + JFFS2 配置持久化）**。

> **为什么需要“开源底座 + 本地提取闭源件”？**
> 原厂固件中的 `wl.ko`、`rdpa.ko`、`/lib32/` 及 `/etc/wlan/` 射频校准参数属于 Broadcom / OEM 闭源二进制，且可能与批次/板载校准绑定。本仓库只提供开源脚本、GPL-2.0 Linux `4.1.51` 模块与配置框架，由脚本直接从**您自己的原厂光猫**中安全提取并本地合成为专属刷机镜像。

---

## 一、安全红线与刷前准备

1. **绝不覆盖 `mtd4`（`Boot image = 0`）与 `mtd0`**：本方案全程只刷写备槽 **`/dev/mtd5`（`image_update`）**，保留完好无损的原厂 `mtd4` 作为随时一键回退的救砖底座。
2. **必须核对分区大小与设备 ID**：刷前脚本会自动检查 `/proc/mtd` 中 `mtd5` 为 `03d00000` (`61 MiB`)。
3. **刷机环境要求**：
   - 一台 Windows（推荐 WSL2 Ubuntu）或 Linux 主机；
   - 网线直连光猫任意 LAN 口，电脑有线网卡设置静态 IP **`192.168.1.2 / 255.255.255.0`**（不填网关）；
   - 安装：`python3`、`pyserial`、`squashfs-tools`、`gcc-aarch64-linux-gnu`、`wget`。
   - 串口线（115200 8N1，用于在 CFE 切换 `Boot image = 1`；若已在原厂获取 Shell，后续也将支持 `/bin/bcm_bootstate` 软件切槽）。

---

## 二、一键构建专属 OpenWrt 21.02.7 镜像（`owrt_v13`）

### 第 1 步：登录原厂光猫备份并提取硬件驱动包
```bash
# 1. 连接原厂 192.168.1.1 生成 /tmp/vendor_extract.tar
python openwrt/scripts/extract_from_stock.py --host 192.168.1.1 --pc-ip 192.168.1.2

# 2. 在原厂 Shell 中先全量备份你本机的 mtd2 / mtd3 / mtd4 到电脑 backups/ 目录（用 tftp -p 传回）
#    例如：
#      dd if=/dev/mtd4 of=/var/mtd4_full.bin bs=131072
#      tftp -p -l /var/mtd4_full.bin -r mtd4_full.bin 192.168.1.2
#    同时传回 /tmp/vendor_extract.tar -> extracted/vendor_extract.tar
```

### 第 2 步：在 WSL / Linux 下自动组装 `owrt_v13.squashfs`
```bash
sudo apt-get update && sudo apt-get install -y squashfs-tools gcc-aarch64-linux-gnu wget binutils
bash openwrt/scripts/build_owrt_image.sh
```
脚本将自动完成：
- 下载官方 **OpenWrt `21.02.7` (`armvirt/64`)** 与简体中文 LuCI 语言包（`base` / `firewall` / `opkg`）；
- 编译静态 64 位 `taskset`（解决 `wl.ko` 在 `call_usermodehelper` 下触发的空指针 panic）；
- 集成 `openwrt/kmods-4.1.51/prebuilt/` 中 **33 个 GPL `4.1.51` 模块**（5 个 USB 共享网络 + 28 个 Netfilter/NAT 模块）；
- 注入您本地提取的 Broadcom `4.1.51` 驱动、`/lib32` 工具链与 `/etc/wlan` 固件；
- 生成压缩镜像 `work/owrt_v13.squashfs`（约 11.2 MB）。

### 第 3 步：封装 UBI 镜像并安全刷入 `/dev/mtd5`
```bash
# 1. 注入用户自己的 mtd4_full.bin 底座（PEB 38..224）并校验 UBI/SquashFS magic
python openwrt/scripts/inject_ubi_image.py \
  --base backups/mtd4_full.bin \
  --squashfs work/owrt_v13.squashfs \
  --out work/owrt_mtd5_image.bin

# 2. 仅刷写 /dev/mtd5，并在刷后用 dd 读回进行 100% MD5 校对
python openwrt/scripts/flash_mtd5.py --image work/owrt_mtd5_image.bin --host 192.168.1.1 --pc-ip 192.168.1.2
```
> 只有看到 `FLASH_VERIFIED_100PCT_OK`，才允许进入第 4 步切换启动槽位！

### 第 4 步：切换至 `Boot image = 1` 启动 OpenWrt
```bash
python openwrt/scripts/cfe_switch_boot.py --port COM3 --slot 1
```
首次冷启动约 90~120 秒，期间系统会自动挂载 `/dev/mtdblock2`（JFFS2 `/data`）、通过 `mount --bind /data/owrt/etc_config /etc/config` 开启持久配置、加载全套 Broadcom 驱动 + 5 个 `usbnet` + 28 个 Netfilter 模块，并自动拉起 4 口有线网桥与双频 WiFi。

---

## 三、刷后使用与日常管理

- **Web 管理界面**：`http://192.168.1.1/` 或 `https://192.168.1.1/`（默认简体中文，用户名 `root`，**空密码**，请登录后立即修改密码）
- **SSH 登录**：`ssh root@192.168.1.1`（或 `ssh -o HostKeyAlgorithms=+ssh-rsa root@192.168.1.1`）
- **WiFi 默认热区**：
  - 5GHz：`TEWA-5G`（信道 36）
  - 2.4GHz：`TEWA-2.4G`（信道 6）
  - 均已直接桥接进 `br0` 并自动分配 `192.168.1.100~249` DHCP 地址。
- **将 `eth3` 拆出作为千兆电口 WAN（1 WAN + 3 LAN）**：
  ```sh
  # 设为 DHCP 上网 WAN 口
  /usr/sbin/set-eth-wan.sh enable
  # 或设为 PPPoE 拨号
  /usr/sbin/set-eth-wan.sh pppoe <宽带账号> <宽带密码>
  # 恢复 4 口全为 LAN
  /usr/sbin/set-eth-wan.sh disable
  ```
- **USB 共享网络 / 存储**：已预置 `wan_usb` (`usb0` DHCP) 接入 `wan` 防火墙区并自动 `MASQUERADE`；插入手机 USB 网络共享（RNDIS / CDC Ethernet / CDC NCM）或 USB 网卡/U 盘即可识别。
- **使用 `opkg` 安装软件注意事项**：
  - 本机已预置可用的 `21.02.7` 软件源（`aliyun`）。
  - **可放心安装纯用户态软件**（如 `htop`、`curl`、`ttyd`、`socat`、`luci-app-*` 纯脚本插件等）。
  - **严禁强制安装官方源中的 `kmod-*` 包**（官方源面向 Linux `5.4.238`，与 `4.1.51` 内核不兼容，项目脚本已默认注释掉 `openwrt_core`）。

---

## 四、随时无焊回退原厂系统

如果任何时刻希望回到电信原厂固件，只需运行：
```bash
python openwrt/scripts/cfe_switch_boot.py --port COM3 --slot 0
```
重启后即可完好回到原封未动的 `mtd4` 原厂系统。
