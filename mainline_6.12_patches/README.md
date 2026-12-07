# TEWA-1000G / BCM6856 主线 Linux 6.12.120 补丁序列

目标硬件：Tianyi TEWA-1000G（Broadcom BCM6856 / TY968560D9CT，ARM64，双核 Cortex-A9）。
基线内核：主线 **Linux 6.12.120**（`/root/work/linux-6.12`）。
本补丁序列只覆盖「内核源码改动」；根文件系统/initramfs 内容见 `D:\UserData\666\mainline_6.12` 与 `/root/work/initramfs_612`。

## 应用顺序

```sh
cd /root/work/linux-6.12
patch -p1 < 0001-arm64-head-bcm6856-el1-boot.patch
patch -p1 < 0002-pmdomain-bcm-pmb-add-bcm6856-indirect-keyhole.patch
patch -p1 < 0003-pci-brcmstb-add-bcm6856-support.patch
patch -p1 < 0004-arm64-dts-bcmbca-add-tewa-1000g.patch
patch -p1 < 0005-bcma-tewa1000g-bcm43217-sprom-fallback.patch
patch -p1 < 0006-bcm6856-xrdp-eth-diagnostic-driver.patch
```

六个补丁均已用 `patch -p1 --dry-run` 对主线 6.12.120 原始文件验证通过（2B / 2D / **2E 全序列重导出后再次逐一通过**）。2F 重导 0006 后再次全序列通过；2E 起除 dry-run 外还做了真实叠加：在由各 `.orig` 重建的 pristine 树上按顺序 `patch -p1` 全部成功（`ALL_APPLY_FAIL=0`），且应用后的 `pcie-brcmstb.c` / `bcm6856_xrdp_eth.c` / `bcm-pmb.c` / `bcm6856-tewa-1000g.dts` / `head.S` 五个文件与内核树**逐字节一致**。2G / 2H / 2I / **2J** 每次重导 0006 后都重跑了这套验证，最近一次（2J，0006 = 1488 行）结果为 `ALL_DRYRUN_FAIL=0` / `ALL_APPLY_FAIL=0` / 7 个文件 `MATCH`。

## 补丁清单

### 0001-arm64-head-bcm6856-el1-boot.patch
`arch/arm64/kernel/head.S`：仅 1 行——`init_kernel_el` 中 `BOOT_CPU_MODE_EL2` 改为 `BOOT_CPU_MODE_EL1`。
原因：CFE 以 EL1 交出控制权，主线启动路径会误判 EL，导致 SMP secondary 起不来。
diff 与 `head.S.orig` 相比只有这 1 行。

### 0002-pmdomain-bcm-pmb-add-bcm6856-indirect-keyhole.patch
`drivers/pmdomain/bcm/bcm-pmb.c`：新增 `brcm,bcm6856-pmb` 兼容项。
- BCM6856 的 PMB 是 **keyhole 间接寻址**（`PMB_BASE = 0xffb20100`，事务地址 = `device * num_regs + word_offset`，bus 写入 `control[21:20]`），与主线已有的 4908 直映射（`bus * 0x20`）二进制不兼容，因此独立一张表。
- zone 布局按 6856 `BPCM.h`：`BPCM_REGS` 在 byte offset `0x80`，stride `0x20`（主线 63xx 为 0x40/0x10，**不适用**）。
- 设备号来自 U-Boot `pmc_addr.h`：USB = bus0/dev4；PCIe0/1/2 = bus1/dev7/8/9。
- `bcm_pmb_power_on()` 对 USB 遍历 `BPCM_CAPABILITIES & 0xff` 个 zone；`platform_probe()` 在驱动 probe 之前完成 genpd power_on，因此 USB PHY 节点挂 `power-domains = <&pmb BCM_PMB_HOST_USB>` 即可完成 CFE 冷复位后缺失的上电/解复位。

### 0003-pci-brcmstb-add-bcm6856-support.patch
`drivers/pci/controller/pcie-brcmstb.c`：新增 BCM6856 Root Complex 支持。
- enum `pcie_soc_base` 增 `BCM6856`；`of_match` 增 `brcm,bcm6856-pcie`。
- `pcie_offsets_bcm6856[]`：`EXT_CFG_INDEX=0x9000`、`EXT_CFG_DATA=0x8000`、`PCIE_HARD_DEBUG=0x4204`、`PCIE_INTR2_CPU_BASE=0x4300`、`RGR1_SW_INIT_1=0x9210`（保留占位但运行时不写）。
  偏移来自厂商 `bcm_pcie_hcd.ko`（4.1.51）反汇编：`bcm963xx_pcie_map_bus` 用 `add x2,x2,#0x9,lsl#12` 写 config index、`mov w0,#0x8000` 作 data window。
- `brcm_pcie_bridge_sw_init_set_6856()`：只走 reset_control，**不碰 RGR1_SW_INIT_1**；`brcm_extend_rbus_timeout()` 对 6856 跳过（该芯片没有 7712 的 RGR1 定时器）。
- PERST# 复用 `brcm_pcie_perst_set_7278()`：写 `PCIE_MISC_PCIE_CTRL` 0x4064 bit2，与厂商 `bcm963xx_pcie_core_set_reset` 一致。
- MSI：厂商 ko 无 msi 相关字符串，故 DTS 不挂 `msi-parent`，走传统 INTx。
- **注意：本补丁带 3 行 BCM6856 专用 `dev_info` 调试日志**（`bcm6856 pre-setup: rev=...`、`... ctrl/status/misc/linkcap=...`、post-setup 一行），用于 bring-up 抓取硬件快照。上线前可按需删除，不影响功能。
- **2B 新增 INTx unmask**：DTS 无 `msi-parent` 时 MSI 路径不初始化，`PCIE_INTR2_CPU_BASE(0x4300)` 的 INTA/B/C/D 屏蔽位从未清除，导致 b43 收不到 PCI 中断、`iw scan` 空。厂商 `bcm_pcie_hcd.ko` 反汇编确认 CFE 已做同等 unmask。
- **2C 修正 INTx 过度 unmask（Run #18 → Run #20 实机）**：2B 初版对 `0x430c/0x940c/0x9114` 写 `GENMASK(31,0)`，Run #18 出现 `irq 19: 200000` / `irq 20: 400000` + `nobody cared` → `Disabling IRQ #20` 的中断风暴。厂商 ko 的真实序列是分阶段时序（`0x940c=0x20` → `0x9114=0xffff` → `0x940c=0x80`），收敛后只有 INTx 相关位有效。**2C 终版只对 `0x940c` 写 `0x1e`（bit 1..4 = INTA..INTD），不放开 bit 7（L2/errlog）**。Run #20 实测：`GIC-0 92` 计数为 0，`GIC-0 93 (b43)` 为 32 次干净硬件中断，风暴彻底消失，2.4GHz 稳定扫出 8+ 个真实热点。
- **2D 新增 inbound UBUS remap（修 b43 `Fatal DMA error: 0x00001000`）**：厂商 `bcm_pcie_hcd.ko`（`bcm963xx_pcie_probe`，反汇编 `0x1d54-0x1d80`）在写完 `PCIE_MISC_RC_BAR1_CONFIG_LO(0x402c)` 之后立即写 `PCIE_MISC_UBUS_BAR1_CONFIG_REMAP(0x40ac) = 1`，即打开 inbound 窗口的 `ACCESS_EN`。主线 `set_inbound_win_registers()` 原本**只在 BCM7712 分支**做这一步，BCM6856 从未使能该 remap，于是 endpoint（b43）的 inbound DMA 写不到 DRAM：`DMA0_REASON` bit12（`B43_DMAIRQ_FATALMASK` 的 `1<<12`，descriptor-read error）置位 → `b43` 打印 `Fatal DMA error: 0x00001000` 并永久降级 PIO。补丁把条件改为 `soc_base == BCM7712 || (soc_base == BCM6856 && size)`，只对已使能的窗口写 remap（`size == 0` 的窗口跳过，与厂商语义一致），完全复用主线已有的 `brcm_ubus_reg_offset()` 与 `ACCESS_EN` 宏，不引入任何新偏移。

