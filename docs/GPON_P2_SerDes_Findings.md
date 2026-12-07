# GPON Phase2 块1 逆向发现 — SerDes 2.488G RX-only 寄存器位域与初始化链

> 100% 离线静态逆向。来源：原厂 `bcm_pondrv.ko`（392,840 B，`4.1.51 SMP preempt mod_unload aarch64`）。
> 工具：CT210 `aarch64-openwrt-linux-musl-objdump`（24,033 行反汇编）+ 自写 ELF 描述符解析脚本 `parse_fields.py`。
> 配套脚本：`D:\UserData\666\_patch\pon_p2\{parse_fields.py,dis_funcs.sh}`；CT210 副本 `/root/pon_p2/`。

## 1. 破解 Broadcom 寄存器描述表布局（关键方法论）

`bcm_pondrv.ko` 用 `ru_reg_rec` / `ru_field_rec` 描述寄存器（原厂自动生成代码）。实测布局（ET_REL，符号 st_value=段内偏移）：

- **FIELD 描述符（0x30 字节）**：`mask@+0x18`(u32 LE)、`width@+0x20`(u32)、`lsb/shift@+0x24`(u32)。前缀 6 个 word 全 0（name ptr 在 .rodata 里通过 reloc 填，静态文件为 0）。
- **REG 描述符（0x48 字节）**：`blkoff@+0x18`(u32)，绝对地址 = 对应 `*_ADDRS` 指针值 + blkoff。

解析脚本按符号名 dump 16 个 word，读出每个 FIELD 的 mask/width/lsb。

## 2. WAN TOP 关键寄存器与精确位域（物理基址 0x82db2000）

`MISC_ADDRS = 0x82db2040`。`MISC_0/1/2/3_REG` 的 blkoff 分别为 0x00/0x04/0x08/0x0c，即：

| 寄存器 | 绝对地址 | blkoff |
|---|---|---|
| MISC_0 | 0x82db2040 | 0x00 |
| MISC_1 | 0x82db2044 | 0x04 |
| MISC_2 | 0x82db2048 | 0x08 |
| MISC_3 | 0x82db204c | 0x0c |

### 2.1 ★ MISC_2（0x82db2048）— PON SerDes lane 电源/模式控制（RX-only 核心）

| 字段 | bit (mask) | width | 说明 |
|---|---|---|---|
| **`MISC_2_PMD_LN_TX_H_PWRDN`** | **bit7 (0x80)** | 1 | **TX lane 硬件断电**（写1=关断 TX lane 电源）——RX-only 必须=1 |
| **`MISC_2_PMD_LN_RX_H_PWRDN`** | **bit8 (0x100)** | 1 | **RX lane 断电**（写0=RX lane 上电）——RX-only 必须=0 |
| `MISC_2_PMD_TX_DISABLE` | bit9 (0x200) | 1 | PMD TX 禁用（写1=禁发） |
| `MISC_2_PMD_LN_H_RSTB` | bit2 (0x4) | 1 | lane 复位（1=正常） |
| `MISC_2_PMD_LN_DP_H_RSTB` | bit1 (0x2) | 1 | lane datapath 复位（1=正常） |
| `MISC_2_PMD_POR_H_RSTB` | (见描述符) | 1 | POR 复位 |
| `MISC_2_PMD_EXT_LOS` | bit6 (0x40) | 1 | 外部 LOS 极性/状态 |
| `MISC_2_PMD_RX_MODE` | bit0 (0x1) | 1 | RX 模式 |
| `MISC_2_PMD_TX_MODE` | bits16-17 (0x30000) | 2 | TX 模式 |
| `MISC_2_PMD_RX_OSR_MODE` | bits20-23 (0xf00000) | 4 | RX oversample 模式 |
| `MISC_2_PMD_TX_OSR_MODE` | bits12-15 (0xf000) | 4 | TX oversample 模式 |
| `MISC_2_CFGNGPONRXCLK` / `CFGNGPONTXCLK` / `CFG_APM_MUX_SEL_0/1` / `CFGACTIVEETHERNET2P5` | (见描述符) | — | 时钟/复用选择 |

