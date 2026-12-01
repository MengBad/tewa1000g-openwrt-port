# U-Boot 网卡 TX 不通 —— 根因分析

> 日期：2026-12-02
> 状态：接收通、发送阻塞

## 现象

```
non empty at bbh full(ingress=2, egress=0, diff=2)
ARP Retry count exceeded; starting again
ping failed; host 192.168.1.100 is not alive
```

## 内存实测（U-Boot 下 dm/md 命令）

```
0x82d80000  00000101 00005fbf 00000012 0f201401   ← 有效（Runner core 头）
0x82d80050  deadbeef deadbeef ...                 ← TX Ring Table 未初始化！
0x82d80080  ff3ff3ff ff3ff3ff ...                 ← 有配置（data_path 写入）
0x82d800dc  3f0ff0ff 3f0ff0ff ...                 ← 有配置（data_path 写入）
0x82d80800  00000000 deadbeef ...                 ← PD FIFO 未初始化！
```

## 根因

**Runner CPU 固件未加载。**

### 证据链

1. `data_path_6856.c` 的 1132 条配置里，只有 2 条涉及 0x82d8xxxx：
   ```
   { 0x82d80080, 0xfff00f3f }
   { 0x82d80100, 0xfff00f3f }
   ```
   **没有 TX Ring Table (0x82d80050) 和 PD FIFO (0x82d80800) 的初始化**

2. 这两个表由 **Runner CPU 固件**（`fw_binary_0[]` 等）在启动时自动初始化

3. U-Boot 移植中没有包含 Runner 固件加载器：
   ```
   grep -r "fw_inst_binaries" drivers/net/bcmbca/  → 无结果
   grep -r "runner_fw" drivers/net/bcmbca/         → 无结果
   ```

## 需要的固件

从 Asuswrt 仓库 `rdp/projects/PON_6856_PRV/firmware_bin/`：
```
runner_fw_0.c ~ runner_fw_7.c    各 107,809 B   （8 个 Runner core）
predict_runner_fw_*.c             各 5,362 B
fw_binary_auto.c                  2,099 B
fw_binary_auto.h                  1,484 B
rdd_runner_labels.h               42,931 B
```

固件格式：
```c
uint32_t fw_binary_0[] = {
    0x06000012, 0x06000027, 0x0A09F806, 0xAD59C000, ...
};
uint32_t *fw_inst_binaries[] = {
    fw_binary_0, fw_binary_3, fw_binary_2, fw_binary_1,
    fw_binary_4, fw_binary_5, fw_binary_6, fw_binary_7
};
```

## 缺失的加载器

需要找到/实现以下逻辑：
1. 把 `fw_binary_N[]` 拷贝到 Runner core 的执行地址（推测 `0x82d80000` 或 `0x82d00000`）
2. 启动 Runner CPU（写某个控制寄存器）
3. 等待固件初始化 TX Ring Table / PD FIFO

**加载器可能在：**
- CFE 的 `rdp_drv_rnr.c`
- Linux 的 `rdp.ko`
- 或需要自己写

## 当前成就

```
✅ 驱动编译链接成功（508KB）
✅ DTS 节点注册（Net: eth0: ethernet@0）
✅ MMU 映射修正（0x82000000 区域）
✅ 1132 条寄存器配置写入成功（rc=0）
✅ 接收通路工作（ingress 有计数）
❌ 发送通路需 Runner 固件
```

## 下一步

1. **找 Runner 固件加载器**
   - 搜索 `rdp_drv_rnr.c` 或 `rdp_cpu_init`
   - 或从 CFE 的 boot 日志看它怎么启动 Runner

2. **或者绕开 U-Boot 网卡**
   - 用 CFE 的 TFTP（5.4 KB/s，472KB 要 90 秒，可用）
   - 或用原厂 Linux 的千兆网卡（最快）

## 参考

- [逆向完整成果](../hardware/bcm6856_src/逆向完整成果.md)
- [U-Boot 网卡移植 README](README.md)

---

## 深入调研结果（2026-12-02 00:50）

### 找到的核心代码（175 KB）

