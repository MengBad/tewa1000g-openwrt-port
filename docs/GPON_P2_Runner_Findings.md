# BCM6856 TEWA-1000G GPON Phase2：Runner 微码裸 MMIO 加载与唤醒发现

- 逆向对象：原厂 `rdpa.ko`，5,271,304 B，ET_REL / aarch64 little-endian。本地路径 `D:\UserData\666\_patch\pon_p2\rdpa.ko`；容器路径 `/root/pon_p2/rdpa.ko`。
- 方法：100% 离线静态分析。`nm` / `readelf -rW` / `readelf -SW` + aarch64 交叉 objdump：
  `/root/work/openwrt-25.12/staging_dir/toolchain-aarch64_cortex-a53_gcc-14.3.0_musl/bin/aarch64-openwrt-linux-musl-objdump`
- 本文只给可照抄的确定结论；不确定处明确写「推测」。所有 ET_REL `st_value` / 反汇编地址均为**段内偏移**。

## 0. 关键修正

早期侦察把 `0x82d00000` 写成「Runner Core0 SRAM 基址」。实测 `RNR_REGS_ADDRS` 证明 **`0x82d00000..0x82d07000` 是 Runner 寄存器块（RNR_REGS）每核基址，不是指令 SRAM**。真正的指令/预测/数据 SRAM 在 `0x82c00000` 一段，来自 `RNR_*_ADDRS` 表。

## 1. ELF 段布局

| 段 | 文件偏移 | 大小 |
|---|---:|---:|
| `.text` | `0x68` | `0x12f568` |
| `.rodata` | `0x12f778` | `0x12234` |
| `.rodata.str1.8` | `0x141a58` | `0x74f08` |
| `.data` | `0x1b6b50` | `0xef840` |
| `.bss` | `0x2a6940` | `0x2b6878` |

因此 `.data+N` 的文件偏移 = `0x1b6b50 + N`，`.rodata+N` 的文件偏移 = `0x12f778 + N`。

## 2. `rdp_runner_core_addr[]` 到底装了什么

- 符号：`rdp_runner_core_addr` @ `.bss+0xb2ac0`，`size=0x40` → 8 个 `u64`。
- `.bss` 是 NOBITS。文件里该地址处的字节是无意义的，**不要从文件读它**。
- 初始化函数 `drv_rnr_cores_addr_init` @ `.text+0x8ba60`：把 `RNR_MEM_BLOCK` 里的 `RNR_MEM_ADDRS` 逐项复制到 `rdp_runner_core_addr[8]`。证据：

```asm
8ba60: ldr x0, 8baa0        ; .data+0x4b138 = _num_of_cores (=8)
8ba64: ldr w0, [x0]
8ba68: cbz w0, 8ba9c
8ba6c: ldr x1, 8baa8        ; RNR_MEM_BLOCK
8ba74: add x2, x2, #1
8ba7c: lsl x2, x2, #3       ; 8*num_cores bytes
8ba84: ldr x3, [x1, #8]     ; RNR_MEM_ADDRS
8ba88: ldr x1, [x3, x0]
8ba8c: str x1, [x4, x0]     ; x4 = 8bab0 -> .bss+0xb2ac0
8ba90: add x0, x0, #0x8
8ba94: cmp x0, x2
8ba98: b.ne 8ba88
```

结论：`rdp_runner_core_addr[core] == RNR_MEM_ADDRS[core]`，即 Core0= `0x82c00000`，Core1=`0x82c20000` … Core7=`0x82ce0000`。它是 Runner **context/data SRAM 窗口**，不是指令 SRAM，也不是寄存器块。

`_num_of_cores` @ `.data+0x4b138`，文件偏移 `0x201c88`，值为 `08 00 00 00` = 8。

### 2.1 全部 Runner 物理基址表（精确内容）

`RNR_*_ADDRS` 都是 8×u64，直接量在 `.data`，无重定位：

