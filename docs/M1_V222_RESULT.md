# M1 v2.2.2 结果与最终阻塞清单

**日期**：2026-12-11
**轮次**：按用户选项 1 授权，仅 1 轮编译+上机，已用尽。
**13 MB 门禁**：未通过（前置条件不满足，未进入 `scp`）。
**设备状态**：已恢复原厂 OpenWrt 21.02.7（Linux `4.1.51`，`TEWA-OpenWrt`）。**零 flash 写入，零 mtd0/mtd1/mtd2 触碰，零槽位切换。**

---

## 一、本轮做了什么

### 1.1 回退 v2.2.1 的误写（已完成）

`xr2_init_qm()` 改为纯只读，不再向 `0x82d98000` 写任何 QM 参数。基线恢复：

```
INST@82c10000 after load: 16008006 000000fc 000000fc 24008006 -> OURS (bswapped)
SRAM probe INST@82c10000 ... -> WRITABLE
```

v2.2.1 的 `swap_match=0/8` 回归已消除。

### 1.2 纯离线静态反汇编（已完成，见 `M1_V222_RDPA_STATIC_RE.md`）

从 `rdpa.ko` 扒出以下地址（全部有 `objdump` 证据）：

| 符号 | 地址 | 来源 |
|---|---|---|
| `DQM_ADDRS[0]` | `0x82180034` | `.data 0x439e8` |
| `DQM_TOKEN_FIFO_ADDRS` | `0x82180080/0x82180084` | `.data 0x43ad0` |
| `PSRAM_ADDRS[0]` | `0x82d9a800` | `.data 0x44500` |
| `PSRAM_MEM_ADDRS[0]` | `0x82600000` | `.data 0x44638` |
| `QM_ADDRS[0]` | `0x82100000` | `.data 0x44648` |
| `SBPM_ADDRS[0]` | `0x82d99000` | `.data 0x45210` |

DQM 三寄存器偏移（`.rodata` + 反汇编双重确认）：

| 寄存器 | 偏移 | 绝对地址 |
|---|---|---|
| `DQM_FPM_ADDR` | `+0x18` | `0x8218004c` |
| `DQM_BUF_SIZE` | `+0x24` | `0x82180058` |
| `DQM_BUF_BASE` | `+0x28` | `0x8218005c` |

SBPM 位域（反汇编确认，**与驱动现有实现完全一致**）：

```
bn_alloc_set      @0x10d708 : sa <= 0x3f, [base+0x04] = sa << 14
init_free_list_set @0x10d5c0 : [base+0x00] = (dir<<31)|(bn<<14)|(grp<<30)|core
```

---

## 二、本轮上机拿到的决定性证据

串口 dmesg 原文：

```
XR2: FPM GLOBAL_CFG=00010000 (init_mem=0 pool1_en=1, left as CFE set)
XR2: UBUS slv @82d98000 (read-only) VPB=82d00000/ffe00000 APB=82e00000/ffe00000 DQM=00000000/ffffffff
XR2: PSRAM ctl @82d9a800:
 +00=00007fff +04=deadbeef +08=deadbeef +0c=0f200f01 +10=deadbeef +14=deadbeef +18=deadbeef +1c=deadbeef
XR2: SBPM free list @82d99000 81ffc000 -> 81ffc000 get=81ffc000 (2047 bufs)
XR2: SBPM alloc=000fc000 rply=00000000 gnrply=00004000 cnrply=00000000
XR2: datapath rebuilt from 1132 tuples: 1121 replayed, 3 skipped (GPON fuse), 1 skipped (no window)
```

### 2.1 【核心根因】UBUS DQM 窗口处于完全禁用状态

```
DQM=00000000/ffffffff
```

`base=0`、`mask=0xffffffff` 意味着 **DQM 窗口没有任何地址被放行**。而 SBPM 分配、Runner 的 dispatcher、`0x8218xxxx` 的 DQM 寄存器全在这条路由之下。

