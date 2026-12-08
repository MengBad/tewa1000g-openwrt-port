# GPON P2 SerDes `pon_drv_gpon_init` 95 步 writePONSerdesReg A/B/C 分类表

> 100% 离线静态分析。素材：本地 `D:\UserData\666\_patch\pon_p2\bcm_pondrv.ko` + PVE CT210 `aarch64-openwrt-linux-musl-objdump` 反汇编 `/tmp/pondrv.dis`（24,033 行）。
> 提取脚本：`/root/pon_p2/extract_serdes_writes.py`；本表用改进回溯脚本（每个 w0–w3 取调用前最后一条赋值，含 `mov wN,wM` 拷贝链）提取 95 步的 `(call_addr, dev=w0, reg16=w1&0xffff, val=w2, aux=w3)`。
> **重要更正**：extract 脚本原打印的 "val(w1)" 实为 **reg16（内部 SerDes 寄存器地址）**；`writePONSerdesReg` 入口 `uxth w1,w1` 会把 `0xffffd0b9` 截成 `0xd0b9`。本表按 lead 更正后的参数映射编写。

## 0. 编码与参数映射（反汇编实证）

### 0.1 `writePONSerdesReg`@0x11910 关键指令

```
11910 stp x29,x30,[sp,#-48]!
11914 uxth w1, w1          ; reg16 = (uint16)w1 ★ 0xffffd0b9 -> 0xd0b9
11918 mvn  w3, w3          ; w3 = ~aux (逐位取反)
11920 mov  x0, #0x53e3      ; PMI command/preamble
11924 orr  w1, w1, w0,lsl #16 ; PMI_LP_1 = (dev<<16) | reg16
1192c uxth w3, w3          ; data16 = ~aux & 0xffff
11944 str  w1, [x4,#4]      ; PMI_LP_1(0x82db2060)
11958 orr  w2, w1, w2,lsl #16 ; PMI_LP_2 = (val<<16) | data16
11974 orr  w3, w1, w3      ; PMI_LP_2 high = dev/addr high, low = ~aux
11988/119a4 orr w1,#1/#2    ; PMI_LP_0 write-enable/strobe
119c0/119d8 and w0,#~2/~1   ; 清写脉冲
```

- `w0 = dev`：PMI 内部页选择。`0x800` = 主 lane/常规页，`0x900` = 第二通道/页切换写。
- `w1 = reg16`：**SerDes 内部寄存器地址**。`0xffffd0xx` 高半被 `uxth` 截掉，实际就是 `0xd0xx`。
- `w2 = val`：写入值/高位字段。多数为小立即数（`0/1/2/4/8/0xa/0x1e/0x38/0x6c` 等），也有 `0x5003/0x2b2/0x5077/0x432c/0xffff8c70` 等宽值（常见于数据/掩码打包；按 lead 的映射 `w2=val16` 原样标注，不二次解释）。
- `w3 = aux/flag/mask`：取反后放到 PMI_LP_2 低 16 位（`~w3 & 0xffff`），常见 `4/3/1/0x1e/7/0xffffffff`（全 1 表示对 16 位数据无屏蔽）。`w3` 与 `w2` 经常相同（如 `0x5077/0x432c/0xffff8c70`），表明是「值+掩码」成对编码。
- PMI_LP 块在 `0x82db205c..0x82db2068`（见 `GPON_P2_SerDes_Findings.md` §2.6）。

### 0.2 内部寄存器分段（按 `reg16 = 0xd0xx`）

对照同 ko 其它函数读同一批寄存器的实证：

```
chk_pll_locked@0x11aa0:
  11acc mov w1,#0xffffd128; mov w0,#0x800; bl readPONSerdesReg
  11ad8 tbz w0,#8,loop           ; bit8 = PLL_LOCK
  11af8 mov w1,#0xffffd01e; bl readPONSerdesReg
  11b08 cmp w20,#0x4800          ; CDR/PLL 状态常量
average_cdr_integ@0x11b28:
  11b3c mov w1,#0xffffd005; bl readPONSerdesReg  ; CDR integrator 累积
pll_ppm_adj_FracN_10G@0x11b80:
  11c3c mov w1,#0xffffd0b8; bl readPONSerdesReg
  11c4c mov w1,#0xffffd0b7; bl readPONSerdesReg
  11ce4 mov w1,#0xffffd0b7; bl writePONSerdesReg ; 改 FracN/PPM
  11cf0 mov w1,#0xffffd0b8; bl writePONSerdesReg
  11d04/11d20 mov w1,#0xffffd154; write 0/0x2000 ; PLL 复位/释放
  11d3c bl chk_pll_locked
rx_pi_spacing@0x12070:  写 d004（RX PI 相位间隔）
rx_sigdet_dis@0x12240:  写 d0c1/d0c2/d0c3（RX Signal Detect 禁用配置）
```

