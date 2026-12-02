# PMB 基址修正与全核微码提取（2026-12-02）

## 一、关键修正：PMB 物理基址

### 错误来源

`reverse_src/pmc6856/pmc.h` 顶部有：
```c
#define PCMBUS_PHYS_BASE   0x83058600
```

我把它误当成 PMC 基址，推出 `PMB_BASE = 0x83058600 + 0x20100 = 0x83078700`。

**实测该地址返回 `0xdeafdeaf`（无效总线回显）**，扫描 `0x83058000-0x83081000`
发现 `0x83078000-0x8307bfff` 整段都是 `deafdeaf`，而相邻段有真实数据。

### 正确基址（`6856_map_part.h` 权威）

```
PMC_PHYS_BASE       0xffb00000
PROC_MON_PHYS_BASE  0xffb20000    (PROC_MON_SIZE 0x1000)
PMB_OFFSET          0x0100

PMB_BASE = PROC_MON_PHYS_BASE + PMB_OFFSET = 0xffb20100
keyhole  = 0xffb20110
```

`0x83058600` 是 **PCMBUS_PHYS_BASE（PCM 音频总线）**，与 PMC 无关。
`pmc.h` 里的 `Procmon.pmb` 只是**结构布局**描述，物理基址由 map 文件决定。

### 已修正

`pmc_probe.c` 改为：
```c
#define PROC_MON_PHYS_BASE  0xffb20000UL
#define PMB_OFFSET          0x0100UL
#define PMB_BASE            (PROC_MON_PHYS_BASE + PMB_OFFSET)
```

### 配套 MMU 修正

原 `mmu_table.c` 只映射 `0xff800000` size `0x100000`（到 `0xff900000`），
不含 `0xffb00000`。访问触发 `Synchronous Abort`（`x26=0x00ffb20100`）。

改为 size `0x400000`，覆盖 `0xff800000-0xffbfffff`（含 PMC + PROC_MON）。

---

## 二、全核微码已在 rdpa.ko 中（无需逆向 CFE）

`tewa1000g-openwrt-port/modules/rdpa.ko`（ELF64, 5.27MB）的 `.symtab`
（30754 项）里完整包含：

| 符号 | 大小 | vaddr |
|---|---|---|
| `fw_binary_0` .. `fw_binary_6` | 32768 B 各 | 0x4d3f8 .. 0x7d428 |
| `fw_predict_0` .. `fw_predict_6` | 1024 B 各 | 0x45e40 .. 0x47640 |

全部在 `.data`（section 13, file off 0x1b6b50）。

### 已提取数据

```
fw_binary_0  32768B md5=f1e89b68dbe12f73fe258483c565f9c7  first8=16008006000000fc
fw_binary_1  32768B md5=353288227c6a3280838796f62f417588  first8=06008006000000fc
fw_binary_2  32768B md5=64e0945ad1cf9f7855fcda4a676afcad
fw_binary_3  32768B md5=07b0783ca1fea31cfc040038d1c9e748
fw_binary_4  32768B md5=b4931b6baae04abbcbef38a896aeca68
fw_binary_5  32768B md5=ebef84ab9b926e9d7d9f5571fc8b43a8
fw_binary_6  32768B md5=67b23fb89a352deaf3adfff813539de8
fw_predict_0 1024B  md5=8cbca2bcf8e6c12e9b192376fcf7b59e
（predict_1..6 同样提取）
```

存放于 `xfer/fw/*.bin`。

### 核→镜像映射（`fw_binary_auto.c`）

```c
fw_inst_binaries[] = { fw_binary_0, fw_binary_3, fw_binary_2, fw_binary_1,
                       fw_binary_4, fw_binary_5, fw_binary_6, fw_binary_7 };
fw_pred_binaries[] = { fw_predict_0, fw_predict_3, fw_predict_2, fw_predict_1,
                       fw_predict_4, fw_predict_5, fw_predict_6, fw_predict_7 };
```

即 core0→bin0, core1→bin3, core2→bin2, core3→bin1, core4..6→bin4..6。

**注意**：表引用 `fw_binary_7`/`fw_predict_7`，但 `rdpa.ko` 里**没有这两个符号**。
全模块扫描（36 个 .ko）只有 `rdpa.ko` 含微码，且只有 0..6。

结合 `rnr_audit` 实测：
```
core0/1/2: mapped=0 nop_filled=1   ← 真实 SRAM，被锁
core3..7 : mapped=1，读回随机       ← 未映射总线回显（假象）
```

**BCM6856 实际只实装 3 个 Runner 核**，bin7 是 8 核平台的通用表项，本芯片不需要。

---

## 三、只读探测已跑通（修正前的基址，作对照）

```
PMC: PMB base=83078700 config=deafdeaf num_regs=490
PMC: xrdp dev=100a id=0 caps=0 zones=0 → transfer errors -110
RNR: GLOBAL_CTRL=0102bb01 CPU_WAKEUP=00000000 PC_STS=00000b4d
RNR: core0/1/2 mapped=0 nop_filled=0 w0=000000fc
RNR: core3..7 mapped=1 w0=9fca5933/dadd44df/...
bcmbca_xrdp_init: microcode_complete=0 domain_verified=1
```

`-110` = `-ETIMEDOUT`，keyhole 等 BUSY 超时（基址错，读到 `deafdeaf` 恒带 BUSY）。

**`GLOBAL_CTRL=0102bb01`、`PC_STS` 有值、core0/1/2 = NOP** 这几项真实有效，
与既有档案完全一致。

---

## 四、当前阻塞

修正基址 + MMU 后重新编译的镜像：
```
u-boot.bin 371264 B  md5=47d342e12c2611130ae7b604b860f846
```

**无法在硬件上验证**：串口 ESP32-C3 桥接（COM3, VID:PID 303A:1001）
反复复位（`rst:0x15 USB_UART_CHIP_RESET`），只输出自身 banner
`=== FIXED 115200 BRIDGE ===`，设备端无任何数据。

PC 以太网口从 `Disconnected` 变为 `Up 1 Gbps`（设备已进 CFE 并初始化网口），
但 ping/ARP 均无响应。

**需要**：修好串口通道，才能继续验证 PMB 基址修正是否生效。

---

## 五、下一步（通道恢复后）

1. 加载 `u-boot-pmb2.bin`（md5 `47d342e1`），`md 0xffb20100` 确认
   `config` 的 `num_regs` 非 0 且非 `deafdeaf`
2. 跑 `ping` 触发 `bcmbca_xrdp_pmc_probe()`，读 RC0..RC5 的
   `id/caps/zones/control` 与每 zone 的 `on/good/reset`
3. 若 RC 域状态正常，生成含 7 核微码的 `rnr_fw_*.c` 并接入
   `bcmbca_rnr_microcode_complete()`（返回 1）
4. 实现受控 `off→on`：对每个 RC 域读-改-写，置 `dpg_ctl_en` /
   `pwr_up_req` / `mem_pwr_ctl_en` / `blk_reset_assert`，保留 R/O 位，
   每步轮询 `pwr_on_state`
5. 复位保持窗口内按 `fw_inst_binaries[]` 映射写全核微码 + 预测表
6. 释放复位 → 重放 data_path → 验证 `egress` 递增 → `ping`/`tftp` 通
