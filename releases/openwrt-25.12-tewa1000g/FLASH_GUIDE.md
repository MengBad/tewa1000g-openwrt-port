# TEWA-1000G OpenWrt 25.12 刷机与恢复手册

设备：天邑 TEWA-1000G（Broadcom BCM6856，ARM64 Cortex-A53，512 MB NAND，512 MB DDR）
固件：OpenWrt 25.12-SNAPSHOT，Linux 6.12.120，包管理器 **apk**

> **本手册假设引导由原厂 CFE 完成。** 原厂 CFE 不认 OpenWrt 的标准
> `bcm4908img` 容器，只认它自己的 `filestruct_full.bin` 静态 UBI 卷。
> 本项目产出的 `*-cfe.ubi.bin` 就是按原厂格式复刻的镜像。

---

## 0. 术语与分区表

| 分区 | 起始 | 大小 | 用途 | 本项目策略 |
|---|---|---|---|---|
| `nvram` (mtd0) | `0x00000000` | 1 MiB | CFE 板级参数（MAC、无线校准等） | **保持 `read-only`，永不写入** |
| `rootfs_update` (mtd1) | `0x00100000` | 61 MiB | 备用固件槽 | 可写，`rootfs_data` 前期落点 |
| `rootfs` (mtd2) | `0x03e00000` | 61 MiB | 主固件槽 | 可写，`rootfs_data` 落点 |
| `saf` (mtd3) | `0x07b00000` | 128 MiB | 厂商保留 | **不动** |
| `data` (mtd4) | `0x0fb00000` | 4 MiB | 厂商数据 | **不动** |

`rootfs` 与 `rootfs_update` 互为备份，所以刷机永远只动其中一个 —— 另一个就是你的救砖底牌。

---

## 1. 刷机前必做的三件验证

### 1.1 纯 RAM 终验（强烈建议，零风险）

刷 Flash 前先用 `initramfs` 镜像跑一次完整开机，确认内核、DTS、驱动、Wi-Fi 都正常：

```
CFE> ip -addr=192.168.1.1 -mask=255.255.255.0
CFE> r openwrt-bcm4908-generic-tianyi_tewa-1000g-initramfs.bin
CFE> go 0x10000000
```

串口应看到 `Linux version 6.12.120` 与 `OpenWrt 25.12-SNAPSHOT`。
此步骤**完全不写 Flash**，断电即恢复。

### 1.2 校验镜像完整性

```powershell
Get-FileHash -Algorithm SHA256 .\<镜像文件名>
Get-FileHash -Algorithm MD5    .\<镜像文件名>
```

与 `MANIFEST.txt` 中的值逐字符比对。**不要只看文件大小。**

### 1.3 确认目标分区确实是空的/可覆盖

在已跑的 OpenWrt 里（或从 initramfs 里）：

```sh
cat /proc/mtd
# 应看到 5 个分区，mtd2 = "rootfs"，mtd1 = "rootfs_update"
```

---

## 2. 刷入（TFTP 直刷到 rootfs 分区）

### 2.1 准备 TFTP 服务器

Windows 侧用 `tftpd64`/`tftpd-hpa`，根目录指向 releases 目录，绑定 `192.168.1.2`。

### 2.2 CFE 侧加载并写入

```
CFE> ip -addr=192.168.1.1 -mask=255.255.255.0
CFE> r <镜像文件名>
```
CFE 会打印加载到 RAM 的地址（通常 `0x10000000`）和长度。

写入前**务必确认长度 ≤ 61 MiB**（`0x03d00000`）。超出会覆盖后面的 `saf` 分区。

```
CFE> flash -offset=0x03e00000 -size=0x03d00000 0x10000000
```

> ⚠️ **先刷 `rootfs_update`（`0x00100000`）而不是 `rootfs`。** 万一失败，
> 原厂/旧固件仍在 `rootfs` 里，可以从另一槽启动。
>
> ```
> CFE> flash -offset=0x00100000 -size=0x03d00000 0x10000000
> ```