**★ 用户要确认的两位已实锤**：`TX_H_PWRDN=bit7(mask 0x80)`、`RX_H_PWRDN=bit8(mask 0x100)`。描述符原始 word（fo=0x1a308 / 0x1a2d8）：
```
MISC_2_PMD_LN_TX_H_PWRDN: mask=0x00000080 width=1 lsb=7
MISC_2_PMD_LN_RX_H_PWRDN: mask=0x00000100 width=1 lsb=8
```
`ag_drv_misc_misc_2_set`@0x15a20 逐个 ldrb 参数 + 范围校验 + `orr/lsl` 打包成 32-bit 写 MISC_2。

### 2.2 MISC_0（0x82db2040）
| 字段 | bit (mask) | width | 说明 |
|---|---|---|---|
| `MISC_0_PMD_LANE_MODE` | bits16-31 (0xffff0000) | 16 | PMD lane 模式 |
| `MISC_0_EPON_AE_2P5_FULL_RATE_MODE` | bit12 (0x1000) | 1 | 2.5G 全速率模式 |
| `MISC_0_PMD_LN_DP_H_RSTB`(若有) | — | — | — |
| `MISC_0_REFIN_EN` / `REFOUT_EN` / `ONU2G_*` / `MDIO_*` | (见描述符) | — | 参考时钟/MDIO |

### 2.3 MISC_3（0x82db204c）— 激光器控制
| 字段 | bit (mask) | width | 说明 |
|---|---|---|---|
| `MISC_3_LASER_MODE` | bits2-4 (0x1c) | 3 | 激光器模式 |
| `MISC_3_LASER_INVERT` | bit1 (0x2) | 1 | 激光极性反转 |
| `MISC_3_LASER_OE` | bit7 (0x80) | 1 | 激光输出使能（RX-only 必须=0） |
| `MISC_3_WAN_INTERFACE_SELECT` / `_HS` / `EPON_POWER_ZONE_SEL` / `NTR_SYNC_PERIOD_SEL` | (见描述符) | — | 接口选择 |

### 2.4 RESCAL_CFG（0x82db2034）
| 字段 | bit (mask) | width | 说明 |
|---|---|---|---|
| `RESCAL_CFG_PWRDN` | bit13 (0x2000) | 1 | RESCAL 断电 |
| `RESCAL_CFG_RSTB` | bit15 (0x8000) | 1 | RESCAL 复位 |
| `RESCAL_CFG_DIAG_ON` | bit14 (0x4000) | 1 | 诊断开 |
| `RESCAL_CFG_CTRL` | bits0-12 (0x1fff) | 13 | 校准控制字 |

RESCAL 状态寄存器 `RESCAL_STATUS0`@blkoff（STATUS0_COMP/DONE/VALID/STATE/PON/CTRL_DFS/PREV_COMP_CNT）与 STATUS1_CURR_COMP_CNT 用于校准完成轮询。

### 2.5 WAN_SERDES_PLL_CTL（0x82db2050）
| 字段 | bit (mask) |
|---|---|
| `PLL0_REFIN_EN` | bit0 (0x1) |
| `PLL0_REFOUT_EN` | bit1 (0x2) |
| `PLL0_LCREF_SEL` | bit2 (0x4) |

### 2.6 PMI_LP_0..3（0x82db205c/60/64/68）— PMD 低功率 mailbox
| 字段 | bit (mask) | width |
|---|---|---|
| `PMI_LP_0_PMI_LP_EN` | bit1 (0x2) | 1 |
| `PMI_LP_0_PMI_LP_WRITE` | bit0 (0x1) | 1 |
| `PMI_LP_1_PMI_LP_ADDR` | bits0-31 (0xffffffff) | 32 |
| `PMI_LP_2_PMI_LP_WRDATA` | bits16-31 (0xffff0000) | 16 |
| `PMI_LP_2_PMI_LP_MASKDATA` | bits0-15 (0xffff) | 16 |
| `PMI_LP_3_PMI_LP_ACK` | bit16 (0x10000) | 1 |
| `PMI_LP_3_PMI_LP_ERR` | bit17 (0x20000) | 1 |
| `PMI_LP_3_PMI_LP_RDDATA` | bits0-15 (0xffff) | 16 |