### 0004-arm64-dts-bcmbca-add-tewa-1000g.patch
新增 `arch/arm64/boot/dts/broadcom/bcmbca/bcm6856-tewa-1000g.dts` 并在同目录 `Makefile` 增加一行 dtb 目标。
- 1A 基线：双核 SMP `spin-table @ 0xfff8`、`/delete-node/ &{/psci}`、`ttyS0 115200n8`（`CONFIG_SERIAL_BCM63XX`，非 8250）、512MB RAM、HSSPI。
- 5 个 NAND 分区全部 `read-only;`：nvram / rootfs_update / rootfs / saf / data。**任何阶段都不要去掉 read-only。**
- 1B/1C：syscon-reboot（`reboot@wdt0`，`0xff80048c <= 1` → `reboot -f` 直回 CFE，实机已验证）、USB PHY + EHCI×2/OHCI×2/xHCI、`pciec0` 与 `pciec1`（`brcm,bcm6856-pcie`，挂 `power-domains`）。
- bootargs 保持 `earlycon console=ttyS0,115200n8 ignore_loglevel loglevel=8`；`stdout-path = "serial0:115200n8";`。
- 2A 新增 `i2c0: i2c@ff802100`（`brcm,brcmper-i2c`，`reg 0x58`，GIC SPI 83），用于 SFF-8472 光模块 EEPROM/DDM 探测；`.config` 需 `CONFIG_I2C=y` / `CONFIG_I2C_CHARDEV=y` / `CONFIG_I2C_BRCMSTB=y`。
- 2B 新增 `reserved-memory` 的 `xrdp_fpm_pool: reserved@d800000`（`reg <0 0x0d800000 0 0x02800000>`，40 MiB，`no-map`）：这是厂商 CFE 的 FPM/RNR 保留池（`iomem.txt` 中 System RAM `0x0–0x0d7fffff` 与 `0x10000000–0x1fffffff` 之间的空隙），避免 Linux 覆盖 CFE 仍在用的 RX ring / FPM 池。
- 2B 新增根节点 `xrdp: ethernet@82000000`（`brcm,bcm6856-xrdp-eth`，4 段各 `0x1000` 的 reg：`rnr-core0 0x82c00000` / `rnr-global 0x82d00000` / `sbpm 0x82d99000` / `unimac 0x82da0000`），由 0006 驱动绑定。
- **2E 把 `cfe_rx_ring` 从 64 KiB 扩到 2.125 MiB**：`cfe_rx_ring: reserved@11aa000`（`reg <0 0x011aa000 0 0x00216000>`，`no-map`）。Run #23 的原始描述符给出决定性证据——四个连续槽的 `be32(w0)` 分别是 `0x011aa4c0` / `0x011aad00` / `0x011ab540` / `0x011abd80`，**步长精确为 `0x840` = 2112 字节**（2048 payload + 64 headroom），1024 个 RX buffer 覆盖 `0x011aa4c0 .. 0x013ba4c0`。原来的 64 KiB 只护住了 ring 表本身（`0x0127e4c0`，恰好落在该区间内），1024 个包缓冲仍裸露在 buddy allocator 视野里——Linux 一旦把其中任何一页分给别的用户，Runner 就会 DMA 进被复用的内存。新保留区一次性覆盖 buffer 池 + ring 表，起点向下对齐到 4 KiB（`0x011aa000`），长度 `0x216000`（`0x013ba4c0 - 0x011aa4c0 = 0x210000`，向上取整并留余量）。
  该保留区的来历：2C 曾把 ring 表 `0x0127e4c0` 标成 64 KiB `no-map`，因为 ARM64 禁止对普通 RAM 页调 `ioremap()`（Run #18 报 `__ioremap_prot` WARN + `-ENOMEM`），标 `no-map` 后 0006 驱动才能用 `memremap(MEMREMAP_WC)` 合法访问。2E 沿用同一机制，只是把范围放大到真实尺寸。

### 0005-bcma-tewa1000g-bcm43217-sprom-fallback.patch
新增 `drivers/bcma/sprom_tewa1000g.c` 并在 `drivers/bcma/Makefile` 加入编译目标。
- 通过 `bcma_arch_register_fallback_sprom()`（`postcore_initcall`）为 `BCMA_CHIP_ID_BCM43217` 提供 fallback SPROM；其它芯片返回 `-ENOENT`，不影响 5GHz BCM4352。
- 关键字段：`il0mac = 02:68:56:00:10:01`（本地管理单播）；**`fem.ghz2.extpa_gain = 2`（IPA）** —— `phy_n.c:6477` 令 `ipa2g_on=1`，使 gain table 选择走 `tables_nphy.c` 的 `b43_nphy_get_ipa_gain_table()`，命中 `case 17 + radio_rev==14` 的 `b43_ntab_tx_gain_ipa_2057_rev14_2g`，从根上消除 `No 2GHz EPA gain table available`。
- 其余字段（board_rev=0x1255、ant/tx/rxchain=3、maxpwr_bg=0x70、itssi_bg=0x20、core0/1 的 pa_2g[0..2]）来自板级真实校准镜像 `/root/work/v12_build/etc/wlan/bcm43217_TY968560D9CT_map.bin`（440 B，SPROM rev11）。
- **2B 修正 boardflags**：2A 曾将 `boardflags*` 全置 0，会关闭板载 2GHz 天线开关/LNA 处理。按 map.bin 真实值补齐：`boardflags_lo = 0x0200`（`B43_BFL_AFTERBURNER`，无 `EXTLNA` → 内部 LNA，符合硬件）、`boardflags2_lo = 0x9800`（bit12 = `B43_BFL2_SINGLEANT_CCK`，bit15/11 为 Broadcom 私有位、b43 忽略）。EPA 报错只依赖 `extpa_gain==2`，补齐 boardflags 不会重新引入。
- `iw dev wlan0 scan` 空的主因是 PCIe INTx 未 unmask（见 0003），非 SPROM；2B 三处根因一并修复，**待 Run #17 实机验证**。

### 0006-bcm6856-xrdp-eth-diagnostic-driver.patch
新增 `drivers/net/ethernet/broadcom/bcm6856_xrdp_eth.c`（诊断驱动，当前 **v0.5.2**），并在同目录 `Makefile` / `Kconfig` 加入 `CONFIG_BCM6856_XRDP_ETH`（tristate，depends `OF && HAS_IOMEM`）。版本演进：v0.2（2C 真实 RX）→ v0.3（2D 环起点对齐）→ v0.4（2E 大端描述符 + SBPM 发包）→ v0.4.1（2F no-map 缺页修复）→ v0.4.2（2G 双池解析 + 原始 w0..w3 dump）→ v0.5（2H 改走 CFE 16 字节 PD）→ v0.5.1（2I 字节序与 `w1` 位域修正）→ **v0.5.2（2J 找到并敲下真正的门铃 `writel(1, 0x82d00004)`）**。各版本实证见文末对应 Milestone 章节。
- DT compatible `brcm,bcm6856-xrdp-eth`，仅 `devm_ioremap` 4 个实测子块各 `0x1000`（RNR_CORE0 `0x82c00000` / RNR_GLOBAL `0x82d00000` / SBPM `0x82d99000` / UNIMAC `0x82da0000`），**不做整块 16MB XRDP 映射**；MIB 计数块 `0x82da8000`、PSRAM `0x82600000`（`0x40000`）与 DRAM RX ring 分别用 `ioremap` / `memremap` 单独映射。
- probe **不 reset XRDP**（CFE 已在 TFTP 阶段拉起 Runner 与 Port0 1000M/full-duplex），只读打印 GLOBAL_CTRL / UNIMAC Port0 / MIB / SBPM / CFE RX ring 状态，绝不写未验证寄存器（避免 Bus Error）。
- 注册标准 `net_device` `eth0`（MAC `02:68:56:00:00:01`），实现 `ndo_open`/`ndo_stop`；6.12 API：`netif_napi_add_weight()`、`.remove` 返回 `void`、`eth_hw_addr_set()`。
- **v0.2（2C）**：实现真实 RX —— 按 `final_tx.c:131-166` 语义轮询 CFE 留在 DRAM `0x0127e4c0` 的 RX 环（1024×16B），消费时写回 `0x80000014`/`0x80000000`，`rx_idx` 步进 +2；NAPI 由 100 ms timer kick（本路径未接 RX 中断）。
- **v0.3（2D）修 `rx_packets` 恒为 0**：Run #19 证实 `UNIMAC MIB GRPKT` 在递增（`0xc89a → 0xc89b`）但 `eth0` 收包为 0，根因是 CFE 交棒前已收 ~51k 帧，**环形生产者索引不在 0**，v0.2 从 slot 0 起扫、首个空槽即 `break`，永远看不到有效描述符。v0.3 三处改动：① `ndo_open()` 时全量扫描 1024 槽，统计非空槽数并 dump 前 4 个 `w0..w3` 原始值，把 `rx_idx` 对齐到首个非空槽；② `->poll()` 遇空槽不再 `break`，改为跳过并继续（最多绕环一周）；③ 首个成功收包打印一次性 `XRDP first RX: ... GRPKT=...`。

#### v0.4（2E）：大端描述符 + SBPM 发包

Run #23 打印的四个原始描述符是整条链路的钥匙：

```text
XRDP rx[0] w0=c0a41a01 w1=b8080100 w2=14000080 w3=00000080
XRDP rx[1] w0=00ad1a01 w1=b8080100 w2=14000080 w3=00000080
XRDP rx[2] w0=40b51a01 w1=b8080100 w2=14000080 w3=00000080
XRDP rx[3] w0=80bd1a01 w1=b8080100 w2=14000080 w3=00000080
XRDP CFE RX-ring: 1024/1024 slots populated, scan starts at 0
```