### 2.3 从新槽启动

```
CFE> nvram set boot_hw_partition=1     # 从 rootfs_update 启动
CFE> nvram commit
CFE> reset
```

若串口出现 `ubiblock0_0: created from ubi0:0(rootfs)` 与
`VFS: Mounted root (squashfs filesystem) readonly`，则引导链打通。

---

## 3. 首启后配置

镜像内已带 `uci-defaults`，首次启动会自动：

- `br-lan` = `192.168.1.1/24`
- 2.4 GHz AP：SSID `OpenWrt-TEWA1000G`，无密码，绑在真正支持 2.4G 的
  BCM43217 射频上（BCM4352 5 GHz 核在本板不工作，脚本会自动跳过它）

连接方式（三选一）：

1. **Wi-Fi**：搜 `OpenWrt-TEWA1000G` 直接连，浏览器开 `http://192.168.1.1`
2. **有线**：接任意 LAN 口（`br-lan` 已桥接 `eth0`）
3. **串口**：`ttyS0` 115200 8N1

首次进 LuCI 建议立刻：

```sh
# 1) 改 Wi-Fi 密码
uci set wireless.tewa.key='your-password'
uci set wireless.tewa.encryption='psk2'
uci commit wireless && wifi reload

# 2) 改 root 密码
passwd
```

---

## 4. 装 kmod 包（离线 / 局域网源）

镜像内 `/lib/firmware/b43/` 已有 155 个固件，`kmod-b43` 已内建。
其余模块用 release 里的 `packages/` 目录：

### 4.1 离线单包装

```sh
apk add --no-network --allow-untrusted --force-non-repository /tmp/kmod-dummy-*.apk
modprobe dummy
ip link show dummy0
```

### 4.2 局域网 HTTP 源

PC 侧：
```powershell
python -m http.server 8000 --directory .\packages
```

设备侧：
```sh
mkdir -p /etc/apk/repositories.d
echo "http://192.168.1.2:8000/packages/packages.adb" > /etc/apk/repositories.d/local.list
apk update
apk add kmod-tun
```

### 4.3 vermagic 校验（务必先做）

```sh
apk info -a kmod-dummy | head -5     # 看依赖的 kernel 版本
cat /proc/version                     # 6.12.120
```
两者必须都是 `6.12.120`，否则 `insmod` 会报
`version magic '6.12.120 SMP mod_unload aarch64' should be ...`。

---

## 5. 回滚 / 救砖

### 5.1 软回滚（设备还能进 CFE）

```sh
CFE> nvram set boot_hw_partition=0
CFE> nvram commit
CFE> reset
```
即回到另一个槽（原厂或旧 OpenWrt）。

### 5.2 恢复到原厂固件

原厂镜像在本项目里保存为 `mtd4_full.bin`（`0x3d00000` = 61 MiB，
即 `rootfs` 分区全镜像，MD5 见 `MANIFEST.txt`）。

```
CFE> ip -addr=192.168.1.1 -mask=255.255.255.0
CFE> r mtd4_full.bin
CFE> flash -offset=0x03e00000 -size=0x03d00000 0x10000000
CFE> nvram set boot_hw_partition=0
CFE> nvram commit
CFE> reset
```

### 5.3 恢复到已验证可用的 v12

`owrt_v12_image.bin`（同样 61 MiB）刷法同上，把文件名换掉即可。
这是本项目验证过的"已知良好"状态，是最稳的回退点。

### 5.4 硬救砖（CFE 都进不去）

BCM6856 的 NAND 在板上，需要：

1. 串口接 `ttyS0`（115200）
2. 上电时短接 NAND 的 `CS`/`WP`（板上有测试点）阻止 CFE 从 Flash 启动
3. CFE 会进入"无 Flash"模式，此时用 `flash` 命令写回 `mtd4_full.bin`

> **这一步有物理风险。** 建议先把 `mtd4_full.bin` 与 `owrt_v12_image.bin`
> 各存三份（本机、网盘、U 盘），再考虑动硬件。

