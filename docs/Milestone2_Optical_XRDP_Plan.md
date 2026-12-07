# Milestone 2A — TEWA-1000G 光口 (Optical) 与 XRDP 有线数据面开源路线图

> 本文所有结论均基于对实机日志、厂商源码树、厂商 ko 符号与 Linux 6.12.120 主线源码的**只读核对**，未对 Flash 做任何写入，5 个 NAND 分区保持 `read-only;`，未触碰 COM3 / 米家插座。
> 证据路径：`hardware/bcm6856_src/`、`uboot/net_port/`、`modules/*.ko`、`bcm963xx/6856_map_part.h`、`bcm963xx/6856_intr.h`、`/root/work/linux-6.12/`。

---

## 1. 光口硬件：I2C 可实现的开源能力边界

### 1.1 硬件与寄存器实证

| 项目 | 实证值 | 来源 |
|---|---|---|
| I2C 控制器基址 | `0xff802100`（`PERF_PHYS_BASE 0xff800000 + I2C_OFFSET 0x2100`） | `6856_map_part.h:145,169` |
| I2C 寄存器窗口 | `ff802100–ff80215f`（0x60），主线节点用 0x58 | `hardware/iomem.txt:25` |
| I2C0 中断 | `INTERRUPT_PER_I2C0_IRQ = SPI_TABLE_OFFSET2 + 19 = 96+19 = 115` (hwirq) → GIC SPI **83** | `6856_intr.h:41-44,84` |
| I2C1 中断 | `SPI_TABLE_OFFSET2 + 11 = 107` → GIC SPI 75 | `6856_intr.h:83` |
| PON 顶层寄存器 | `NGPON2_PHYS_BASE 0x82db4000`, size `0xE000` | `6856_map_part.h:215-216` |
| EPON 控制 | `EPON_TOP_RESET_OFFSET 0xdac004`、`EPON_CLK_PRG_BASE 0xdac800` | `6856_map_part.h:3524-3528` |

### 1.2 主线驱动匹配（已核对源码，非猜想）

- `drivers/i2c/busses/i2c-brcmstb.c` 的 `of_match`（`:732-737`）明确包含 `brcm,brcmper-i2c`；该兼容串即 Broadcom "peripheral I2C"（BSC）布局。
- probe 逻辑（`:651,657,669`）：中断**可选**（`platform_get_irq_optional`），拿不到中断自动降级为 polling；`data_regsz` 对 `brcm,brcmper-i2c` 设为 `sizeof(u8)`（8-bit 数据寄存器）——与 BCM6856 BSC 布局一致。
- 主线 `bcm4908.dtsi:606-613` 的 `i2c@2100` 用的正是 `brcm,brcmper-i2c` + `reg 0x58` + `clock-frequency=<97500>`。
- 已在 2A 中据此添加 `i2c0: i2c@ff802100`（`compatible="brcm,brcmper-i2c"`，`reg=<0 0xff802100 0 0x58>`，`interrupts=<GIC_SPI 83 IRQ_TYPE_LEVEL_HIGH>`，`status="okay"`），DTB 编译与 `dtc` roundtrip 均已通过。
- `.config` 已内置：`CONFIG_I2C=y`、`CONFIG_I2C_CHARDEV=y`、`CONFIG_I2C_BRCMSTB=y`、`CONFIG_I2C_BOARDINFO=y`。

### 1.3 光模块/DDM 探测能力（开源可做）

已交叉编译静态 ARM64 工具 `/root/work/initramfs_612/bin/i2cscan`（源码 `_patch/i2cscan.c`）：
- 打开 `/dev/i2c-0`，以 `I2C_RDWR` 扫描 `0x08..0x77`；
- 若 `0x50` 应答：读 SFF-8472 EEPROM vendor（offset 20..35）、model（40..55）；
- 若 `0x51` 应答：读 DDM（offset 96..105：温度/偏置电流/Rx 光功率/Tx 光功率原始字节）。

**主线 Linux 6.12 能做的**：I2C 总线枚举、SFF-8472 EEPROM/DDM 原始字节读取、激光器偏置/温度/光功率的**监控与呈现**（可写极简 hwmon 字符设备或直接用户态读）。这是纯 I2C 寄存器访问，无需闭源协议栈。

**主线做不到的**：GPON/EPON/XGPON 的 PLOAM/OMCI 协议栈、SERDES gearbox 初始化、光链路注册/测距/加密。

### 1.4 厂商 ko 实证（为何闭源栈不可直接复用）

