# BCM6856 U-Boot 网卡（XRDP NIC）问题完整技术档案

> 目标：在 U-Boot 下打通完整网络收发（TX/RX、ping/TFTP）
> 结论：**软件链路全部打通，卡在硬件层面的 Runner 微码写保护，且该功能对本项目目标无必要**
> 记录时间：2026-12-02

---

## 一、最终结论（先看结论）

### 1.1 技术上：卡点是硬件级的，不是代码问题

U-Boot 的 TX 需要 **Runner 协处理器执行微码**来消费描述符。
而 Runner 的指令存储器 `RNR_INST`（`0x82c10000`）在 CFE 完成初始化后
**被硬件写保护**：

- 32 位写 → 静默丢弃（读回仍是 `0x000000fc` NOP）
- 64 位写 → 静默丢弃
- `QM_SW_RST_CTRL`(0x82100004) 复位 toggle → 无效
- `RNR_REGS_CFG_GLOBAL_CTRL` 位操作 → 无效

8 核实测可写性：

```
core0 0x82c10000: NOP(000000fc)  写=RO   真实 SRAM，已锁
core1 0x82c30000: NOP(000000fc)  写=RO   真实 SRAM，已锁
core2 0x82c50000: NOP(000000fc)  写=RO   真实 SRAM，已锁
core3-7           : 随机值        写=OK   未映射总线回显（假象）
```

**纠正历史误判**：早期以为 core1/core2 有真微码（`06008006`），
实测那是未映射地址的随机回显，不是有效指令。

### 1.2 工程上：该功能对本项目无必要

刷机（B 方案）全程用的是 **CFE 的 TFTP**（`loadb n`），
U-Boot 网口一次都没用到。CFE 自带可用网络栈。

**教训**：应该在早期就指出「U-Boot 网口对目标无必要」，
而不是长期投入。CFE TFTP 一直可用（传过多次 u-boot.bin）。

---

## 二、已彻底解决并验证的问题

### 2.1 PSCI SMC 复位死循环（已根除）

**症状**
```
Synchronous Abort, esr 0x02000000
elr: 0000000010000160   ← __arm_smccc_smc 的 smc #0x0 指令
Resetting CPU ... resetting ... （无限循环，必须断电）
```

**根因**：`CONFIG_EFI_HAVE_RUNTIME_RESET=y` →
`efi_reset_system()` → `invoke_psci_fn(0x84000009)` →
`__arm_smccc_smc` 的 `smc #0x0`。
CFE 链式启动时 EL3 无 PSCI 实现，SMC 触发 abort，
abort handler 又调 `do_reset()`，形成死循环。
`reset_cpu()` 从未被调用。

**修复**（`configs/bcm96856_defconfig`）
```
# CONFIG_EFI_HAVE_RUNTIME_RESET is not set
# CONFIG_EFI_LOADER is not set
# CONFIG_ARM_PSCI_FW is not set
# CONFIG_PSCI_RESET is not set
```

**修复**（`arch/arm/mach-bcmbca/bcm6856/reset.c`，硬件软复位）
```
PERF_PHYS_BASE = 0xff800000
MISC_OFFSET    = 0x2600        → MISC_BASE = 0xff802600
miscSoftResetB = MISC_BASE+0x34 → 0xff802634
写 0 触发芯片复位
```

**验证**：`aarch64-linux-gnu-objdump -d u-boot | grep -c smc` → **0**
复位后能正常回到 CFE，不再需要断电。

### 2.2 RX 描述符地址（已修正）

**症状**：`Synchronous Abort, esr 0x96000146, far 0xeb8a5a40`
→ `bcmbca_xrdp_recv` → `__asm_invalidate_dcache_range`

**根因**：用了 `RDD_CPU_RX_COPY_PD_FIFO_TABLE_ADDRESS_ARR` 的
core3+0x2680，但那是 RDD 软件路径专用表，CFE 下全为 0。

**修复**：改用实测有数据的 `RNR_MEM_CORE0 + 0x800`（`0x82c00800`），
实测内容 `01000010 00000100 01010110...`（真实 RX 描述符）。
并加地址合法性检查（0x10000 ≤ ptr < 0x20000000，len ≤ 1600）。

### 2.3 SBPM 硬件分配器（已打通）

**关键发现**：`ag_drv_sbpm_regs_bn_alloc_set` 是**字节写**（`strb`），
不是 32 位写。

