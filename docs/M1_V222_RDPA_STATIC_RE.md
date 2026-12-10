# M1 v2.2.2 — rdpa.ko 纯离线静态反汇编报告

**日期**：2026-12-11
**方法**：`aarch64-openwrt-linux-musl-objdump -d / -t / -r / -s` 只读反汇编，零编译、零动光猫。
**目标模块**：`/tmp/rdpa.ko`（5,271,304 B，原厂 5.04.xx）
**证据等级**：静态分析（低于真机实测；所有地址均标注「已实测」或「仅静态」）

---

## 一、决定性发现：DQM 才是 QM 侧真正的数据面入口

### 1.1 `DQM_ADDRS[0] = 0x82180034`（.data 0x439e8）

```
439e8  34001882 00000000        ->  0x82180034
```

这是 DQM（Dispatcher Queue Manager）寄存器块的**真实物理基址**。注意它不是我此前猜测的 `0x82140000`（已实测读回 `deadbeaf`），也不是 `0x82d98000`（已实测会破坏路由）。

### 1.2 `DQM_TOKEN_FIFO_ADDRS = 0x82180080 / 0x82180084`（.data 0x43ad0）

```
43ad0  80001882 00000000 84001882 00000000  ->  0x82180080, 0x82180084
```

### 1.3 DQM 三个数据面寄存器的精确偏移（.rodata）

| 符号 | rodata 地址 | 寄存器偏移 | 值 |
|---|---|---|---|
| `DQM_FPM_ADDR_REG` | 0x8fb8 | **+0x18** | `0x18` |
| `DQM_BUF_SIZE_REG` | 0x8f58 | **+0x24** | `0x24` |
| `DQM_BUF_BASE_REG` | 0x8f38 | **+0x28** | `0x28` |

反汇编 `ag_drv_dqm_*_set` 完全吻合：

```
ag_drv_dqm_fpm_addr_set  @0xaed28 : str w2, [x1, #24]   -> +0x18
ag_drv_dqm_buf_size_set  @0xaedc8 : str w1, [x2, #36]   -> +0x24
ag_drv_dqm_buf_base_set  @0xaee90 : str w2, [x1, #40]   -> +0x28
```

**所以三个寄存器的绝对地址是：**
- `0x82180034 + 0x18 = 0x8218004c` — DQM_FPM_ADDR
- `0x82180034 + 0x24 = 0x82180058` — DQM_BUF_SIZE
- `0x82180034 + 0x28 = 0x8218005c` — DQM_BUF_BASE

### 1.4 厂商在 `_data_path_init` 中的实际调用（`0x74860 / 0x74884 / 0x74894`）

```asm
74854: ldr  x0, 75210          ; 取一个指针
74858: bl   xrdp_virt2phys     ; 转成物理地址
7485c: add  w0, w0, #0x400     ; +0x400 偏移
74860: bl   ag_drv_dqm_fpm_addr_set   ; -> 0x8218004c

74870: add  x1, x28, x27
74874: add  x1, x2, x1
74878: lsr  x0, x1, #32
7487c: lsr  w1, w1, #8
74880: orr  w0, w1, w0, lsl #24      ; 拼成 (addr>>8) | (addr>>32)<<24
74884: bl   ag_drv_dqm_buf_base_set   ; -> 0x8218005c

74890: mov  w0, w23
74894: bl   ag_drv_dqm_buf_size_set   ; -> 0x82180058
```

**结论**：`buf_base` 不是简单地址，而是 `(phys >> 8) | ((phys >> 32) << 24)` 的压缩编码。`buf_size` 来自 `[x21+72]` 指向的结构首字节（`w23`）。

---

## 二、SBPM `BN_ALLOC_RPLY = 0` 根因

### 2.1 `bn_alloc_set` 的位域（`0x10d708`）

```asm
10d708: uxtb  w0, w0            ; 参数只有 1 字节
10d70c: cmp   w0, #0x3f         ; 上限 0x3f
10d710: b.hi  <error>
10d714: ldr   x2, [SBPM_BLOCK+8]
10d718: lsl   w1, w0, #14       ; sa << 14
10d728: str   w1, [x2, #4]      ; SBPM+0x04 = BN_ALLOC
```

**与驱动现有实现完全一致**（`SBPM_ALLOC_SA << 14` 写 `+0x04`）。**写入方式没有错。**

### 2.2 `init_free_list_set` 的位域（`0x10d5c0`）

```asm
10d5f8: lsl   w3, w3, #31       ; dir << 31
10d5fc: orr   w1, w3, w1, lsl #14   ; | (bn_last << 14)
10d600: orr   w2, w0, w2, lsl #30   ; | (grp << 30) | core
10d604: orr   w2, w1, w2
10d614: str   w2, [x1]          ; SBPM+0x00
```

参数 `(0, 0x7ff, 0, 0)` → `0x01FFC000`，**与驱动一致**。v2.2.0 实测写回 `0x81FFC000`（硬件自置 bit31），证明存储落地。

### 2.3 根因判定

`BN_ALLOC` 写入正确、`RPLY` 恒 0，说明 **SBPM 硬件侧没有可分配的 buffer**。SBPM 的 buffer 位于 PSRAM，而：