### 2.7 SERDES_STATUS（0x82db2094）
| 字段 | bit (mask) |
|---|---|
| `STATUS_PMI_LP_ACKNOWLEDGE` | bit7 (0x80) |
| `STATUS_PMI_LP_ERROR` | bit8 (0x100) |
| `STATUS` (CDR/lock) | [11:0]（报告） |

### 2.8 FORCE_LBE_CONTROL_CONTROL（0x82db209c）
| 字段 | bit (mask) |
|---|---|
| `CFG_FORCE_LBE` | bit0 (0x1) |
| `CFG_FORCE_LBE_VALUE` | bit1 (0x2) |
| `CFG_FORCE_LBE_OE` | bit2 (0x4) |
| `CFG_FORCE_LBE_OE_VALUE` | bit3 (0x8) |

## 3. 初始化调用链（来自 pon_drv_gpon_init）

`pon_drv_gpon_init`@0x12e18（0xe18 = 3,612 B）调用序列：

```
pon_drv_gpon_init
  ├─ UtilGetChipRev                        (芯片版本)
  ├─ wan_init.isra.0 @0x12610              ★ WAN_TOP/SerDes 初始化
  │    ├─ sgb_rescal_init @0x11e88         (RESCAL 校准；readPONSerdesReg 轮询)
  │    ├─ set_pll_refclk @0x120c8          (PLL 参考时钟)
  │    ├─ ag_drv_early_txen_txen_set @0x14d90  (Early-TXEN 配置) ← TX 相关，RX-only 跳过
  │    └─ 多处 ldr/str [x19,#+8/+0/+4]      (MISC_0/1/2/3 直接 MMIO 写)
  ├─ writePONSerdesReg @0x11910 × 95       ★ PMD SerDes 内部寄存器（MDIO 类，前导码 0x53e3）
  │    （每次写 reg<<16 | val，通过 PCS SerDes 接口）
  ├─ readPONSerdesReg @0x119f8 × 5         (回读校验)
  ├─ rx_pi_spacing @0x12070                (RX PI 相位间隔)
  └─ rx_sigdet_dis @0x12240 × 2            (RX 信号检测禁用/配置)
```

- `writePONSerdesReg`@0x11910：把 `reg<<16 | val` 组合，写 PMD SerDes 内部寄存器（前导码 `0x53e3`），带 udelay + 读回确认。这是 **PMD 芯片内部寄存器，不是 WAN_TOP MMIO**。
- `ag_drv_misc_misc_2_set`@0x15a20：逐字段 ldrb + `cmp #1`（枚举校验）+ `orr/lsl` 打包 → 写 MISC_2。

## 4. ★ 2.488G GPON RX-only SerDes 初始化清单（严格剔除全部 TX 使能步骤）

> 目标：只点亮 RX lane 与 SerDes CDR，锁 2.488Gbps 下行；TX lane 硬件断电、激光器恒关。
> 所有写操作前先确认 §Phase1 三重熔断已生效（FORCE_LBE=0x0d / TEN=0 / GEARBOX tx reset）。

| 步骤 | 寄存器/操作 | 值 | 理由 |
|---|---|---|---|
| 0 | 确认三重 TX 熔断 | FORCE_LBE=0x0d, TEN&=~0x81, GEARBOX|=0x3 | 任何后续误写都无法发光 |
| 1 | `MISC_2` TX lane PWRDN (bit7) | **=1** | TX lane 硬件断电 |
| 2 | `MISC_2` PMD_TX_DISABLE (bit9) | =1 | PMD 发送器禁用 |
| 3 | `MISC_3` LASER_OE (bit7) | =0 | 激光输出使能关闭 |
| 4 | `MISC_2` RX lane PWRDN (bit8) | **=0** | RX lane 上电 |
| 5 | `MISC_2` RX_MODE (bit0) | 按原厂 2.5G 值 | RX 模式 |
| 6 | `MISC_2` RX_OSR_MODE (bits20-23) | 按原厂 2.488G 值 | RX 过采样 |
| 7 | `MISC_2` LN_H_RSTB(bit2)/LN_DP_H_RSTB(bit1)/POR_H_RSTB | =1 | lane/datapath 退出复位 |
| 8 | `RESCAL_CFG` (0x82db2034) | RSTB=1, PWRDN=0, 启动校准 | SerDes 重校准 |
| 9 | 轮询 `RESCAL_STATUS0.DONE/VALID` | 直到完成 | 校准收敛 |
| 10 | `WAN_SERDES_PLL_CTL` (0x82db2050) | REFIN_EN=1 | PLL 参考时钟使能 |
| 11 | PMD SerDes 内部寄存器（writePONSerdesReg 95 步中 **RX 相关子集**） | 原厂值 | PMD CDR 2.488G 配置 |
| 12 | `rx_pi_spacing` / `rx_sigdet_dis` | 原厂值 | RX 相位/信号检测 |
| 13 | 读 `SERDES_STATUS@0x82db2094` CDR lock + `GPON RCVR_STATUS@0x82db1057` LOF | 等 LOF 0→1→0 同步 | 确认 O1→O2 |