分段结论（Broadcom Eagle/Merlin PMD 寄存器编号惯例 + 本 ko 交叉引用）：

| reg16 段 | 功能判定 | 类别 | 依据 |
|---|---|---|---|
| `0xd001–0xd003` | 通用控制/复位/时钟 | B | 贯穿初始化、小掩码写，非 TX 专用 |
| `0xd004–0xd009` | RX PI / CLK90 / CLKP1 相位 | B | `rx_pi_spacing`/`set_clk90_offset`/`set_clkp1_offset` 实证 |
| `0xd005`, `0xd01a`, `0xd01e`, `0xd128` | CDR integ / DSC / PLL Lock（只读诊断） | A | 对应 read + 状态检查实证 |
| `0xd010–0xd02b` | RX 时钟/解串/数据通路 | B | 掩码位型，与 wan_type/rate 分支配套 |
| `0xd040–0xd042`, `0xd050`, `0xd070`, `0xd07c` | 公共 PLL 分频 / RX 偏置 / 公共控制 | B | 通用小值写；无 TX 专属证据 |
| `0xd080/081/08d/092/0a0/0a1` | RX 数字/均衡器/DFE 配置 | B | 与 RX 分支同批；值随 rate 改变 |
| `0xd0b1/0b2/0b4/0b6/0b7/0b8/0b9` | **TX Driver / TX FIR / TX PI / TX Analog** | C | 与 `pll_ppm_adj_FracN_10G` TX FracN 写重合，且 ko 有 `proc_set_serdes_tx_amp`/`proc_set_serdes_tx_fir`；0x900 成对页写 |
| `0xd0c1–0xd0c3` | RX Signal Detect 禁用配置 | B | `rx_sigdet_dis` 实证 |
| `0xd127` | RX CDR 状态（初始化中写 0x9，推测为状态/校准触发） | A | 同簇 d128 为 PLL lock 状态读 |
| `0xd154` | PLL 复位/释放控制 | B | `chk_pll_locked` 前置，0→0x2000 配套 udelay |

> 注：Broadcom 私有 SerDes 微码寄存器无公开完整 map，`d050/d070/d07c/d080/d0a0` 等具体位功能标注「推测」，但按「无法证明为 TX 即保守视作 RX/公共」纳入 B。凡明确 TX 簇或 `dev=0x900` 跨页的一律 C（#35 `0x900/d154` 是 PLL 释放、B 类，保守子集另将其剔除）。

## 1. A/B/C 分类原则

- **A 类（只读诊断）**：原厂在初始化中或诊断函数中以 `readPONSerdesReg` 回读，明确对应 PLL Lock / CDR Lock / RX PPM 频偏 / Signal Detect 等状态。debugfs/serdes_pmi 只读安全。本 95 步里 #84 写 `d127` 按 A 处理（Phase1 不写）。
- **B 类（RX / PLL 公共初始化）**：2.488G 下行时钟、CDR、RX 均衡器、复位/电源、公共 PLL 配置，RX-only 点亮下行所需。
- **C 类（TX 相关，Phase 1.x 严禁写入）**：TX Driver / TX FIR / TX PI / TX Analog / Laser 相关。依据：① `d0b1/d0b2/d0b4/d0b6/d0b7/d0b8/d0b9` 与 TX FracN 校准写重合；② `0x900` 成对页写；③ ko 字符串 `proc_set_serdes_tx_amp`/`proc_set_serdes_tx_fir`/`serdes_firmware_download` 等 TX proc 存在；④ Eagle SerDes 寄存器编号惯例 `0xd0b0–0xd0c0` 为 TX 模拟/FIR 区。

## 2. 95 步逐条分类表

