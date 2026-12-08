# 交叉验证：CPU RX ring 硬件 READ INDEX 位于 +0x0C

> 验证：2026-12-09，Lead 在 CT210 反汇编 rdpa.ko
> 样本 md5：`17d07cb5d3564c5fd0c78f58e4711690`（286661 行反汇编）
> 目的：坐实 `docs/XRDP_CPURX_Refill_Protocol.md` 推导的 `ring_base + 0x0C`

---

## 一、两个独立函数给出同一结论

### 路径 1：`rdp_cpu_ring_read_packet_refill` @0x79bd0（消费时推进）

```
79c04: lsl  x3, x0, #4          ; core
79c08: ubfiz x2, x6, #4, #16    ; read_idx << 4
79c14: add  x5, x4, x3          ; ring struct
79c18: ldr  x7, [x5, #24]       ; 描述符表
79c1c: add  x2, x7, x2          ; + 索引偏移
79cc4: add  w6, w6, #0xc        ; ★ 环内偏移 = +0x0C
79cf8: ldr  w2, [x11, x3, lsl #2]  ; RDD_CPU_RING_DESCRIPTORS_TABLE_ADDR_ARR[core]
79d04: b.eq 79d14               ; sentinel 跳过
79d08: ldr  x5, [x8, x3, lsl #3]   ; runner_core_addr[core]
79d0c: add  x5, x6, x5             ; core_addr + ring_off
79d10: strh w7, [x5, x2]           ; ★ 写 READ INDEX（16 位 BE）
```

### 路径 2：`rdp_cpu_ring_read_idx_ddr_sync` @0x7ac68（强制同步时推进）

```
7ad50: ldr  w3, [x2, w1, sxtw #2]  ; RDD_CPU_RING_DESCRIPTORS_TABLE_ADDR_ARR[core]
7ad54: add  x3, x3, x4             ; + runner_core_addr[core] = 环基址
7ad58: ldrh w2, [x3, #12]          ; ★ 读当前 READ INDEX（+0x0C）
7ad5c: ldrh w1, [x3]               ; NUM_OF_ENTRIES（+0x00）
7ad60: rev16 x1, x1
7ad64: ubfiz w1, w1, #5, #11       ; entries << 5
7ad6c: sub  w1, w1, #1             ; mask = entries*32 - 1
7ad70: add  w2, w7, w2, uxth       ; new = accum + old
7ad74: and  w1, w1, w2             ; 掩码
7ad78: rev16 x1, x1                ; 转 16 位 BE
7ad7c: strh w1, [x3, #12]          ; ★ 写 READ INDEX（+0x0C）
```

**两条路径的基址构造完全一致**：

```
ring_base = runner_core_addr[core] + RDD_CPU_RING_DESCRIPTORS_TABLE_ADDR_ARR[core]
read_idx  = ring_base + 0x0C   (16 位大端)
```

### 路径 3（第三方佐证）：`rddp_cpu_ring_read_idx_ddr_sync` 的入口守卫

```
7ace0: ldrh w7, [x2, #100]   ; accum_inc
7ace4: cbz  w7, 7ad90        ; == 0 -> 直接返回，不做任何事
```

这印证了 `XRDP_514_Freeze_Disasm_Findings.md` 铁证 5：
> `read_idx_ddr_sync` 的前提是 `accum_inc != 0`。若从不累加，这个函数就是**空操作**。

**驱动的现状正是 `accum_inc` 恒为 0** —— 它从不清零计数器，也从不累加，
所以即便调用了 `ddr_sync` 也是空转。

---

## 二、与驱动现有代码的对应关系

| rdpa 概念 | rdpa 位置 | 驱动现有 | 唯一缺的 |
|---|---|---|---|
| shadow_read_idx | ring struct +96 | `priv->rx_idx`（已按 1023 掩码） | 无，可直接复用 |
| accum_inc | ring struct +100 | **无** | 需新增 |
| 推送阈值 | `entries/4` | **无** | 需新增 |
| 硬件 READ INDEX | ring_base + 0x0C | **无** | 需新增 |

驱动的 `priv->rx_idx` 语义与 rdpa 的 `shadow_read_idx` 完全等价：
两者都是「下一条待消费槽位」，都按 `entries-1` 掩码。

---

## 三、关键差异：ring_base 的取得方式

rdpa 用 `runner_core_addr[core] + table[core]` 现算。
驱动用的是 **CFE 遗留的固定物理地址** `RX_RING_PHYS = 0x0127e4c0`（patch:433）。

这两个地址是否等价？**这是唯一尚未坐实的点**，需要一次实机只读验证：

```
在驱动里读出 runner_core_addr[0] + RDD_CPU_RING_DESCRIPTORS_TABLE_ADDR_ARR[0]，
与 0x0127e4c0 比对。
```

但注意：驱动**已经能从 0x0127e4c0 正确读到 RX 描述符**（v1.0.0~v1.0.10 都能收到 514 个包），
说明这个基址**至少对描述符表是正确的**。
而 `+0x0C` 是同一块基址上的 MMIO 头部字段，因此极可能同样正确。

---

## 四、结论

**`ring_base + 0x0C` 作为 CPU RX ring 硬件 READ INDEX 的判据成立**，
有三条独立指令级证据（refill / ddr_sync / accum_inc 守卫）互相印证。

`docs/XRDP_CPURX_Refill_Protocol.md` 的方案可以进入实现，唯一残留风险是
`0x0127e4c0` 与 `runner_core_addr[0]+table[0]` 是否同一地址 ——
**建议 v1.0.11 先做只读比对（不写），确认后再启用写入。**