从 `rdp/projects/XRDP_CFE2/drivers/rdp_subsystem/xrdp/`：
```
rdp_drv_rnr.c        8,513 B   ★ Runner 固件加载器
rdp_drv_bbh_tx.c    51,717 B   BBH TX 驱动
rdp_drv_bbh_rx.c    14,466 B   BBH RX 驱动
rdp_drv_dis_reor.c  19,554 B   分发/重排序
rdp_drv_dma.c        4,913 B   DMA
rdp_drv_psram.c      1,704 B   PSRAM
rdp_common.c        15,261 B   公共层
ru.h                18,947 B   寄存器工具
rdp_cpu_ring.h       9,287 B   CPU 环定义
rdp_mm.h             6,724 B   内存映射
```

### 关键函数（rdp_drv_rnr.c）

```c
void drv_rnr_cores_addr_init(void)
{
    for (i = 0; i < _num_of_cores; i++) {
        rdp_runner_core_addr[i] = RU_BLK(RNR_MEM).addr[i] 
                                + RU_REG_OFFSET(RNR_MEM, HIGH);
    }
}

void drv_rnr_mem_init(void)         // 清零 SRAM
void drv_rnr_load_microcode(void)   // 写 fw_binary_N[] 到 RNR_INST
    → MWRITE_I_32(RU_BLK(RNR_INST).addr[rnr_idx], inst, fw_inst_binaries[rnr_idx][inst])
```

### 卡点：`ru_chip.h` 和 autogen 未开源

sources.list 里引用了：
```
drivers/rdp_subsystem/BCM6856/autogen/ru_chip.h          ← RU_BLK(RNR_MEM).addr[] 定义
drivers/rdp_subsystem/BCM6856/autogen/bbh_tx/xrdp_drv_bbh_tx_ag.h
drivers/rdp_subsystem/BCM6856/autogen/XRDP_AG.h
```

**但这些文件在 GPL 仓库里不存在**（404），只有 sources.list 清单引用了它们。

博通只开源了通用驱动层（`xrdp/*.c`），**芯片相关的自动生成寄存器定义层（autogen/）没有开源**。

### 需要的地址（可从硬件反推）

```c
RU_BLK(RNR_MEM).addr[0]   ← Runner core 的 SRAM 基址
RU_REG_OFFSET(RNR_MEM, HIGH)  ← HIGH 半区偏移
RNR_INST MEM_ENTRY        ← 指令内存入口
```

**已有线索**（从内存实测）：
```
0x82d80000  有效数据（Runner core 头）
0x82d80050  deadbeef（TX Ring Table，未初始化）
```

### 三条出路

| 方案 | 说明 | 可行性 |
|---|---|---|
| **A. 反推地址** | 从 `0x82d80000` 和 data_path 配置反推 RNR_MEM/MEM_HIGH 偏移 | 🟡 需试错 |
| **B. 从原厂内核提取** | `rdp.ko` 里应该有这些常量，逆向 ARM64 | 🟡 1-2 天 |
| **C. 放弃 U-Boot 网卡** | 用 CFE 的 TFTP（5.4KB/s）或原厂 Linux 千兆网卡 | 🟢 立即可用 |

### 我的判断

**U-Boot 网卡这条路已经走到 GPL 源码的边界。**

- 通用驱动层全部拿到（驱动能编译、能 probe、能初始化硬件）
- 芯片寄存器定义层（autogen）是博通私有
- 要么反推地址（试错），要么逆向 `rdp.ko`

**投入产出比已明显下降**：CFE 的 TFTP 虽然只有 5.4 KB/s，但能刷 472KB（90秒），刷 20MB 要 63 分钟——一次能接受。而原厂 Linux 系统有千兆网卡，几分钟搞定。

**建议：把 U-Boot 网卡作为研究课题搁置，推进 OpenWrt rootfs。**

---

## 第二轮深入（2026-12-02 01:05）

### 找到完整初始化链

```
data_path_init.c (86KB) —— 主控
  └── f_configure_runner()
        ├── rdd_init()                       清零 Runner 内存
        ├── rdd_load_microcode(...)          加载微码
        ├── rdd_load_prediction(...)         加载预测表
        └── rdd_data_structures_init(...)    建立 TX Ring Table
              ├── rdd_cpu_tx_init()          ★ TX 队列初始化
              │     ├── g_cpu_tx_queue_write_ptr[...] = CPU_TX_FAST_QUEUE_ADDRESS
              │     ├── MWRITE_16(rx_dispatch_fifo_read_ptr, ...)
              │     └── _rdd_runner_flow_header_descriptor_init(...)
              └── rdd_ring_init(ring_id, ..., ring_address, ...)
```