| 表 | 符号地址 | 文件偏移 | Core0 | Core1 | Core2 | Core3 | Core4 | Core5 | Core6 | Core7 |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| `RNR_MEM_ADDRS` | `.data+0x44da0` | `0x1fb8f0` | 0x82c00000 | 0x82c20000 | 0x82c40000 | 0x82c60000 | 0x82c80000 | 0x82ca0000 | 0x82cc0000 | 0x82ce0000 |
| `RNR_INST_ADDRS` | `.data+0x44d58` | `0x1fb8a8` | 0x82c10000 | 0x82c30000 | 0x82c50000 | 0x82c70000 | 0x82c90000 | 0x82cb0000 | 0x82cd0000 | 0x82cf0000 |
| `RNR_CNTXT_ADDRS` | `.data+0x44d10` | `0x1fb860` | 0x82c18000 | 0x82c38000 | 0x82c58000 | 0x82c78000 | 0x82c98000 | 0x82cb8000 | 0x82cd8000 | 0x82cf8000 |
| `RNR_PRED_ADDRS` | `.data+0x44df0` | `0x1fb940` | 0x82c1c000 | 0x82c3c000 | 0x82c5c000 | 0x82c7c000 | 0x82c9c000 | 0x82cbc000 | 0x82cdc000 | 0x82cfc000 |
| `RNR_REGS_ADDRS` | `.data+0x45118` | `0x1fbc68` | 0x82d00000 | 0x82d01000 | 0x82d02000 | 0x82d03000 | 0x82d04000 | 0x82d05000 | 0x82d06000 | 0x82d07000 |
| `RNR_QUAD_ADDRS` | `.data+0x44e38` | `0x1fb988` | 0x82d08400 | 0x82d09400 | 0 | 0 | 0 | 0 | 0 | 0 |

`RNR_REGS_ADDRS` 原始字节（`rdpa.ko` 文件偏移 `0x1fbc68`）：

```
00 00 d0 82 00 00 00 00  00 10 d0 82 00 00 00 00
00 20 d0 82 00 00 00 00  00 30 d0 82 00 00 00 00
00 40 d0 82 00 00 00 00  00 50 d0 82 00 00 00 00
00 60 d0 82 00 00 00 00  00 70 d0 82 00 00 00 00
```

块描述符（`.rodata`）：`RNR_CNTXT_BLOCK @ 0xd3f8`、`RNR_INST_BLOCK @ 0xd438`、`RNR_MEM_BLOCK @ 0xd478`、`RNR_PRED_BLOCK @ 0xd4d8`、`RNR_REGS_BLOCK @ 0xe078`。反汇编统一用 `ldr xN, literal; ldr xM,[xN,#8]` 取上表指针：`8bce0→RNR_INST_BLOCK`、`8bdb0→RNR_PRED_BLOCK`、`473e8/47430→rdp_runner_core_addr`（后者间接就是 MEM 表）。

## 3. 镜像槽位映射：Core N 用哪份 fw

`rdp_core_to_image_map` @ `.data+0x355b0`（文件偏移 `0x1ec100`），u32[0..7]：

```
Core :  0  1  2  3  4  5  6  7
slot:  0  3  2  1  4  5  6  6
```

`fw_inst_binaries` / `fw_pred_binaries` 的重定位表（`.data+0x45e00` / `.data+0x45dc0`）：

| slot | 指令镜像 | 预测镜像 |
|---:|---|---|
| 0 | `fw_binary_0` (`.data+0x4d3f8`, file `0x203f48`) | `fw_predict_0` (`.data+0x45e40`, file `0x1fc990`) |
| 1 | `fw_binary_1` (`.data+0x55400`, file `0x20bf50`) | `fw_predict_1` (`.data+0x46240`, file `0x1fcd90`) |
| 2 | `fw_binary_2` (`.data+0x5d408`, file `0x213f58`) | `fw_predict_2` (`.data+0x46640`, file `0x1fd190`) |
| 3 | `fw_binary_3` (`.data+0x65410`, file `0x21bf60`) | `fw_predict_3` (`.data+0x46a40`, file `0x1fd590`) |
| 4 | `fw_binary_4` (`.data+0x6d418`, file `0x223f68`) | `fw_predict_4` (`.data+0x46e40`, file `0x1fd990`) |
| 5 | `fw_binary_5` (`.data+0x75420`, file `0x22bf70`) | `fw_predict_5` (`.data+0x47240`, file `0x1fdd90`) |
| 6 | `fw_binary_6` (`.data+0x7d428`, file `0x233f78`) | `fw_predict_6` (`.data+0x47640`, file `0x1fe190`) |
| 7 | `fw_binary_6` 重复 | `fw_predict_6` 重复 |