`val` = w2 原值，`aux` = w3 原值（取反后成为 PMI 数据低 16 位）。`-` 表示该 wN 由寄存器拷贝/分支传入、静态回溯未取到立即数（不影响分类，分类只依赖 reg16 与 dev）。

### 2.1 主初始化公共段（12ea8–13180，30 步）

| # | addr | dev(w0) | reg16(w1) | val(w2) | aux(w3) | 类 | 依据/说明 |
|---|---|---|---|---|---|---|---|
| 1 | 12ea8 | 0x800 | 0xd0b9 | 0x0 | 0x4 | C | TX 公共模拟初始化首步；#2 的 0x900 成对写证实跨 lane |
| 2 | 12ec4 | 0x900 | 0xd0b9 | - | 0x4 | C | 同上，第二通道（val=w3=0x4 拷贝） |
| 3 | 12ef8 | 0x800 | 0xd08d | 0x0 | 0x3 | B | RX 模式选择，随 wan_type/rate 变化 |
| 4 | 12f0c | 0x800 | 0xd0b2 | 0xa | 0x1e | C | TX Driver/模拟寄存器 |
| 5 | 12f20 | 0x800 | 0xd050 | - | 0x7 | B* | RX 模拟偏置（推测；val 来自配置结构 `ldrh [x20,#6]`） |
| 6 | 12f4c | 0x800 | 0xd070 | 0x5003 | 0xffffffff | B* | RX 公共控制（推测） |
| 7 | 12f60 | 0x800 | 0xd001 | - | 0x4 | B | 通用控制位（val=w3=4） |
| 8 | 12f74 | 0x800 | 0xd003 | 0x0 | 0x300 | B | 通用控制 |
| 9 | 12f88 | 0x800 | 0xd001 | 0x0 | 0x40 | B | 通用控制 |
| 10 | 12f9c | 0x800 | 0xd017 | 0x0 | 0xf | B | RX 解串位对齐 |
| 11 | 12fb0 | 0x800 | 0xd017 | 0x0 | 0xf00 | B | 同上 |
| 12 | 12fc4 | 0x800 | 0xd017 | 0x0 | 0x3000 | B | 同上 |
| 13 | 12fd8 | 0x800 | 0xd017 | 0x0 | 0xffffc000 | B | 同上（掩码写） |
| 14 | 12fec | 0x800 | 0xd001 | 0x0 | 0x80 | B | 通用控制 |
| 15 | 13000 | 0x800 | 0xd002 | 0x2b2 | 0xffffffff | B | 通用时钟 |
| 16 | 13014 | 0x800 | 0xd018 | 0x0 | 0xf | B | RX 对齐 |
| 17 | 13028 | 0x800 | 0xd018 | 0x0 | 0x300 | B | RX 对齐 |
| 18 | 1303c | 0x800 | 0xd001 | - | 0x1 | B | 通用控制（val=w3=1） |
| 19 | 13050 | 0x800 | 0xd003 | 0x0 | 0x2 | B | 通用控制 |
| 20 | 13064 | 0x800 | 0xd003 | - | 0xf0 | B | 通用控制（val=w3=0xf0） |
| 21 | 13078 | 0x800 | 0xd041 | 0x7 | 0xf | B | 公共 PLL/分频 |
| 22 | 1308c | 0x800 | 0xd042 | 0x3 | 0x7 | B | 公共 PLL/分频 |
| 23 | 130a0 | 0x800 | 0xd02b | 0x0 | 0x3e00 | B | 数据通路配置 |
| 24 | 130b4 | 0x800 | 0xd02b | 0x100 | 0x1ff | B | 同上 |
| 25 | 130c8 | 0x800 | 0xd02b | - | 0xffff8000 | B | 同上（val=w3） |
| 26 | 130e4 | 0x800 | 0xd07c | 0x0 | 0x100 | B | 通用/RX 控制 |
| 27 | 13110 | 0x800 | 0xd154 | - | 0x2000 | B | PLL 释放（val=w3=0x2000） |
| 28 | 13158 | 0x800 | 0xd081 | - | 0x2 | B | RX 数字配置（读 d128 确认 PLL 后；val=w3=2） |
| 29 | 1316c | 0x800 | 0xd0a0 | 0x0 | 0xffffffff | B | RX/PLL 公共配置 |
| 30 | 13180 | 0x800 | 0xd010 | - | 0x200 | B | RX 时钟配置（val=w3=0x200） |

