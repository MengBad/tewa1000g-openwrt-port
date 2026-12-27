# TEWA-1000G（BCM6856）U-Boot 链式引导与规范刷机指南（实验性）

> [!WARNING]
> **当前状态：🧪 实验性（尚未实机验证）**
>
> 本文档及配套的 `u-boot-tewa1000g-512M-0x10000000.bin`、`uboot_chainload.py`、`uboot_full_boot.py`、FIT 打包脚本目前**仅通过离线编译、`mkimage` FIT 校验与脚本语法检查，尚未在真实 TEWA-1000G 串口上跑通验证**。
>
> 已知待真机实测与修正的高风险点：
> 1. 天邑原厂 `CFE>` 命令行实际支持的内存加载指令（`loadb` vs `load -raw -addr=... -tftp`）需实机确认；
> 2. `go 0x10000000` 跳转 U-Boot 时的异常等级（EL2/EL1）、Cache/MMU 状态与串口输出需实机确认；
> 3. 原厂 Linux `4.1.51` 内核依赖 CFE 动态注入的 DTB `reserved-memory`（RDP 预留内存）与 NVRAM 参数，直接由 U-Boot `bootm`/`booti` 传递静态 `96856.dtb` 可能卡在 `Starting kernel ...` 或触发驱动初始化失败；
> 4. U-Boot 路径下的 `bootargs`（`ubi.mtd=5` 与 `mtdparts`）需结合真机启动日志微调。
>
> **如需稳定可用的日常刷机方案，请直接使用已实机冷启动验证的[原厂 CFE + `/dev/mtd5` 双槽刷机指南](OPENWRT_FLASH_GUIDE.md)（对应 Release `v1.0.0`）。**

> [!CAUTION]
> **铁律：严禁覆写原厂 CFE（`mtd0` / `mtd3`）及 `Vol 10`（`cferam.000`）！**
>
> Broadcom BCM6856 的 DDR3 内存训练代码（`MemsysInit / Shmoo`）位于原厂 `CFE-ROM` 中，主线 U-Boot 不包含闭源 DDR3 训练逻辑。
> - **禁止**将 U-Boot 刷入 `mtd0` / `mtd3`（会直接导致 DDR 无法初始化、死机变砖）。
> - **禁止**对运行中的 `Vol 10`（`filestruct_full.bin` / `cferam.000`）单独使用 `ubiupdatevol` 覆盖（会破坏 CFE-ROM 的静态卷校验，导致停在 `TRY1 -> NAN3 -> UBI! -> NAN8 -> DIE0`）。
> - **安全架构**：原厂 CFE 永久保留在 `mtd0`，由 CFE 完成 DDR3 初始化后再**链式加载 U-Boot 至 RAM `0x10000000`**；OpenWrt `21.02.7`（Linux `4.1.51`）固件继续严格走 **A/B 双槽隔离（仅刷写备槽 `/dev/mtd5`）**，原厂槽位 `/dev/mtd4` 永久保底。

---

## 一、架构与安全性说明

```text
通电启动
  └─▶ mtd0 原厂 CFE-ROM（永久不动，负责 DDR3 训练与硬件自检）
        ├─▶ 正常启动 ──▶ A/B 双槽：
        │                 • Slot 0 (mtd4)：原厂电信系统（永久保留，随时一键回退）
        │                 • Slot 1 (mtd5)：OpenWrt 21.02.7 (Linux 4.1.51) 全硬件系统
        └─▶ 串口按 ty ──▶ CFE> 命令行
                          └─▶ loadb n 0x10000000 → go 0x10000000（纯内存零写入）
                                └─▶ 上游主线 U-Boot 2025.10（512MB RAM / NAND / MTD / UBI / FIT / booti / bootm）
```

### U-Boot 预编译产物信息（纯上游 GPL `u-boot-2025.10`）

| 项目 | 参数 |
| :--- | :--- |
| 产物路径 | [`uboot/prebuilt/u-boot-tewa1000g-512M-0x10000000.bin`](../uboot/prebuilt/u-boot-tewa1000g-512M-0x10000000.bin) |
| 版本基线 | 上游主线 `U-Boot 2025.10`（`bcm96856_tewa1000g_defconfig`） |
| 加载与运行地址 | `TEXT_BASE=0x10000000`，`SYS_INIT_SP=0x11000000`（避开 CFE 低地址段） |
| 内存配置 | `512 MB`（`0x20000000`，已修正上游默认 `128 MB` 限制） |
| 环境变量存储 | `CONFIG_ENV_IS_NOWHERE=y`（**绝不写入 Flash NVRAM/CFE**） |
| 已启用规范能力 | `booti`、`bootm`、`FIT`、`LZMA`、`fdt`、`nand`、`mtd`、`ubi`、`ubifs`、`md5sum`、`hush` |

---

## 二、完整端到端 U-Boot 闭环流程（从零到 OpenWrt 启动，全程不碰 CFE）

> 下面 4 步可从头到尾完整跑完：利用原厂 CFE 完成 DDR3 训练与千兆 TFTP 预加载 → 进入 U-Boot `2025.10` → U-Boot 校验 FIT SHA256 并动态注入 `bootargs` → 拉起 Linux `4.1.51` + OpenWrt `21.02.7`（挂载备槽 `/dev/mtd5`）。**全程零写入 `mtd0`/`mtd3`/`mtd4`/`Vol 10`**。

### 第 1 步：准备 OpenWrt `21.02.7` 备槽系统（仅写 `/dev/mtd5`，原厂 `mtd4` 永不动）

如果你尚未刷入备槽 OpenWrt，先按标准双槽流程完成 `mtd5` 写入（已刷好可跳过）：