直接展开成「Core → 文件」：

| Core | 指令文件 (file offset) | 指令目标基址 | 预测文件 (file offset) | 预测目标基址 |
|---:|---|---:|---|---:|
| 0 | `fw_binary_0` `0x203f48` | `0x82c10000` | `fw_predict_0` `0x1fc990` | `0x82c1c000` |
| 1 | `fw_binary_3` `0x21bf60` | `0x82c30000` | `fw_predict_3` `0x1fd590` | `0x82c3c000` |
| 2 | `fw_binary_2` `0x213f58` | `0x82c50000` | `fw_predict_2` `0x1fd190` | `0x82c5c000` |
| 3 | `fw_binary_1` `0x20bf50` | `0x82c70000` | `fw_predict_1` `0x1fcd90` | `0x82c7c000` |
| 4 | `fw_binary_4` `0x223f68` | `0x82c90000` | `fw_predict_4` `0x1fd990` | `0x82c9c000` |
| 5 | `fw_binary_5` `0x22bf70` | `0x82cb0000` | `fw_predict_5` `0x1fdd90` | `0x82cbc000` |
| 6 | `fw_binary_6` `0x233f78` | `0x82cd0000` | `fw_predict_6` `0x1fe190` | `0x82cdc000` |
| 7 | `fw_binary_6` `0x233f78` | `0x82cf0000` | `fw_predict_6` `0x1fe190` | `0x82cfc000` |

注意：有 7 份不同微码、8 个 Runner Core；Core6 与 Core7 共用 slot 6 的镜像。预测表也按同一 `rdp_core_to_image_map[core]` 取，天然同序号配对。

`misc_image_sram_write_handler` @ `.text+0x47228` 证实映射：它用输入 core 在 `rdp_core_to_image_map`（`47248` 处 literal `47328`）中匹配 slot，再 `472d8 ldr x28,[x4,x19,lsl #3]`（x4= `rdp_runner_core_addr`）、`472ec add x28,x23,x28` 得到 `core_base+offset`，随后 `bdmf_strhex` 校验 CLI 文本。它是 BDMF CLI handler，不是裸 MMIO 写入器。

## 4. `drv_rnr_load_microcode`：写入粒度、地址递增、字节交换

符号 @ `.text+0x8bc68`，`size=0x70`。字面量重定位：

```
8bcd8: R_AARCH64_ABS64  .data+0x4b138   (_num_of_cores)
8bce0: R_AARCH64_ABS64  RNR_INST_BLOCK
8bce8: R_AARCH64_ABS64  fw_inst_binaries
```

反汇编核心：

```asm
8bc68: ldr x0, 8bcd8         ; _num_of_cores
8bc6c: ldr w9, [x0]
8bc74: b.le 8bcd4
8bc78: ldr x0, 8bce0         ; RNR_INST_BLOCK
8bc7c: mov x5, #0            ; image slot index (sxtw for fw_inst_binaries)
8bc80: ldr x7, 8bce8         ; fw_inst_binaries
8bc84: mov w8, #0            ; core index
8bc88: ldr x10, [x0, #8]     ; RNR_INST_ADDRS
8bc8c: add x6, x10, w8, uxtb #3   ; dest = RNR_INST_ADDRS[core]
8bc90: mov x2, #0            ; source byte offset
8bc94: mov w0, #0            ; 2 * dest index
8bc98: lsr w4, w0, #1        ; dest word index = w0/2
8bc9c: ldr x1, [x7, x5, lsl #3]   ; fw_inst_binaries[slot]
8bca0: ldr x3, [x6]          ; dest base
8bca4: add w0, w0, #2        ; +2 words
8bca8: cmp w0, #0x2000       ; 2*4096 words = 32768 bytes
8bcac: ldr x1, [x1, x2]      ; load 8 source bytes
8bcb0: add x2, x2, #8        ; source += 8
8bcb4: rev32 x1, x1          ; swap bytes within each 32-bit word
8bcb8: str x1, [x3, w4, uxtw #3]   ; dest[w4] = swapped u64
8bcbc: b.ne 8bc98
8bcc0: add w8, w8, #1        ; next core
```