对比厂商期望值（`.rodata 0x10a68`）：`DQM base=0x82180000, mask=0x0c000000`。

v2.1.8 的 UBUS bring-up 只写了 `+0x04..+0x10`（VPB 与 APB），**从未写 `+0x14/+0x18`（DQM base/mask）**。这就是 `BN_ALLOC_RPLY` 恒 0 的机制性解释：分配请求发出后，回复经由 DQM 路由返回，而该路由未使能。

> **这条与 v2.2.1 的失败不矛盾**：v2.2.1 的错误是把 **QM 的 base/mask**（`0x82140000` 等）写进 VPB/APB 位置，覆盖了本来正确的路由。正确的做法是**保留 VPB/APB 现值不变，只补写 `+0x14/+0x18` 两个 DQM 字**。

### 2.2 PSRAM 控制块地址不成立

```
+00=00007fff +04=deadbeef +08=deadbeef +0c=0f200f01 +10..1c=deadbeef
```

`0x82d9a800` 大部分未映射（`deadbeef`）。`PSRAM_ADDRS[0]` 是某个运行时结构的起始地址，不是一块连续可读的寄存器组。**这条方向需要放弃或重新定位。**

---

## 三、最终阻塞清单（精确到寄存器）

### 阻塞点 1（唯一且明确）：`UBUS_SLV + 0x14 / + 0x18` 未配置

| 项 | 值 |
|---|---|
| 地址 | `0x82d98014`（DQM base）、`0x82d98018`（DQM mask） |
| 当前实测 | `0x00000000` / `0xffffffff`（禁用） |
| 厂商期望 | `0x82180000` / `0x0c000000` |
| 依据 | `rdpa.ko` `.rodata 0x10a68` 第三对；`ag_drv_qm_ubus_slave_set @0xe2ef8` 的 `str w4,[x2,#20]` 与 `str w3,[x1,#24]` |
| 预期效果 | 解除 DQM 路由屏蔽 → SBPM 分配回复可达 → `BN_ALLOC_RPLY != 0` → `GTPKT` 可递增 |

**这是唯一一处有静态与实测双重证据支撑、且尚未尝试的写入。**

### 阻塞点 2：DQM 数据面三寄存器未写（依赖阻塞点 1 先解决）

`0x8218004c` / `0x82180058` / `0x8218005c`。其中 `buf_base` 需要 `(phys>>8)|((phys>>32)<<24)` 编码，`buf_size` 来自未解析结构首字节，`xrdp_virt2phys` 语义未知。**在阻塞点 1 解决前不应尝试。**

### 阻塞点 3：Linux 自持 `dma_alloc_coherent` ring

`rdpa_cpu_ring_create_ring` / `rdd_cpu_rx_initialize` / `rdd_cpu_tx_initialize` **均不在 `rdpa.ko` 符号表中**（`objdump -t | grep` 无匹配）。可能在独立 `rdd` 模块或已内联。**纯静态阶段无法拿齐。**

---

## 四、13 MB 门禁与红线

- `ping 192.168.1.2` → 100% 丢包（未达 0% 门槛）
- `GTPKT` 冻结，未递增
- **未进入 `scp`，未执行 `ubiformat`，未切换 CFE 槽位**
- `0x82db0000..0x82dbffff` 全程硬熔断，tuple 回放主动丢弃 3 条
- 未提交任何二进制；CT 210 全程 `make -j4`；补丁纯 LF，hunk 自检通过

---

## 五、给下一步的一句话

如果还有下一轮，**只改一处**：在现有 UBUS bring-up 之后追加

```c
writel(0x82180000UL, priv->ubus_slv + 0x14);   /* DQM base */
writel(0x0c000000UL, priv->ubus_slv + 0x18);   /* DQM mask */
```

保留 `+0x04..+0x10` 现值不动。单变量验证 `BN_ALLOC_RPLY` 是否开始非零、`GTPKT` 是否递增。这是本报告能给出的最后一个有证据支撑的动作。