```bash
python openwrt/scripts/extract_from_stock.py --host 192.168.1.1 --pc-ip 192.168.1.2
bash openwrt/scripts/build_owrt_image.sh
python openwrt/scripts/inject_ubi_image.py --base backups/mtd4_full.bin --squashfs work/owrt_v13.squashfs --out work/owrt_mtd5_image.bin
python openwrt/scripts/flash_mtd5.py --image work/owrt_mtd5_image.bin --host 192.168.1.1 --pc-ip 192.168.1.2
```

### 第 2 步：从本地 `mtd4_full.bin` 备份离线提取内核与 DTB（不接触光猫）

```bash
python uboot/scripts/extract_kernel_from_mtd4.py \
  --mtd4 backups/mtd4_full.bin \
  --out-dir work/uboot_boot
```

输出验证通过的 `work/uboot_boot/Image`（ARM64 内核）、`vmlinux.lz` 与 `96856.dtb`（`0xd00dfeed`）。

### 第 3 步：打包带 SHA256 校验的标准 U-Boot FIT 镜像（`.itb`）

在 WSL2 / Linux 下执行（需安装 `u-boot-tools`、`device-tree-compiler`、`xz-utils`）：

```bash
bash uboot/scripts/build_fit_image.sh work/uboot_boot work/uboot_boot/tewa1000g-4.1.51-openwrt.itb
```

脚本会使用 [`uboot/scripts/tewa1000g-4.1.51.its`](../uboot/scripts/tewa1000g-4.1.51.its) 生成带 `sha256` 校验的标准 FIT 镜像并用 `mkimage -l` 打印校验清单。

### 第 4 步：一键全自动跑完 U-Boot 链式引导至 OpenWrt 启动

将电脑网口设为与 CFE 同网段静态 IP（如 `192.168.1.100/24`），连接光猫 LAN 口与串口（`115200 8N1`）：

```bash
# FIT 模式（推荐：U-Boot 自动校验 SHA256 后 bootm 0x04000000）
python openwrt/scripts/uboot_full_boot.py \
  --port COM3 \
  --pc-ip 192.168.1.100 \
  --uboot uboot/prebuilt/u-boot-tewa1000g-512M-0x10000000.bin \
  --fit work/uboot_boot/tewa1000g-4.1.51-openwrt.itb \
  --rootfs-mtd 5
```

> 也可不打包 FIT，直接用分离内核模式（U-Boot 执行 `booti 0x04000000 - 0x08000000`）：
> ```bash
> python openwrt/scripts/uboot_full_boot.py \
>   --port COM3 --pc-ip 192.168.1.100 \
>   --image work/uboot_boot/Image --dtb work/uboot_boot/96856.dtb --rootfs-mtd 5
> ```

如果只需要停在 U-Boot `=>` 命令行做底层诊断，使用：

```bash
python openwrt/scripts/uboot_chainload.py --port COM3 --pc-ip 192.168.1.100
```

---

## 三、在 U-Boot 下进行规范只读检查与引导

进入 `=>` 后可执行标准 U-Boot 命令（以下均为只读或纯内存操作）：

```text
# 查看内存与板级信息（应显示 512 MiB）
=> bdinfo

# 探测片上 256MB Broadcom NAND
=> nand info
=> mtd list

# 从 RAM 引导标准 ARM64 内核或 FIT 镜像（需提前经 CFE loadb 传至 RAM）
=> booti <kernel_addr> - <fdt_addr>
=> bootm <fit_addr>
```

---

## 四、OpenWrt 21.02.7（Linux 4.1.51）完整构建与安全刷机

U-Boot 负责规范的内存引导与底层 NAND/UBI 诊断；日常刷入 OpenWrt `21.02.7`（Linux `4.1.51`）请严格遵循 **A/B 双槽隔离流程**（仅写 `/dev/mtd5`，不动 `mtd0`/`mtd3`/`mtd4`）：

1. **提取自有原厂驱动与备份**：
   ```bash
   python openwrt/scripts/extract_from_stock.py --host 192.168.1.1 --pc-ip 192.168.1.2
   ```
2. **组装 OpenWrt 21.02.7 完整 SquashFS（含中文 LuCI + 33 个 GPL 4.1.51 kmod）**：
   ```bash
   bash openwrt/scripts/build_owrt_image.sh
   ```
3. **注入 UBI 镜像并整分区安全刷入备槽 `/dev/mtd5`（带 100% 读回 MD5 校验）**：
   ```bash
   python openwrt/scripts/inject_ubi_image.py --base backups/mtd4_full.bin --squashfs work/owrt_v13.squashfs --out work/owrt_mtd5_image.bin
   python openwrt/scripts/flash_mtd5.py --image work/owrt_mtd5_image.bin --host 192.168.1.1 --pc-ip 192.168.1.2
   ```
4. **安全切槽（随时可 `--slot 0` 秒回原厂）**：
   ```bash
   python openwrt/scripts/cfe_switch_boot.py --port COM3 --slot 1
   ```

---

## 五、从源码复现编译 U-Boot

```bash
bash uboot/build_uboot.sh
```

脚本会自动拉取上游 `u-boot-2025.10.tar.bz2`，应用 [`uboot/patches/0001-bcm96856-tewa1000g-512m-ram.patch`](../uboot/patches/0001-bcm96856-tewa1000g-512m-ram.patch) 与 [`uboot/configs/bcm96856_tewa1000g_defconfig`](../uboot/configs/bcm96856_tewa1000g_defconfig)，交叉编译输出至 `uboot/prebuilt/u-boot-tewa1000g-512M-0x10000000.bin`。