精确规则（照抄）：

1. 对 `core = 0..num_cores-1`（实测 0..7）：
2. `slot = rdp_core_to_image_map[core]`（字节表，见 §3）。
3. `src = fw_inst_binaries[slot]`（32,768 B）。
4. `dst = RNR_INST_ADDRS[core]`（每核 0x10000 步长的指令 SRAM）。
5. 对 `i = 0..4095`：取 `src` 的 8 字节 `u64`；做 `rev32`（**每个 32-bit 字内部字节反转**，64-bit 两个半字互换位置不变）；写入 `dst + i*8`。
6. 共 4096×8 = 32,768 B；无 delay、无 poll、无读回校验。

注意源镜像文件里首 8 字节是小端序列（例如 `fw_binary_1` 文件头 `06 00 80 06 00 00 00 fc`）；`rev32` 后写入 SRAM 的 32-bit 字为 `06 80 00 06` / `fc 00 00 00`（按 little-endian store）。裸 MMIO 实现必须做同样的 `bswap32`，否则指令全错位。

## 5. `drv_rnr_load_prediction`：预测表 1KB → 2KB 展开

符号 @ `.text+0x8bd48`，`size=0x60`。字面量重定位：

```
8bda8: .data+0x4b138  (_num_of_cores)
8bdb0: RNR_PRED_BLOCK
8bdb8: fw_pred_binaries
```

反汇编核心：

```asm
8bd48: ldr x0, 8bda8
8bd4c: ldr w5, [x0]
8bd58: ldr x1, 8bdb0            ; RNR_PRED_BLOCK
8bd5c: mov w0, #0               ; image slot
8bd60: ldr x7, 8bdb8            ; fw_pred_binaries
8bd64: mov w4, #0               ; core
8bd68: ldr x6, [x1, #8]         ; RNR_PRED_ADDRS
8bd6c: ldr x1, [x6, w4, uxtw #3]     ; dst base
8bd70: ldr x2, [x7, w0, sxtw #3]     ; src = fw_pred_binaries[slot]
8bd74: add x3, x1, #0x800             ; dst end = base + 2048
8bd78: ldrh w0, [x2], #2              ; read u16
8bd7c: uxth w0, w0
8bd80: rev32 x0, x0                   ; u16 << 16
8bd84: str w0, [x1], #4               ; store u32 at dst += 4
8bd88: cmp x1, x3
8bd8c: b.ne 8bd78
8bd90: add w4, w4, #1
```

精确规则：对每核，把对应 `fw_predict_N` 的 **1024 个 u16** 每个转成 `u32 = h << 16`，写到 `RNR_PRED_ADDRS[core] + i*4`，共 **2048 B**。这是唯一一处预测表配对/展开逻辑；slot 与指令加载共用 `rdp_core_to_image_map[core]`。

`drv_rnr_mem_init` @ `0x8bbd8` 前置 memset（见 8bc00 处）：`__memset_io(RNR_CNTXT_ADDRS[c],0,0x4000)`、`__memset_io(RNR_MEM_ADDRS[c],0,0x800)`，每核清零。

## 6. `ag_drv_rnr_regs_cfg_cpu_wakeup_set`：寄存器与写法

符号 @ `.text+0x109338`，`size=0x64`。权威反汇编：

