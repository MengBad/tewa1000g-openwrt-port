# TEWA-1000G 主线 Linux 6.12 移植 — 最终交付报告

**目标设备**：天邑 TEWA-1000G（Broadcom BCM6856 / TY968560D9CT，ARM64 双核 Cortex-A53）
**内核**：Linux 6.12.120（mainline，非 OpenWrt 树）
**引导方式**：纯 RAM 引导，**零 Flash 写入**
**报告日期**：2026-12-06
**最后验证镜像**：`Image` 26359816 B（25.14 MiB），MD5 `2685d18ffd5ec94b2c3370ce3b403ade`
**设备树**：`bcm6856-tewa-1000g.dtb` 7046 B，MD5 `72392d8642177bce8d8b5a44eb8c9364`

---

## 1. 硬件支持矩阵

### 1.1 已实机验证通过

| 子系统 | 状态 | 实机证据（boot29.log 等） |
|---|---|---|
| **CPU 双核 SMP** | ✅ 通过 | `smp: Brought up 1 node, 2 CPUs` / `SMP: Total of 2 processors activated.` / `CPU1: Booted secondary processor 0x0000000001`。用 `spin-table @ 0xfff8`（原厂 CFE 1.0.38-163.156 无 EL3 PSCI/ATF 处理器，故 `/delete-node/ &{/psci}`） |
| **串口控制台** | ✅ 通过 | `ttyS0` @ 115200n8，`CONFIG_SERIAL_BCM63XX`（`# CONFIG_SERIAL_8250 is not set`，否则 8250 抢注 ttyS0 会导致控制台静默） |
| **内存** | ✅ 通过 | `Memory: 409196K/524288K available`（512 MB，其中 40 MiB XRDP FPM 池 + 2.125 MiB CFE RX 池 + 64 KiB spin-table 页被 `no-map` 保留） |
| **NAND 只读** | ✅ 通过 | `nand: Micron MT29F2G08ABAGAWP` / `256 MiB, SLC, erase size: 128 KiB` / `5 fixed-partitions partitions found`；`mtd0 nvram 1 MiB`、`mtd1 rootfs_update 61 MiB`、`mtd2 rootfs 61 MiB`、`mtd3 saf 128 MiB`、`mtd4 data 4 MiB`，**全部 `read-only;`** |
| **软复位** | ✅ 通过 | `syscon-reboot` 绑 `wdt0: syscon@ff800480`，`offset=0x0c` → 写 1 到 `0xff80048c` 立即回 CFE（`reboot -f` 实测直回 CFE 提示符） |
| **USB 2.0 主机（EHCI×2 / OHCI×2）** | ✅ 通过 | `ehci-platform 8000c300.usb`（irq 21）、`8000c500.usb`（irq 22）、`ohci-platform 8000c400.usb`（irq 24）、`8000c600.usb`（irq 25）全部 `USB 2.0 started, EHCI 1.00`，分配 bus 1..4 |
| **USB 3.0 主机（xHCI）** | ✅ 通过 | `xhci-hcd 8000d000.usb`（irq 23），`Host supports USB 3.0 SuperSpeed`，`hcc params 0x0250f17d hci version 0x100`。注意：`USB2 root hub has no ports` —— 该 SoC 的 xHCI 只暴露 SuperSpeed 口，USB2 口由 EHCI/OHCI 承担，属正常拓扑 |
| **USB PHY** | ✅ 通过 | `brcmstb-usb-phy 8000c200.usb-phy` probe 成功（`brcm,bcm4908-usb-phy` 兼容串）。CFE 冷复位后 USB 块未上电，由 `power-domains = <&pmb BCM_PMB_HOST_USB>` 经 PMB keyhole 上电，避免首个 `usb_init_ipp()` 读 `0x8000c200` 触发 synchronous external abort |
| **USB 主机侧网卡** | ✅ 编译内置 | `rndis_host` / `cdc_ether` / `cdc_ncm` / `ax88179_178a` / `usb-storage` / `uas` / `usbhid` 全部注册 |
| **PCIe0（5 GHz 槽）** | ✅ 通过 | `brcm-pcie 80040000.pcie: link up, 5.0 GT/s PCIe x1 (!SSC)`；端点 `pci 0000:01:00.0: [14e4:4360] type 00 class 0x028000`；`bcma-pci-bridge` 识别 `chip id 0x4352, rev 0x03`，5 个 core（ChipCommon / IEEE 802.11 / ARM CR4 / PCIe Gen2 / USB 2.0 Device） |
| **PCIe1（2.4 GHz 槽）** | ✅ 通过 | 端点 `[14e4:a8db]`，`b43-phy1: Broadcom 43217 WLAN found (core revision 30)` |
| **PCIe 控制器** | ✅ 通过 | `brcm,bcm6856-pcie` 新条目；`bcm6856 pre-setup: rev=0x0321`、`post-setup: misc=0x70263480`（含 `SCB_ACCESS_EN`，`SCB0_SIZE=14`=512 MB）、`IB MEM 0x0..0x1fffffff`、`rgr1(0x9210)=0x00000000`（该 SoC 不写 RGR1_SW_INIT_1，避免未验证寄存器） |
| **2.4 GHz WiFi（BCM43217）** | ✅ 通过 | `b43-phy1: Found PHY: Analog 9, Type 4 (N), Revision 17` / `Found Radio: Manuf 0x17F, ID 0x2057, Revision 14, Version 1`；`iw dev wlan0 scan` 扫出 8+ 个真实 SSID（含 `Ciallo` -33 dBm）；SPROM 由 `sprom_tewa1000g.c` 兜底（`fem.ghz2.extpa_gain=2` 走 IPA 增益表，根除 `No 2GHz EPA gain table available`） |
| **DMA（b43）** | ✅ 通过 | Milestone 2D 修复：`pcie-brcmstb.c` 的 `set_inbound_win_registers()` 对 BCM6856 也写 `PCIE_MISC_UBUS_BAR1_CONFIG_REMAP` 的 `ACCESS_EN`（`base+0x40ac`，实证来自厂商 `bcm_pcie_hcd.ko` 反汇编 `0x1d54-0x1d80`）。此前缺这一步导致 `Fatal DMA error: 0x00001000`（`DMA0_REASON` bit12 = descriptor-read error）永久降级 PIO |
| **I2C（光模块）** | ✅ 通过 | `i2c0: i2c@ff802100`（`brcm,brcmper-i2c`，`GIC_SPI 83`）；`brcmstb-i2c ff802100.i2c: i2c0@100000hz registered in interrupt mode` |
| **光模块诊断** | ✅ 通过 | `gpon-diag` 读出 `Vendor name: "SCTY"` / `Vendor PN: "GPON_28L95"` / `Date code: "GP41A08R"` / `Temperature: 30.56 C` / `Supply voltage: 3.2614 V` / `TX_DISABLE=1` / `RX_LOS=0`，Alarm/Warn 位全部正确 |
| **XRDP 以太网 RX** | ✅ 通过 | `eth0` 注册成功；1024 槽大端描述符环正确解析；`UNIMAC MIB GRPKT` 真实递增（`0xc89a → 0xc89b`），收到真实 IPv4 帧（937 B，ethertype `0800`），FPM 池（`0x0e000000`，32 MiB）描述符也能正确解析 |
| **XRDP 以太网 TX** | ⚠️ 未打通 | 见 §1.3 |