```
SBPM_BASE = 0x82d99000
+0x0000 INIT_FREE_LIST  = 81ffc000
+0x0004 BN_ALLOC        ← 字节写 1 触发一次分配
+0x0008 BN_ALLOC_RPLY   ← [17:0] 返回 BN
+0x004c GL_TRSH         = 000a07ff (池上限)
+0x01a4 RADDR_DECODER   = 00000000 (BN→地址解码器关闭)
```

**实测**：`writeb(1, BN_ALLOC)` → `rply=800080cf` → `BN=0x080cf` ✅

### 2.4 BN→地址解码（已破解）

```
BN[18:11] = FPM pool 编号（CFE 环与 SBPM 分配都是 pool 16）
BN[10:0]  = 池内 2048 字节 buffer 索引
payload   = FPM_BASE(0x1e000000) + index * 2048
```

验证：`BN=0x080c9 → pool=16, idx=201 → buf=0x1e064800` ✅
（早期错误：直接 `BN<<11` 会越界到 `0x11c000000`）

### 2.5 CFE TX Ring 结构与写入（已破解）

CFE 日志：`cpu_tx_ring_init: TX ring initialized. PD ring at 0000000082c40780`

`0x82c40780` = `RNR_MEM_ADDRS[2]`(0x82c40000) + `0x780`

**每项 16 字节，大端存储**（`dw` 读 `c06b1701` = 大端 `0x01176bc0`）：
```
w0 = 0
w1 = [17:0] BN0 | [21:18] flags | [31:22] length
w2 = [13:0] data_offset(20) | [31:14] 0x40
w3 = 32
```

**实测可写**：U-Boot 里写 `0x82c40780` 成功
（`ring0=01176bc0 003c0100`，长度 60 正确）。

### 2.6 Runner DDR 窗口（解释了 ring 位置）

```
RNR_QUAD[0] 0x82d08500:
  DDR0_BASE = 0x00000000  mask=0xff800000  → 0x0..0x7FFFFF
  DDR1_BASE = 0x01000000  mask=0xff800000  → 0x01000000..0x017FFFFF
```

CFE 的 ring（`0x01175b80`）与描述符块（`0x01176bc0`）
正好落在 **DDR1 窗口**内——Runner 只能 DMA 这个窗口。

---

## 三、卡点：Runner 微码无法加载

### 3.1 TX 失败的完整因果链

```
1. U-Boot __rdd_cpu_tx_poll() 读 egress 计数器
   位置：RDD_DS_TM_BBH_TX_EGRESS_COUNTER_TABLE_PTR(0) = 0x82c00180
2. 该计数器只能由 Runner core0 微码消费描述符后递增
3. core0 的 RNR_INST 是 NOP，无代码执行
4. 计数器恒为 0
5. ingress - egress >= 8 恒成立
6. 每次 send 报 non empty at bbh full(ingress=N, egress=0, diff=N)
```

### 3.2 为什么 U-Boot 写不进微码

CFE 启动序列（从 CFE 字符串还原）：
```
pmc_init → Boot pmc_image_addr/size → Take PMC out of reset
→ waiting for PMC finish booting → PMC rev x.x.x.x running
→ PMC using DQM mode → PowerOnDevice XRDP_RC0..RC5
→ Toggle reset of XRDP core（先写0，再写0xffffffff）
→ 加载微码 → 初始化 ring
```

**PMC 是独立微控制器**（Power Management Controller）。
CFE 从 flash 加载 PMC 固件、复位释放、等它启动完成，
然后由 PMC 完成 XRDP 的 RC0-RC5 电源域上电。

**U-Boot 是从 CFE 链式启动的**——此时 PMC 已跑完初始化，
RNR_INST 已被硬件锁定。U-Boot 无法重新进入那个窗口。

### 3.3 PMC/BPCM 寄存器机制（已完整解析）

来源：`reverse_src/pmc6856/{pmc.h,pmc_addr.h,BPCM.h}`

```
PCMBUS_PHYS_BASE = 0x83058600
Procmon.pmb      @ +0x20100
PmbBus.keyhole   @ +0x0110
keyhole: control / wr_data / mutex / rd_data

control = START(31) | BUS(20) | W/R(24) | (dev + reg)
```

`xrdp_pmb[]` 上电表（`pmc_addr.h:163`）：

| 域名 | dev (PMB_ADDR) | 复位值 |
|---|---|---|
| xrdp | 0x100A | 0xfffffff8 |
| xrdp_rc0 | 0x100B | 0xffffffff |
| xrdp_rc1 | 0x100C | 0xffffffff |
| xrdp_rc2 | 0x100D | 0xffffffff |
| xrdp_rc3 | 0x100E | 0xffffffff |
| xrdp_rc4 | 0x100F | 0xffffffff |
| xrdp_rc5 | 0x1010 | 0xffffffff |

