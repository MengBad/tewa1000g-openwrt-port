# TEWA-1000G (BCM6856) 原生 OpenWrt 21.02.7 (`owrt_v12`) 最终验收报告

> **完成时间**：2026-12-06 03:54 (UTC+8)  
> **系统版本**：原生官方 **OpenWrt `21.02.7`** (`r16847-f8282da11e`, `armvirt/64`, musl `1.1.24`, `firewall3`, `dnsmasq 2.85`, modern JS LuCI) + Broadcom Linux `4.1.51` aarch64 全套原厂硬件驱动  
> **红线审计**：全程未擦写/未修改 `mtd4`（`Boot image = 0`）与 `mtd0`；未触碰 JTAG；零 `/bin/smd` / TR069 / SAF；`mtd5` 刷写后读回 MD5 **100% 一致**。

---

## 一、为什么选择 OpenWrt `21.02.7` 作为 `4.1.51` 的最终稳定版
在实机 `4.1.51` 内核上对比测试了 OpenWrt `23.05.5` 与 `21.02.7`（[owrt_compat_report2.txt](owrt_compat_report2.txt) + [nf_live_test_report2.txt](nf_live_test_report2.txt)）：
- 两者用户态二进制（`busybox` / `ubusd` / `netifd` / `uhttpd` / `dnsmasq` / `uci`）在 `4.1.51` 上均 **零 `ENOSYS`、零崩溃**。
- 核对原厂内核配置 `stock_kernel_4.1.51_config.txt` 确认 `# CONFIG_NF_TABLES is not set`、`CONFIG_NETFILTER_XTABLES=y`。`23.05.5` 默认基于 `firewall4`/`nftables`，而 **`21.02.7` 原生基于 `firewall3`/`iptables`**，与本机交叉编译的 28 个 `4.1.51` Netfilter/NAT 模块完美契合，是无需重编/魔改内核源码即可开箱跑通全硬件+NAT 防火墙+现代 JS LuCI 的**最新兼容官方发行版**。

---

## 二、镜像构建与安全刷写信息
- **构建脚本**：[build_v12_rootfs.sh](vmwork/build_v12_rootfs.sh)、[build_v12_image.py](vmwork/build_v12_image.py)
- **RootFS 包**：`D:\UserData\666\owrt_v12.squashfs`（`11,706,368` 字节，`93` PEBs，XZ 压缩，上限 `225` PEBs / `23,617,536` 字节）
- **刷入镜像**：`D:\UserData\666\owrt_v12_image.bin`（`63,963,136` 字节，PEB38 SquashFS magic `68737173`，MD5 **`303398c440f1bb9561299fc4abfe2111`**）
- **刷写与读回校验**：原厂 `mtd4` 下通过 `LD_LIBRARY_PATH=/opt/upt/framework/saf/rootfs/lib:/opt/upt/framework/saf/rootfs/usr/lib /opt/upt/framework/saf/rootfs/sbin/mtd` 擦写 `/dev/mtd5`，`dd if=/dev/mtd5 bs=131072 count=488 | md5sum` 读回 **`303398c440f1bb9561299fc4abfe2111`**（100% 一致）。

---

## 三、双次无干预冷启动全硬件验收矩阵（实测证据）

完整串口启动日志：[v12_coldboot1.log](v12_coldboot1.log)、[v12_coldboot2.log](v12_coldboot2.log)  
终端核验原始记录：[verify_v12_cold1.txt](verify_v12_cold1.txt)、[verify_v12_cold2.txt](verify_v12_cold2.txt)