- **描述符是大端**。`be32(0xc0a41a01) = 0x011aa4c0`、`be32(0x00ad1a01) = 0x011aad00`，差值 `0x840` —— 正好是 `2048 + 64` 的 payload+headroom，与 `rdp_drv_sbpm.c` 的 `SBPM_BUF_SIZE 128` / `HEADROOM_SIZE 18` 换算出的 6856 分支一致。厂商源码里 `access_macros.h` 把 `swap4bytes` 直接 `#define` 成 `cpu_to_be32`，`rdp_cpu_ring.c` 的 `GetPdFromRamFifo()` 也是先 `INV_RANGE()` 再逐字 `swap4bytes` 后解析 —— 结论一致。v0.3 按小端解析，`w0` 被读成 `0x011aa4c0` 的高低位颠倒值，`pfn_valid()` 直接判非法，于是 `rx_packets` 恒 0。
- **RX 判空依据厂商语义**：`GetPdFromRamFifo()` 用 `if (*word1 == 0) return -1;`，`enet_ring.c` 的 `rxq_queued_get()` 用 `(swap4bytes(p->word2) & 0x80000000)` 判 ownership。v0.4 两者都用：先看 `be32(w1)` 是否为 0，再看 `be32(w2) & 0x80000000`。字段解析取 `cpu_ring_read_packet()` 的口径 —— `packet_size = fpm.packet_length`（`w1` 的 `[29:16]`，v0.4 用 `(w1 >> 2) & 0x3fff` 兼容两种写法）、`data_offset = lan.data_offset`、`src_bridge_port = lan.source_port`、`reason = lan.reason`。
- **RX 自校准**：`bcm6856_xrdp_rx_scan()` 把 slot 0 的 `(w1, w2, w3)` 记成指纹，若 `matches * 2 > 1024` 则认定这一组值就是「空槽形态」（`rx_have_rest`），`->poll()` 用指纹比对判空。这样即使 CFE 交棒时 ring 全是空槽（指纹全部一致）也能正常跳过，不会把空槽误当有效包。
- **TX 走 SBPM + GEN45 PD，复用 CFE 已经跑起来的 Runner**。`boot*.log` 每次 TFTP 下载内核前都打印 `cpu_tx_ring_init: TX ring initialized. PD ring at 0000000082c40780` —— 也就是说 CFE 本身就是通过这套 Runner 微码 + `0x82c40780` PD ring 完成 25MB TFTP 双向收发的，微码**已经在跑**，不需要（也做不到）重载。v0.4 的 `ndo_start_xmit()` 因此只做「往已运行的 Runner 里塞 PD」：
  1. `sbpm_alloc_list()`：写 `SBPM_BN_ALLOC(0x04) = 30 << 14`（`sa=30`，与 `rdp_drv_sbpm.c` 调用处一致），轮询 `SBPM_BN_ALLOC_RPLY(0x08)` 等 `bit31`(rdy) 与 `bit0`(valid)，取 `bn = (rply & 0x7ffe) >> 1`；再 `SBPM_BN_CONNECT(0x1c) = bn | ack<<14 | wr<<15 | pointed_bn<<16` 把后续 BN 串起来。
  2. `sbpm_copy_to_bn()`：`memcpy_toio(psram + bn*128 + 18, skb->data, len)`，headroom 18 字节与 `drv_sbpm_copy_buf_to_bn()` 一致。
  3. `xrdp_tx_publish()`：按 `rdd_data_structures.h` 的 GEN45 宏拼 16 字节 PD —— `w1` 高字节写 `SOF(bit7) | LAST(bit7)`、`BN_NUM` 在 `[14:7]`；`w2 = TARGET_MEM_1 | BN1_FIRST`；`w3 = TARGET_MEM_0 | BN0_FIRST`；`PACKET_LENGTH` 必须在**最后**写入（厂商 `rdd_cpu_tx_sbpm()` 注释明确：先写所有字段，最后写长度，Runner 见到非零长度即开始搬包）。BB destination 用 `BB_ID_TX_LAN(32) + (tx_port << 6)`，port 0 即 32。
  4. `writel(1, rnr_global + 0x04)`：`rnr_regs_cfg_cpu_wakeup_set(0, IMAGE_0_CFE_CORE_CPU_TX_THREAD_NUMBER=1)` 的等价动作，叫醒 CPU TX 线程。
- 首包打印 `XRDP first TX: %u bytes bn0=%u bn1=%u bns=%u egress=%02x`，配合 `tx_packets/tx_bytes` 计数，实机一眼可判 TX 是否真的被 Runner 消费（egress 计数器在 `RDD_DS_TM_BBH_TX_EGRESS_COUNTER_TABLE_PTR`）。
- 版本字符串统一为 `v0.4`：`DRV_VERSION`、`MODULE_DESCRIPTION`、probe 日志三处。

#### v0.4.1（2F）：修 no-map 保留区上的 `phys_to_virt()` 缺页 Oops

Run #24 是第一次真正收到包的一轮——`XRDP CFE RX-ring: 3/1024 non-rested slots, rest-fingerprint=yes (b8080100 14000080 00000080, 1021/1024 match), scan starts at 662`——然后立刻在 `__napi_poll -> __memcpy` 崩了：

```text
Unable to handle kernel paging request at virtual address ffffff80011f8280
[ffffff80011f8280] ... pte=0000000000000000
x19: 00000000011f8280   (真实收到的 RX buffer 物理地址，落在 0x011aa000..0x013c0000 内)
x2 : 0000000000000106   (262 字节真实以太网帧)
x1 : ffffff80011f8280   (phys_to_virt(0x011f8280))
```

- **根因**：DTS 把整个 CFE RX 区（`cfe_rx_ring: reserved@11aa000`，`0x011aa000` + `0x216000`）标成了 `no-map`，arm64 因此**刻意不为这段物理地址建线性映射页表**（`pte=0`）。v0.4 的 `poll()` 里还留着 `phys_to_virt()` 分支，而它前面那句 `pfn_valid(__phys_to_pfn(paddr))` 判断恰好为真——这块内存确实是普通 RAM，只是被 reserve 了——于是走了错误的分支，一碰就是 level-3 translation fault。
- **修法**：`probe()` 用 `devm_memremap(dev, 0x011aa000, 0x216000, MEMREMAP_WC)` 一次性映射整个保留区为 `priv->rx_pool`，并由它派生出 ring 表 `priv->rx_ring = priv->rx_pool + (0x0127e4c0 - 0x011aa000)`，省掉原来那次独立的 `memremap(RX_RING_PHYS, RX_RING_SZ)`。`devm_` 前缀保证所有退出路径自动释放，`remove()` 里那句手工 `memunmap()` 随之删除。
- **`poll()` 改成纯指针运算**：
  - 边界检查 `paddr >= 0x011aa000 && (paddr - 0x011aa000) + data_off + len <= 0x216000`；
  - `src = (const u8 *)priv->rx_pool + (paddr - RX_POOL_PHYS) + data_off`；
  - 越界的描述符只计数 `rx_bad_phys++` 并 `netdev_warn` 打印一次地址，**绝不解引用**；
  - 文件里已无任何 `phys_to_virt()` / `pfn_valid()` / `__phys_to_pfn()` 调用（`nm` 复核为 0 个符号引用）。
- **`data_offset` 终于用上了**：取自 `w2` 的 `[12:6]`（`CPU_RX_DESCRIPTOR.lan.data_offset`），与厂商 `bcmbca_xrdp_api.c:memcpy(data_ptr, (u8 *)rx_desc.word0, packet_size + data_offset)` 一致——buffer 前 `data_offset` 字节是 XRDP 头，以太网帧从 `word0 + data_offset` 开始。v0.4 一直把它当 0 用，真包一到就会错位。
- **首包诊断行换成可一眼验证帧头的形式**：`XRDP first RX: len=%u off=%u phys=%08x dst=%pM src=%pM ethertype=%04x GRPKT=%08x`。`dst` 是 skb 数据区起点、`src` 是源 buffer 内帧起点，两个 `%pM` 直接打印 6 字节 MAC——实机上只要这两个 MAC 与 `ethertype`（`0800`/`0806`/`86dd`）对得上，就说明偏移与字节序全对。
- **安全边界复核**：`ndo_start_xmit()` 路径只碰 `SBPM(0x82d99000)`、`PSRAM(0x82600000)`、`core0(0x82c00000)`、`global(0x82d00000)` 四个 `devm_ioremap` 出来的 MMIO 块，没有任何指向 DRAM 的裸物理地址访问；`0x82c40780` PD ring 未被使用（v0.4 走的是 `core0 + 0x50` 的 BBH TX PD 表，与 CFE 的 `cpu_tx_ring_init` 报告值不冲突，后者是描述符数据块地址）。


## 已实机验证通过（Milestone 1A → 2E）

- **2F（boot24.log，Run #24）**：`gpon-diag` 100% 干净输出（`Vendor name: "SCTY"` / `Vendor PN: "GPON_28L95"` / `Date code: "GP41A08R"` / `Temperature: 30.56 C` / `Supply voltage: 3.2614 V` / `TX_DISABLE=1` / `RX_LOS=0`，全部 Alarm/Warn 位正确）；XRDP v0.4 **首次真正收到来自网卡的真实帧**（`3/1024 non-rested slots`，`x2=0x106` = 262 字节），并在 `__memcpy` 暴露 no-map 缺页 Oops —— v0.4.1 即为此修复。
- **2E（boot23.log，Run #23）**：`PCIE_MISC_UBUS_BAR1_CONFIG_REMAP(0x40ac)` 的 `ACCESS_EN` 打开后，`b43-phy1` **0 次** `Fatal DMA error: 0x00001000`、0 次 PIO 降级、0 次 `nobody cared`，`iw dev wlan0 scan` 在原生 PCIe DMA 模式下稳定扫出 8+ 个 2.4GHz SSID（`ChinaNet-rfyv`、`Ciallo`、`天气那么热`、`Tu-LINK` 等）。XRDP v0.3 抓到决定性原始描述符（见 0006 段），确认大端布局与 `0x840` 步长。
- **2C（boot20.log，Run #20）**：`0x940c` 只写 `0x1e` 后 `GIC-0 92` 中断计数为 0、`GIC-0 93 (b43)` 为 32 次干净硬件中断，`nobody cared` / `Disabling IRQ` 彻底消失；2.4GHz `wlan0` 稳定扫出 8+ 个真实周边 SSID；`bcm6856_xrdp_eth` v0.2 零警告注册并 `eth0` up，`UNIMAC MIB GRPKT` 实机递增 `0xc89a → 0xc89b`；`reboot -f` 直回 CFE。
- 2A（boot16.log）：光口 I2C `brcmstb-i2c ff802100.i2c` 中断模式读 GPON 模块 `0x50 SCTY / GPON_28L95`、`0x51 DDM`；BCM43217 SPROM fallback 生效，`wlan0` MAC `02:68:56:00:10:01`、固件 784.2、零报错上线，`ip link set wlan0 up` 成功；`reboot -f` 干净回 CFE。

- 双核 SMP spin-table 启动，串口控制台 ttyS0 正常输出。
- 512MB RAM、256MB BCMNAND 5 个只读分区识别正常。
- syscon-reboot：`0xff80048c <= 1; reboot -f` 直接回到 CFE（`boot13.log`）。
- USB：EHCI×2 / OHCI×2 / xHCI 共 5 个 HCD 全部 probe；PMB 成功拉起 4 个 USB BPCM zone。
- PCIe：pciec0 `14e4:4360`（BCM4352，5GHz）、pciec1 `14e4:a8db`（BCM43217，2.4GHz）均链路建立；`bcma` 与 `b43` 绑定，2.4G `b43-phy1` 识别为 core rev 30 / N-PHY rev 17。
- 1D：`b43-phy1` 固件 `784.2` 加载成功，`ip link set wlan0 up` 拉起 `<NO-CARRIER,BROADCAST,MULTICAST,UP>`，`iw` 原生可用（boot14/boot15.log）。
- 镜像构建：`make -j12 ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- Image broadcom/bcmbca/bcm6856-tewa-1000g.dtb` 零错误；`dtc -I dtb -O dts` roundtrip 零 stderr。