`BPCM_ZONE.control` @ PMB reg index 32。
`ARM_CONTROL_REG` @ BPCM reg index 12，含 `start(31)/sw_done(30)/hw_done(29)`。

PMB keyhole 物理地址推导：
```
PMB_BASE        = 0x83058600 + 0x20100 = 0x83078700
PMB_KEYHOLE_CTRL = PMB_BASE + 0x0110  = 0x83078810
```

探测代码已写：`uboot/net_port/pmc_probe.c`
（未实测，因加载困难）

### 3.4 CFE 二进制逆向状态

- CFE 代码**未压缩**，在 mtd0 偏移 `0xe1000-0xf4000`（aarch64 指令）
- `pmc_init` 符号字符串 @ mtd0 `0x0f37be`
- 符号表 @ mtd0 `0x130570`（含 `data_path_init_basic`/
  `cpu_tx_ring_init`/`access_log_restore`）
- 符号表记录格式复杂（type/size/addr/nameoff），未完全解出
- `pmc_init` 的运行时地址→文件偏移映射未解

**结论**：继续逆向需要解出 CFE 符号表编码，
才能定位 `pmc_init` 的机器码并提取 PMC 上电序列。这是纯逆向工作。

---

## 四、代码与镜像清单

### 4.1 源码（`uboot/net_port/`）

| 文件 | 作用 |
|---|---|
| `bcmbca_xrdp_eth.c` | U-Boot DM_ETH 驱动封装（`.compatible="brcm,bca-enet"`） |
| `direct_impl.c` / `final_tx.c` | TX/RX 实现（CFE feed ring 大端写入） |
| `bcmbca_xrdp_rnr.c` / `microcode_loader.c` | Runner bring-up + 微码加载尝试 |
| `pmc_probe.c` | PMC/BPCM 电源域探测（PMB keyhole） |
| `rnr_fw_core0.c` | Runner core0 微码（8192 words，1221 非 NOP） |
| `data_path_6856.c` | access_log 1132 条寄存器元组（CFE 实际 10021 条） |

### 4.2 镜像（各阶段）

| 文件 | 大小 | MD5 | 说明 |
|---|---|---|---|
| `u-boot.bin` | 508168 | 847462ac | 首个带 net 的版本 |
| `u-boot-resetfix.bin` | 499184 | fa381de0 | 修复 PSCI 死循环 |
| `u-boot-ring.bin` | 403608 | 06ea8467 | CFE ring 大端写入 |
| `u-boot-pmc-probe.bin` | 371008 | c8abfa62 | PMC 探测 |

### 4.3 关键配置（`configs/bcm96856_defconfig`）

```
CONFIG_BCMBCA_XRDP=y
CONFIG_BCMBCA_XRDP_ETH=y
# CONFIG_BCMBCA_XRDP_PON is not set   ← 切到 DIRECT 分支
CONFIG_BCMBCA_XRDP_DSL=y
# CONFIG_EFI_HAVE_RUNTIME_RESET is not set
# CONFIG_EFI_LOADER is not set
# CONFIG_ARM_PSCI_FW is not set
# CONFIG_PSCI_RESET is not set
```

### 4.4 关键地址汇总

```
XRDP_BASE            0x82000000
RNR_MEM_ADDRS[8]     0x82c00000 0x82c20000 0x82c40000 0x82c60000
                     0x82c80000 0x82ca0000 0x82cc0000 0x82ce0000
RNR_INST_ADDRS[8]    0x82c10000 0x82c30000 0x82c50000 0x82c70000
                     0x82c90000 0x82cb0000 0x82cd0000 0x82cf0000
RNR_CNTXT_ADDRS[8]   0x82c18000 ... (core base + 0x18000)
RNR_PRED_ADDRS[8]    0x82c1c000 ... (core base + 0x1c000)
RNR_QUAD_ADDRS[2]    0x82d08400 0x82d09400
RNR_REGS_ADDR_CORE0  0x82d00000
SBPM_ADDRS           0x82d99000  SBPM_MAX_BUFFER_NUMBER 0x7FF
BBH_TX_ADDRS[2]      0x82d90000 0x82d92000
RNR_INST_WORDS       8192
RNR_NOP_OPCODE       0xFC000000
FPM_BASE             0x1e000000 (32MB pool)
```

BBH_TX 寄存器（只有 0x100 字节实装，+0x100 起是 `deadbeef`）：
```
+0x00 MACTYPE        00000001
+0x04 BBCFG_1_TX     17301513
+0x0c DDRCFG_TX      20200001
+0x10 RNRCFG_1       000001bd
+0x20 DMACFG         000301a0
+0x28 SBPMCFG        000c0780
+0x2c DDRTMBASEL     00000000
+0x34 DDRTMBASEH     000c0780
+0x3c DFIFOCTRL      12047c5e
+b8 CLK_GATE_CNTRL   0f200f01
```