```asm
109338: uxtb w2, w0            ; core (w0 低 8 位)
10933c: uxtb w1, w1            ; thread mask
109340: cmp w2, #0x7
109344: ccmp w1, #0xf, #0x2, ls   ; core<=7 且 mask<=0xf 才合法
109348: b.hi 109368           ; 否则 bdmf_strerror(-8)+bdmf_trace, return -8
10934c: ldr x3, 1093b0        ; RNR_REGS_BLOCK
109350: mov w0, #0            ; return 0
109354: ldr x3, [x3, #8]      ; RNR_REGS_ADDRS
109358: ldr x2, [x3, w2, uxtw #3]   ; core register base = RNR_REGS_ADDRS[core]
10935c: str w1, [x2, #4]      ; <<< WAKEUP REG = base + 0x4, value = thread mask
109360: ret
```

getter `ag_drv_rnr_regs_cfg_cpu_wakeup_get` @ `0x1093b8`：`ldr w2,[x2,#4]; and w2,w2,#0xf` → 确认低 4 位有效。

结论：
- 唤醒寄存器物理地址 = `0x82d00000 + core*0x1000 + 0x4`（Core0=`0x82d00004`）。
- 写入值是 4-bit thread mask `0..0xf`；一次 32-bit `str`。
- 函数内**没有 delay、没有轮询、没有读回**。守卫仅 `core<=7 && mask<=0xf`。
- 符号 `RNR_REGS_CFG_CPU_WAKEUP_REG @ .rodata+0xe338` 与实际 `[base+4]` 一致（推测用于元数据索引，不影响裸地址）。

原厂真实调用样本（全部 `bl 109338`，无额外延时）：

| 调用点 | 值 (core, mask) | 上下文 |
|---|---|---|
| `rdpa_rdd_tx_queue_flush+0x14c` (`0x31a94`) | `(core where map[core]==0, 1)` | 先前 `dsb st` (`0x31a74`) |
| `flow_ctrl_timer_set` (`0x3c440/0x3c458`) | `(map[core]==2 的核, 6)` | 定时器 |
| `rdpa_dhd_helper_complete_wakeup` (`0x46568/0x46598/0x465b4`) | `(core, thread+3 或 thread)` | DHD 完成 |
| `misc_task_wakeup_handler` (`0x47214`) | `(对象字段 40, 字段 136)` | BDMF CLI |
| `rdd_ring_init` (`0x54b34`) | `(某个核, 0)` | 环初始化 |
| `rdd_cpu_rx_interrupt_coalescing_config` (`0x55268`) | `(某核, 2)` | `dsb st` 后 |
| `rdd_scheduling_flush_timer_set` (`0x69854/0x69888`) | `(核, 6)`, `(核, 3)` | 调度 flush |

配套初始化寄存器（同一 `RNR_REGS_ADDRS[core]` 基址，裸写）：
- `ag_drv_rnr_regs_cfg_gen_cfg_set` @ `0x1098e8`：`str w2,[x1,#0x30]`（`w2 = (param2<<1)|param1`）。`_data_path_init` 在微码加载后用 `w1=1,w2=0` 对 8 核循环调用。
- `ag_drv_rnr_regs_cfg_sch_cfg_set` @ `0x109df0`：`str w1,[x2,#0x4c]`。
- 这些偏移均来自 `RNR_REGS_BLOCK` 元数据；裸 MMIO 时可用作 bring-up 对齐，但加载/唤醒最小闭环只需 `+0x4`。

原厂 `_data_path_init` 的顺序（`0x7455c` 起）：

```asm
7455c: bl drv_rnr_cores_addr_init
74560: bl drv_rnr_mem_init
74564: bl drv_qm_update_queue_tables
74568: bl drv_rnr_load_microcode
7456c: bl drv_rnr_load_prediction
74570: loop core=0..7: ag_drv_rnr_regs_cfg_gen_cfg_set(core, 1, 0)
74590: bl drv_rnr_set_sch_cfg
```