### 1.2 开源边界（明确不支持，附技术原因）

| 项目 | 状态 | 原因（可复核） |
|---|---|---|
| **5 GHz WiFi（BCM4352 / BCM4360）** | ❌ 不支持 | `b43-phy0 ERROR: FOUND UNSUPPORTED PHY (Analog 12, Type 11 (AC), Revision 1)` → `probe with driver b43 failed with error -95`。AC PHY 支持在 `drivers/net/wireless/broadcom/b43/Kconfig:152` 的 `CONFIG_B43_PHY_AC` 里被 `depends on ... && BROKEN` 锁死，标准 Kconfig 路径取不到 `=y`。`brcmfmac` 是 FullMAC 且其 PCIe ID 表（`brcmfmac/pcie.c:2683-2719`）不含 `0x4360`/`0x4352`。**5 GHz 射频在本项目内不可用。** |
| **ISP GPON 数据面（OMCI / PLOAM / GEM 端口）** | ❌ 不支持 | 依赖 Broadcom 闭源 `rdpa`/`bcm_otp`/`gpon_drv` 栈与授权微码，主线无对应子系统。本项目的 XRDP 驱动只碰 CPU-RX/CPU-TX 通道，不做 PON 注册。 |
| **XRDP CPU-TX** | ⚠️ 诊断完成，未闭环 | 见 §1.3，已定位到 Runner 状态层，非编码问题。 |
| **以太网交换（5 口 GbE）** | ⚠️ 未接入 | 交换机在 XRDP 内部由 Runner 微码驱动，主线无 DSA/switchdev 绑定；`eth0` 是 CPU 通道，不是交换口。 |