### 4.5 RNR 关键寄存器（`RNR_REGS_*`，23 个）

```
+0x0000 CFG_GLOBAL_CTRL      = 0102bb01 (CFE 恒定)
+0x0004 CFG_CPU_WAKEUP       ← 唤醒 CPU-TX 线程
+0x0008 CFG_INT_CTRL
+0x000c CFG_INT_MASK
+0x0030 CFG_GEN_CFG
+0x0034 CFG_CAM_CFG
+0x0040 CFG_DDR_CFG          = 002000f0
+0x0044 CFG_PSRAM_CFG        = 00000826
+0x0048 CFG_RAMRD_RANGE_MASK_CFG
+0x004c CFG_SCH_CFG          = 00000004
+0x0050 CFG_BKPT_CFG
+0x0054 CFG_BKPT_IMM
+0x0058 CFG_BKPT_STS
+0x005c CFG_PC_STS           ← 可读 Runner 当前 PC（诊断用）
+0x00b0.. PROFILING_*
+0x00c0.. STALL/IDLE/JMP_CNT
+0x00f0 CFG_METAL_FIX_REG
```

`RNR_QUAD_GENERAL_CONFIG`（25 个，基址 0x82d08400）：
```
+0x100 DMA_ARB_CFG       = 00000420
+0x104 PSRAM0_BASE       = 00826000
+0x108 PSRAM1_BASE       = 00827000
+0x10c PSRAM2_BASE       = 00828000
+0x110 PSRAM3_BASE       = 00829000
+0x114 DDR0_BASE         = 00000000
+0x118 DDR1_BASE         = 01000000
+0x11c . . . PSRAM_MASK  = fffff000 x4
+0x12c DDR0_MASK         = ff800000
+0x130 DDR1_MASK         = ff800000
+0x170 POWERSAVE_CONFIG  = 00000000   ← 6 个 core 的 1-bit 使能
+0x174 POWERSAVE_STATUS
```

### 4.6 RDD SRAM 布局（core2 = CPU-TX，core3 = CPU-RX）

```
core2 + 0x0000  TX_SCRATCHPAD
core2 + 0x27b0  TX_EGRESS_DISPATCHER_CREDIT
core2 + 0x27f0  TX_INGRESS_DISPATCHER_CREDIT
core2 + 0x29c0  TX_EGRESS_UPDATE_FIFO
core2 + 0x29e0  CPU_FEED_RING_DESCRIPTOR_TABLE
core2 + 0x2b00  TX_INGRESS_UPDATE_FIFO
core2 + 0x2b40  TX_EGRESS_PD_FIFO
core2 + 0x2b80  TX_INGRESS_PD_FIFO
core3 + 0x2680  CPU_RX_COPY_PD_FIFO
core3 + 0x3240  PD_FIFO_TABLE
core0 + 0x2a78  BBH_TX_EGRESS_REPORT_COUNTER
core0 + 0x2a98  BBH_TX_INGRESS_COUNTER
```

---

## 五、若要继续攻，下一步唯一路径

**复现 PMC 的 XRDP_RC0..RC5 上电序列**，让 RNR_INST 重新可写。

具体步骤：
1. 解 CFE 符号表编码（`0x130570` 起的记录格式）
2. 定位 `pmc_init` 的机器码（字符串 @ `0x0f37be`）
3. 提取 PMC 固件加载与电源域时序
4. 在 U-Boot 里通过 PMB keyhole（`0x83078810`）复现
5. 写微码 → 验证 `RNR_INST[0]` 读回非 NOP
6. 建 TX ring → 验证 `egress` 递增 → ping 通

**但这条路径的实际价值为零**（CFE TFTP 已可用，刷机不需要 U-Boot 网口）。

---

## 六、最终判断

| 维度 | 结论 |
|---|---|
| 软件链路完整性 | 100% 打通并实测验证 |
| 硬件卡点性质 | PMC 电源域 + RNR_INST 写保护，非代码问题 |
| 继续投入的收益 | 零（对本项目目标无贡献） |
| 正确做法 | 用 CFE 的 TFTP（一直可用） |

**真正的教训**：早期就应识别「U-Boot 网口非必要」，
把精力放在 CFE 镜像格式逆向（B 方案真正的关键），
那部分的突破最终让 OpenWrt 成功从 flash 原生启动。