### 已下载的完整 RDD 层（约 250 KB）

```
rdd_cpu_ring.c        48,842 B   ★ TX/RX 环初始化
rdd_cpu.h             43,918 B   数据结构
rdd_common.c          39,584 B
rdd_cpu.c             28,263 B
rdd_defs.h            25,466 B
rdd_data_structures.h 21,363 B
rdd_cpu_dqm.c         19,284 B
rdd_cpu_common.c      18,179 B
rdd_cpu_ring.c        48,842 B
```

### 卡点：需要完整的 RDD 框架

`rdd_init()` 依赖：

| 依赖项 | 状态 |
|---|---|
| `S_DPI_CFG` 配置结构 | ⚠️ 需构造 |
| `rdd_init_params` (含 DDR pool 地址) | ⚠️ 需计算 |
| BPM（Buffer Pool Manager） | ⚠️ 需初始化 |
| SBPM（Shared Buffer Pool） | ⚠️ 需初始化 |
| `firmware_binary_B/C/D` | ✅ 已找到源码 |
| `drv_rnr_load_microcode` | ✅ 已找到源码 |
| **autogen 寄存器定义**（RNR_MEM/RNR_INST 地址） | ❌ **未开源** |

### 核心卡点仍是 autogen

```c
RU_BLK(RNR_MEM).addr[i]        // ← 定义在 BCM6856/autogen/ru_chip.h
RU_BLK(RNR_INST).addr[i]       // ← 同上
NEW_RDD_CPU_RX_DESCRIPTOR_PTR() // ← 依赖 RUNNER_PRIVATE_x_OFFSET 定义
```

**这些常量都在 `drivers/rdp_subsystem/BCM6856/autogen/` 里，GPL 仓库只有 sources.list 引用，文件本身没发布。**

### 三条路重新评估

| 方案 | 关键动作 | 时间 | 成功率 | 判断 |
|---|---|---|---|---|
| **A. 从 rdp.ko 反推** | 已有 rsdp 符号表，可提取 `rnr_mem_addr` 等常量 | 1-2 天 | 60% | 可行 |
| **B. 二进制补丁** | 把华硕的 `bcmbca_xrdp_eth.o`（102KB ARM64）直接链接 | 半天 | 30% | 版本不匹配 |
| **C. 放弃 U-Boot 网卡** | 用 CFE TFTP 或原厂 Linux | 立即 | 100% | 务实 |

### 已确认的正确信息（有价值）

```
✅ rdp_runner_core_addr[0] = 0x82D90000   （从 rdp.ko 地址表确认）
✅ Runner core 区域: 0x82d00000 - 0x82e00000
✅ XRDP 基址: 0x82000000
✅ 1132 条寄存器配置正确写入
✅ MMU 映射正确（0x82xxxxxx 可访问）
✅ 驱动 probe/start 流程正确
❌ TX Ring Table (0x82d90050) 未被初始化
❌ 需要 rdd_init() 完整框架
```

---

## 第三轮：从原厂日志找到答案（2026-12-02 01:10）

### 原厂 dmesg 的关键信息

```
RNR_TBLS memory allocation (8-13) (MB) : 8
creating mapping for reserved memory phys 0x0d800000 virt 0xffffffc00d800000 size 0x00800000 for rnr_tbls
fpm base =0xffffffc00e000000 fpm poolsize 33554432, MTU: 1536, token: 512 
rnr_tables=0xffffffc00d800000 size=8388608

Done initializing Ring 6  Base=0xffffffc015ecc000 entries=512   RDD Base=15ecc000
Done initializing Ring 5  Base=0xffffffc015d58000 entries=256   RDD Base=15d58000
Done initializing Ring 17 Base=0xffffffc01ccc0000 entries=16384 RDD Base=1ccc0000
Done initializing Ring 18 Base=0xffffffc01cdc0000 entries=16384 RDD Base=1cdc0000
Done initializing Ring 16 Base=0xffffffc01cd00000 entries=2048  RDD Base=1cd00000
Done initializing Ring 4  Base=0xffffffc01a1b8000 entries=1024  RDD Base=1a1b8000
Done initializing Ring 3  Base=0xffffffc01a078000 entries=1024  RDD Base=1a078000
Done initializing Ring 7  Base=0xffffffc017e50000 entries=1024  RDD Base=17e50000
Done initializing Ring 8  Base=0xffffffc017e58000 entries=1024  RDD Base=17e58000
Done initializing Ring 10 Base=0xffffffc0170e0000 entries=1024  RDD Base=170e0000
Done initializing Ring 11 Base=0xffffffc0170e8000 entries=1024  RDD Base=170e8000
```

