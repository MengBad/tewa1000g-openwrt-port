# TEWA-1000G（BCM6856）U-Boot 链式引导与规范刷机指南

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

## 二、零风险启动 U-Boot（不写任何 Flash）

### 方式 A：使用一键脚本（推荐）

将电脑网口设为与 CFE 同网段的静态 IP（如 `192.168.1.100/24`），连接光猫任意 LAN 口并接好 TTL 串口（`115200 8N1`）：

```bash
python openwrt/scripts/uboot_chainload.py \
  --port COM3 \
  --pc-ip 192.168.1.100 \
  --uboot uboot/prebuilt/u-boot-tewa1000g-512M-0x10000000.bin
```

按提示给光猫断电重开，脚本会自动打断进入 `CFE>`，经 TFTP 将 U-Boot 传入 `0x10000000` 并执行 `go 0x10000000`，直到出现 U-Boot `=>` 提示符。断电重启即无损回到原厂 CFE。

### 方式 B：手动 CFE 命令

```text
CFE> loadb n 0x10000000 192.168.1.100:u-boot-tewa1000g-512M-0x10000000.bin
CFE> go 0x10000000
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