- `modules/laser_dev.ko`（10424 B）：未定义符号依赖 `bcm_i2c_pon_optics_type_get` / `bcm_i2c_sfp_register_notifier` / `bcmsfp_read_word` / `opticaldet_get_xpon_i2c_bus_num` / `xpon_phy_generic_read|write`；导出 `Laser_Dev_Ioctl_Get_Nphtncs_Laser_Bias_Current/Temp/Votage/Rx_Optical_Pwr/Tx_Optical_Pwr` 字符设备 ioctl。→ 光功率监控本质是 **I2C + ioctl**，开源可重写。
- `modules/bcm_pondrv.ko`（392840 B）：字符串列出 `GPON / EPON_1G / EPON_2G / EPON_10G_SYM / EPON_10G_ASYM / XGPON_10G_2_5G / NGPON_10G_10G`；函数 `pon_drv_gpon_init`/`pon_drv_epon_init`/`ngpon_wan_post_init`、SERDES `ngpon_gearbox_tx_ctl/rx_ctl_0` 读写；依赖专有 BDMF/BPM API（`bdmf_trace`、`BpGetAePolarity`、`kerSysSetGpio*`、`remap_ru_block_addrs`）。→ **闭源 PON 栈无法在主线直接加载**。

**结论（开源边界）**：Milestone 2A 可稳定交付“I2C 光模块存在性 + SFF-8472 厂商/型号 + DDM 原始监控”。GPON/EPON 完整数据通路在可预见范围内只能靠自研开源栈（工作量极大）或保持闭源 ko 用户态桥接，不属于主线内核范畴。

---

## 2. 有线数据面：为何必须走 XRDP Runner（而非 BCM4908 unimac/sf2）

### 2.1 厂商实证：BCM6856 数据面是 XRDP/Runner 路径

- `hardware/bcm6856_src/enet_impl7/port_types.h:39-58` 端口类型首列即 `PORT_TYPE_RUNNER_SW / RUNNER_PORT / RUNNER_GPON / RUNNER_EPON / RUNNER_MAC / RUNNER_WIFI`，`SF2_*`/`SYSP_*` 仅为枚举中的其它类，6856 走 RUNNER。
- `enet_impl7/enet.c:1955`：`port->port_type == PORT_TYPE_RUNNER_PORT || PORT_TYPE_SF2_PORT` 分支；`:49,991,2085` 多处 `#ifdef RUNNER` 条件编译，说明数据面由 RUNNER 宏选定。
- `uboot/net_port/Kconfig`：`BCMBCA_XRDP_ETH` / `BCMBCA_XRDP` / `BCMBCA_XRDP_PON` 均 `default y if BCM6856`（RDP 仅 63138/63148 支持）——U-Boot 阶段就用 XRDP。
- 专用源码：`xrdp/data_path_6856.c`（32 KB）、`xrdp/rdp_drv_sbpm.c`、`uboot/net_port/runner_drv/bcm6856_ag/`（BBH/RNR 实例头文件）、`uboot/net_port/rdd_layer/rdd_cpu_ring.c`、`enet_impl7/enet_ring.c`。
- 关键地址（均出自 `bcm963xx/6856_map_part.h`，权威实证）：
  - `XRDP_PHYS_BASE 0x82000000`（`:101`，size `0x1000000`）；
  - `UNIMAC_BASE = XRDP_BASE + 0x00da0000 = 0x82da0000`（`:3509`），其下 `UNIMAC_CFG_BASE +0x0`、`UNIMAC_MIB_BASE +0x8000`、`UNIMAC_TOP_BASE +0xa000`（`:3510-3512`）；
  - `MST_PORT_NODE_B53_PHYS_BASE 0x83020000`（`:221`，size `0x1000`）；
  - 另有 `RGMII_BASE = XRDP_BASE+0xd98300`、`WAN_MISC_BASE +0xdb2000`、`QEGPHY_BASE +0xdb2200`、`SGMII_BASE +0xdb2280`（`:3504-3507`）。

### 2.2 主线驱动均不覆盖 BCM6856 数据面

| 主线驱动 | 匹配对象 | 为何不适用 |
|---|---|---|
| `bcm4908_enet.c:782` | 仅 `brcm,bcm4908-enet` | BCM4908 是 unimac 直连 DMA，无 XRDP/Runner |
| `bcmsysport.c:2467-2471` | systemport | 不同 MAC 架构 |
| `bgmac-platform.c:286-288` | amac / nsp-amac | 不同 MAC 架构 |
| `b53_srab.c:501-517` | 53xx SRAB | 交换机芯片不同 |

`drivers/net/` 全树对 `xrdp`/`runner` 关键字**零命中**。→ 主线内核没有任何可用于 BCM6856 有线数据面的驱动。