### 1.3 XRDP 以太网实测状态（诚实结论）

**RX 完全可用**：`rx_packets > 0`，真实帧可解析，MIB 计数真实递增。

**TX 未打通**，且已把问题收敛到唯一一个未解点。完整证据链（全部来自磁盘上的厂商源码，非猜测）：

1. **门铃地址与值已确认正确**。`xrdp/rdd_data_structures.h:164-168`：
   ```c
   static inline void rnr_regs_cfg_cpu_wakeup_set(uint8_t rnr_id, uint8_t thread_num)
   { writel(thread_num, RNR_REGS_ADDR_CORE0 + 0x4); }
   ```
   `rdd_data_structures.h:24-29` 的 BCM6856 分支只定义**一个**基址 `RNR_REGS_ADDR_CORE0 = 0x82d00000`（没有 Core1/Core2 变体），`bcmbca_xrdp_api.c:19` 的线程号就是 `1`。即门铃 = 单次写 `1` 到 `0x82d00004`。

2. **boot29 实测：写进去了，但从不自清零**。
   ```
   XRDP CFE-TX wakeup@82d00004 before=00000000 wrote=00000001 after=00000001 late=00000001
   XRDP CFE-TX GTPKT before=0000cce2 after=0000cce2 late=0000cce2 (delta=0)
   ```
   描述符本身与 CFE 自己留下的完全同构（`before=00000000/4180002e/14001000/20000000` → `after=00000000/4180003c/14001000/20000000`，仅 `w1` 低 16 位变帧长），所以 PD 编码也不是问题。

3. **`rdp_runner_core_addr[0] = 0x82c00000`**，从 `xrdp/data_path_6856.c:26` 全表唯一的 `ACCESS_LOG_OP_SET_CORE_ADDR` 元组 `{ 0x5c00000, 0x0 }` 解出（`access_logging.h` 的 `addr:24 / op:4 / size:4` 布局，`addr_used = addr + 0x82000000`；`op = 5`）。按 rdpa 布局，BBH TX PD 应在 `0x82c00050`、BB 目标表在 `0x82c000dc`、egress 计数在 `0x82c00180` —— boot29 读这三处**全为 0**，说明该布局在本机未被使用；CFE 实际使用的是 `0x82c40780` 的 16 字节 PD 环。

4. **`0x82c00800` 不是 TX 门铃**，而是 `RDD_SRAM_PD_FIFO_PTR(0)`（CPU-RX 描述符 FIFO），被 `cpu_ring_read_packet()`/`GetPdFromRamFifo()` 以 4 字步进消费。2H/2I 反复翻转它是无效动作。

5. **剩余未解点**（v0.5.3 已加入只读探测去区分）：
   - (a) Runner 核被停住，没有任何线程会读命令寄存器；
   - (b) Runner 在跑（RX 描述符持续到达），但它的 CPU-TX 线程轮询的环游标存在我们没写的偏移。

   v0.5.3 每次发送后轮询 `RNR_CFG_CPU_WAKEUP` 2 ms 并打印 `consumed=0/1`；同时在 `open()` 与首包发送后各打印一次 `0x82d00000..0x82d0003c`（含 `PC_STS@0x5c`）与 `0x82c40700..0x82c40840`。**PC_STS 在两个采样点之间变化 ⇒ (b)；PC_STS 静止 ⇒ (a)。** 全部为只读，不改变任何行为。

   U-Boot 侧同类试验（`uboot/net_port/drivers/net/bcmbca/xrdp/bcmbca_xrdp_rnr_recover.c` 头注释）已记录：CFE 加载了全部 8 个 Runner 核镜像后 `RNR_INST` 被硬件写保护，恢复需 RC 域断电重启 + 完整 `fw_binary_0..7` 微码，而当前树里只有 `fw_binary_0`。在该条件下强写 core0 会破坏正常工作的 PMC 域状态，**比什么都不做更糟**。

