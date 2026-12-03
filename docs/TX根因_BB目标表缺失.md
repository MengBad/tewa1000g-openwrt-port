# TX 失败根因定位：缺 BB Destination Table 写入（2026-12-03）

> 结论：**TX 从来没写过 BB destination table，导致 Runner 认为端口无效并丢弃包。**
> 这正是 CFE 字符串 `Dropped packets from Invalid port %d` 的触发点。

---

## 一、追到根因的路径

### 1.1 从 CFE 字符串定位

mtd0 里 `0xe1c00-0xe2400` 段是 CFE 的 XRDP/以太网初始化代码，字符串序列完整还原了逻辑：

```
0x0e1c66  MAC and PHY Init Start
0x0e1c7e  pmc xrdp init failed
0x0e1cb6  XRDP init failed
0x0e1d46  cpu ring init Failed
0x0e1d9e  Failed to read packet from ring (rc) %d
0x0e1e86  No active ports                              <- 启动时状态
0x0e1e9e  %s: Failed to send packet len %d: error = %d
0x0e1ece  Port %d:
0x0e1ede  Setting as Active                            <- link up 后设置
0x0e1ef6  No active port is set                        <- 发送时检查
0x0e1f0e  Port %d set as Active
0x0e1f26  Packet request is too large %d [MAX 1536]
0x0e1f56  Going to send packet %d size %d bytes to port %d
0x0e1f8e  Failed to send dummy buffer
0x0e21ee  Dropped packets from Invalid port %d         <- 实际丢弃点！
0x0e2216  The requested port is not up
```

**关键**：`No active ports` 只是启动时的提示；真正导致发不出包的是
`Dropped packets from Invalid port %d`（`net_stats` 那条），
说明**传给发送函数的 port 参数无效**。

### 1.2 找到原厂 TX 实现

`reverse_src/xrdp/bcmbca_xrdp_api.c` 的 `rdd_cpu_tx_fpm()`（第 260-306 行）
是完整的 CPU→BBH TX 路径。

---

## 二、原厂 TX 完整序列（决定性）

```c
static int rdd_cpu_tx_fpm(uint32_t length, void *buffer, uint8_t tx_port)
{
    /* 1. 轮询 BBH 是否有空间 */
    rc = __rdd_cpu_tx_poll(tx_port);
    if (rc) return rc;

    tx_pd   = bbh_pd_table;    /* RDD_BBH_TX_RING_TABLE_PTR(0) */
    bb_dest = bb_dest_table;   /* RDD_BBH_TX_BB_DESTINATION_TABLE_PTR(0) */

    /* 2. 把数据拷到固定 TX buffer 并 flush cache */
    memcpy(tx_buffer_ptr, buffer, length);
    FLUSH_RANGE(tx_buffer_ptr, length);

    /* 3. 写描述符标志位 */
    RDD_BBH_TX_DESCRIPTOR_LAST_WRITE(1, tx_pd);          /* p+4,  bit7 */
    RDD_BBH_TX_DESCRIPTOR_ABS_WRITE(1, tx_pd);           /* p+5,  bit3 */
    RDD_BBH_TX_DESCRIPTOR_TARGET_MEM_0_WRITE(1, tx_pd);  /* p+12, bit6 */
    RDD_BBH_TX_DESCRIPTOR_TARGET_MEM_1_WRITE(1, tx_pd);  /* p+8,  bit6 */

    /* 4. ★ BB destination —— 关键且我们从未做 ★ */
    bb_id = __rdd_cpu_tx_get_bb_id(tx_port);
    RDD_BB_DESTINATION_ENTRY_BB_DESTINATION_WRITE(bb_id, bb_dest);

    /* 5. 最后写长度（触发硬件） */
    if (length < ETH_ZLEN) length = ETH_ZLEN;
    RDD_BBH_TX_DESCRIPTOR_PACKET_LENGTH_WRITE(length, tx_pd);

    WMB();

    /* 6. 更新本地 ingress 计数并唤醒 Runner */
    bbh_ingress_counter[tx_port] += 1;
    rnr_regs_cfg_cpu_wakeup_set(0, IMAGE_0_CFE_CORE_CPU_TX_THREAD_NUMBER);
    return 0;
}
```

---

## 三、关键地址（DSL 配置，`CONFIG_BCMBCA_XRDP_DSL`）

`reverse_src/xrdp/rdd_data_structures.h`（第 89-110 行）给出 BCM6856/DSL 的偏移：