## 需实机确认（2E 新增，尚未 boot 验证）

- **XRDP v0.4.1 收包（Run #25 首要）**：`ndo_open()` 应打印 `XRDP ring hdr @0x800`、`SBPM alloc/rply`、`PSRAM[0]`；`ping 192.168.1.2` 后 `ip -s link show eth0` 的 `RX packets` 应递增，且 `dmesg` 出现一次 `XRDP first RX: len=... off=... phys=... dst=..:..:.. src=..:..:.. ethertype=0800 GRPKT=...`。**判据是 `dst` 与 `src` 两个 MAC 相同、且 `ethertype` 为 `0800`/`0806`/`86dd`**——三者一致即证明 `data_offset` 与字节序全对。若 `off` 恒为 0 而 MAC 错位，说明该芯片的 `data_offset` 不在 `w2[12:6]`，需要把 `w2` 原值贴回来重新定位。
- **`rx_bad_phys` 计数**：新加的越界保护若在实机被触发（`XRDP RX: buffer ... outside reserved pool`），说明还有描述符指向保留区之外，需要把该地址贴回来扩大保留区，而不是放宽检查。
- **TX 是否真的被 Runner 消费**：`xrdp_tx_publish()` 只负责塞 PD 与敲门铃，真正的搬包在 Runner 微码里。判据是 `XRDP first TX` 打印后 `tx_packets` 递增、且对端能收到 ICMP。若 PD 塞进去但 egress 计数不动，说明 BB destination 的 `BB_ID_TX_LAN(32)` 与 CFE 实际用的 BB 号不一致，需要 dump `RDD_BBH_TX_BB_DESTINATION_TABLE_PTR`（`core0 + 0xdc`）的现值核对。
- **`cfe_rx_ring` 扩到 2.125 MiB 后内存是否完整**：`MemTotal` 应从 512MB 减去 `0x216000`（约 2.1 MiB）与 `reserved@d800000` 的 40 MiB；确认 initramfs（约 4.3 MiB）没有落进 `0x011aa000..0x013ba4c0`。若启动时出现 `cma` 或 `memblock` 相关告警，把 `reserved-memory` 的实际 layout 贴回来。
- **gpon-diag 在实机的输出**：`gpon-diag --all` 应打印完整的 `0x50` 身份（Vendor / PN / Rev / SN / Date 全部为干净 ASCII，不再有 `"SCTY` 那种截断）与 `0x51` 的 5 项 DDM 换算值。boot21 的原始字节 `1e 90 7f 66 00 00 00 00 00 00` 解算应为 30.56 °C / 3.2614 V / 0 mA / 无光功率，实机读数应与之接近。
- **I2C 若 probe 超时**，去掉 DTS 中 `interrupts` 属性即可回退 polling（驱动 `platform_get_irq_optional` 支持）。

## 已知未支持 / 待办

- **5GHz BCM4352（`0x4352`，AC PHY Type 11 Rev 1）**：`b43` 报 `FOUND UNSUPPORTED PHY` 并返回 `-EOPNOTSUPP`；`brcmfmac` 是 FullMAC，其 PCIe ID 表（`brcmfmac/pcie.c:2683–2719`）确认不含 0x4360/0x4352，未匹配直接 `-ENODEV`（`:2414–2419`）。`CONFIG_B43_PHY_AC` 在 `b43/Kconfig:152` 带 `depends on ... && BROKEN`（`init/Kconfig:176` 的 `BROKEN` 永不置 y），标准配置路径不可启用；后续本地去 `&& BROKEN` 强开属内核标为 "crashes driver" 的实验路径，需实机验证。当前 5GHz 不可用。详见 `docs/Milestone1D_WiFi_Ethernet_Roadmap.md`。
- **有线数据面**：BCM6856 走 XRDP Runner，主线 `bcm4908_enet`/`bcmsysport`/`bgmac` 均不覆盖，只能靠 0006 自建。2E 的 v0.4 已实现大端 RX 解包 + SBPM/GEN45 TX 发布，Run #24 证明 RX 路径**确实能收到真包**；2F 的 v0.4.1 修掉了收包后的缺页 Oops，但**尚未跑通一轮完整的 ping 往返**，USB 网卡仍是可靠过渡。
- PCIe 2（`pciec2`）在 DTS 中保持 disabled，未实机验证。
- `b43` 2.4G 在 1D 因 SPROM 全零出现 MAC 全零 + `No 2GHz EPA gain table`；2A SPROM fallback 已修复，2B 补齐 boardflags + PCIe INTx unmask 以图解决 scan 空，**待 Run #17 实机确认**（见上节）。
- 无 Flash 写入支持：所有 MTD 分区强制只读，升级需 CFE TFTP 方式重新加载 Image。

## 编译与配置约束（勿改）

```text
CONFIG_ARM64_VA_BITS=39
# CONFIG_RANDOMIZE_BASE is not set
# CONFIG_SERIAL_8250 is not set
CONFIG_SERIAL_BCM63XX=y
CONFIG_SERIAL_BCM63XX_CONSOLE=y
CONFIG_INITRAMFS_SOURCE="/root/work/initramfs_612.cpio"
CONFIG_MFD_SYSCON=y / CONFIG_POWER_RESET=y / CONFIG_POWER_RESET_SYSCON=y
CONFIG_PHY_BRCM_USB=y / CONFIG_USB_EHCI_HCD_PLATFORM=y / CONFIG_USB_OHCI_HCD_PLATFORM=y / CONFIG_USB_XHCI_PLATFORM=y
CONFIG_USB_NET_RNDIS_HOST=y / CONFIG_USB_NET_CDCETHER=y / CONFIG_USB_NET_CDC_NCM=y
CONFIG_PCI=y / CONFIG_PCIE_BRCMSTB=y
CONFIG_B43=y / CONFIG_BCMA=y / CONFIG_B43_BCMA=y
CONFIG_I2C=y / CONFIG_I2C_CHARDEV=y / CONFIG_I2C_BRCMSTB=y / CONFIG_I2C_BOARDINFO=y
CONFIG_BCM6856_XRDP_ETH=y
```

Image 必须 `< 32 MB` 以便 CFE TFTP 装载；**2F 本次构建 `26032136` 字节（24.83 MiB）**，含 `i2cscan` 708160B + `gpon-diag` 704872B + `regulatory.db`/`.p7s` + 155 个 b43 固件 + XRDP v0.4。`MAKE_EXIT=0`、`errors=0 warnings=0`、`dtc` 0 warning。

## 清理说明

`D:\UserData\666\_patch\` 下 `check_orig_1d.sh` / `scan_*.sh` / `get_fw_1d.sh` / `m2a_*.sh` / `m2b_*.sh` / `m2c_*.sh` / `m2d_*.sh` / `m2e_*.sh` / `m2f_*.sh` / `sprom_tewa1000g.c` / `i2cscan.c` / `gpon-diag.c` / `bcm6856_xrdp_eth_v04.c` 等均为一次性核查/下载/源文件，补丁正文已全部落入本目录六个 `.patch` 文件（`sprom_tewa1000g.c` / `i2cscan.c` / `bcm6856_xrdp_eth.c` 的源码也分别随 0005 / initramfs / 0006 固化），删除这些临时脚本不影响补丁复现。固件包缓存在 `/root/work/fwpkg/`，initramfs 在 `/root/work/initramfs_612/`，已备份 `/root/work/initramfs_612.cpio.bak-1d`（1D 前）、`.bak-2a`（2A 前）、`.bak-2b`（2B 前）与 `.bak-2e`（2E 前，3784704B）。

## Milestone 2G (Run #26)

### `0x3f2303c0` 的确切根因

`boot25.log` 里 8.668 s 那个 74 字节的包（正是宿主机 `ping 192.168.1.1`
产生的 ICMP/ARP），描述符里的 buffer 地址是 `0x3f2303c0`，落在 CFE 预留的
CPU-RX 池 `0x011aa000..0x013c0000` 之外，于是被 v0.4.1 丢弃。

**它不是 FPM token，也不是 `rx_idx` 步进错误。** 证据链：

1. 厂商 `xrdp/bcmbca_xrdp_api.c` 的 `CPU_RX_DESCRIPTOR` 里确实有位叫 `abs`，
   但**全树没有任何一行代码读它**（`grep -rn "\.abs\|abs ="` 只命中定义）。
   厂商的 `cpu_ring_read_packet()` 无条件把 `word0` 当地址用。所以不存在
   "abs 标志位"这条分支。
2. `uboot/net_port/drivers/net/bcmbca/xrdp/tx_cmd3.c:47` 写着
   `#define FPM_BASE 0x1e000000UL`、`FPM_BUF_SIZE 2048`，
   `bn_to_buf(bn) = FPM_BASE + (bn & 0x7ff) * 2048`。
3. **决定性证据**是厂商内核自己打印的保留内存映射
   （`v12_coldboot1.log:155-156`）：
   ```
   creating mapping for reserved memory phys 0x0e000000 ... size 0x02000000 for fpm_pool
   creating mapping for reserved memory phys 0x0d800000 ... size 0x00800000 for rnr_tbls
   ```
   配合 CFE 的 `XRDP INIT FPM Address 000000001e000000`，可以看出
   `0x1e000000 & 0x0fffffff == 0x0e000000`：**Runner 通过 `0x1e000000` 这个
   别名访问 FPM 池，CPU 侧的物理基址是 `0x0e000000`，容量 32 MiB。**

   于是 `0x3f2303c0 & 0x0fffffff = 0x0f2303c0`，正好落在
   `0x0e000000..0x0fffffff` 之内，偏移 `0x12303c0`，也就是 FPM 的
   buffer #9312。CFE 交棒前已经收过 51k 帧，其中一部分就是 Runner 直接
   从 FPM 池分配的——它们从来就不在 CPU-RX 池里。

   `rnr_tbls`（`0x0d800000`，8 MiB）是 Runner 的表池，不装报文。