---

## 2. 补丁清单（6 个，全部 `patch -p1 --dry-run` 通过）

| # | 文件 | 行数 | 作用 |
|---|---|---|---|
| 0001 | `0001-arm64-head-bcm6856-el1-boot.patch` | 11 | `arch/arm64/kernel/head.S` 单行：`BOOT_CPU_MODE_EL2` → `BOOT_CPU_MODE_EL1`。CFE 以 EL2 交接，不改这一行内核会在早期挂死。**`diff -u` 只有 1 个 `-`/`+` 对。** |
| 0002 | `0002-pmdomain-bcm-pmb-add-bcm6856-indirect-keyhole.patch` | 338 | `drivers/pmdomain/bcm/bcm-pmb.c` 新增 `brcm,bcm6856-pmb`。6856 的 PMB 是 **keyhole 间接寻址**（`PMB_BASE 0xffb20100`，事务地址 = `device*num_regs + word_offset`，`START` 自清零作为完成信号），与 BCM4908 的 `bus*0x20` 直映射二进制不兼容，故不能复用。zone 偏移用 6856 的 `0x80/stride 0x20`（`BPCM_REGS` 布局）。USB = bus 0 / dev 4，PCIe0/1/2 = bus 1 / dev 7/8/9。 |
| 0003 | `0003-pci-brcmstb-add-bcm6856-support.patch` | 229 | `drivers/pci/controller/pcie-brcmstb.c` 新增 `brcm,bcm6856-pcie` 与 `pcie_offsets_bcm6856[]`（`RGR1=0x9210`、`EXT_CFG_INDEX=0x9000`、`EXT_CFG_DATA=0x8000`、`HARD_DEBUG=0x4204`、`INTR2_CPU_BASE=0x4300`）。含两处实机修正：① INTx 只放开 `0x940c = 0x1e`（bit1..4 = INTA..INTD，不碰 bit7），避免 `nobody cared` 中断风暴；② 对 BCM6856 也写 `UBUS_BAR1_CONFIG_REMAP` 的 `ACCESS_EN`，修 b43 `Fatal DMA error: 0x00001000`。 |
| 0004 | `0004-arm64-dts-bcmbca-add-tewa-1000g.patch` | 420 | 新建 `arch/arm64/boot/dts/broadcom/bcmbca/bcm6856-tewa-1000g.dts` + `Makefile` 一行。含 spin-table、5 分区 `read-only`、syscon-reboot、PMB、USB PHY + 5 个 HCD、PCIe0/1/2、I2C0、XRDP、三段 `reserved-memory`。 |
| 0005 | `0005-bcma-tewa1000g-bcm43217-sprom-fallback.patch` | 138 | `drivers/bcma/sprom_tewa1000g.c`（+ `Makefile`/`Kconfig`）：`bcma_arch_register_fallback_sprom()` + `postcore_initcall`，仅对 `BCMA_CHIP_ID_BCM43217` 生效，喂入 440 B SPROM rev11 数据（关键项 `fem.ghz2.extpa_gain=2`，让 `phy_n.c:6477 ipa2g_on=1` 走 IPA 增益表）。 |
| 0006 | `0006-bcm6856-xrdp-eth-diagnostic-driver.patch` | 1734 | `drivers/net/ethernet/broadcom/bcm6856_xrdp_eth.c` v0.5.3（+ `Kconfig`/`Makefile`）。RX 完整可用；TX 诊断完整，含 §1.3 的只读探测。 |

**辅助文件**

- `config-6.12-tewa1000g`（4864 B，127 个 config 行）—— 从实际构建的 `.config` 逐行抽取，可直接 `merge_config.sh` 合并。
- `tools/gpon-diag.c`（12138 B）、`tools/ping.c`（5697 B）—— `-O2 -static -Wall -Wextra -Werror` 零警告通过。

---

## 3. 一键复现构建

### 3.1 前置

```bash
# Ubuntu 22.04/24.04 x86_64
sudo apt-get install -y gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu \
                        build-essential bc bison flex libssl-dev libelf-dev \
                        device-tree-compiler cpio gzip
```

### 3.2 取树与打补丁