---

## 6. 已知限制

| 项 | 状态 |
|---|---|
| 有线 `eth0` TX | 未打通（XRDP TX ring 初始化未完成，只能收不能发） |
| BCM4352 5 GHz | 内核报 `FOUND UNSUPPORTED PHY (Analog 12, Type 11 (AC), Revision 1)`，不可用 |
| 2.4 GHz (BCM43217) | **可用**，已在第 34 轮真机验证扫到 9 个周边 SSID |
| `reboot -f` | 可用，能稳定回到 CFE |
| GPON 光口 | `gpon-diag` 可枚举，数据面未验证 |
| `rootfs_data` 持久化 | 依赖 `rootfs`/`rootfs_update` 去 `read-only`，本轮已放开 |

---

## 7. 参考文件清单

| 文件 | 说明 |
|---|---|
| `openwrt-bcm4908-generic-tianyi_tewa-1000g-cfe.ubi.bin` | 正式 CFE 可启动镜像 |
| `openwrt-bcm4908-generic-tianyi_tewa-1000g-initramfs.bin` | 纯 RAM 验证镜像 |
| `bcm6856-tewa-1000g.dtb` | 设备树 |
| `packages/` | 全部 kmod 与用户包 + `packages.adb` 索引 |
| `MANIFEST.txt` | 所有文件的大小、MD5、SHA256 |
| `mtd4_full.bin` | 原厂 61 MiB 全镜像（回滚用） |
| `owrt_v12_image.bin` | 已验证良好状态（回滚用） |

---

## 附录 A — 正式 UBI 镜像卷表（verify-ubi.py 实测，BAD=0）

镜像 `openwrt-bcm4908-generic-tianyi_tewa-1000g-cfe.ubi.bin`

```
size              13,107,200 bytes = 12.50 MiB = 100 PEB
PEB size          131072 (128 KiB)
VID header offset 2048   (aligned 2048)
data offset       4096
image_seq         0x04dcfb26   (与原厂 mtd4 一致)
erasesize / LEB   126976
```

| vol_id | 卷名 | PEB 数 | 类型 | 作用 |
|---|---|---|---|---|
| 0x0 | `rootfs` | 38 | dynamic | squashfs 根文件系统（ubiblock0_0） |
| 0x1 | `METADATA` | 1 | dynamic | CFE 目录卷（`committed` / `cferam.000` / `squash`） |
| 0x2 | `METADATACOPY` | 1 | dynamic | CFE 目录卷副本（与 0x1 逐字节相同） |
| 0x3 | `rootfs_data` | 1 | dynamic, `flags=0x01` | **autoresize**，首启格式化 UBIFS，配置与 `apk add` 结果持久化 |
| 0xa | `filestruct_full.bin` | 41 | **static** | CFE 引导 paylaod 容器 |
| 0x7fffefff | (布局卷) | 2 | internal | UBI vtbl，copy_flag=1/2 |

### filestruct_full.bin 内部 5 条记录

记录格式：`u32 total_len | u32 flags | u32 data_len | u32 tag_crc | name\0 | data | u32 image_crc`

- `tag_crc`   = CRC-32/reflected(poly 0xEDB88320, init 0xFFFFFFFF, **xorout 0**) over 头 12 字节
- `image_crc` = 同一算法 over `name\0 + data`

| 顺序 | 名称 | data 长度 | flags | 说明 |
|---|---|---|---|---|
| 1 | `96856.dtb` | 7,162 | 0x12 | 本机 DTS 编译产物（CFE 按文件名查找，故沿用原名） |
| 2 | `cferam.000` | 1,470,060 | 0x13 | 原厂第二阶段 loader（AArch64，未改动） |
| 3 | `vmlinux.lz` | 3,608,557 | 0x13 | 我们的 6.12.120 内核 v0.7（`BRCM` 头 + lzma_alone，MD5 `8fc8bf1d8798ae1248522c8ea2622aea`） |
| 4 | `image_ident` | 72 | 0x14 | `@(#) $imageversion: Tianyi_V1.0.2 $` ×2 |
| 5 | `image_version` | 14 | 0x16 | `Tianyi_V1.0.2\n` |