### 决定性洞察

**1. TX Ring Table 不在 0x82C00000，而在 DRAM！**
```
rnr_tables 物理地址: 0x0d800000
大小: 8 MB (0x00800000)
```
这是 CFE 的 `RNR_TBLS memory allocation (8-13) (MB) : 8` 分配的保留内存。

**2. Ring 是由 Linux 内核（rdd_ring_init）在 DRAM 里动态创建的**
```
Ring 3~18，每个 Ring 有独立 Base 地址和 descriptor
这些地址在 0x15xxxxxx - 0x1dxxxxxx 范围（DRAM 高区）
```

**3. 我们一直在读 0x82C40000 和 0x82D90050，但那里不是 TX Ring Table**
- `0x82C3xxxx` = RNR_INST（Runner 指令内存，固件在这里）
- `0x82C4xxxx` = 某种固定 pattern（62617c10...），可能是 TCAM 或别的
- `0x82D90050` = deadbeef（从未被写过）

### 修正后的架构理解

```
┌─────────────────────────────────────────────┐
│ DRAM (0x00000000 - 0x20000000)              │
│   ├── Linux/U-Boot 代码和数据               │
│   ├── 0x0d800000-0x0dFFFFFF  rnr_tables 8MB │  ← Ring 表在这里！
│   └── 0x0e000000-0x0FFFFFFF  fpm pool 32MB  │  ← 包缓冲池
├─────────────────────────────────────────────┤
│ XRDP (0x82000000 - 0x83000000)              │
│   ├── 0x82C30000  RNR_INST[0]  固件已加载   │
│   ├── 0x82C50000  RNR_INST[1]  固件已加载   │
│   ├── 0x82C40000  固定pattern（待确认）     │
│   ├── 0x82D80000  有效数据                  │
│   ├── 0x82D90000  有效数据（core addr候选） │
│   ├── 0x82D98000  配置窗口                  │
│   └── 0x82DA0000  UNIMAC                    │
└─────────────────────────────────────────────┘
```

### 为什么 TX 不通（真正原因）

**不是固件缺失，而是 Ring 表未创建。**

原厂 Linux 的启动流程：
```
1. CFE 分配 rnr_tables (0x0d800000, 8MB) 和 fpm pool (0x0e000000, 32MB)
2. Linux 启动，rdp.ko 加载
3. rdd_init() 建立 Ring 3~18（在 DRAM 里）
4. rdd_ring_init() 把 Ring 地址写入 Runner SRAM 的 BBH TX Ring Table
5. 网卡开始工作
```

**U-Boot 只做了 1（CFE 做的），没做 2-4。**

### 最小可行方案

要在 U-Boot 里让 TX 通，需要：
```c
// 1. 分配 rnr_tables 和 fpm（或复用 CFE 留的）
uint32_t rnr_tables_phys = 0x0d800000;
uint32_t fpm_pool_phys  = 0x0e000000;

// 2. 建立 Ring（简化版，只要 TX 需要的）
rdd_ring_init(ring_id, ..., ring_address, num_entries, ...);

// 3. 或者：直接用硬编码的 Ring 地址
```

**但这需要 `rdd_init_params` 的完整配置，仍有 autogen 依赖。**

### 最后的技术判断

**U-Boot 网卡 TX 的真正障碍不是固件（已加载），而是 Ring 表的动态创建。**

| 方案 | 需要什么 | 难度 |
|---|---|---|
| **完整 rdd_init()** | autogen 常量（RNR_MEM addr 等） | 🔴 需反推 |
| **硬编码 Ring 表** | 知道 Ring 结构格式 + Runner 期望的格式 | 🔴 需逆向 |
| **用原厂 Linux** | 无 | 🟢 现成 |

**结论：U-Boot 网卡 TX 需要移植整个 RDD 层（约 500KB 源码 + autogen），工作量超过 1 周，且成功率不确定。**
