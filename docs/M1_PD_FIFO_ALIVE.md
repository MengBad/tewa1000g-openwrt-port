# 新线索：PD FIFO 指针是活的，CPU RX ring 是死的

> 时间：2026-12-09
> 方法：重读 v1.0.13/1.0.14 转录中的 HWSNAP 字段（未上机）
> 性质：**观察 + 推断**，未验证

---

## 一、发现

HWSNAP 行里有三个字段此前没被认真看：

```
  FIFO=%08x  LASTIDX=%08x  GCTRL=%08x  CWAKE=%08x  PCSTS=%08x
```

源码（`bcm6856_xrdp_eth.c:2442-2445`）：

```c
if (priv->core0) {
    fifo    = readl(priv->core0 + RNR_CFE_RX_RING);   /* core0 + 0x800 */
    lastidx = readl(priv->core0 + 0xdfc);
}
```

`RNR_CFE_RX_RING = 0x800`，`RNR_MEM_CORE0_PHYS = 0x82c00000`，
所以 **`fifo` 读的是 `0x82c00800`——PD FIFO 基址**。

---

## 二、实测值

v1.0.13 与 v1.0.14 的连续采样：

```
FIFO=01000010
FIFO=01000030
FIFO=01000010
FIFO=01000030
```

**在 `0x01000010` 和 `0x01000030` 之间交替。**

差异：

```
0x01000010 ^ 0x01000030 = 0x00000020 = bit5
```

而 `LASTIDX=00000000` 始终不变。

---

## 三、这说明什么

### 3.1 PD FIFO 指针是活的

`0x82c00800` 的值在两次采样间改变了（bit5 翻转）。
这是 **Runner 还在活动**的证据——它在更新 PD FIFO 状态。

### 3.2 同时，CPU RX ring 是死的

同一批采样里：

```
rx_idx=0     （驱动侧，因为归零后不再前进）
retok=514/515（冻结）
ri=51/53     （Runner 侧读索引，几乎不动）
```

**同一时刻：PD FIFO 在动，CPU RX ring 不动。**

### 3.3 这印证了 CFE 路径

`XRDP_514_Freeze_Disasm_Findings.md` 铁证 9：

> CFE 走「PD FIFO 直取 + 清零归还」，**根本不依赖 feed ring**，所以 27.8 MB 不断流。

现在有了运行时佐证：**PD FIFO 确实在活动，而驱动依赖的 CPU RX ring 不活动。**

---

## 四、推断（未验证）

**Runner 把包投进的是 PD FIFO，不是 CPU RX ring。**

这能一次解释所有现象：

| 现象 | 解释 |
|---|---|
| `GRPKT` 持续增长 | UMAC 收包正常 |
| `0x82c00800` 在变 | PD FIFO 在收发 |
| `retok` 冻在 514 | 驱动读的 CPU RX ring 只收到过 514 个 |
| `ri` 几乎不动 | 驱动归还的是 CPU RX 的描述符，Runner 不看这个环 |
| feed ring refill 无效 | 喂的是第三条环，与投递路径无关 |
| `badphys=0` | 地址解析没错，是环选错了 |

**这与「驱动应该改走 PD FIFO」的候选 1 完全吻合。**

---

## 五、正面与反面证据

### 5.1 支持

- `0x82c00800` 值在变，CPU RX ring 索引不变 —— 直接对比
- CFE 源码明写走 PD FIFO，且实证能跑 27.8 MB
- `retok=514` 恰好接近一整个 feed ring 容量，说明驱动确实收到过东西，但来源有限

### 5.2 需要解释的

- 若 Runner 从不投 CPU RX ring，**那 514 个包是怎么来的？**
  - 可能：开机初期 Runner 短暂投过，之后切换；或
  - 可能：这 514 个来自另一条路径（如 CFE 遗留），驱动误读

**这一点必须在实机上确认，不能推断。**

---

## 六、v1.0.16 应验证什么

不是改代码，是**读 PD FIFO 的内容**：

```c
/* 只读：dump 0x82c00800 起的 64 个 slot（64 x 16B = 1024B） */
for (i = 0; i < 64; i++) {
    u32 *d = priv->core0 + 0x800 + i * 16;
    /* 打印 w0..w3（BE32 解码） */
}
```

判据：

- 若 PD FIFO 里有**有效描述符**（w1 bit16 置位、有 plen）
  → Runner 确实在往这里投，驱动应改走 PD FIFO
- 若 PD FIFO 全空 → PD FIFO 指针变化只是状态位，投递路径仍是 CPU RX ring

**这是二值判据，一次实机定论。**

---

## 七、状态

**未验证。** 环境仍阻塞（PVE `/mnt/data` I/O 挂死，负载 34，CT210 无 banner）。

本条线索的价值在于：把「驱动该走哪条环」这个最大分歧点，
收敛成一个二值实验。