| 子系统 / 功能 | 冷启 #1 状态 | 冷启 #2（无干预 `reboot -f`）状态 | 关键实现与证据 |
| :--- | :--- | :--- | :--- |
| **OpenWrt 系统 & LuCI** | `21.02.7` HTTP `:80` `200` / HTTPS `:443` | `<title>TEWA-OpenWrt-2102 - Overview - LuCI</title>` `200` | `root` 空密码直接登录 SSH `:22` & LuCI；证书持久化至 `/data/owrt/uhttpd.*` |
| **4 口千兆有线 LAN** | `ping 4/4` 0 丢包 0ms，动态 ARP | `ping 4/4` 0 丢包 ≤1ms，动态 ARP `c4-a1-51-0f-16-d2` | `brctl addif br0 eth0..3`、`bcmsw down`、8x RDPA `ingress_filter`、`tmctl` 8 队列、`cpu int_enabled[3]=yes` |
| **双频 WiFi (`wl0`/`wl1`)** | `wl0`=`TEWA-5G`, `wl1`=`TEWA-2.4G` 入 `br0` | 6 口均 `forwarding`，零 panic | 原生静态 `/usr/bin/taskset` + `/etc/wlan/` 65 固件 + `start-wifi.sh`；另已内置 32 位 `nas`/`eapd` 包装器（开放 AP 稳定模式，因 NVRAM 仅 20B 未启 `nas` 加密守护） |
| **USB Host + 存储 + 网络共享** | 5 个 `usbnet` `.ko` + `uas`/`usb_storage`/`usblp` 自载 | `mii`/`usbnet`/`cdc_ether`/`rndis_host`/`cdc_ncm` 全部常驻 | 基于 `stock_kernel_4.1.51_config.txt` 交叉编译，`wan_usb` 已预置 DHCP WAN 口映射 `usb0` |
| **NAT 防火墙 (`fw3`)** | 28 个 `4.1.51` Netfilter `.ko` 自动加载，NAT `RC=0` | `-A zone_wan_postrouting -m comment --comment "!fw3" -j MASQUERADE` | 跳过内核内建 `x_tables` 及缺符号 `xt_REDIRECT`/`nf_log_ipv4` |
| **DHCP / DNS (`dnsmasq 2.85`)** | `:53` 监听（初始 `armvirt` 带 `dhcpv4=disabled`） | **`uci get dhcp.lan.dhcpv4 = server`**，**UDP `:67`** + `:53` 正常监听 | 已修正并持久保存在 `/data/owrt/etc_config/dhcp` |
| **JFFS2 真持久化** | `/dev/mtdblock2` 挂载于 `/data` 与 `/etc/config`（4MB，3.5MB 空闲） | 重启后 `hostname` 保持 `TEWA-OpenWrt-2102`、`dhcpv4=server` 保持 | 修复旧 `mountpoint` bug，改用 `S05bcm-data-mount` (`mount --bind /data/owrt/etc_config /etc/config`) 避开 4.1.51 `overlayfs` 下层不可见问题 |
| **PON 光路驱动摸底** | 未设自启（仅安全摸底） | 系统稳定无崩溃 | `pmd.ko`/`laser_dev.ko`/`wantypedet.ko` 可安全加载；`gponstack.ko` 需真实光路配合 `wanconf`，暂不设自启 |

---

## 四、常用操作与安全回退指引
- **管理入口**：
  - Web LuCI：`http://192.168.1.1/` 或 `https://192.168.1.1/`（用户名 `root`，空密码，建议登录后修改密码）
  - WiFi 初始开放 AP：`TEWA-5G`（5GHz，ch 36）、`TEWA-2.4G`（2.4GHz，ch 6），均已桥接至 `br0`（可通过 DHCP 获取 `192.168.1.x` 地址）
  - SSH：`ssh -o HostKeyAlgorithms=+ssh-rsa root@192.168.1.1`（或用 21.02 生成的 Ed25519 密钥直接 `ssh root@192.168.1.1`）
- **配置持久化注意**：所有 `/etc/config/*` 更改与 `uci commit` 都会实时落盘至 `/data/owrt/etc_config/`（`mtd2` JFFS2）。请注意保留 `/data/` 下原有出厂保留文件（如 `psi`/`scratchpad` 等）。
- **无焊回退原厂方法**：开机串口按 `ty` 进入 `CFE>` → 输入 `c` 一路回车 → 将 `Boot image` 改为 `0` → `r` 启动原厂完好无损的 `mtd4`。