4. `dst == src` 是**打印 bug**：v0.4.1 打印的 `dst` 其实是 `skb->data`，
   也就是 `memcpy` 的目标，内容当然和 `src` 一样。现在打印的是
   `frame_dst`（`src`）与 `frame_src`（`src + ETH_ALEN`）。

### v0.4.2 的改法

- 新增 `FPM_POOL_PHYS 0x0e000000` / `FPM_POOL_SIZE 0x02000000` /
  `FPM_BUF_SIZE 2048`，在 `probe()` 里用
  `devm_memremap(..., MEMREMAP_WC)` 映射；映射失败只 `dev_warn`，不影响
  RX 池那条主路径。
- 新增 `xrdp_rx_resolve()`：对 `w0` 依次尝试
  `0xffffffff` / `0x1fffffff` / `0x0fffffff` / `0x3fffffff` 四种掩码，
  每种掩码再分别对 CPU-RX 池和 FPM 池做 `offset + need <= size` 边界检查，
  返回第一个命中的区域；命中后由调用方再加上 `data_offset`。
- 无法解析时，前 3 个描述符打印完整的原始 `w0 w1 w2 w3`，外加
  `abs/plen/off/valid`、两个候选地址 `c1/c2` 以及
  `fpm_idx(c2)`（`c2` 相对 FPM 池的 buffer 序号，越界则为 `-1`）。
  第 4 个起静默计数，避免刷屏。
- 首包打印改为
  `phys=%08x via=%s/cand%d frame_dst=%pM frame_src=%pM ethertype=%04x GRPKT=%08x`，
  `via` 直接告诉你这个包是从哪个池、用哪个掩码解析出来的。
- `ndo_start_xmit()` 在发布前先读一次 `egress` 计数；SBPM 分配失败时打印
  `alloc/rply/free_rply/getnext_rply/bn0/bn1/bns` 全部原始值，成功时打印
  `egress_before/egress_now` 与 4 个 PD 字、`bb_dest`、`wakeup`。

### `bin/ping`

`boot25.log` 里 `TX packets = 0`，因为 initramfs 里没有任何能发包的工具
（busybox 这份构建**没有 ping applet**，`bin/busybox --list` 里没有它）。
本轮静态编译了一个 `bin/ping`（708456 B，aarch64 static），支持
`-c/-i/-s/-w`，`SOCK_DGRAM` 优先、失败回退 `SOCK_RAW`，自动跳过 IPv4 头。
下轮真机上直接 `ping -c 4 192.168.1.2` 就能同时触发 ARP、`ndo_start_xmit()`
和 RX 回程。

**打包注意**：`initramfs_612.cpio` 必须是**未压缩**的 newc cpio。
`_patch/m2g_repack2.sh` 里 `find . -mindepth 1 -print0 | cpio -o -H newc
--null -R 0:0`，打成 gzip 会让内核内嵌的内容和磁盘上的对不上。

### 需要实机确认

1. `via=` 会不会出现 `fpm/cand3`——如果出现，说明掩码表要再加一档。
2. `fpm_idx(c2)` 打印出来是不是一个合理的 buffer 序号（0..16383）。
3. `ping` 之后 `ip -s link show eth0` 的 `TX packets` 是否非 0，以及
   `egress_now` 是否真的在涨。

## Milestone 2H (Run #27)：TX 改走 CFE 的 `0x82c40780` 提交路径

### 先说结论

2G 的 v0.4.2 已经把 RX 做到字节级精确（`boot26.log` 首包
`frame_dst=c4:a1:51:0f:16:d2 frame_src=10:7c:61:62:2b:2d ethertype=0800`），
但 TX 是 `egress_before=00 egress_now=00`。SBPM 那边其实全对——`bn0=8
bn1=8 bns=1`，分配成功、PSRAM 拷贝也成功。**错的只有"写到哪里"和"写成
什么样"**：v0.4.2 写的是 GEN45 的 32 字节描述符、发布在 `core0+0x50`
（`0x82c00050`）、目标表在 `core0+0xdc`（`0x82c000dc`），而 CFE 从头到尾
不碰这两个位置（实测全 0）。CFE 每次初始化有线口都会打印：

```
cpu_tx_ring_init: TX ring initialized. PD ring at 0000000082c40780
```

`0x82c40780` = **Runner core2 SRAM + `0x780`**（`0x82c40000 + 0x780`），
不是 core0。

### 实证：CFE 发一个包，内存里只有 4 个地方动

对 CFE 自身的 TFTP 发包做了前后 9 个区域的完整快照对比
（`docs/TX帧在core2SRAM_决定性发现.md`）：

| 地址 | 变化 | 含义 |
|---|---|---|
| `0x82c40000` | 出现完整以太网帧 | TX 帧缓冲 |
| `0x82c40780` | 16 字节 × 8 槽被写 | TX PD ring |
| `0x82c00800` | `0x01000010` ↔ `0x01000030` | PD FIFO 生产者索引翻转 |
| `0x82d00024/28/2c/5c` | 递增 | RNR_REGS 只读状态 |

**`0x82d00004`（`RNR_CFG_CPU_WAKEUP`）全程为 0** —— CFE 自己发包根本不敲
wakeup。这也解释了 2G 里 `wakeup=00000001` 为什么毫无作用。

### CFE 的 16 字节 PD 格式（实测）

```
w0 = 0x00000000
w1 = 0x2a008041      [31:22] = 帧长（168 → 42 字节 ARP）
                     [17:0]  = 0x8041（缓冲号 / 标志）
w2 = 0x00100014      [13:0]  = 0x14 = 20（data offset）
w3 = 0x00000020      BB_ID_TX_LAN = 32（Port 0）
```

长度字段的实证：同一条描述符在 42 字节 ARP 时是 `2a008041`，换成 75 字节
TFTP 帧后变成 `4b008041` —— 只有 `w1[31:22]` 变了。

这套格式和 `rdd_data_structures.h` 里的 GEN45 32 字节描述符**完全不是
一个东西**：GEN45 那边 `w1[31:22]`=长度、`w1[17:0]`=缓冲号、
`w2=0x00100014`、`w3=0x00000020`，字段位置看着像，但结构体大小、发布
地址、FIFO 索引、wakeup 全不一样，混用必然 egress 不动。

### v0.5 的改法

`drivers/net/ethernet/broadcom/bcm6856_xrdp_eth.c` 新增
`xrdp_tx_publish_cfe()`，严格按上面实测的顺序：

1. 帧写到 `core2 + 0x000`（不足 `TX_MIN_LEN` 补 0）。
2. PD 写到 `core2 + 0x780`，**`w0/w2/w3` 先写，`w1` 最后写**——`w1` 里
   带长度，最后写才是"提交"语义。
3. 翻转 `core0 + 0x800` 的 PD FIFO 生产者索引：读回是 `0x01000010` 就写
   `0x01000030`，反之写 `0x01000010`。
4. `udelay(50)` 读回 PD 与 FIFO，再 `udelay(200)` 读一次。

首包会打印四行，一次开机就能判断到底卡在哪：

```
XRDP first CFE-TX: len=... data=... bn0=...(0x%04x) w1=...
pd before=... / after=... / late=...
fifo before=... / wrote=... / after=... / late=...
GTPKT before=... / after=... / late=... (delta=%d)  GTBYT/GTPOK/GTUC
```

- `pd late` 变了 → Runner 消费了描述符。
- `fifo after` 变回原值 → 硬件自己走了。
- `GTPKT` 涨了 → UNIMAC 真的把帧发出去了（`GTPKT` 在
  `0x82da8000 + 0x0a8`，`GTBYT=+0xe8`、`GTPOK=+0xec`、`GTUC=+0xf0`，
  来自 `unimac_drv.h:125,141` 与 `6856_map_part.h:3511`）。

GEN45 那条老路没有删，挂在模块参数后面：

```
insmod bcm6856_xrdp_eth.ko tx_gen45_ring=1
```

内置进 Image 的话用 `bcm6856_xrdp_eth.tx_gen45_ring=1` 走内核命令行。
一个 Image 可以试两条路径，不用重编。

`probe()` 新增 `devm_ioremap(RNR_MEM_CORE2_PHYS=0x82c40000, 0x1000)`，
`probe()` 和 `open()` 都会调 `xrdp_dump_tx_state()` 打一遍
`0x82c40780` 前 4 字 + `0x82c00800` + 4 个 TX MIB。

### RX 零回退

v0.4.2 的 `xrdp_rx_resolve()`（4 种掩码 × rx-pool/FPM 两个池）、
`devm_memremap` 的 RX 池与 FPM 池映射、首包 `via=` 打印全部原样保留。
本轮一行没动。

### 编译与验证

- `make -j12 ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- Image ...`：
  `MAKE_EXIT=0`，`errors=0`，`warnings=0`。
- `Image` 26359816 B（25.14 MiB，< 32 MiB），MD5
  `cbe37316d59b3f38f6572e6985d72d90`。
- `bcm6856-tewa-1000g.dtb` 7046 B，MD5
  `72392d8642177bce8d8b5a44eb8c9364`（本轮未改 DTS，与 2G 一致）。
- 对象审计：`bcm6856_xrdp_eth.o` 里 `R_AARCH64_CALL26 devm_ioremap` × 7，
  反汇编能查到 `mov x1, #0x82c40000`、`add x2, x2, #0x780`、
  `mov w5, #0x10`、`mov w0, #0x30`——常量确实编进去了。