随后才进入各功能模块按需 wakeup；**没有一条「加载完立刻全核唤醒」的固件路径**。

## 7. Phase2 裸 MMIO 加载器骨架（离线可写 / 可照抄）

约束：以下只是把静态发现编码成可复现的初始化流程；所有地址来自原厂表，不做任何「自动探测」。在隔离环境里运行前必须自行保证 RX-only / 光口断开 / 环回或光衰物理条件（见 §8）。

```c
/* runner_p2_load.c — BCM6856 Runner bare-MMIO skeleton (静态逆向复刻) */
#include <stdint.h>
#include <string.h>

#define RNR_REG_BASE(core)   (0x82d00000UL + (core) * 0x1000UL)
#define RNR_WAKEUP_REG(core) (RNR_REG_BASE(core) + 0x4UL)

static const uintptr_t rnr_inst_base[8] = {
    0x82c10000UL, 0x82c30000UL, 0x82c50000UL, 0x82c70000UL,
    0x82c90000UL, 0x82cb0000UL, 0x82cd0000UL, 0x82cf0000UL,
};
static const uintptr_t rnr_pred_base[8] = {
    0x82c1c000UL, 0x82c3c000UL, 0x82c5c000UL, 0x82c7c000UL,
    0x82c9c000UL, 0x82cbc000UL, 0x82cdc000UL, 0x82cfc000UL,
};
static const uintptr_t rnr_mem_base[8] = {   /* == rdp_runner_core_addr[] */
    0x82c00000UL, 0x82c20000UL, 0x82c40000UL, 0x82c60000UL,
    0x82c80000UL, 0x82ca0000UL, 0x82cc0000UL, 0x82ce0000UL,
};
static const uintptr_t rnr_cntxt_base[8] = {
    0x82c18000UL, 0x82c38000UL, 0x82c58000UL, 0x82c78000UL,
    0x82c98000UL, 0x82cb8000UL, 0x82cd8000UL, 0x82cf8000UL,
};
/* slot = rdp_core_to_image_map[core] */
static const unsigned core2slot[8] = { 0, 3, 2, 1, 4, 5, 6, 6 };

/* 外部提供：从固件文件按原始字节读入，长度已校验 */
extern int  p2_read_image(unsigned slot, uint8_t  *buf, size_t len);
extern int  p2_read_predict(unsigned slot, uint8_t *buf, size_t len);
/* MMIO 原语：必须 quirks 正确（见下），写 4/8 字节 */
extern void mmio_write32(uintptr_t addr, uint32_t val);
extern void mmio_write64(uintptr_t addr, uint64_t val);
extern uint32_t mmio_read32(uintptr_t addr);
extern void io_memset(uintptr_t addr, uint32_t val, size_t len);

/* 复刻 drv_rnr_load_microcode: rev32(每个 32-bit 字内字节反转) */
static void rnr_load_inst(int core, const uint8_t *src)
{
    uintptr_t dst = rnr_inst_base[core];
    for (unsigned i = 0; i < 32768 / 8; i++) {
        uint64_t w;
        memcpy(&w, src + i * 8, 8);          /* 小端 CPU 读入 */
        uint32_t lo = (uint32_t)w;
        uint32_t hi = (uint32_t)(w >> 32);
        lo = __builtin_bswap32(lo);          /* rev32 低半字 */
        hi = __builtin_bswap32(hi);          /* rev32 高半字 */
        mmio_write32(dst + i * 8 + 0, lo);
        mmio_write32(dst + i * 8 + 4, hi);
    }
    /* dsbsy/st 视平台内存属性决定；原厂 loader 内未显式调用 */
}

/* 复刻 drv_rnr_load_prediction: u16 -> u32 << 16, 1KB -> 2KB */
static void rnr_load_pred(int core, const uint8_t *src)
{
    uintptr_t dst = rnr_pred_base[core];
    for (unsigned i = 0; i < 1024; i++) {
        uint16_t h;
        memcpy(&h, src + i * 2, 2);          /* 小端 u16 */
        mmio_write32(dst + i * 4, (uint32_t)h << 16);
    }
}

int runner_p2_load_all(void)
{
    uint8_t inst[32768], pred[1024];

    /* 1) 原厂 _data_path_init 顺序：先核基址解析（静态表里已是解析结果），
     *    再清 context/data SRAM。 */
    for (int c = 0; c < 8; c++) {
        io_memset(rnr_cntxt_base[c], 0, 0x4000);  /* drv_rnr_mem_init */
        io_memset(rnr_mem_base[c],   0, 0x800);
    }

    /* 2) 逐核加载微码 + 预测；slot 映射来自 rdp_core_to_image_map */
    for (int c = 0; c < 8; c++) {
        unsigned s = core2slot[c];
        if (p2_read_image(s, inst, sizeof inst) ||
            p2_read_predict(s, pred, sizeof pred))
            return -1;
        rnr_load_inst(c, inst);
        rnr_load_pred(c, pred);
    }

    /* 3) 可选对齐原厂 cfg_gen_cfg_set(core,1,0): str 1 at REG+0x30 */
    for (int c = 0; c < 8; c++)
        mmio_write32(RNR_REG_BASE(c) + 0x30, 1);

    /* 4) 唤醒：默认不在此处自动执行；由上层在确认 RX-only 后显式调用 */
    return 0;
}

/* 裸唤醒：writel(thread_mask, RNR_REGS_ADDRS[core] + 4) */
void runner_p2_wakeup(int core, unsigned thread_mask)
{
    if ((unsigned)core > 7 || (thread_mask & ~0xfU))
        return;                      /* 与 109340/109344 的守卫一致 */
    mmio_write32(RNR_WAKEUP_REG(core), thread_mask);
}

/* 读回校验：与 ag_drv_rnr_regs_cfg_cpu_wakeup_get 一致 */
unsigned runner_p2_wakeup_read(int core)
{
    if ((unsigned)core > 7) return 0;
    return mmio_read32(RNR_WAKEUP_REG(core)) & 0xfU;
}
```