```bash
wget https://cdn.kernel.org/pub/linux/kernel/v6.x/linux-6.12.120.tar.xz
tar -xf linux-6.12.120.tar.xz
cd linux-6.12.120

# 依次应用 6 个补丁（顺序不可颠倒：0002 在 0003 之前，0004 依赖 0002/0003 的 compatible 串）
for p in /path/to/mainline_6.12_patches/000*.patch; do
    echo "== $p"
    patch -p1 < "$p" || exit 1
done
```

### 3.3 配置

```bash
# 方式 A：从 defconfig 合并本项目的片段（推荐）
ARCH=arm64 scripts/kconfig/merge_config.sh \
    arch/arm64/configs/defconfig \
    /path/to/mainline_6.12_patches/config-6.12-tewa1000g

# 方式 B：完整 .config（需自行改 CONFIG_INITRAMFS_SOURCE）
# cp /path/to/your/config .config

# 必改项：指向本地 initramfs cpio
scripts/config --set-str INITRAMFS_SOURCE "/abs/path/to/initramfs_612.cpio"

# 强制复核这几项（片段已含，但 merge 后请确认没被 defconfig 覆盖）
scripts/config --set-val  ARM64_VA_BITS 39
scripts/config --disable RANDOMIZE_BASE
scripts/config --disable SERIAL_8250

make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- olddefconfig

# 断言
grep -E '^(CONFIG_ARM64_VA_BITS=39|# CONFIG_RANDOMIZE_BASE is not set|# CONFIG_SERIAL_8250 is not set|CONFIG_SERIAL_BCM63XX=y|CONFIG_SERIAL_BCM63XX_CONSOLE=y)$' .config
```

### 3.4 编译

```bash
make -j$(nproc) ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- \
     Image broadcom/bcmbca/bcm6856-tewa-1000g.dtb
```

产物：
- `arch/arm64/boot/Image` —— **必须 < 32 MiB**（CFE 的 TFTP/加载窗口限制；本项目为 25.14 MiB）
- `arch/arm64/boot/dts/broadcom/bcmbca/bcm6856-tewa-1000g.dtb`

### 3.5 initramfs

initramfs 是纯 RAM 根文件系统，必须用**未压缩的 newc** 格式（gzip 版内嵌后与磁盘 cpio 对不上）：

```bash
cd initramfs_root
find . -mindepth 1 -print0 | cpio -o -H newc --null -R 0:0 > ../initramfs_612.cpio
```

### 3.6 纯 RAM 引导（不写 Flash）

```
# 光猫上电，串口 115200n8 停在 CFE 提示符
CFE> ifconfig eth0 -addr=192.168.1.1 -mask=255.255.255.0
CFE> tftp -r Image -g 192.168.1.2
CFE> tftp -r bcm6856-tewa-1000g.dtb -g 192.168.1.2
CFE> boot -z -elf 0x01000000:Image -dtb 0x02000000:bcm6856-tewa-1000g.dtb
```

> 具体 `boot` 参数随 CFE 版本略有差异，核心是：**只把 Image 与 DTB 载入 RAM 后跳转，全程不调用任何 `flash`/`write` 命令。**

---

## 4. 零 Flash 写入安全说明

本移植从设计上保证**光猫闪存内容在整条流程中不发生任何字节变化**：

1. **引导链路**：Image 与 DTB 经 TFTP 载入 RAM，`boot` 只做跳转。不使用 `flash`、`write`、`erase`、`update` 等任何 CFE 写命令。
2. **分区表硬锁**：DTS 里 5 个分区（`nvram` / `rootfs_update` / `rootfs` / `saf` / `data`）全部带 `read-only;`。这使 MTD 层直接拒绝写请求，即使有程序试图 `mtd write` 也会失败。
3. **无持久化**：根文件系统是 initramfs（内存中），`/tmp` 是 tmpfs。断电即复原，不留痕迹。
4. **只读探测优先**：XRDP/PCIe/PMB 的调试路径一律先读后判。新增的 v0.5.3 探测全部是纯读操作。绝不盲写未验证的寄存器地址 —— 这是本项目多次强调的纪律（早期盲写 `0x82d00004` 之外的候选基址曾导致 Bus Error）。
5. **回退路径**：任何时刻断电重启即回到原厂固件，因为原厂 `rootfs` 分区从未被触碰。

**操作红线**：
- 不接 COM3（保留给原厂调试），使用独立的串口通道。
- 不执行任何 CFE 的 flash 相关命令。
- 不在没有串口日志的情况下盲试新寄存器。