（13184 后调用 `rx_pi_spacing`@0x12070，内含 d004 写；1319c/131bc 读 d01a/d01e 做 CDR/DSC 诊断。）

### 2.2 GPON 特化分支（13494–134f4，5 步）

| # | addr | dev(w0) | reg16(w1) | val(w2) | aux(w3) | 类 | 依据/说明 |
|---|---|---|---|---|---|---|---|
| 31 | 13494 | 0x800 | 0xd07c | - | - | B | GPON 分支通用控制（w2/w3 来自 130d0 的 w3=0x100 拷贝） |
| 32 | 134b0 | 0x800 | 0xd0a1 | 0x6c | 0x7f | B | RX 均衡器（GPON 值） |
| 33 | 134c4 | 0x800 | 0xd092 | 0x4 | 0x7 | B | RX 配置 |
| 34 | 134d8 | 0x800 | 0xd154 | - | 0x2000 | B | PLL 复位释放（val=w3） |
| 35 | 134f4 | 0x900 | 0xd154 | - | 0x2000 | B† | 第二通道 PLL 释放（dev=0x900；保守子集剔除） |

### 2.3 公共后段与 dev=0x900 成对写（1356c–137d4，23 步）

| # | addr | dev(w0) | reg16(w1) | val(w2) | aux(w3) | 类 | 依据/说明 |
|---|---|---|---|---|---|---|---|
| 36 | 1356c | 0x800 | 0xd08d | - | - | B | RX 模式（rate 分支） |
| 37 | 13584 | 0x900 | 0xd0b9 | 0x0 | - | C | TX 公共模拟，第二页 |
| 38 | 135a0 | 0x800 | 0xd0b1 | 0x38 | 0xf8 | C | TX Driver |
| 39 | 135b4 | 0x800 | 0xd0b2 | - | - | C | TX Driver（w2/w3 来自 w19=1，原值小常数；静态回溯未取到） |
| 40 | 135c8 | 0x800 | 0xd0b4 | 0x5077 | 0xffffffff | C | TX FIR/驱动强度 |
| 41 | 135dc | 0x800 | 0xd0b6 | - | 0x21 | C | TX 模拟/偏置（val=w19=1） |
| 42 | 135f0 | 0x800 | 0xd0b7 | 0x432c | 0xffffffff | C | TX PI/FracN |
| 43 | 13604 | 0x800 | 0xd0b8 | 0xffff8c70 | 0xffffffff | C | TX PI/FracN |
| 44 | 13628 | 0x800 | 0xd0a1 | 0x27 | 0x7f | B | RX 均衡器（非 GPON 分支值） |
| 45 | 1363c | 0x800 | 0xd092 | 0xffffa804 | 0xffffffff | B | RX 配置 |
| 46 | 13660 | 0x800 | 0xd080 | 0xffffc040 | 0xffffffff | B | RX 数字/均衡器 |
| 47 | 13684 | 0x800 | 0xd080 | 0x0 | - | B | RX 数字/均衡器（复位值） |
| 48 | 1369c | 0x800 | 0xd0a1 | 0x26 | - | B | RX 均衡器 |
| 49 | 13730 | 0x800 | 0xd080 | 0xffffc074 | 0xffffffff | B | RX 数字/均衡器 |
| 50 | 13748 | 0x800 | 0xd0b1 | 0x0 | 0xc0 | C | TX Driver |
| 51 | 1375c | 0x900 | 0xd0b1 | 0x0 | 0xc0 | C | TX Driver 第二页 |
| 52 | 13770 | 0x800 | 0xd0b4 | 0x5077 | 0xffffffff | C | TX FIR |
| 53 | 13784 | 0x900 | 0xd0b4 | 0x5077 | 0xffffffff | C | TX FIR 第二页 |
| 54 | 13798 | 0x800 | 0xd0b7 | 0x432c | 0xffffffff | C | TX PI |
| 55 | 137ac | 0x900 | 0xd0b7 | 0x432c | 0xffffffff | C | TX PI 第二页 |
| 56 | 137c0 | 0x800 | 0xd0b8 | 0xffff8c70 | 0xffffffff | C | TX PI/FracN |
| 57 | 137d4 | 0x900 | 0xd0b8 | 0xffff8c70 | 0xffffffff | C | TX PI 第二页 |