实现注意（来自反汇编语义，不是臆测）：
- `rev32 x1,x1` 是 AArch64 对 64-bit 值的两个 32-bit lane 分别做字节反转，等价于上面两个 `__builtin_bswap32`。若用 `mmio_write64` 一次写 8 字节，必须先把 `lo`/`hi` 重组回 `((uint64_t)hi<<32)|lo` 并保证 MMIO 属性允许 64-bit 访问；用两次 32-bit store 最稳。
- 预测表 `ldrh` + `rev32 x0` + `str w0` 的净效果就是 `(u16)h << 16`，与小端 `str` 组合后的字节序为 `00 00 hi lo`（高 16-bit 在前）；上面代码等价。
- 若镜像从文件直接 `mmap` 而非小端 `memcpy`，注意 `rev32` 必须照做，不能因为「图省事」跳过。
- `dsb st` 只在原厂若干 wakeup 调用点前出现（如 `rdpa_rdd_tx_queue_flush` 的 `0x31a74`），loader 内无显式 barrier；裸实现建议在 `runner_p2_load_all()` 结束、`runner_p2_wakeup()` 之前加一次 `dsb st`（推测：保守对齐，不与原厂冲突）。

## 8. 隔离环境安全守则（不发光的边界）

这些是物理/流程边界，不是逆向结论；目的是让 Phase2 实验始终停在 RX/离线域：