---

## 5. `gpon-diag` 使用说明

源码：`tools/gpon-diag.c`。静态链接 aarch64，无运行时依赖。

```bash
# 编译
aarch64-linux-gnu-gcc -O2 -static -Wall -Wextra -Werror \
    -o gpon-diag tools/gpon-diag.c -lm

# 放入 initramfs
cp gpon-diag initramfs_root/bin/ && chmod 755 initramfs_root/bin/gpon-diag
```

```bash
# 设备上使用（默认 /dev/i2c-0，地址 0x50/0x51）
gpon-diag --all          # 等价于 --id + --ddm + 状态位（默认行为）
gpon-diag --id           # 只读 0x50：Vendor / PN / SN / Date code
gpon-diag --ddm          # 只读 0x51 SFF-8472：温度 / 电压 / 偏置 / 收发光功率
gpon-diag --scan         # 扫描 I2C 总线上的所有地址
gpon-diag -d /dev/i2c-0  # 指定设备节点

# 光口发射控制（谨慎）
gpon-diag --tx-enable    # 清 A2h byte110 bit6（Soft TX_DISABLE）
gpon-diag --tx-disable   # 置 A2h byte110 bit6
```

**实测输出样例**：
```
Vendor name: "SCTY"
Vendor PN: "GPON_28L95"
Date code: "GP41A08R"
Temperature: 30.56 C
Supply voltage: 3.2614 V
TX_DISABLE=1  RX_LOS=0
```

**设计要点**：`sanitize()` 过滤非可打印字节（`0x00`/`0xff` 截断、`<0x20`/`>0x7e` 跳过、去尾空格），解决旧 `i2cscan` 输出 `"SCTY` 乱码的问题。

---

## 6. 硬约束核验

| 约束 | 结果 |
|---|---|
| `head.S` 仅 1 行修改 | ✅ `diff -u head.S.orig head.S` = 11 行，`changed_pairs = 2`（1 个 `-` + 1 个 `+`），仅 `BOOT_CPU_MODE_EL2 → EL1` |
| `bcm7038_wdt.c` 零改动 | ✅ diff = 0 行 |
| `syscon-reboot.c` 零改动 | ✅ diff = 0 行 |
| 5 个 NAND 分区 `read-only;` | ✅ DTS 与反编译 DTB 中均命中 5 次 |
| `CONFIG_ARM64_VA_BITS=39` | ✅ |
| `# CONFIG_RANDOMIZE_BASE is not set` | ✅ |
| `# CONFIG_SERIAL_8250 is not set` | ✅ |
| `CONFIG_SERIAL_BCM63XX=y` / `_CONSOLE=y` | ✅ |
| `CONFIG_INITRAMFS_SOURCE` | ✅ `"/root/work/initramfs_612.cpio"` |
| `bootargs = "earlycon console=ttyS0,115200n8 ignore_loglevel loglevel=8"` | ✅ |
| `stdout-path = "serial0:115200n8"` | ✅ |
| `/delete-node/ &{/psci}` | ✅ |
| `spin-table @ 0xfff8` | ✅ |
| `Image < 32 MiB` | ✅ 25.14 MiB |
| 编译零错误零警告 | ✅ `MAKE_EXIT=0 errors=0 warnings=0` |
| 6 补丁 dry-run | ✅ `ALL_DRYRUN_FAIL=0`；真实叠加 `ALL_APPLY_FAIL=0`；8 文件逐字节 `MATCH` |

---

## 7. 待实机确认的风险点

1. **XRDP TX 的 Runner 状态**（§1.3 第 5 条）。v0.5.3 首次启动请重点看两行：
   - `XRDP CFE-TX wakeup@82d00004 ... consumed=0`（预期为 0）
   - `XRDP RNR PC_STS moved: open=XXXXXXXX post-tx=YYYYYYYY (Runner executing | Runner PC static)`
   PC_STS 变化 ⇒ 走 (b) 路线（找游标）；静止 ⇒ 走 (a) 路线（Runner 停住，需 RC 域断电重启 + 完整微码，属高风险操作，暂不做）。