- Image 字符串命中：`v0.5`、`CFE-TX ring`、`82c40780`、`first CFE-TX`、
  `GTPKT before`、`tx_gen45_ring`、`pd before=`。
- 6 个补丁 dry-run 全 `OK`（`ALL_DRYRUN_FAIL=0`），真实叠加全 `APPLIED`
  （`ALL_APPLY_FAIL=0`），7 个文件逐字节 `MATCH`。

### 需要实机确认

1. `pd late=` 有没有被 Runner 改写——这是"描述符是否被消费"的唯一硬证据。
2. `fifo after=` 是保持我们写的值，还是被硬件翻回去。
3. `GTPKT delta` 是否 > 0——这是"帧有没有真的从 UNIMAC 出去"的唯一硬证据。
4. `ping 192.168.1.2` 能不能收到回程（RX 已经证明是通的，回程只差 TX）。
5. 如果 `pd late` 没变、`GTPKT delta=0`，说明 `0x82c00800` 的翻转协议还差
   一步（比如需要在写 PD 前先读一次 FIFO 做握手），下一步就在
   `0x82c00800` 和 `0x82c00804` 上做单步观测。

## Milestone 2I (Run #28)：PD 字节序与 `w1` 位域的实证修正（v0.5.1）

### 一句话

v0.5 把 PD 写错了字节序和位域。同一个函数里读同一个槽位，`before` 与
`after` 差了整整一次 16 位半字交换——这就是 `GTPKT delta=0` 的全部原因。

### 铁证：`boot27.log` 里 `before` 与 `after` 的对比

```
XRDP CFE-TX pd before=00000000/4180002e/14001000/20000000
               after =00000000/0f000000/00100014/00000020
               late  =00000000/0f000000/00100014/00000020
XRDP CFE-TX fifo before=01000030 wrote=01000010 after=01000010 late=01000010
XRDP CFE-TX GTPKT before=0000cce1 after=0000cce1 late=0000cce1 (delta=0)
```

两处独立自洽的交叉验证：

1. **`w2` / `w3` 是纯粹的半字交换**
   `bswap32(0x14001000) = 0x00100014`、`bswap32(0x20000000) = 0x00000020`。
   CFE 留下的就是 `0x14001000` / `0x20000000`，v0.5 写进去的是它们的字节反转。

2. **`w1` 的归档 `md.l` 快照反推同构**
   `docs/TX帧在core2SRAM_决定性发现.md` §8.2 记录的 `md.l` 是小端视图：
   `d0: 2a008041 → 4b008041`。做一次 `bswap32`：
   `0x2a008041 → 0x4180002a`（`0x2a = 42`，正是 ARP 应答长度）
   `0x4b008041 → 0x4180004b`（`0x4b = 75`，正是 TFTP 帧长度）
   与 `before=4180002e`（`0x2e = 46`，CFE 最后一个 TFTP ACK）完全同构。

所以真实布局（以驱动已有的 `be32` 视角）是：

```
w0 = 0x00000000
w1 = token | length     token 在 [31:16]（slot 0 = 0x4180），length 在 [15:0]
w2 = 0x14001000
w3 = 0x20000000         ABS 位是 byte12 bit5（0x20），这里表现为 bit29
```

v0.5 写的 `0f000000` 等于把长度 `0x3c` 左移 22 位后又被字节反转，既丢了
`0x4180` 令牌，又完全错位。

### 细节 A：帧起始偏移是 `+0x00`，不是 `+0x14`

`docs/TX帧在core2SRAM_决定性发现.md` §2 的 16 进制快照（`+00` 起）：

```
[+00] 62617c10  [+04] a1c42d2b  [+08] d2160f51  [+0c] 01000608
[+10] 04060008  [+14] a1c40200  [+18] d2160f51  [+1c] 0101a8c0
```

按小端还原字节：`10 7c 61 62 | 2b 2d c4 a1 | 51 0f 16 d2 | 08 06 | ...`

- 偏移 `0x00` 起就是 **目的 MAC** `10:7c:61:62:2b:2d`（PC 的 MAC）
- 偏移 `0x0c` 是 ethertype `0x0806`（ARP）
- 偏移 `0x14` 是 **ARP opcode `0x0002`**（ARP Reply）

所以 `w2` 里的 `0x14` 是描述符内部的 data offset 字段，**不是帧缓冲偏移**。
帧数据从 `core2+0x000` 起按普通字节序写入即可（驱动的 `writeb()` 循环已经
是正确的），不需要 `memcpy_toio` 之外任何特殊处理。

### 细节 B：CFE 永远写 slot 0，`0x82c00800` 只是门铃

三条实证：

1. `boot27.log` 的 `before`（当时 `fifo=0x01000030`）读出来是
   `4180002e`，而 `4180002e` 正是 slot 0（`0x82c40780`）里 CFE 留下的值。
   如果 FIFO 值真的在选择槽位，`fifo=0x30` 应该读到 slot 3。
2. `docs/TX帧在core2SRAM_决定性发现.md` §3.2 的 8 条描述符 dump 显示
   `[+04]`（即 slot 0 的 `w1`）从 `2a008041` 变成 `4b008041`，**变化的是
   slot 0**；其余 `[+14]`/`[+24]` 等是环初始化时就写好的静态令牌
   （`2e009043`/`2e00a045`，令牌依次 `0x4181`/`0x4182`…），不随包变化。
3. `docs/TX提交机制破解_PD_FIFO.md` §2.1 记录的翻转规律是
   `0x01000030 → 0x01000010 → 0x01000030`，**每发一个包就翻一次**，
   与"选择槽位"的语义不符，与"有新工作"的门铃语义吻合。

结论：PD 固定写 `0x82c40780`（slot 0），写完翻转 `0x82c00800`。
**不写 `0x82d00004`（wakeup）**——CFE 自己发包时它全程为 0（`boot27.log`
与 `docs/TX帧在core2SRAM_决定性发现.md` §4.1 双重确认）。

驱动仍然暴露 `tx_slot=0..3` 模块参数，万一上面的推断在实机上不成立，
不用重编就能换槽位试。

### v0.5.1 的改动

`drivers/net/ethernet/broadcom/bcm6856_xrdp_eth.c`：

```c
#define CFE_PD_W1_FLAGS   0x41800000u   /* slot-0 token; low half = length */
#define CFE_PD_W2         0x14001000u
#define CFE_PD_W3         0x20000000u
#define CFE_PD_LEN_MAX    0xffffu       /* length lives in w1[15:0] */
#define CFE_PD_SLOTS      4             /* 4 x 16 bytes at core2+0x780 */
```

`xrdp_tx_publish_cfe()` 的关键三行：

```c
token = pd_before[1] & 0xffff0000u;      /* 保留 CFE 写好的槽位令牌 */
if (!token)
        token = CFE_PD_W1_FLAGS;
w1 = token | (len & CFE_PD_LEN_MAX);     /* 长度在低 16 位 */
```

写序不变（`w0`/`w2`/`w3` 先，`w1` 最后），门铃不变（翻转 `0x82c00800`），
`GTPKT` 基线/增量打印不变。

令牌从槽位里**原样继承**而不是硬编码 `0x4180`，这样 `after=` 与 `before=`
永远可以直接逐字比对：发 60 字节帧时应当看到

```
before=00000000/4180002e/14001000/20000000
after =00000000/4180003c/14001000/20000000
```

只有 `w1` 的低 16 位从 `0x002e` 变成 `0x003c`，其余三个字一字不差。

同时把 `bn0` 参数从函数签名里去掉（CFE 的 PD 不用 SBPM 缓冲号，它走
`core2+0x000` 绝对地址），`tx_slot` 参数加入 `module_param`。

### RX 零回退

`xrdp_rx_resolve()`、双池 `devm_memremap`、`via=` 首包打印、`rx_bad_phys`
计数全部原样保留，本轮一行没动。

### 编译与验证

- `MAKE_EXIT=0`，`errors=0`，`warnings=0`。
- `Image` 26359816 B（25.14 MiB，< 32 MiB），MD5
  `a0d3a3a752af5169417a52b047b38ae8`。
- `bcm6856-tewa-1000g.dtb` 7046 B，MD5
  `72392d8642177bce8d8b5a44eb8c9364`（本轮未改 DTS）。
- 常量确实编入：反汇编命中 `mov w1, #0x20000000`（`w3`）与
  `mov w0, #0x41800000`（令牌），以及 `movk w0, #0x10, lsl #16`
  ——后者正是 `cpu_to_be32(0x14001000)` 被编译器折叠成 `0x00100014` 的结果。
- Image 字符串命中：`v0.5.1`、`first CFE-TX: slot=%d`、`tx_slot`、
  `token=%08x w1=%08x`。
- 6 个补丁 dry-run 全 `OK`（`ALL_DRYRUN_FAIL=0`），真实叠加全 `APPLIED`
  （`ALL_APPLY_FAIL=0`），7 个文件逐字节 `MATCH`。

### 需要实机确认

1. `after=` 是否等于 `before=` 但 `w1` 低 16 位变成帧长——
   这是"字节序已修正"的直接判据。
2. `pd late=` 是否被 Runner 改写。
3. `GTPKT delta` 是否 > 0——帧是否真的从 UNIMAC 出去。
4. `ping 192.168.1.2` 能否收到回程。
5. 若 `after` 正确但 `GTPKT delta` 仍为 0，说明门铃协议还差一步；
   届时用 `tx_slot=1/2/3` 逐个试槽位，无需重编。

---

## Milestone 2J (Run #29)：找到 CFE 真正的发包门铃（v0.5.2）

### boot28.log 把范围锁死到「门铃」这一件事

v0.5.1 交出的描述符与 CFE 自己留下的那一份**逐字同构**：

```text
XRDP CFE-TX pd before=00000000/4180002e/14001000/20000000
               after =00000000/4180003c/14001000/20000000
               late  =00000000/4180003c/14001000/20000000
XRDP CFE-TX fifo before=01000010 wrote=01000030 after=01000030 late=01000030
XRDP CFE-TX GTPKT before=0000cce2 after=0000cce2 late=0000cce2 (delta=0)
```