```c
RDD_BBH_TX_RING_TABLE_PTR(core)            = rdp_runner_core_addr[core] + 0xd60
RDD_BBH_TX_BB_DESTINATION_TABLE_PTR(core)  = rdp_runner_core_addr[core] + 0xd7c
RDD_DS_TM_BBH_TX_EGRESS_COUNTER_TABLE_PTR  = rdp_runner_core_addr[core] + 0xe80
RDD_US_TM_BBH_TX_EGRESS_COUNTER_TABLE_PTR  = rdp_runner_core_addr[core] + 0x100
RDD_SRAM_PD_FIFO_PTR(core)                 = rdp_runner_core_addr[core] + 0x0
RDD_CPU_RX_LAST_READ_INDEX_PTR(core)       = rdp_runner_core_addr[core] + 0xdfc
```

`rdp_runner_core_addr[0]` = `RNR_MEM_ADDRS[0]` = **`0x82c00000`**，所以：

```
TX PD ring table      = 0x82c00d60
BB destination table  = 0x82c00d7c     ★ 我们从未写过
DS egress counter     = 0x82c00e80
US egress counter     = 0x82c00100
SRAM PD FIFO          = 0x82c00000
CPU RX last read idx  = 0x82c00dfc
```

> 注意：`RDD_SRAM_PD_FIFO_PTR` 在 DSL 配置下是 `+0x0`，不是之前记录的 `+0x800`。

---

## 四、BB ID 映射（BCM6856）

`rdd_data_structures.h` 第 112-162 行：BCM6856 只定义 `BB_ID_TX_LAN = 32`，
**没有** `BB_ID_TX_BBH_x`（那是 6858 才有的）。

第 198-216 行：

```c
static inline uint32_t __rdd_cpu_tx_get_bb_id(uint8_t tx_port)
{
#if defined(CONFIG_BCM6858)
    ...  // 6858 用查表
#elif defined(CONFIG_BCM4912) || defined(CONFIG_BCM6813)
    ...
#else
    /* BCM6856 / 6846 / 6855 走这里 */
    return (BB_ID_TX_LAN + (tx_port << 6));   /* = 32 + (port << 6) */
#endif
}
```

所以：
```
tx_port 0 -> bb_id = 32
tx_port 1 -> bb_id = 96
tx_port 2 -> bb_id = 160
```

---

## 五、对照我们之前的实现，缺什么

| 步骤 | 原厂 | 我们之前 | 影响 |
|---|---|---|---|
| 轮询 BBH 空间 | `__rdd_cpu_tx_poll` | 有（但读的计数器位置可能错） | 会误判 full |
| memcpy + FLUSH_RANGE | 有 | 有 | — |
| LAST/ABS/TARGET_MEM | 有 | 部分有 | — |
| **BB destination 写入** | **`*(u32*)0x82c00d7c = 32`** | **无** | **★ 包被丢弃** |
| 最后写 PACKET_LENGTH | 有 | 有 | — |
| 唤醒 Runner | `wakeup(0, 1)` | 有 | — |

**最关键的缺失：`bb_dest` 从未被写成 `32`**，所以 Runner 的 BB destination table
里没有有效目标，包直接被丢。

---

## 六、下一步验证方案

### 6.1 只读检查（低风险）

在 U-Boot 下读这几处，确认当前值：

```
md.l 0x82c00d60 4    TX PD ring table（PACKET_LENGTH 应为 0 才可发）
md.l 0x82c00d7c 4    BB destination（应为 32）
md.l 0x82c00e80 4    DS egress counter
md.l 0x82c00100 4    US egress counter
```

如果 `0x82c00d7c` 不是 32，就印证了根因。

### 6.2 最小写入测试

```
# 写 BB destination
mw.l 0x82c00d7c 20          # 32 = 0x20

# 写描述符标志（p = 0x82c00d60）
# LAST(1) @ p+4 bit7, ABS(1) @ p+5 bit3, TM0(1) @ p+12 bit6, TM1(1) @ p+8 bit6
# 最后写 PACKET_LENGTH(len) @ p+6 bits[13:0]

# 唤醒
mw.l 0x82d00004 1
```

观察 `0x82c00e80` 是否递增（egress 生效）。

### 6.3 注意事项

- 描述符是大端位域（`FIELD_MWRITE_*` 用 `MWRITE`）
- **必须最后写 PACKET_LENGTH**，它是触发位
- 写之前 `0x82c00d60` 的 PACKET_LENGTH 必须为 0（否则 BBH full）

---

## 七、同时修正的其他记录

之前文档里记的几处偏移需要更新：

| 项 | 旧记录 | 正确值（DSL 配置） |
|---|---|---|
| SRAM PD FIFO | `core+0x800` | `core+0x0` |
| TX PD ring | `0x82c40780`（CFE 报的） | `core+0xd60` = `0x82c00d60` |
| egress counter | `core0+0x2a78` | `core+0xe80`（DS） |

CFE 日志里 `PD ring at 0x82c40780` 是 **CPU TX 描述符块的物理地址**
（数据存放处），而 `0x82c00d60` 是 **ring 表头**（描述符指针）。两者不同层。