### 2.4 XGPON/NGPON 分支（137f0–13b3c，37 步）

| # | addr | dev(w0) | reg16(w1) | val(w2) | aux(w3) | 类 | 依据/说明 |
|---|---|---|---|---|---|---|---|
| 58 | 137f0 | 0x800 | 0xd0b1 | 0x80 | 0xc0 | C | TX Driver |
| 59 | 13804 | 0x800 | 0xd0b4 | 0x4377 | 0xffffffff | C | TX FIR |
| 60 | 13820 | 0x800 | 0xd0b1 | 0x0 | 0xc0 | C | TX Driver |
| 61 | 13834 | 0x800 | 0xd0b4 | 0x1000 | 0x3000 | C | TX FIR 高位 |
| 62 | 13848 | 0x800 | 0xd0b4 | 0x0 | 0x300 | C | TX FIR |
| 63 | 1385c | 0x800 | 0xd0b6 | 0x0 | 0x1 | C | TX 模拟 |
| 64 | 13878 | 0x800 | 0xd0b4 | - | 0x4000 | C | TX FIR（val=w3=0x4000） |
| 65 | 1388c | 0x800 | 0xd0b4 | 0x2000 | 0x3000 | C | TX FIR |
| 66 | 138a0 | 0x800 | 0xd0b7 | 0x432c | 0xffffffff | C | TX PI |
| 67 | 138b4 | 0x800 | 0xd0b8 | 0x0 | 0xffffffff | C | TX PI/FracN（aux 静态回溯取到 w1，按 0xffffffff 全掩码处理） |
| 68 | 138c8 | 0x800 | 0xd0b8 | 0x0 | 0x8 | C | TX PI |
| 69 | 138dc | 0x800 | 0xd0b8 | 0x0 | 0x4 | C | TX PI |
| 70 | 138f0 | 0x800 | 0xd0b8 | 0xc70 | 0x3ff0 | C | TX PI 掩码写 |
| 71 | 13904 | 0x800 | 0xd0b8 | 0x0 | 0x4000 | C | TX PI |
| 72 | 13918 | 0x800 | 0xd0b8 | - | 0xffff8000 | C | TX PI（val=w3） |
| 73 | 1392c | 0x800 | 0xd0b1 | - | 0x30 | C | TX Driver（val=w3） |
| 74 | 13940 | 0x800 | 0xd0b1 | - | 0x8 | C | TX Driver（val=w3） |
| 75 | 13954 | 0x800 | 0xd0b2 | - | 0x1 | C | TX Driver（val=w3） |
| 76 | 13970 | 0x800 | 0xd0a1 | 0x0 | 0x1 | B | RX 均衡器 |
| 77 | 13984 | 0x800 | 0xd0a1 | 0xc | 0xe | B | RX 均衡器 |
| 78 | 13998 | 0x800 | 0xd0a1 | 0x60 | 0x70 | B | RX 均衡器 |
| 79 | 139ac | 0x800 | 0xd092 | 0xffffab04 | 0xffffffff | B | RX 配置 |
| 80 | 139c8 | 0x800 | 0xd080 | 0xffffc000 | 0xffffffff | B | RX 数字/均衡器 |
| 81 | 139e0 | 0x800 | 0xd040 | - | 0x80 | B | 公共 PLL/分频（val=w3=0x80） |
| 82 | 139f4 | 0x800 | 0xd041 | 0x8 | 0xf | B | 公共 PLL/分频 |
| 83 | 13a08 | 0x800 | 0xd042 | 0x0 | 0x7 | B | 公共 PLL/分频 |
| 84 | 13a60 | 0x800 | 0xd127 | 0x9 | 0xf | A* | RX CDR 状态（只读诊断；此步为初始化写，Phase1 不写） |
| 85 | 13a74 | 0x800 | 0xd0b4 | - | 0x4000 | C | TX FIR（val=w3） |
| 86 | 13a88 | 0x800 | 0xd0b4 | 0x2000 | 0x3000 | C | TX FIR |
| 87 | 13a9c | 0x800 | 0xd0b7 | 0x0 | 0xffffffff | C | TX PI |
| 88 | 13ab0 | 0x800 | 0xd0b8 | 0x0 | 0xffffffff | C | TX PI（同 #67 的静态回溯说明） |
| 89 | 13ac4 | 0x800 | 0xd0b8 | - | 0x8 | C | TX PI（val=w3） |
| 90 | 13ad8 | 0x800 | 0xd0b8 | 0x400 | 0x3ff0 | C | TX PI |
| 91 | 13aec | 0x800 | 0xd0b8 | 0x0 | 0x4000 | C | TX PI |
| 92 | 13b00 | 0x800 | 0xd0b8 | 0x0 | 0xffff8000 | C | TX PI |
| 93 | 13b14 | 0x800 | 0xd0b1 | 0x0 | 0x30 | C | TX Driver |
| 94 | 13b28 | 0x800 | 0xd0b1 | 0x0 | 0x8 | C | TX Driver |
| 95 | 13b3c | 0x800 | 0xd0b2 | 0x0 | 0x0 | C | TX Driver（aux 静态回溯取到 w1，按 0 值处理） |