`w2`/`w3` 一字未动、`w1` 只有低 16 位从 `0x002e` 变成 `0x003c`（46 → 60，
正是新帧长），令牌 `0x4180` 原样继承 —— 描述符格式、字节序、位域已经
不可能再是问题。但 `UNIMAC GTPKT` 三个采样点完全不动，说明硬件根本没
被通知「有新包」。

### 不再猜：厂商 XRDP 源码就在盘上

2H/2I 曾把 `0x82c00800` 当作门铃，理由是「CFE 每次发包都在
`0x01000010` 与 `0x01000030` 之间翻转一次」。这个观察是对的，结论是错的。

先尝试反汇编 `cfe_full_fixed.bin`（4317184 B，MD5
`7740a7cd51b787adc49fb86e8ab133aa`）：无 ELF 头、无 FDT magic、无
xz/zstd/bzip2/lz4 魔数，`a64_stp_x29` 只命中 1 处、`arm32_push_lr` 命中
1133 处但按 4 KiB 块分布完全杂乱，`objdump -D -b binary -m aarch64
--adjust-vma=0x01067500` 与 `-m arm --adjust-vma=0x07a800` 解出的都是数据
垃圾。`docs/CFE反汇编成功_字节重排破解.md` §七 自己也记录了重排规则在
`0xb0078` 处解出的 `stp` 立即数不对（`0xa9bd03fd` vs 正确的 `0xa9bd7ffd`）。

真正需要的答案在 `workdirs_工作与逆向目录/reverse_src/` 下，是完整的厂商
XRDP / CFE 源码树，不需要再碰二进制。

### 门铃真身

`reverse_src/xrdp/rdd_data_structures.h:164-168`：

```c
static inline void rnr_regs_cfg_cpu_wakeup_set(uint8_t rnr_id, uint8_t thread_num)
{
	writel(thread_num, RNR_REGS_ADDR_CORE0+0x4);
}
```

`reverse_src/xrdp/rdd_data_structures.h:25`：

```c
#define RNR_REGS_ADDR_CORE0  0x82d00000
```

`reverse_src/xrdp/bcmbca_xrdp_api.c:18-19`：

```c
#define cfe_core_runner_image 0
#define IMAGE_0_CFE_CORE_CPU_TX_THREAD_NUMBER 1
```

`:302` 与 `:353` 两处调用：

```c
rnr_regs_cfg_cpu_wakeup_set(cfe_core_runner_image,
                            IMAGE_0_CFE_CORE_CPU_TX_THREAD_NUMBER);
```

合起来就是一句话：**一次 `writel(1, 0x82d00004)`。**

这是一条**自清零命令寄存器** —— 写完立刻回 0。CFE 自己发完包之后读回
0，2H/2I 因此判定「CFE 全程没写过它」，把门铃错过了整整两个里程碑。

而 `0x82c00800` 的真名是 `RDD_SRAM_PD_FIFO_PTR(0)`
（`rdd_data_structures.h:86`，`rdp_runner_core_addr[core] + 0x800`），是
**CPU-RX 描述符 FIFO 的索引**，`GetPdFromRamFifo()` / `cpu_ring_read_packet()`
用它取 RX 描述符。拿它当 TX 门铃翻转，唯一的效果是扰动已经字节级精确的
RX 路径。

### `rdd_cpu_tx_sbpm()` 的完整写序列（`bcmbca_xrdp_api.c:310-357`）

```c
tx_pd   = RDD_BBH_TX_RING_TABLE_PTR(0);        /* rdp_runner_core_addr[0] + 0x50  */
bb_dest = RDD_BB_DESTINATION_TABLE_PTR(0);     /* rdp_runner_core_addr[0] + 0xdc  */
memset((void *)tx_pd, 0, CPU_TX_DESCRIPTOR_STRUCT_SIZE);   /* 32 字节 */
RDD_BBH_TX_DESCRIPTOR_SOF_WRITE(0, tx_pd);
RDD_BBH_TX_DESCRIPTOR_LAST_WRITE(1, tx_pd);
RDD_BBH_TX_DESCRIPTOR_AGG_PD_WRITE(0, tx_pd);
RDD_BBH_TX_DESCRIPTOR_ABS_WRITE(0, tx_pd);
RDD_BBH_TX_DESCRIPTOR_SOP_WRITE(0, tx_pd);
RDD_BBH_TX_DESCRIPTOR_BN0_FIRST_WRITE(bn0, tx_pd);
RDD_BBH_TX_DESCRIPTOR_BN1_FIRST_WRITE(bn1, tx_pd);
RDD_BBH_TX_DESCRIPTOR_TARGET_MEM_0_WRITE(1, tx_pd);
RDD_BBH_TX_DESCRIPTOR_TARGET_MEM_1_WRITE(1, tx_pd);
RDD_BBH_TX_DESCRIPTOR_BN_NUM_WRITE(bns_num, tx_pd);
bb_id = __rdd_cpu_tx_get_bb_id(tx_port);
RDD_BB_DESTINATION_ENTRY_BB_DESTINATION_WRITE(bb_id, bb_dest);
RDD_BBH_TX_DESCRIPTOR_PACKET_LENGTH_WRITE(length, tx_pd);  /* 必须最后写 */
bbh_ingress_counter[tx_port] += 1;
rnr_regs_cfg_cpu_wakeup_set(cfe_core_runner_image,
                            IMAGE_0_CFE_CORE_CPU_TX_THREAD_NUMBER);
```

`__rdd_cpu_tx_get_bb_id()`（`rdd_data_structures.h:198-216`）在 6856 上走
`#else` 分支，返回 `BB_ID_TX_LAN + (tx_port << 6)`，port 0 即 32。

`__rdd_cpu_tx_poll()`（`:193-256`）给出背压判据：
`RDD_CPU_TX_MAX_ITERS 2`、`RDD_CPU_TX_ITER_DELAY 1000`、
`(bbh_ingress_counter[tx_port] - egress) >= 8` 即报
`"non empty at bbh full(ingress=%d,egress=%d,diff=%d)"`。

### v0.5.2 的改动

`drivers/net/ethernet/broadcom/bcm6856_xrdp_eth.c`（1368 行）：

1. `#define DRV_VERSION "v0.5.2"`，文件头 banner 同步。
2. 新增宏 `RNR_TBL_CAND_A_PHYS 0x82d80000`、`RNR_TBL_CAND_B_PHYS 0x82d90000`、
   `RNR_BBH_TX_PD_OFF 0x050`、`RNR_BB_DEST_OFF 0x0dc`、
   `RNR_EGRESS_OFF 0x180`、`CPU_WAKEUP_THREAD 1u`。
3. `xrdp_tx_publish_cfe()` 的「步骤 3」换成真正的门铃：

   ```c
   priv->tx_wakeup_last = CPU_WAKEUP_THREAD;
   writel(CPU_WAKEUP_THREAD, priv->global + GLOBAL_CPU_WAKEUP);
   wmb();
   ```

   `0x800` 的翻转降级为 `if (tx_fifo_toggle) { ... }`，默认关闭
   （新增 `module_param(tx_fifo_toggle, bool, 0644)`）。
4. 首包日志新增一行：

   ```text
   XRDP CFE-TX wakeup@82d00004 before=%08x wrote=%08x after=%08x late=%08x
   ```

   `before` 是写之前读回值（自清零所以是 0），`after` 是 `udelay(50)` 后
   读回值，`late` 是再 `udelay(200)` 后读回值。原来的 `fifo` 行追加
   `(toggle=%d)`。
5. 新增 `xrdp_tx_probe_rings()`：在 `probe()` 与 `open()` 各调一次，**只读**
   打印三个候选 Runner-core 基址（`0x82d80000`、`0x82d90000`、
   `0x82c00000`）上的 `pd@+50`（两个字）、`bb_dest@+dc`、`egress@+180`，
   以及 `wakeup@82d00004` 的当前值。
   为什么要打三处：`rdp_runner_core_addr[]` 在运行时才填
   （`runner_drv/rdp_drv_rnr.c:90`，取 `RU_BLK(RNR_MEM).addr[i] +
   RU_REG_OFFSET(RNR_MEM, HIGH)`），而盘上两份记录互相矛盾 ——
   `docs/最终诊断.md` 记 `rdpa.ko` `.data` 里是
   `{0x82D90000, 0x82D92000}`，U-Boot 移植期却在 `0x82D80000` 读到了有效
   Runner core 头（`00000101 00005fbf 00000012 0f201401`）。两个都映射、
   都读，让第一次 boot 的日志直接给出答案，而不是再赌一轮。
6. `probe()` 增加两个 `devm_ioremap(..., SUBBLK_SIZE)`，失败只 `dev_warn`。
7. `dev_info` 注册行与 `MODULE_DESCRIPTION` 都带上 `82d00004 wakeup`。

RX 一行未动：`xrdp_rx_resolve()`、双池 `devm_memremap`、`via=` 首包打印、
`rx_bad_phys` 计数、`rx_live`/`rx_dumped` 全部原样。

### 编译与验证

- `MAKE_EXIT=0`，`errors=0`，`warnings=0`。
- `Image` 26359816 B（25.14 MiB，< 32 MiB），MD5
  `62cdd12c2bdb776a6cd8c237a6aa14b6`。
- `bcm6856-tewa-1000g.dtb` 7046 B，MD5
  `72392d8642177bce8d8b5a44eb8c9364`；`bcm6856-tewa-1000g.dts` 13137 B，
  MD5 `7b47d129ab55a96db6ed58e3a04b659c`（本轮未改 DTS，三者与 2I 完全一致）。