> CFE 从 `METADATA` 卷读到 `committed` / `cferam.000` / `squash` 三条目录项后，
> 到静态卷 `filestruct_full.bin` 按名取出 dtb、cferam、vmlinux.lz 并引导。
> 这与 OpenWrt 官方 `Build/bcm4908img` 的 JFFS2 bootfs 方案**不同**，故本机型使用
> 自定义 `Build/tianyi-cfe`（`scripts/tewa-cfe-pack.py`）打包。

---

## 附录 B — 用 sysupgrade 刷入（有系统时）

`target/linux/bcm4908/base-files/lib/upgrade/platform.sh` 已加入 `ubi-full` 路径
（`platform_expected_image()` 认 `tianyi,tewa-1000g`，`platform_identify()` 读
`UBI#` 头部并按 filestruct 判定）。

```sh
# 1) 上传镜像到 /tmp
scp openwrt-bcm4908-generic-tianyi_tewa-1000g-cfe.ubi.bin root@192.168.1.1:/tmp/

# 2) 保留配置升级（rootfs_data 卷不动）
sysupgrade -v /tmp/openwrt-bcm4908-generic-tianyi_tewa-1000g-cfe.ubi.bin

# 3) 完全干净（丢弃 rootfs_data）
sysupgrade -n -v /tmp/openwrt-bcm4908-generic-tianyi_tewa-1000g-cfe.ubi.bin
```

sysupgrade 只会写 `rootfs_update`（`0x00100000..0x03d00000`，61 MiB）或
`rootfs`（`0x03e00000..0x07b00000`，61 MiB）中的一个槽位，**另一个槽位保持原样**，
因此任何一次刷写都留有回退路径。12.50 MiB 的镜像远小于 61 MiB 槽位。

---

## 附录 C — 纯 RAM 试跑（不写 Flash）

```
CFE> ip -addr=192.168.1.10 -mask=255.255.255.0
CFE> r openwrt-bcm4908-generic-tianyi_tewa-1000g-initramfs.bin
CFE> go 0x10000000
```

- 镜像 27,817,992 B（26.53 MiB，v0.7）< CFE TFTP 的 32 MiB 上限。
- 该镜像内含完整 squashfs（`hsqs` @13,051,295）与 cpio trailer @26,534,028，
  启动后直接得到可用的 OpenWrt 运行环境，**所有改动都在 RAM 里，断电即复原**。
- 串口：`ttyS0` 115200 8N1；登录后 `ifconfig br-lan` 应为 `192.168.1.1`。

---

## 附录 D — U-Boot 侧活体 CFE-RAM TX 抓取（下一步打通 eth0 TX）

脚本：`D:\UserData\666\_patch\uboot_dump_cferam_tx.py`（13,180 B）

```powershell
python D:\UserData\666\_patch\uboot_dump_cferam_tx.py --dry-run
python D:\UserData\666\_patch\uboot_dump_cferam_tx.py --port COM3 --server-ip 192.168.1.10
```

流程：

1. 串口连 CFE，按提示自动回 `ty`，进入 `CFE>`。
2. `ip -addr=` / `ip -mask=` 设好网络，`r u-boot-512M-0x10000000.bin` TFTP 拉到 `0x10000000`。
3. `go 0x10000000` 进入 U-Boot，等 `=>` 提示符。
4. `help` 探测可用命令（`md.l` / `md.b` / `crc32` / `base`），据此选读取方式。
5. 在 `0x01000000 .. 0x0116d9a8`（1,462 KiB，即 cferam.000 的加载区间）内
   按 `0x4000` 分块 `md.l` 读回，扫描 ASCII 标签 `cpu_tx_ring_init`。
