# 核心价值发现：设备本就是 OpenWrt（2026-12-02）

## 决定性发现

这台光猫**内部运行的就是 OpenWrt**，只是被中国电信定制包装：

### 系统架构（实测）

```
物理层: Linux 4.1.51 (Broadcom BCM6856)
   │
   ├─ 主系统 / (电信定制壳, BusyBox 精简版, 无 opkg/uci)
   │
   └─ SAF LXC 容器 (/opt/upt/framework/saf)
        └─ OpenWrt Chaos Calmer 15.05 (FW2.1_CT_TIANYI_BCM6856_R3545)
             ├─ 204 个 opkg 包
             ├─ procd / uci / opkg / sysupgrade / LuCI(uhttpd)
             └─ 内部又跑 8 个 LXC 插件容器
                  (b01odmv3, inter_conndv3, gamespeederv3, xrobotv3...)
```

### 实测证据

```
/opt/upt/framework/saf/rootfs/etc/banner:
  CHAOS CALMER (2.1, R3545)
  ────────────────────────────────────────
  OpenWrt 15.05-based

/etc/openwrt_release:
  DISTRIB_DESCRIPTION='FW2.1_CT_TIANYI_BCM6856_R3545'

/usr/lib/opkg/info/: 204 个包
/sbin/: sysupgrade mtd procd uci ubusd mount_root ...
```

Web 8080 就是 SAF 的 uhttpd（LuCI）：
```
/usr/sbin/uhttpd -f -h /www -r SAF -x /cgi-bin
```

### 结论

**不需要"刷入 OpenWrt"——它已经是了。**

用户看到电信界面是因为：
1. 主系统 / 是电信定制的精简 BusyBox（无 opkg/uci）
2. SAF 容器里的 OpenWrt 被定制成 telecom 界面
3. LuCI 被电信 theme 替换

### 真正想要"原生 OpenWrt"的路径（重新排序）

1. **最简单**：启用 SAF 里的 Luci/SSH，直接在 OpenWrt 环境配置
   - SAF 已有 root shell（通过主系统 LXC exec）
   - SAF 已有 opkg（204 包）
   - 只需改网络配置绕过运营商

2. **中等**：更新 SAF 的 UBI 卷（frwk2_ubi），定制 OpenWrt rootfs
   - 用 ubiupdatevol 写入新 squashfs
   - SAF 已是 OpenWrt，定制比从零构建容易

3. **复杂**：刷真正的原生 OpenWrt 到 mtd4（kernel + rootfs）
   - 需要逆向 CFE 镜像格式（UBI# + cferam.000 + squash）
   - 收益有限（SAF 已经是 OpenWrt）

### 关键提醒

之前"换内核/OpenWrt 18.06/编译 rootfs"的工作方向优先级应降低——
SAF 里的 OpenWrt 15.05 可以直接用，版本虽老但功能完整。

真正要解决的是：
- 网络配置（PPPoE 拨号、LAN/WAN）
- 去掉运营商 TR069/ITMS 控制
- 启用 LuCI/SSH 管理界面