1. **物理层**：GPON 光模块先断开或接光衰减器 + 环回器；确认 TX 不接真实 OLT 上行。只在「假 OLT / 光衰环回」拓扑里上电。
2. **顺序**：永远先 `drv_rnr_mem_init` 清 SRAM → 加载微码 → 加载预测 → 配置 `gen_cfg` → 最后显式调用 `runner_p2_wakeup()`。不要在加载未完成时唤醒任何 thread。
3. **唤醒最小化**：初次 bring-up 只写 `thread_mask=1`（原厂 `rdpa_rdd_tx_queue_flush` 用值），不要一次写 `0xf`。Core 选择优先 `core=0`（slot 0 / `fw_binary_0`），再逐步扩展。
4. **校验**：写完每核后读回 32-bit 影子寄存器 `RNR_WAKEUP_REG(core)` 应等于写入 mask；`runner_p2_wakeup_read()` 已给。SRAM 内容可用 `misc_sram_read_handler` 同款偏移从 `rdp_runner_core_addr` 读回比对（BDMF 版本）或裸 `mmio_read32` 抽样首/末 8B 与期望 `bswap32` 结果比对。
5. **失败处理**：不要因「没反应」连续加大 mask 或重复唤醒；先核对 `rev32`、slot 映射、基址表是否用错（尤其别把 `0x82d00000` 当指令 SRAM）。
6. **可回滚**：保留加载前 `RNR_WAKEUP_REG` 值；退出时用 `runner_p2_wakeup(core, 0)` 停止 thread。

## 9. 证据索引（符号 / 指令 / 文件偏移）

| 结论 | 证据 |
|---|---|
| 8 核 / slot 映射 | `_num_of_cores @ .data+0x4b138 = 8`；`rdp_core_to_image_map @ .data+0x355b0 = {0,3,2,1,4,5,6,6}`；`47248 ldr x20,47328 (rdp_core_to_image_map)` |
| Core SRAM 基址 | `drv_rnr_cores_addr_init @ 0x8ba60` 的 `8ba88 ldr x1,[x3,x0]; 8ba8c str x1,[x4,x0]`；`RNR_MEM_ADDRS @ .data+0x44da0` |
| 指令 SRAM 基址 | `drv_rnr_load_microcode @ 0x8bc68` 的 `8bce0 RNR_INST_BLOCK` + `8bca0 ldr x3,[x6]`；`RNR_INST_ADDRS @ .data+0x44d58` |
| 预测 SRAM 基址 | `drv_rnr_load_prediction @ 0x8bd48` 的 `8bdb0 RNR_PRED_BLOCK` + `8bd6c ldr x1,[x6,w4,uxtw #3]`；`RNR_PRED_ADDRS @ .data+0x44df0` |
| 32KB / 8B / rev32 | `8bca8 cmp w0,#0x2000`; `8bcac ldr x1,[x1,x2]`; `8bcb0 add x2,x2,#8`; `8bcb4 rev32 x1,x1`; `8bcb8 str x1,[x3,w4,uxtw #3]` |
| 1KB→2KB / bswap16→32 | `8bd74 add x3,x1,#0x800`; `8bd78 ldrh w0,[x2],#2`; `8bd80 rev32 x0,x0`; `8bd84 str w0,[x1],#4` |
| 唤醒寄存器 +4 | `109358 ldr x2,[x3,w2,uxtw #3]`; `10935c str w1,[x2,#4]`; getter `1093ec and w2,w2,#0xf` |
| 寄存器块基址 | `RNR_REGS_ADDRS @ .data+0x45118` = 0x82d00000 + 0x1000*i；`1093b0 RNR_REGS_BLOCK` |
| 加载顺序 | `_data_path_init @ 0x7455c..0x74590` 连续 bl 序列 |

## 10. 推测项

- `RNR_REGS_CFG_CPU_WAKEUP_REG @ .rodata+0xe338` 与 `[base+4]` 的关系：推测是元数据/CLI 枚举用，裸 MMIO 以反汇编 `str w1,[x2,#4]` 为准。
- `gen_cfg @ +0x30` / `sch_cfg @ +0x4c` 是否在最小 Phase2 闭环中必需：原厂路径会写，但 `drv_rnr_load_*` 本身不依赖；标记为「建议照抄，非加载硬前提」。
- `0x82c00000` 段在 BCM6856 数据手册中的具体 cache/内存属性（device vs strongly-ordered）：静态二进制无法确认，裸实现用 `ioremap_wc` 还是 `ioremap` 需按平台 DT 决定。