### 2.3 Milestone 2B 最务实的两个方案

**方案 A（推荐，主线自有驱动）**：基于厂商 `xrdp/data_path_6856.c` + `rdp_drv_sbpm.c` + `uboot/net_port/rdd_layer/rdd_cpu_ring.c` + `enet_impl7/enet_ring.c`，编写一个极简 `platform_driver`（DT compatible `brcm,bcm6856-xrdp`）：
- 映射 `XRDP 0x82000000`（BBH/RNR/SBPM 寄存器）、`UNIMAC 0x82DA0000`（MAC 配置）、`B53 0x83020000`（端口/交换）；
- 收发环：复用 U-Boot 实证的 `rdd_ring_init()` / `rdd_cpu_rx_init()` / `rdd_cpu_tx_init()` 描述符环布局（`uboot/net_port/rdd_layer/rdd_cpu_ring.c:74,156,248`，`u-boot-ring.bin` 为 Runner 固件镜像）；
- TX：`rdd_cpu_tx_write_eth_packet()`（`:493`）；RX：`rdd_cpu_rx_queue_discard_get()`（`:280`）+ NAPI；
- 依赖：需要把 `u-boot-ring.bin` Runner 微码加载进 XRDP（固件来源需实机确认，见风险点）。
- 优点：性能与厂商一致、纯开源；缺点：需吃透 Runner 微码接口，工作量中等偏大。

**方案 B（过渡）**：USB 网卡。`.config` 已内置 `CONFIG_USB_NET_RNDIS_HOST=y` / `CONFIG_USB_NET_CDCETHER=y` / `CONFIG_USB_NET_CDC_NCM=y`，xHCI 与 5 个 USB HCD 在 1C 已全部 probe。插一个 USB 千兆网卡即可获得可用的 `eth*`，用于 TFTP/NFS 调试与 OpenWrt 用户态验证，不依赖 XRDP。
- 优点：零内核改动、立即可用；缺点：受 USB 带宽限制，非板载网口真实路径。

**建议**：Milestone 2B 先用方案 B 打通用户态网络/env，再以方案 A 为目标逐步实现板载 XRDP 驱动；两者不冲突。

---

## 3. 需实机确认的风险点

1. **Runner 微码来源**：方案 A 必须把 `u-boot-ring.bin` 正确加载并初始化 XRDP；该固件在冷复位后的装载路径、所需时钟/复位域尚未在 Linux 侧验证。
2. **光模块 I2C 地址**：`0x50`/`0x51` 是否有 BOSA 应答取决于实际插入的光模块与板级 I2C 复用（PON 光模块常走 `opticaldet_get_xpon_i2c_bus_num()` 指定的总线，未必是 bus0）；需在实机用 `i2cscan` 确认。
3. **I2C 中断线**：DTS 用 GIC SPI 83（hwirq 115）是按 vendor 中断表换算；若实机 I2C probe 超时，回退 polling（去掉 `interrupts` 属性）即可。
4. **B53 / UNIMAC 复位域**：方案 A 映射这些块前需经 PMB 上电（类似 USB 的 `brcm,bcm6856-pmb`），否则首读会触发 UBUS Bus Error；尚未逐块验证。
5. **PON SERDES/gearbox**：即使 I2C DDM 可用，PON 链路的初始化仍需专有寄存器序列，主线暂无开源实现。

---

## 4. Milestone 2B — 实机问题修复与 XRDP 驱动 v0.1（源码实证）

> 2A（Run #16 / `boot16.log`）实机确认光口 I2C 与 BCM43217 SPROM fallback 均打通，残留三项问题。本节记录 2B 的逐项源码核查与修复，所有改动均留 `.orig`，5 个 NAND 分区保持 `read-only;`，未写 Flash、未触碰 COM3 / 米家插座。

### 4.1 `iw dev wlan0 scan` 无结果 — 三处根因

#### 根因①（关键）：PCIe INTx 中断未 unmask

- 主线 `drivers/pci/controller/pcie-brcmstb.c`：
  - `MSI_INT_MASK_SET 0x10` / `MSI_INT_MASK_CLR 0x14` / `MSI_INT_CLR 0x8`（`:146-150`），`BRCM_INT_PCI_MSI_MASK GENMASK(31,0)`（`:168`），`INTR2_CPU_BASE(pcie)` 即 `0x4300`（`:201`）。
  - `INTR2_CPU_BASE` 的 masking 只在 MSI 路径被清除：`brcm_pcie_enable_msi()`（`:630`）→ `brcm_msi_set_regs()`（`:610-617`）写 `MASK_CLR` + `INT_CLR`；probe 中仅当 `pci_msi_enabled()` 且 DT `msi-parent = <&pcie>`（self）才调用（`:2003-2013`）。
  - 本板 DTS 为保证 INTx 兼容**移除了 `msi-parent`**，于是 MSI 完全不初始化 → `PCIE_INTR2_CPU_BASE(0x4300)` 的 INTA/B/C/D 屏蔽位从未清除 → `b43` 的 INTx（含 scan probe response 报文中断）全部被屏蔽。
