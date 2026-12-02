# BCM6856 XRDP U-Boot TX 根因分析

## 一、实测数据（CFE 全新初始化后 vs U-Boot 链式启动后）

| 地址 | 含义 | CFE 原始 | U-Boot 重放后 |
|---|---|---|---|
| `0x82c10000` | RNR_INST[0] core0 微码 | `000000fc` (NOP) | `000000fc` (NOP) |
| `0x82c30000` | RNR_INST[1] core1 微码 | `000000fc` (NOP) | **`06008006` 真微码** |
| `0x82c00800` | CPU RX PD FIFO | `01000010 00000100 ...` 有数据 | `00000000` 空 |
| `0x82c00050` | BBH TX descriptor (SRAM) | `00000000` 空闲 | `00000000` |
| `0x82d00000` | RNR 通用配置 | `0102bb01` | `0102bb01` |
| `0x82d00004` | CPU wakeup | `00000000` | `00000001`（已唤醒）|
| `0x82d99000` | SBPM | `81ffc000 000fc000 ...` | 同 |

## 二、两个关键事实

### 1. `xrdp_data_path_init()` 是破坏性的

tuple 表里这三条：

```c
{ 0x2000000 , 0x4000 },      /* MEMSET  len=0x4000 */
{ 0x82c00000 , 0x0 },        /*   -> addr 0x82c00000, val 0 */
{ 0x3000000 , 0x2000 },      /* MEMSET_32 len=0x2000 words */
{ 0x82c10000 , 0xfc000000 }, /*   -> addr 0x82c10000, val NOP */
```

解码后是：
- `MEMSET(0x82c00000, 0, 0x4000)` — 清空 RNR_MEM[0] 16KB
- `MEMSET_32(0x82c10000, 0xFC000000, 0x2000)` — 把 RNR_INST[0] 8192 字全刷成 NOP

CFE 已经跑完 10021 条并建好工作状态，U-Boot 再用自己那 1132 条残缺表重放，
等于把 CFE 建好的 Runner 状态抹掉。这是 TX 失效的直接原因之一。

### 2. RNR_INST[0] 写不进去，RNR_INST[1] 可以

实测：向 `0x82c10000` 写 8192 字微码，读回仍是 `000000fc`；
向 `0x82c30000` 写则生效（core1 出现 `06008006` 等真指令）。

说明 core0 的指令存储器被 CFE 置为不可写/处于复位保持，
而 core1/core2 的指令存储器可写。

## 三、`egress=0` 的机理

`__rdd_cpu_tx_poll()` 读 `RDD_DS_TM_BBH_TX_EGRESS_COUNTER_TABLE_PTR(0)`
= `rdp_runner_core_addr[0] + 0x180` = `0x82c00180`，始终为 0。

这个计数器由 **Runner core0 的微码**在消费 TX 描述符后递增。
core0 微码是 NOP，没有代码在执行，所以计数器永远不动 →
`bbh_ingress_counter - egress >= 8` 永远成立 → 每次 send 都报
`non empty at bbh full(ingress=N, egress=0, diff=N)`。

## 四、已验证的地址（来自 rdpa.ko 符号表 .data）

```
RNR_MEM_ADDRS[8]  = 82c00000 82c20000 82c40000 82c60000
                    82c80000 82ca0000 82cc0000 82ce0000
RNR_INST_ADDRS[8] = 82c10000 82c30000 82c50000 82c70000
                    82c90000 82cb0000 82cd0000 82cf0000
rdp_runner_core_addr[8]  位于 rdpa.ko .bss (0xb2ac0)，由 drv_rnr_cores_addr_init() 填充
RNR_REGS_ADDR_CORE0 = 0x82d00000  (BCM6856)
SBPM_ADDRS = 0x82d99000, SBPM_MAX_BUFFER_NUMBER = 0x7FF
```

## 五、`access_log_restore` 的地址解码

```c
addr = addr_op_size.addr + 0x82000000;
```
其中 `addr` 是 24 位字段。所以：
- `0x40d00000` → `0x82d00000`（RNR_REGS）
- `0x40d98004` → `0x82d98004`
- `0x82c00000` → 超过 24 位，被截断为 `0x00c00000` → `0x82c00000`

因此 `{0x82c00000, 0x0}` 确实是写 RNR_MEM[0]。

## 六、结论

U-Boot 侧无法独立让 TX 工作，因为：
1. core0 的 Runner 微码无法加载（硬件状态由 CFE 控制）
2. `xrdp_data_path_init()` 会破坏 CFE 已建好的状态

**可行路线**：
- 方案 A：U-Boot 完全不碰 XRDP，改用 CFE 保留的路径（需验证 CFE 退出后 UNIMAC 是否仍可用）
- 方案 B：在 U-Boot 里先复位 XRDP 核（Toggle reset），再完整走一遍 CFE 的 10021 条初始化
- 方案 C：U-Boot 不做网络，网络功能交给 Linux（已可用）