`B*` = 功能推测为 RX/公共，依据较弱；`A*` = 原厂此处有写但同地址在诊断路径做状态读取，按 A 类处理（Phase1 不写）；`B†` = dev=0x900 但寄存器为 PLL 释放（非 TX 簇），保守子集剔除。

## 3. 统计

| 类别 | 步数 | 占比 | 说明 |
|---|---:|---:|---|
| A（只读诊断） | 1 | 1.05% | #84（d127/CDR 状态写，Phase1 不写）；另有 5 次 `readPONSerdesReg` 不在 95 写内：d128(PLL lock)、d01e(CDR/DSC)、d01a(DSC state)、d005(CDR integ) |
| B（RX/PLL 公共安全） | 47 | 49.5% | 含 1 步 dev=0x900（#35，保守可剔为 46） |
| C（TX 相关严禁） | 47 | 49.5% | 主集中 d0b1/b2/b4/b6/b7/b8/b9 簇 |
| 合计 | 95 | 100% | dev=0x800: 88 步，dev=0x900: 7 步 |

C 类按 reg16 细分：`d0b8`×14、`d0b4`×10、`d0b1`×9、`d0b7`×5、`d0b2`×4、`d0b9`×3、`d0b6`×2。
**TX 黑名单 reg16：`0xd0b9, 0xd0b2, 0xd0b1, 0xd0b6, 0xd0b4, 0xd0b8, 0xd0b7`**（即 `0xd0b1–0xd0b9` 中除 `d0b0/d0b3/d0b5` 外的全部出现值），以及所有 `dev=0x900` 写。

## 4. 纯 RX 安全子集（可直接照抄的三元组列表）

只含 A+B 中明确 RX/公共项；剔除全部 C 类、剔除 #35 的 dev=0x900 跨页写（保守）、剔除 #84 的 A 类诊断地址写（只读更安全）。共 **45 步**，按原厂执行顺序。`val`/`aux` 为 `-` 的项表示源寄存器拷贝未取到立即数，照抄时按相邻的 `aux` 值（通常相等）填入即可。

