# CPU RX Ring 回收协议 — 反汇编破译（M1 突破口）

> 取证：2026-12-09，Lead 在 CT210 上用 objdump 反汇编 rdpa.ko
> 样本 md5：`17d07cb5d3564c5fd0c78f58e4711690`
> 性质：**只读静态分析**，未碰硬件、未改代码

---

## 一、结论先行

**驱动缺的不是 feed ring refill，而是 CPU RX ring 自己的读索引推进协议。**

原厂 `rdp_cpu_ring_read_packet_refill` 每消费一条 CPU RX 描述符就做三件事，驱动一件都没做：

1. 推进 shadow read_idx（ring struct +96）
2. 累加计数（+100），达到 `entries/4` 时把 shadow read_idx 写进**硬件 read_idx**
3. 清零计数（+100 = 0）

这就是 `retok` 冻在 514 的直接原因：驱动消费了描述符，却从不告诉 Runner「我读到这里了」。
Runner 认为环一直是满的，于是停止投递。

---

## 二、指令级证据

### 2.1 环结构字段（从 `rdp_cpu_ring_read_packet_refill` 读出）

```
79bf4: ldrh w6, [x3, #96]    ; shadow_read_idx        <- +96
79bf8: ldrh w5, [x3, #98]    ; 已推给硬件的 read_idx   <- +98
79c00: b.eq 79ea8            ; 两者相等 => 环空，直接返回
79c18: ldr  x7, [x5, #24]    ; 描述符表基址            <- +24
79c30: ldr  w7, [x5, #8]     ; num_of_entries          <- +8
79c40: ldrh w2, [x5, #100]   ; accum_inc（推送计数）    <- +100
```

对照 `rdp_recycle_buf_to_feed` 的 ring 结构：

```
76c08: ldr  w2, [x19, #1928] ; num_of_entries
76c10: ldrh w6, [x19, #2016] ; shadow_read_idx  (= 98*32 + ... 另一条环的 view)
```

两处偏移不同是因为 rdpa 对不同环用不同结构体；**但语义一致**：都维护 shadow read_idx 与推送计数。

### 2.2 消费一条描述符的完整序列

```
79c34: add  w6, w6, #0x1        ; read_idx++
79c38: sub  w2, w7, #0x1        ; mask = entries - 1
79c3c: and  w6, w6, w2          ; read_idx &= mask
79c44: strh w6, [x5, #96]       ; ★ shadow_read_idx = next   <- 第 1 件事

79c48: add  w2, w2, #0x1        ; (复用 w2) accum_inc++
79c4c: uxth w2, w2
79c50: strh w2, [x5, #100]      ; ★ accum_inc = n            <- 第 2 件事（累加）

79c54: cmp  w2, w7, lsr #2      ; accum_inc >= entries/4 ?
79c58: b.cc 79d30               ; 否 -> 跳过推送
```

### 2.3 推送硬件 READ INDEX（核心！）

```
79cf8: ldr  w2, [x11, x3, lsl #2]   ; RDD_CPU_RING_DESCRIPTORS_TABLE_ADDR_ARR[core]
79cfc: cmp  w2, w12                 ; == 0xffffff (sentinel)?
79d00: mov  w2, w2
79d04: b.eq 79d14                   ; sentinel -> 跳过
79d08: ldr  x5, [x8, x3, lsl #3]    ; runner_core_addr[core]
79d0c: add  x5, x6, x5              ; + 环偏移（w6 = read_idx<<4 + 0xc）
79d10: strh w7, [x5, x2]            ; ★★★ 写硬件 READ INDEX（16 位 BE）

79d20: lsl  x2, x0, #4
79d24: sub  x0, x2, x0
79d28: add  x0, x4, x0, lsl #3
79d2c: strh wzr, [x0, #100]         ; ★ accum_inc = 0（推送后清零）
```

**关键偏移 `+0x0C`**：`w6 = (read_idx << 4) + 0xc`，即
CPU RX ring 的硬件 READ INDEX 寄存器位于 **`ring_base + 0x0C`**。
这与 `XRDP_514_Freeze_Disasm_Findings.md` §13.5 的记录完全一致：
> `0x7ad7c: strh w1,[x3,#12]` → **CPU RX ring 的 read_idx 在 `+0x0C`**

### 2.4 与 feed ring 的对比

| 环 | 写索引偏移 | 读索引偏移 | 推送阈值 |
|---|---|---|---|
| CPU RX ring | 无（Runner 写） | **`+0x0C`** | `entries/4`（1024 环 → 每 256 条） |
| Runner feed ring | `+0x06` | 无（rdpa 私有 shadow） | `WRITE_IDX_UPDATE_THR = 128` |

**驱动 v1.0.8~v1.0.10 做的是 feed ring 的 `+0x06`（写索引），
完全没碰 CPU RX ring 的 `+0x0C`（读索引）。**
方向和环都搞错了。

---

## 三、修复方案（路径 B，证据最完整）

在驱动的 RX 消费路径上，每处理完一条描述符：

```c
/* 1. shadow read_idx 推进 */
priv->rx_shadow_ridx = (priv->rx_shadow_ridx + 1) & (RX_RING_ENTRIES - 1);

/* 2. 累加 + 达阈值推硬件 */
if (++priv->rx_accum_inc >= (RX_RING_ENTRIES >> 2)) {
    dma_wmb();
    writew(cpu_to_be16((u16)priv->rx_shadow_ridx),
           priv->rx_ring + 0x0C);        /* ★ 硬件 READ INDEX */
    priv->rx_accum_inc = 0;
}
```

**必须注意**：
- `+0x0C` 写的是 **16 位大端**（`rev16` 后 `strh`）
- 推送前要 `dmb oshst`（`79d20` 之前 rdpa 有屏障语义）
- 阈值是 `entries/4 = 256`，不是 128
- **绝不要动 feed ring 的 `+0x06`**（那是另一条环，驱动根本不走那条路径）

---

## 四、需要 RE Agent 交叉确认的点

1. `priv->rx_ring + 0x0C` 是否真的是驱动当前映射的 CPU RX ring 基址（`RX_POOL_RING_OFF`）
2. 驱动现有 `priv->rx_idx` 是否可直接当作 shadow_read_idx 使用（它已按 `RX_RING_ENTRIES-1` 掩码）
3. 是否还需要同步写 `core0+0xdfc`（CFE 的 XRDP_DIRECT 路径会写，但 rdpa 路径不写）

---

## 五、为什么这条路径比 PD FIFO 更可靠

| 对比项 | 路径 A（PD FIFO） | 路径 B（CPU RX ring + 读索引） |
|---|---|---|
| 证据来源 | CFE `GetPdFromRamFifo`（GPL 源码，已实证跑 27.8MB） | rdpa.ko 反汇编（Linux 原生路径） |
| 驱动现有代码 | 需大改（换环） | **只需加一段读索引推进** |
| 环容量 | 64 × 16B | 1024 × 16B（更大，抗突发） |
| 与现有 patch 一致性 | 低 | **高**（驱动已在读这个环） |

驱动已经正确地**从 CPU RX ring 读包**（`rx_ring` + 1024 槽），
只差「读完之后告诉 Runner」这一步。路径 B 的改动量最小、风险最低。

---

## 六、停止规则声明

playbook §5.3：同一假设实机失败后禁止连续盲改超过 2 轮。
已连续 **3 轮**失败（v1.0.8 / v1.0.9 / v1.0.10）。

本文件是**停止盲改后的静态取证成果**。下一步必须先由 RE Agent 确认上述三点，
拿到交叉证据后才允许生成 v1.0.11。
