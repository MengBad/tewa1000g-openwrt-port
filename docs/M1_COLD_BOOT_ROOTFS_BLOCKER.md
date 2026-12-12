# M1 备用槽冷启失败：DTB bootargs 的 root 分区指向错误

> 记录时间：2026-12-13
> 证据等级：真机冷启实测 + 串口日志 + 刷后只读回验
> 状态：阻塞（已回切原厂，设备安全）

---

## 1. 结论（结论前置）

步骤 1（备用槽刷写）**完整成功**；步骤 2（切槽冷启）**失败并已回切**。

冷启时 6.12.120 内核从 `0x00100000`（mtd1 / rootfs_update）成功加载，
但 DTB 内置的 `bootargs` 把 root 指向 **`ubi.mtd=rootfs`**，在 6.12 分区表里
`rootfs` = **mtd2（原厂槽，物理 0x3e00000）**。内核 attach mtd2 原厂 UBI
（`image_seq=81591078`）后，`/dev/ubiblock0_0` 始终不出现，
卡死在 `Waiting for root device`，无 VFS mount、无 shell、无网络。

**不是刷写失败**：mtd1 镜像头部回验 `UBI#` + `image_seq=0x743ef443` 完好，
`ubiformat /dev/mtd1` RC=0 / 488 块 100%。

---

## 2. 冷启证据（关键行）

日志：`openwrt_boot_mtd1_coldboot_v040.log`（1445 行）

```
CFE version 1.0.38-163.156 for BCM96856
Boot image (0=latest, 1=previous) : 0
Booting from latest image (address 0x00100000, flash offset 0x00100000) ...
[    0.000000] Kernel command line: ... ubi.mtd=rootfs ubi.block=0,rootfs root=/dev/ubiblock0_0 rootfstype=squashfs rootwait ...
[    0.420687] 0x000000100000-0x000003e00000 : "rootfs_update"
[    0.426435] 0x000003e00000-0x000007b00000 : "rootfs"
[    0.431690] mtd: setting mtd2 (rootfs) as root device
[    1.527189] ubi0: attaching mtd2
[    1.778297] ubi0: attached mtd2 (name "rootfs", size 61 MiB)
[    1.817459] ubi0: image sequence number: 81591078     <- 原厂槽的 seq
[    1.850437] Waiting for root device /dev/ubiblock0_0...   <- 卡死，再无输出
```

没有 `ubiblock0_0: created`、没有 `VFS: Mounted root`、没有 OpenWrt banner。
TCP 22/80/443 全关，串口 TX 停止，判定冷启失败。

---

## 3. 根因分析

### 3.1 分区名冲突（核心）

同一名字 `rootfs` 在两个分区表里指向**不同物理槽**：

| 分区表 | `rootfs` 指向 | 物理偏移 |
|---|---|---|
| 原厂 4.1.51 | mtd0 | `0x00000000` |
| OpenWrt 6.12（本镜像 DTS） | mtd2 | `0x3e00000` |
| 本镜像刷入槽 | **mtd1 / rootfs_update** | `0x00100000` |

DTB 的 `bootargs = "... ubi.mtd=rootfs ubi.block=0,rootfs root=/dev/ubiblock0_0 ..."`
（`mainline_6.12_patches/0004-...patch` L33）用的是 **`rootfs`** 这个名字。
6.12 内核解析为 mtd2（原厂槽），于是去挂原厂 UBI。

### 3.2 为什么挂不上

原厂 mtd2 UBI 的 `ubi0:0` 卷是 `rootfs_ubifs`（UBIFS），而 bootargs 要求
`rootfstype=squashfs` + `/dev/ubiblock0_0`（块设备方式暴露 squashfs 卷）。
原厂卷里没有可供 ubiblock 暴露的 squashfs `rootfs` 卷 → `ubiblock0_0` 永不创建
→ rootwait 无限等待。

### 3.3 CFE 的双槽只换了内核，没换 root 指针