```text
#  addr    dev(w0)  reg16(w1)   val(w2)     aux(w3)
 3  12ef8   0x800    0xd08d      0x0000      0x00000003
 5  12f20   0x800    0xd050      -           0x00000007
 6  12f4c   0x800    0xd070      0x00005003  0xffffffff
 7  12f60   0x800    0xd001      -           0x00000004
 8  12f74   0x800    0xd003      0x0000      0x00000300
 9  12f88   0x800    0xd001      0x0000      0x00000040
10  12f9c   0x800    0xd017      0x0000      0x0000000f
11  12fb0   0x800    0xd017      0x0000      0x00000f00
12  12fc4   0x800    0xd017      0x0000      0x00003000
13  12fd8   0x800    0xd017      0x0000      0xffffc000
14  12fec   0x800    0xd001      0x0000      0x00000080
15  13000   0x800    0xd002      0x000002b2  0xffffffff
16  13014   0x800    0xd018      0x0000      0x0000000f
17  13028   0x800    0xd018      0x0000      0x00000300
18  1303c   0x800    0xd001      -           0x00000001
19  13050   0x800    0xd003      0x0000      0x00000002
20  13064   0x800    0xd003      -           0x000000f0
21  13078   0x800    0xd041      0x0007      0x0000000f
22  1308c   0x800    0xd042      0x0003      0x00000007
23  130a0   0x800    0xd02b      0x0000      0x00003e00
24  130b4   0x800    0xd02b      0x00000100  0x000001ff
25  130c8   0x800    0xd02b      -           0xffff8000
26  130e4   0x800    0xd07c      0x0000      0x00000100
27  13110   0x800    0xd154      -           0x00002000
28  13158   0x800    0xd081      -           0x00000002
29  1316c   0x800    0xd0a0      0x0000      0xffffffff
30  13180   0x800    0xd010      -           0x00000200
31  13494   0x800    0xd07c      -           -
32  134b0   0x800    0xd0a1      0x0000006c  0x0000007f
33  134c4   0x800    0xd092      0x00000004  0x00000007
34  134d8   0x800    0xd154      -           0x00002000
36  1356c   0x800    0xd08d      -           -
44  13628   0x800    0xd0a1      0x00000027  0x0000007f
45  1363c   0x800    0xd092      0xffffa804  0xffffffff
46  13660   0x800    0xd080      0xffffc040  0xffffffff
47  13684   0x800    0xd080      0x0000      -
48  1369c   0x800    0xd0a1      0x00000026  -
49  13730   0x800    0xd080      0xffffc074  0xffffffff
76  13970   0x800    0xd0a1      0x0000      0x00000001
77  13984   0x800    0xd0a1      0x000c      0x0000000e
78  13998   0x800    0xd0a1      0x0060      0x00000070
79  139ac   0x800    0xd092      0xffffab04  0xffffffff
80  139c8   0x800    0xd080      0xffffc000  0xffffffff
81  139e0   0x800    0xd040      -           0x00000080
82  139f4   0x800    0xd041      0x0008      0x0000000f
83  13a08   0x800    0xd042      0x0000      0x00000007
```

> 使用约束：仍须在 Phase1 三重 TX 熔断（FORCE_LBE=0x0d / TEN&=~0x81 / GEARBOX tx reset）之后执行；`rx_pi_spacing`@0x12070（reg16 `0xd004/0xd007/0xd009`）和 `rx_sigdet_dis`@0x12240（`0xd0c1/0xd0c2/0xd0c3`）是独立辅助函数，不在 95 步内，但同属 RX 安全，可按需调用。

## 5. 关键 A 类诊断寄存器（debugfs/serdes_pmi 只读建议）

| reg16 | 功能 | 读取方式/证据 |
|---|---|---|
| `0xd128` | PLL1_Lock | `chk_pll_locked`@0x11aa0 读后 `tbz w0,#8` 轮询 bit8 |
| `0xd01e` | CDR/PLL 状态 | `chk_pll_locked` 读后 `cmp w20,#0x4800`；`pon_drv_gpon_init` 131bc 读 |
| `0xd01a` | DSC 状态 | `pon_drv_gpon_init` 1319c 读，打印 `DSC_State` |
| `0xd005` | CDR integrator（PPM 频偏累积） | `average_cdr_integ`@0x11b28 累积 500 次 |
| `0xd127` | RX CDR 状态（推测） | `pon_drv_gpon_init` 13a60 写 0x9；同簇 d128 已证实为状态 |

Signal Detect 的 PMD 侧状态由 `rx_sigdet_dis` 使用 `0xd0c1/0xd0c2/0xd0c3` 配置，实际 LOS/SD 状态在 WAN_TOP `SERDES_STATUS@0x82db2094` 和 `MISC_2_PMD_EXT_LOS`（见 `GPON_P2_SerDes_Findings.md` §2.5–2.7），debugfs 可从那里读取。

## 6. 局限与置信度

- Broadcom Eagle PMD 微码寄存器无公开完整定义；表中 `*` / 「推测」项基于同 ko 内交叉引用和地址簇惯例，不作绝对断言。
- `d050/d070/d07c/d080/d0a0` 等公共寄存器按「无法证明为 TX 即按 RX 保守使用」归入 B，若后续实测造成误发光，应按 §3 黑名单收窄。
- `dev=0x900` 是否为独立 TX lane 页尚未由硬件证实；基于成对写与 TX 簇重合，Phase1 一律跳过（#35 只有 PLL 释放，列入 B† 但保守子集剔除）。