**严格禁止**（这些是原厂 `pon_drv_gpon_init` 里会发光/开 TX 的步骤，Phase1 RX-only 一律不执行）：
- `ngpon_wan_top_enable_transmitter`@0x1d0
- `gpon_ngpon_wan_top_set_lbe_invert`@0x178（会翻转 LBE 极性）
- `MISC_2_PMD_LN_TX_H_PWRDN=0`（TX lane 上电）
- `MISC_3_LASER_OE=1`（激光输出使能）
- `MISC_2_PMD_TX_DISABLE=0`（PMD 发送器使能）
- 任何 `writePONSerdesReg` 的 TX 相关寄存器（需从 95 步里逐条筛选，见下）

## 4b. PMD SerDes 内部寄存器写入序列（writePONSerdesReg，来自 pon_drv_gpon_init）

提取脚本 `extract_serdes_writes.py` 从反汇编回溯每次 `bl writePONSerdesReg` 前的 `mov w0/w1` 立即数。 pon_drv_gpon_init 内共 95 次调用（全模块 176 次）：

- **reg (w0) 只有两个值**：`0x800` 与 `0x900` —— PMD SerDes 的两个页/通道选择（0x800=主 lane，0x900=页切换/第二通道）。
- **val (w1) 形如 `0xffffd0xx` / `0xffffd1xx`** —— 负数，是 PMD 内部寄存器地址/数据的编码（`writePONSerdesReg(reg, val)` 内部 `mvn w3,w3` + `reg<<16 | val` 组合，前导码 `0x53e3`，走 PCS SerDes MDIO 类接口）。
- 典型序列片段（地址: reg=val）：
  - `12ea8: 0x800=0xffffd0b9`，`12ec4: 0x900=0xffffd0b9`（成对写两通道）
  - 中段大量 `0x800=0xffffd0xx`（d001/d002/d003/d010/d017/d041/d042/d07c/d080/d081/d08d/d090/d092/d0a0/d0a1/d0b1/d0b2/d0b4/d0b6/d0b7/d0b8/d0b9/d154 等）
  - `0x900=...` 出现在需要页切换的成对写（d0b9/d154/d0b1/d0b4/d0b7/d0b8）
- 这些是 PMD 芯片（BCM68900 系列）内部 SerDes 寄存器，**不是 WAN_TOP MMIO**。RX-only 时需从这 95 步中筛选 RX/CDR 相关（0x900 页通常为 TX lane，需逐条对照原厂 `rx_sigdet_dis`/`rx_pi_spacing` 邻近调用判断）。

## 5. 反汇编证据索引
- 函数 `pon_drv_gpon_init`@0x12e18 size 0xe18；`wan_init.isra.0`@0x12610；`sgb_rescal_init`@0x11e88；`set_pll_refclk`@0x120c8；`writePONSerdesReg`@0x11910；`readPONSerdesReg`@0x119f8；`rx_pi_spacing`@0x12070；`rx_sigdet_dis`@0x12240。
- 字段描述符符号（nm -S）：`MISC_2_PMD_LN_TX_H_PWRDN_FIELD`@0x1bb8、`MISC_2_PMD_LN_RX_H_PWRDN_FIELD`@0x1b88、`MISC_2_PMD_TX_DISABLE_FIELD`@0x1b58、`MISC_2_REG`@0x1630、`MISC_3_LASER_OE_FIELD`@0x19f78。
- 全部 95 次 `writePONSerdesReg` 调用的 reg/val 立即数需进一步逐条提取（下一步），以完整区分 RX 子集与 TX 子集。