```
PSRAM_ADDRS[0]     = 0x82d9a800     (.data 0x44500)   <- 驱动从未映射
PSRAM_MEM_ADDRS[0] = 0x82600000     (.data 0x44638)   <- 驱动已映射为 PSRAM_PHYS
```

**两个 PSRAM 窗口是不同的东西**：
- `0x82600000` = PSRAM 存储体本体（buffer 数据存放处）
- `0x82d9a800` = PSRAM 控制寄存器（buffer 池配置）

驱动只映射了前者，**从未映射也从未配置后者**。这是 `BN_ALLOC_RPLY=0` 的最可能根因。

> **状态：推断，尚未实测。** 需在 v2.2.2 中映射 `0x82d9a800` 并读回其内容才能证实。

---

## 三、QM 真实基址

### 3.1 QM UBUS 六参数（.rodata 0x10a68，确认无误）

```
10a68: 00001482 00000c00    -> base=0x82140000 mask=0x0c000000   (VPB)
10a70: 00001082 00000c00    -> base=0x82100000 mask=0x0c000000   (APB)
10a78: 00001882 00000c00    -> base=0x82180000 mask=0x0c000000   (DQM)
```

这三个值是 **UBUS 窗口的 base/mask**，写入目标是 `UBUS_SLV_BLOCK`，不是 QM_BLOCK。

### 3.2 已证伪的两个写入目标

| 地址 | 结论 | 证据 |
|---|---|---|
| `0x82140000` | 不译码 | v2.2.0 六字全 `deadbeaf`（实测） |
| `0x82d98000` | **是 UBUS 路由根，写入即全盘失效** | v2.2.1 `swap_match` 8/8→0/8（实测） |

### 3.3 `QM_ADDRS[0] = 0x82100000`（.data 0x44648）

`QM_BLOCK` / `DQM_BLOCK` / `SBPM_BLOCK` 的 `.rodata` 结构前 16 字节全零，运行时由框架按 `.data 0x43190..0x43230` 那张 block 注册表填充。**静态无法拿到最终值**，但 `QM_ADDRS[0]=0x82100000` 与 UBUS APB base 一致，说明 QM 走 `0x8210xxxx`。

**v2.2.2 决策：QM 不再写任何 UBUS 寄存器。** 该块已由 CFE 配置且 v2.2.0 实测 `0x82d98000` 读回的路由值正确。继续写只会破坏。

---

## 四、Linux 自持 ring：符号不存在

`rdpa_cpu_ring_create_ring` / `rdd_cpu_rx_initialize` / `rdd_cpu_tx_initialize` **均不在 `rdpa.ko` 符号表中**（已用 `objdump -t | grep` 确认无匹配）。

- 它们可能在 `rdd` 独立模块里，或已完全内联
- `rdd_data_structures.h` 中的 `RDD_SRAM_PD_FIFO_PTR(core)` / `RDD_CPU_RX_LAST_READ_INDEX_PTR(core)` 指向 `rdp_runner_core_addr[core] + 0x800` / `+0xdfc`
- 驱动已使用 `RNR_CFE_RX_RING 0x800`

**结论：这一项在纯静态阶段无法拿齐。** 铁律第 2 条要求的 Linux 自持 `dma_alloc_coherent` ring 本轮无法完成。

---

## 五、v2.2.2 的实现决定

基于以上，v2.2.2 **只做两件事**，其余保持 v2.2.0 基线：

1. **回退 v2.2.1 的 UBUS 误写** → QM 函数改为纯只读报告
2. **新增 PSRAM 控制窗口 `0x82d9a800`**（映射 + 只读报告），用于验证 §2.3 的推断

**不做**：DQM 三个寄存器写入。原因：`buf_base` 需要 `(phys>>8)|((phys>>32)<<24)` 编码，而 `xrdp_virt2phys` 的语义未知；`buf_size` 来自一个未解析的结构首字节。**在拿不到这两个值之前写入，等于重演 v2.2.1 的错误。**

---

## 六、证据索引

| 项 | 命令 | 结果 |
|---|---|---|
| DQM 基址 | `objdump -s -j .data --start-address=0x439e8` | `34001882` → `0x82180034` |
| PSRAM 控制 | `objdump -s -j .data --start-address=0x44500` | `00a8d982` → `0x82d9a800` |
| PSRAM 存储 | `objdump -s -j .data --start-address=0x44638` | `00006082` → `0x82600000` |
| QM 基址 | `objdump -s -j .data --start-address=0x44648` | `00001082` → `0x82100000` |
| SBPM 基址 | `objdump -s -j .data --start-address=0x45210` | `0090d982` → `0x82d99000` |
| DQM reg 偏移 | `objdump -s -j .rodata --start-address=0x8fb8/0x8f58/0x8f38` | `0x18` / `0x24` / `0x28` |
| bn_alloc 位域 | `objdump -d --start-address=0x10d708` | `sa<<14` 写 `+0x04` |
| free_list 位域 | `objdump -d --start-address=0x10d5c0` | `(dir<<31)|(bn<<14)|(grp<<30)|core` |
| QM UBUS 参数 | `objdump -s -j .rodata --start-address=0x10a68` | 三个 base/mask 对 |
| 缺失符号 | `objdump -t | grep rdd_cpu_` | 无匹配 |