6. 以命中点为中心 ±`0x1000` 截取 4 KiB 机器码，写 `D:\UserData\666\_patch\cferam_tx_live.bin`，
   并生成 `.map` 边车记录 `tag@偏移 base=地址 len=长度`。

若标签未命中，脚本回退抓取 `0x011AA4C0`（DTS `reserved-memory` 里 XRDP CPU-RX ring 表地址，
1024 项 × 步长 `0x840`）。产出的 4 KiB 可直接反汇编，定位 `cpu_tx_ring_init` 的调用者，
从而推进 U-Boot 网络栈与 Linux `eth0` TX 的打通。

---

## 附录 E — 已知限制

| 项目 | 状态 |
|---|---|
| `eth0` TX | 未打通（RX 正常，DMA ring 已枚举） |
| BCM4352 (5 GHz, AC) | `FOUND UNSUPPORTED PHY (Analog 12, Type 11, Revision 1)`，b43 不支持，`phy0` 不可用 |
| BCM43217 (2.4 GHz, N) | 正常，`phy1`，firmware 784.2，可扫到周边 9 个 SSID |
| 默认 Wi-Fi | SSID `OpenWrt-TEWA1000G`，无密码，桥接 `br-lan`，首次启动由 `99-tewa-wifi` 按能力探测射频 |
| `reboot -f` | 可原生软重启回 CFE |
| `gpon-diag` | 仅枚举，未做业务层 |
| 包管理 | apk 3.0.5（`CONFIG_USE_APK=y`），无 opkg |
| vermagic | `6.12.120 SMP mod_unload aarch64`，apk 安装 kmod 无需 `--force-depends` |
| `nvram` / `saf` / `data` 分区 | 仍为 `read-only;`（防变砖） |

---

## 附录 F — v0.7 `eth0` 验收项（出厂对账 2026-12-07）

> 本附录只新增**只读验收命令**，不改变上文任何双槽刷写 / 回滚流程。

v0.7 内核（`bcm6856_xrdp_eth.c` `DRV_VERSION "v0.7.0"`）在 `eth0` 上加入了
CPU-TX 8-slot ring、`82c00800` handshake 与双格式自动探测
（`tx_fmt=A|B`，见串口 `XRDP v0.7 PROBE: LOCKED format ...`）。
纯 RAM 启动（`initramfs.bin`，27,817,992 B < 32 MiB）后，按顺序做以下只读检查：

```sh
# 1) 驱动已注册（v0.7 标志必须出现）
dmesg | grep -i 'BCM6856 XRDP eth0 registered'
#   期望: ... v0.7.0 ... CPU-TX 8-slot ring + 82c00800 handshake, autoprobe tx_fmt=?

# 2) 双格式探测结论（A=LE tx_cmd4, B=CFE BE staging）
dmesg | grep 'XRDP v0.7 PROBE'
#   期望: LOCKED format A 或 B；若 neither format moved GTPKT → TX 仍未打通，记录 FAIL

# 3) 接口链路与统计（纯只读，不发包）
ip -s link show eth0
cat /sys/class/net/eth0/statistics/rx_packets
cat /sys/class/net/eth0/statistics/tx_packets
#   v0.7 判据: RX 持续增长且 GTPKT 增量>0；TX 计数是否增长取决于格式探测是否锁定

# 4) CFE-TX 环映射（只读寄存器）
dmesg | grep 'XRDP CFE-TX ring'
#   期望: ring@82c40780 已映射，fifo@82c00800 有值（非 all-zero）
```

验收判定：`eth0 registered` + `PROBE LOCKED (A|B)` + `RX>0` 三项为 v0.7 PASS；
`TX` 计数增长为额外的强 PASS（当前硬件本轮仍以 RX 已验证、TX 探测为已知限制）。
任何一步失败都不要写 Flash —— 按第 1.1 节断电即恢复，回到上文双槽回滚流程。
| `rootfs` / `rootfs_update` | 已放开 `read-only;`，供 `rootfs_data` 持久化 |