2. **`brcmstb-usb-phy` 的时钟告警**：`Clock not found in Device Tree` / `USB3.0 clock not found` / `Suspend Clock not found` / `Wake interrupt missing`。这些是 DT 未提供 `clocks`/`wakeup` 属性导致的 `dev_warn`，**不影响 5 个 HCD 全部正常注册**。若后续需要 USB 唤醒或动态时钟门控，需从 `6856_map_part.h` 与厂商 `bcm_usb` 驱动补齐时钟树。
3. **xHCI `USB2 root hub has no ports`**：属该 SoC 拓扑（USB2 口由 EHCI/OHCI 承担），非缺陷。实际插 USB2 设备请接 `8000c300/500` 或 `8000c400/600` 对应的物理口。
4. **PCIe2 保持 `status = "disabled"`**：厂商日志显示该口 link DOWN（未贴片），保持禁用避免无谓的链路训练超时。
5. **5 GHz 与 GPON 数据面不可用**（§1.2）。若需 5 GHz，唯一现实路径是给 `CONFIG_B43_PHY_AC` 摘掉 `BROKEN` 并承担未验证风险，或换用支持 FullMAC 的替代模块 —— 均超出当前主线移植范围。

---

## 8. 目录结构

```
tewa1000g-openwrt-port/
├── mainline_6.12_patches/
│   ├── 0001-arm64-head-bcm6856-el1-boot.patch
│   ├── 0002-pmdomain-bcm-pmb-add-bcm6856-indirect-keyhole.patch
│   ├── 0003-pci-brcmstb-add-bcm6856-support.patch
│   ├── 0004-arm64-dts-bcmbca-add-tewa-1000g.patch
│   ├── 0005-bcma-tewa1000g-bcm43217-sprom-fallback.patch
│   ├── 0006-bcm6856-xrdp-eth-diagnostic-driver.patch
│   ├── config-6.12-tewa1000g          <- 内核配置片段
│   └── README.md                       <- 逐补丁技术说明 + 里程碑演进史
├── tools/
│   ├── gpon-diag.c                     <- 光模块 SFF-8472 诊断
│   └── ping.c                          <- 极小静态 ping（initramfs 用）
└── docs/
    ├── TEWA1000G_Mainline_6.12_Final_Report.md   <- 本文件
    ├── 硬件档案.md
    ├── PMB打通与Runner运行实测.md
    ├── TX正确实现_GEN45_SBPM.md
    └── ...（40+ 篇过程记录）
```

---

## 9. 里程碑演进一览

| 里程碑 | 内容 | 状态 |
|---|---|---|
| 1A | 双核 SMP spin-table、ttyS0 控制台、512 MB RAM、NAND 5 分区只读 | ✅ 实机 |
| 1B | syscon-reboot、USB PHY + EHCI×2/OHCI×2/xHCI、PMB 上电 | ✅ 实机 |
| 1C | PCIe0/1 双口点亮、bcma + b43 绑定 | ✅ 实机 |
| 1D | b43 固件提取与打包（n16 系列）、iw 工具 | ✅ 实机 |
| 2A | BCM43217 SPROM 兜底（`fem.ghz2.extpa_gain=2`）、I2C 光口 | ✅ 实机 |
| 2B | i2cscan v2、regulatory.db、XRDP 诊断驱动 v0.1 | ✅ 实机 |
| 2C | PCIe INTx L1 unmask 收敛（`0x940c=0x1e`）、XRDP v0.2 | ✅ 实机 |
| 2D | b43 DMA 修复（UBUS remap `ACCESS_EN`）、XRDP v0.3 | ✅ 实机 |
| 2E | XRDP v0.4 大端描述符、`gpon-diag`、2.125 MiB RX 池保留 | ✅ 实机 |
| 2F | v0.4.1 修 no-map 区 `phys_to_virt` Oops（`devm_memremap`） | ✅ 实机 |
| 2G | v0.4.2 FPM 池（`0x0e000000`）解析、ping 工具 | ✅ 实机 |
| 2H/2I | v0.5/v0.5.1 转向 CFE 16 字节 PD 环，修正字节序与位域 | ✅ 实机 |
| 2J | v0.5.2 定位门铃 `0x82d00004`（厂商源码实证） | ✅ 实机 |
| 2K | v0.5.3 只读探测（`consumed=`、`PC_STS`、core2 页扫描）+ 交付包 | ✅ 本报告 |

---

*本报告所有技术结论均可在 `docs/` 下的过程记录与 `mainline_6.12_patches/README.md` 中逐条复核。*
