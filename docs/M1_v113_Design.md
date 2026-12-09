# v1.0.13 设计：用 Runner 的真实 ri 判断归还，而不是自增

> 依据：v1.0.12 实测 `cpuring-obj ri=51 wi=51`（`docs/M1_v112_Breakthrough.md`）
> 前提：`cfe_pool` 映射已覆盖 ring object（`0x0116c0b8` 落在 `0x01000000..0x02000000` 内，v1.0.12 已成功读出）

---

## 一、核心思路

**不要再自己维护 `rx_idx` 当作「我读到哪」。改用 Runner 公布的 `ri`。**

当前驱动：

```
priv->rx_idx  自增，与 Runner 无关
归还时无条件重写描述符 + feed refill
Runner 是否接受这个归还 -> 无反馈
```

v1.0.13：

```
读 ring_obj +112 (ri)  <- Runner 真实消费进度
读 ring_obj +116 (wi)  <- Runner 真实生产进度
only 在 (wi - ri) 表明环里有空位时，才归还
归还后回读 ri，确认 Runner 真的接受了
```

---

## 二、为什么这能解决 514 冻结

514 冻结的本质：驱动归还了缓冲，但 Runner 没接受，环里可用槽逐渐耗尽。

用 `ri/wi` 就能**第一次看到 Runner 的真实态度**：

- 归还前 `(wi - ri)` = 环里未消费数量
- 归还后回读 `ri`，若 `ri` 前进了 → Runner 接受了
- 若 `ri` 不动 → Runner 拒绝了，此时停止继续归还，避免破坏环

这比任何「猜偏移」的方案都更可靠，因为**判据来自 Runner 自己**。

---

## 三、实现要点

### 3.1 新增字段

```c
u32 rx_ri_last;      /* 上次读到的 ri */
u32 rx_ri_advances;  /* ri 前进次数（Runner 接受的证据） */
u32 rx_ri_stalls;    /* ri 不动次数（Runner 拒绝的证据） */
```

### 3.2 新增函数

```c
static u32 xrdp_rx_ring_ri(struct bcm6856_xrdp_priv *priv)
{
    if (!priv->cfe_pool)
        return 0;
    return le32_to_cpup((const __le32 *)((const u8 *)priv->cfe_pool +
        (u32)(CFE_RING_OBJ_ARR - (u32)CFE_POOL_PHYS) + ROBJ_READ_IDX));
}
```

同理 `xrdp_rx_ring_wi()`。

### 3.3 RX 循环里的门禁

```c
ri = xrdp_rx_ring_ri(priv);
wi = xrdp_rx_ring_wi(priv);

/* 环里还有多少未消费 */
pending = (wi - ri) & (RX_RING_ENTRIES - 1);

if (pending >= RX_RING_ENTRIES - 32) {
    /* Runner 还没消化，归还无效 —— 停止，不要破坏 */
    priv->rx_ri_stalls++;
} else {
    /* 归还，然后回读确认 */
    ... 归还描述符 ...
    new_ri = xrdp_rx_ring_ri(priv);
    if (new_ri != ri) priv->rx_ri_advances++;
    else priv->rx_ri_stalls++;
}
```

### 3.4 HWSNAP 增加可观测

```
ri=%u wi=%u pending=%u ri_adv=%u ri_stall=%u
```

---

## 四、安全边界

- 全部为 **DRAM ring object 读取 + 描述符归还**，不碰任何 MMIO 环形头
- 不碰 `0x82c00000`（v1.0.11 的教训：那里是 PD FIFO，不是环头）
- 不碰 PON / TX 相关任何寄存器
- 若 `cfe_pool` 为空或 probe 未成功，全部路径直接返回，保持 v1.0.12 行为

---

## 五、验证判据

成功标准（按优先级）：

1. `ri_adv > 0` —— Runner **确实接受了归还**（这是首次能观测到的事）
2. `retok` 突破 514 并持续增长
3. 13 MB scp 通关

若 `ri` 始终不动（`ri_stalls` 持续增长），说明归还格式仍不对，
但至少**有明确反馈**，不用再靠时间点猜。