CFE `Boot image=0` 让引导从 `0x00100000` 取内核/DTB（`filestruct_full.bin`
容器），但 DTB 内 bootargs 是镜像固化的，仍写 `ubi.mtd=rootfs`。
仓库 `FLASH_GUIDE.md` §2.5 预期 `ubiblock0_0: created from ubi0:0(rootfs)`，
但实测 CFE 不会按启动槽自动改写 `ubi.mtd` 目标——这是文档未覆盖的行为。

### 3.4 排除项

- 排除「刷写损坏」：mtd1 头部回验完好，SHA256 写前已校验一致
- 排除「ubiformat 中断」：本次 RC=0、488 块 100%（上一轮被 reboot 打断那次已重做）
- 排除「槽写错」：mtd1 = rootfs_update @ 0x00100000，与 FLASH_GUIDE 一致

---

## 4. 修复方向（未验证，需下一轮）

**方向 A（推荐）：改镜像 DTB 的 bootargs，指向自身槽**

把 `0004-...dts.patch` 的 bootargs 从
```
ubi.mtd=rootfs ubi.block=0,rootfs root=/dev/ubiblock0_0
```
改为指向 `rootfs_update`（镜像实际所在槽）：
```
ubi.mtd=rootfs_update ubi.block=0,rootfs_update root=/dev/ubiblock0_0
```
重编 cfe.ubi.bin、重新 ubiformat 到 mtd1、再切槽冷启。
- 风险：需确认 `ubi.block=0,rootfs_update` 语法在 6.12 内核可用
- 前置：先用 RAM 引导（flasher.dtb 已能把 bootargs 路由到 initramfs）验证参数组合

**方向 B：让 CFE 按启动槽自动改 root**

研究 CFE 是否在 Boot image=0 时通过 `kernp`/NVRAM 覆盖 bootargs。
但仓库 `CFE完整信息档案.md` 记录 `kernp` 会触发 CPU 异常、60s 重启，属红线禁命令，不走。

**方向 C：镜像刷到 rootfs 槽（mtd2）**

与 FLASH_GUIDE 和安全红线冲突（mtd2 是原厂主槽，禁止写），排除。

---

## 5. 已完成 / 未完成 / 回滚状态

| 项 | 状态 |
|---|---|
| 静态 ubiformat 交叉编译 | 完成（133 KB aarch64 static） |
| ramread.ko | 完成（6,904 B，vermagic 6.12.120 匹配） |
| flasher.dtb（dtc 改 bootargs 路由 initramfs） | 完成，RAM 引导稳定进 6.12.120 |
| ubiformat /dev/mtd1 | **完成，RC=0，488 块 100%，SHA256 一致** |
| CFE 切槽 Boot image 1→0 | 完成（自适应脚本，见下） |
| 真断电冷启 | **失败：卡 rootwait（本文根因）** |
| 回切 Boot image=1 | **完成，原厂 4.1.51 已恢复，22/80/443 全开** |

---

## 6. 本次新增的工程经验（可复用）

1. **CFE `c` 菜单行结束符是单个 CR，不是 CRLF**（仓库 `switch_slot.sh` L170-173 已记录）。
   之前 6 次自动化全用 `\r\n`，导致每个应答错位一格。改用 `\r` 后成功。
2. **自适应应答法**：不要靠字段位置/关键词顺序猜（会漂移）。正确做法是
   「每发一个保留回车后只看**新输出**，当目标字段（如 Boot image）出现在新输出里，
   就在**下一个**回车发值」。依据 `cfeset.log` 的 `Boot image appeared early! sent 1: 1`
   与 `bto2.log` 的 `in6 BootImg 0` 太晚失败。
3. **在线判活用 TCP/ARP，不用 ICMP**：原厂与 OpenWrt 均过滤 ping，
   `Test-Connection` 100% 丢包但 22/80/443 正常。
4. **先查仓库再动手**：CFE 交互的所有关键事实（CRLF 陷阱、应答日志、菜单顺序）
   都在仓库 `scripts/community_install/` 和历史 logs 里，早查可省 6 次失败。