- `boot16.log` 佐证：`pcieport` 有 `PME: Signaling with IRQ 19/20`，但 `b43-phy1` 无任何 IRQ 注册打印。`b43/main.c:4413` 走 `request_threaded_irq(dev->dev->irq, ...)`，`bus.c:105 dev->irq = core->irq`（bcma core irq 由 PCI `interrupt-map` 映射）。
- 厂商 `bcm_pcie_hcd.ko` 反汇编：`map_irq` 走 `bcm_legacy_irq_map` / `of_irq_parse_and_map_pci`，CFE 阶段已 unmask；无 0x4300 立即数写。
- **修复**：在 `brcm_pcie_setup()` 结尾、`return 0` 前，对 `soc_base == BCM6856` 显式清除 INTR2 屏蔽/挂起位：
  ```c
  if (pcie->cfg->soc_base == BCM6856) {
      void __iomem *intr2 = base + INTR2_CPU_BASE(pcie);
      writel(BRCM_INT_PCI_MSI_MASK, intr2 + MSI_INT_MASK_CLR);
      writel(BRCM_INT_PCI_MSI_MASK, intr2 + MSI_INT_CLR);
  }
  ```
  该操作幂等，仅在 BCM6856 主干执行，不影响已验收的 1A–1C。

#### 根因②：`boardflags*` 全零关掉板载 LNA / 天线分集

- `bcm43217_TY968560D9CT_map.bin`（本板真实 SPROM rev11，440B）@0x80 实证：`boardflags_lo@0x84 = 0x0200`（`B43_BFL_AFTERBURNER`，**无** `B43_BFL_EXTLNA 0x1000`），`boardflags2_lo@0x88 = 0x9800`（bit15/12/11；bit12 = `B43_BFL2_SINGLEANT_CCK`，见 `b43.h:213`，bit15/11 为 Broadcom 私有位、b43 忽略）。
- `b43/phy_n.c:2499`：`ext_lna = sprom->boardflags_lo & B43_BFL_EXTLNA` → 未置位时用内部 LNA（符合硬件）；`:3341` `SINGLEANT_CCK` 控制 CCK 天线处理。
- EPA 报错只取决于 `fem.ghz2.extpa_gain == 2`（2A 已证实），与 `boardflags` 无关 → 补真实 boardflags **不会**重新引入 `No 2GHz EPA gain table`。
- **修复**：`sprom_tewa1000g.c` 填 `boardflags_lo = 0x0200`、`boardflags2_lo = 0x9800`，其余保持 0。

#### 根因③：`regulatory.db` 缺失

- `boot16.log`：`Direct firmware load for regulatory.db failed with error -2`。主线 initramfs 未含 cfg80211 监管域数据库。
- 从 Ubuntu `wireless-regdb` 包（候选 `2026.05.30-0ubuntu1~26.04.1`）解出 `regulatory.db`（6380B）与 `regulatory.db.p7s`（1085B），放入 `/root/work/initramfs_612/lib/firmware/`。消除警告，并让 `iw reg get` / 信道选择可用。

### 4.2 `i2cscan` v2 — 探测修正与 SFF-8472 DDM 换算

- 旧版 probe 用 **0 字节 quick-write**，`brcmstb-i2c` 对全部地址 ACK → 误报 `112 device(s) responded`（`0x08..0x77` 全中）。
- 新版（`_patch/i2cscan.c`）：
  - probe 改为 **1 字节读**（`I2C_M_RD`, `len = 1`, `ioctl(fd, I2C_RDWR, ...)` 返回 `>= 0` 才算应答）；
  - `0x51` 一次读 24 字节（offset 96..119），按 SFF-8472 换算：
    - 温度 `int16 / 256 °C`（实测 `1f 64` → `31.39 °C`）
    - 电压 `uint16 × 0.0001 V`（实测 `7f 66` → `3.2614 V`）
    - 偏置电流 `uint16 × 0.002 mA`
    - TX / RX 光功率 `raw × 0.0001 mW` → `µW` 与 `10·log10(mW) dBm`
    - `0x51:110/111` Status/Control：Temp/Vcc/Bias/RxPwr/TxPwr 告警位与 **LOS（bit1）**、TX_DISABLE（bit4 of 110）
  - 静态交叉编译 `aarch64-linux-gnu-gcc -O2 -static`，产物 `bin/i2cscan` 708160B（ELF aarch64 statically linked，无 interpreter/NEEDED）。