- `file` → `Linux kernel ARM64 boot executable Image, little-endian, 4K pages`。
- `dtc -I dtb -O dts` → `dtc_exit=0`、`dtc_stderr_lines=0`；节点计数
  `pcie@80040000`=1、`pcie@80050000`=1、`brcm,bcm6856-pcie`=3、
  `dma-ranges`=3、`ethernet@82000000`=1、`brcm,bcm6856-xrdp-eth`=1、
  `reserved@11aa000`=1、`reserved@d800000`=1、`read-only`=5、
  `spin-table`=1、`serial0:115200n8`=1、`earlycon console=ttyS0`=1。
- `.config` 15 项全命中（`CONFIG_ARM64_VA_BITS=39`、
  `# CONFIG_RANDOMIZE_BASE is not set`、`# CONFIG_SERIAL_8250 is not set`、
  `CONFIG_SERIAL_BCM63XX=y`、`CONFIG_SERIAL_BCM63XX_CONSOLE=y`、
  `CONFIG_INITRAMFS_SOURCE="/root/work/initramfs_612.cpio"`、
  `CONFIG_BCM6856_XRDP_ETH=y`、`CONFIG_BCM_PMB=y`、
  `CONFIG_PCIE_BRCMSTB=y`、`CONFIG_B43=y`、`CONFIG_MFD_SYSCON=y`、
  `CONFIG_POWER_RESET=y`、`CONFIG_POWER_RESET_SYSCON=y`、
  `CONFIG_PHY_BRCM_USB=y`、`CONFIG_PCI=y`）。
- `head.S` 与 `.orig` diff 11 行、`changed_pairs=2`，仅
  `- mov w0, #BOOT_CPU_MODE_EL2` / `+ mov w0, #BOOT_CPU_MODE_EL1`。
- `drivers/watchdog/bcm7038_wdt.c` diff=0、
  `drivers/power/reset/syscon-reboot.c` diff=0。
- Image 内字符串命中 `v0.5.2`，以及
  `XRDP RNR 82d80000: pd@+50=%08x/%08x bb_dest@+dc=%08x egress@+180=%08x`、
  `XRDP RNR 82d90000: ...`、`XRDP CFE-TX wakeup@82d00004 before=%08x ...`。
- 6 个补丁 dry-run 全 `OK`（`ALL_DRYRUN_FAIL=0`），真实叠加全 `APPLIED`
  （`ALL_APPLY_FAIL=0`），7 个文件逐字节 `MATCH`。

### 需要实机确认

1. `XRDP RNR 82d80000:` 与 `XRDP RNR 82d90000:` 两行里，哪一行的
   `pd@+50` / `bb_dest@+dc` 是结构化值（而不是 `deadbeef` / `ff3ff3ff`
   填充）——那一行就是真正的 `rdp_runner_core_addr[0]`。
2. `wakeup@82d00004 now=00000000` 属于预期（自清零命令寄存器）；
   关键是 `CFE-TX wakeup@82d00004 before=00000000 wrote=00000001`。
3. `GTPKT delta` 是否 > 0。这是「帧真的从 UNIMAC 出去」的唯一判据。
4. 若 `GTPKT delta` 仍为 0，下一步是把 PD 搬到第 1 步确认的
   `rdp_runner_core_addr[0] + 0x50`（32 字节 GEN45 描述符，配合
   `drv_sbpm_alloc_list()` 分配的 BN），而不是继续用 CFE 的 16 字节残留
   PD —— v0.4 走的就是那条路，只是当时缺了 `0x82d00004` 这一下。

## Milestone 2K (Run #30) -- measure the Runner, stop guessing the doorbell

Run #29 (`boot29.log`) produced the decisive datapoint:

```
XRDP RNR 82d80000: pd@+50=deadbeef/deadbeef bb_dest@+dc=ff3ff3ff egress@+180=ff3ff3ff
XRDP RNR 82d90000: pd@+50=00000000/00000000 bb_dest@+dc=deadbeef egress@+180=deadbeef
XRDP RNR 82c00000: pd@+50=00000000/00000000 bb_dest@+dc=00000000 egress@+180=00000000
XRDP CFE-TX pd before=00000000/4180002e/14001000/20000000 after=00000000/4180003c/14001000/20000000
XRDP CFE-TX wakeup@82d00004 before=00000000 wrote=00000001 after=00000001 late=00000001
XRDP CFE-TX GTPKT before=0000cce2 after=0000cce2 late=0000cce2 (delta=0)
```

Three facts follow, and only one of them was expected.

**1. The doorbell address and value were already correct.** Milestone 2J took
them from `xrdp/rdd_data_structures.h:164-168`, and the BCM6856 branch at
`:24-29` defines exactly one `RNR_REGS_ADDR_CORE0` (0x82d00000) with no
per-core variant and no bit encoding -- the stored value is the thread number
itself (`bcmbca_xrdp_api.c:19`, `= 1`). There is nothing else to try.

**2. `rdp_runner_core_addr[0]` really is 0x82c00000, and the rdpa layout is
not what this box runs.** `xrdp/data_path_6856.c:26` holds the only
`ACCESS_LOG_OP_SET_CORE_ADDR` tuple in the whole table, `{ 0x5c00000, 0x0 }`.
`access_logging.h` encodes that word as `addr:24 / op:4 / size:4` with
`addr_used = addr + 0x82000000`:

```
op   = (0x05c00000 >> 24) & 0xf           = 5   (SET_CORE_ADDR)
addr = (0x05c00000 & 0xffffff) + 0x82000000 = 0x82c00000
idx  = 0
```

so the rdpa layout would put the BBH TX PD at `0x82c00050`, the BB destination
table at `0x82c000dc` and the egress counter at `0x82c00180`. Run #29 read all
three as zero. CFE's live ring is the 16-byte one at `0x82c40780` (RNR core2
data + 0x780), so CFE and the rdpa kernel driver configure **different XRDP
images** -- which is why ringing the GEN45 doorbell wakes nothing.

**3. `0x82c00800` is an RX index, not a TX doorbell.** It is
`RDD_SRAM_PD_FIFO_PTR(0)`, the CPU-RX descriptor FIFO consumed by
`cpu_ring_read_packet()` / `GetPdFromRamFifo()` in 4-word steps. Milestones
2H/2I were toggling the RX FIFO.

### What v0.5.3 changes

Nothing behavioural. Every addition is a read or a log:

* **self-clear probe** -- after the `0x82d00004` store, poll
  `RNR_CFG_CPU_WAKEUP` for 2 ms and log `consumed=0/1`. A vendor CFE send
  leaves it at 0, so `consumed=0` with the correct address and value means
  "nobody is listening", not "wrong register". A `netdev_warn` states that
  conclusion explicitly.
* **`xrdp_rnr_global_dump()`** -- dumps `0x82d00000..0x82d0003c` plus `PC_STS`
  at `+0x5c`, at `open()` and once after the first real transmit. The same
  three offsets are read by the U-Boot port's
  `bcmbca_xrdp_rnr_recover.c:36-38`. **PC_STS moving between the two samples
  proves the Runner is executing; a static PC proves it is parked.**
* **`xrdp_core2_scan()`** -- dumps `0x82c40700..0x82c40840`, i.e. the 192 bytes
  before the CFE PD ring and the 192 after it, annotating the four PD slots and
  `0x82c00800`. A cursor the Runner polls has to live in that page.

`DRV_VERSION` is `v0.5.3`, `MODULE_DESCRIPTION` mentions "measured 82d00004
wakeup", and the Kconfig title/help carry the same reasoning.

### Why the Runner itself is not restarted

`uboot/net_port/drivers/net/bcmbca/xrdp/bcmbca_xrdp_rnr_recover.c` documents
that CFE loads all eight Runner core images and then `RNR_INST` becomes
hardware write-protected. Recovering TX requires an RC-domain power cycle plus
the complete `fw_binary_0..7` microcode set; this tree carries `fw_binary_0`
only, so writing core0 alone would "disturb a working PMC/domain state,
strictly worse than doing nothing". Milestone 2K therefore measures instead of
resetting.

### Files touched in 2K

* `drivers/net/ethernet/broadcom/bcm6856_xrdp_eth.c` -- v0.5.3
  (v0.5.2 backup kept as `.orig2j`)
* `drivers/net/ethernet/broadcom/Kconfig` -- title and help

### Build and verification

```
MAKE_EXIT=0  errors=0  warnings=0
Image 26359816 B (25.14 MiB)  md5 2685d18ffd5ec94b2c3370ce3b403ade
DTB   7046 B                  md5 72392d8642177bce8d8b5a44eb8c9364
dtc -I dtb -O dts: exit 0, 0 stderr lines
patch -p1 --dry-run x6: ALL_DRYRUN_FAIL=0
apply to pristine copy: ALL_APPLY_FAIL=0, 8 files byte-identical MATCH
```

Patch line counts: 0001=11, 0002=338, 0003=229, 0004=420, 0005=138,
**0006=1734**.

### Deliverables added in 2K

* `config-6.12-tewa1000g` -- 127 config lines extracted from the live
  `.config`, ready for `scripts/kconfig/merge_config.sh`
* `tools/gpon-diag.c` -- verified `-O2 -static -Wall -Wextra -Werror` clean
* `tools/ping.c` -- same
* `docs/TEWA1000G_Mainline_6.12_Final_Report.md` -- support matrix, patch
  list, one-shot reproduction, zero-flash safety, `gpon-diag` usage

### Still open after 2K

XRDP CPU-TX. The next boot decides which of two states the box is in:

* `PC_STS` moves => the Runner runs and its CPU-TX thread polls a cursor we do
  not write; the `core2` scan should show it.
* `PC_STS` static => the Runner is parked; recovering it needs the full
  microcode set and an RC-domain power cycle, which is out of scope here.

Everything else in the matrix (SMP, UART, 512 MB RAM, NAND read-only, reboot,
USB 2.0/3.0, both PCIe ports, 2.4 GHz b43 with working DMA, I2C optical
diagnostics, XRDP RX) is verified on hardware.
