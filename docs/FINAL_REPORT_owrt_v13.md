# TEWA-1000G (BCM6856) 原生 OpenWrt 21.02.7 发布基线 (`owrt_v13`) 验收报告

> **验收时间**：2026-12-06 04:16 (UTC+8)  
> **版本**：OpenWrt `21.02.7` (`r16847-f8282da11e`, `armvirt/64`) + 官方简体中文 LuCI + Broadcom `4.1.51` 全套驱动 + 33 个 GPL `4.1.51` 内核模块

## 一、相对 `owrt_v12` 的发布级完善项
1. **开箱简体中文 LuCI**：集成官方 `21.02.7` 中文语言包（`base.zh-cn.lmo` / `firewall.zh-cn.lmo` / `opkg.zh-cn.lmo`），默认 `luci.main.lang='zh_cn'`。实机请求 `http://192.168.1.1/cgi-bin/luci` 直接返回中文页面 `TEWA-OpenWrt - 概览 - LuCI`、`用户名` / `密码` / `登录`。
2. **开箱即用 DHCP 服务器**：固化 `dhcp.lan.dhcpv4='server'`，首次冷启动即在 `udp 0.0.0.0:67` 正常监听分发地址。
3. **可用 `opkg` 软件源**：预置可用 `mirrors.aliyun.com` `21.02.7` 软件源并注释掉不兼容 `5.4.238` 的 `openwrt_core` `kmod-*` 源。
4. **可选千兆电口 WAN 一键切换**：内置 `/usr/sbin/set-eth-wan.sh`（支持将 `eth3` 拆出作为 DHCP/PPPoE 千兆电口 WAN，或恢复 4 口 LAN，配置持久保存并在开机时自动尊重）。

## 二、镜像与安全校验
- **镜像体积**：`owrt_v13.squashfs` `11,743,232` 字节（`93` PEBs，上限 `225` PEBs）
- **刷机包 MD5**：`8c244d5f2dc3e30cc83231652e82da62`（仅写入 `/dev/mtd5`，读回 `dd | md5sum` 100% 一致；`mtd4`/`mtd0` 未触碰）

## 三、冷启动实测结果
- **有线与端口**：`ping 4/4` 0% 丢包 / ≤1ms、动态 ARP、SSH `:22`、HTTP `:80`（`200`）、HTTPS `:443`、DNS `:53`、DHCP `:67` 全通。
- **桥接与双频 WiFi**：`/sys/class/net/br0/brif/` = `eth0 eth1 eth2 eth3 wl0 wl1`，`wl0`=`TEWA-5G`、`wl1`=`TEWA-2.4G`，零 panic。
- **USB 与 NAT**：5 个 `usbnet` 模块全部自载，`iptables -t nat -S` 确认 `-A zone_wan_postrouting -j MASQUERADE`。
- **持久化与纯净度**：`/dev/mtdblock2` 挂载于 `/data` 与 `/etc/config`（`.v13_init` 就绪），进程列表零 `/bin/smd`。