### 4.3 XRDP 有线网卡驱动 v0.1（诊断型，不 reset 硬件）

**数据源（全部实证）**：`hardware/iomem.txt`、`hardware/device_tree.txt`、`docs/TX攻关完整进展.md`、`docs/TX正确实现_GEN45_SBPM.md`、`uboot/net_port/final_tx.c`、`bcm963xx/6856_map_part.h`。

**保留内存实证**：`hardware/iomem.txt` 中 System RAM 为 `0x00000000–0x0d7fffff` 与 `0x10000000–0x1fffffff`，中间 `0x0d800000–0x0fffffff`（40 MiB）是厂商 `dt_reserved_fpm_pool` / `dt_reserved_rnr_tbls` 保留池；CFE 的 RX ring / FPM 池（如 `0x0127e4c0`）位于低端内存，initramfs 仅 ~24 MiB 远端加载，不冲突。DTS 新增：
```dts
reserved-memory {
    xrdp_fpm_pool: reserved@d800000 {
        reg = <0x0 0x0d800000 0x0 0x02800000>;  /* 40 MiB */
        no-map;
    };
};
```

**驱动实现（`drivers/net/ethernet/broadcom/bcm6856_xrdp_eth.c`）**：
- `platform_driver` `compatible = "brcm,bcm6856-xrdp-eth"`，`CONFIG_BCM6856_XRDP_ETH=y`（Kconfig `depends on OF && HAS_IOMEM`）。
- **安全映射**：仅 `devm_ioremap` 4 个实测子块各 `0x1000`，**不做整块 16MB XRDP 映射**：
  - `RNR_MEM_CORE0 0x82c00000`（+0x800 CFE RX ring 状态）
  - `RNR_GLOBAL 0x82d00000`（GLOBAL_CTRL / CPU_WAKEUP / DDR_CFG）
  - `SBPM 0x82d99000`
  - `UNIMAC 0x82da0000`（Port0 MAC + MIB）
- **不 reset XRDP**：CFE 已在 TFTP 阶段拉起 Runner 与 Port0 1000M full-duplex；probe 只读取并打印 `GLOBAL_CTRL`、`UNIMAC` Port0 配置、MIB 计数、SBPM 状态与 CFE RX ring 状态，绝不写未验证寄存器（避免 Bus Error）。
- 注册标准 `net_device` `eth0`，MAC `02:68:56:00:00:01`；`ndo_open`/`ndo_stop` 就位；`ndo_start_xmit` 仅做 `dev_kfree_skb` 安全丢弃；NAPI poll 为空壳。**TX/RX 描述符环尚未实现**——后续须严格对照 `TX正确实现_GEN45_SBPM.md`（GEN45 位域）与 `uboot/net_port/final_tx.c` 验证后再写，当前版本不会因写未知地址触发总线 abort。
- 6.12 API 适配：`netif_napi_add_weight()`（3 参数 `netif_napi_add()` 已移除）、`.remove` 返回 `void`、`eth_hw_addr_set()` 设 MAC。单文件交叉编译 `OBJ_EXIT=0`。

**定位**：v0.1 是**只读诊断 +  netdev 骨架**，为后续完整收发（Runner 微码加载 + RDD 环）提供安全的观测入口；真实数据面收包仍需实机确认 RX ring 布局。

### 4.4 需实机确认的新风险点

1. **INTx unmask 后 scan**：需 Run #17 实机确认 `iw dev wlan0 scan` 能列出真实 2.4G SSID（INTx 屏蔽清除后 b43 应能收到 probe response）；若仍空，下一步查 `b43` 的 `core->irq` 是否有效映射。
2. **boardflags 射频**：`0x9800` 的 bit15/11 为 Broadcom 私有位，b43 忽略但仍写入 SPROM，实机确认无射频异常（EPA 报错不应重现）。
3. **XRDP v0.1 probe**：首读 `0x82c00000`/`0x82d00000` 前若 PMB 未上电可能触发 UBUS Bus Error；CFE 冷复位通常已拉起，但需实机确认 `eth0` probe 无异常、`dmesg` 打印的 GLOBAL_CTRL/UNIMAC/MIB 值合理。
4. **reserved-memory**：`0x0d800000..0x0fffffff` 保留后需确认 512MB RAM 仍完整启动、initramfs 未落入保留区。
