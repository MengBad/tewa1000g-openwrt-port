# 实测：PD FIFO 在流量期间确实变化

> 时间：2026-12-09
> 方法：xrdp_debug=1，13MB scp 期间抓 HWSNAP SBPM 行的 FIFO 字段
> 证据等级：**实测**

---

## 一、观测序列

```
1034.4s  GRPKT=0xd9a6  FIFO=01000030
1035.5s  GRPKT=0xd9a6  FIFO=01000030
1036.5s  GRPKT=0xd9a6  FIFO=01000030
1037.6s  GRPKT=0xd9ab  FIFO=01000010   <- GRPKT +5, FIFO 变化
```

**PD FIFO 的 word0（slot 0）在流量到来时从 `0x01000030` 变为 `0x01000010`。**

## 二、这说明什么

`FIFO` 字段读的是 `core0 + 0x800`，即 `RDD_SRAM_PD_FIFO_PTR(0)`，
与 CFE `GetPdFromRamFifo` 用的**完全同一个地址**。

它在动 → **Runner 确实在更新 PD FIFO**。

## 三、SBPM 侧旁证

```
SBPM alloc=000fc000  gnrply=00004000  cnrply=00000000  frply=00000000
```

`gnrply`（get-next reply）非零 = 0x4000，说明 SBPM 分配器在响应请求。
但 `frply`（free reply）为 0 —— **释放路径没有活动**。

## 四、仍缺的关键数据

FIFO 字段只有 slot 0 的 word0。要判断"有没有有效包"，需要：

- word1（`packet_length` 位域）
- 全部 64 槽的分布

## 五、下一步（v1.0.19 探针）

加一个 PD FIFO 深度 dump，在流量期间打印：

```c
for (i = 0; i < 64; i++) {
    void __iomem *s = priv->core0 + 0x800 + i*16;
    u32 w0 = be32_to_cpu(readl(s));
    u32 w1 = be32_to_cpu(readl(s+4));
    u32 bn0  = (w0 >> 14) & 0x3FFFF;
    u32 plen = (w1 >> 2) & 0x3FFF;
    if (w1)  /* CFE 的有效判据 */
        printk("slot%02d bn0=%u plen=%u w0=%08x w1=%08x", i, bn0, plen, w0, w1);
}
```

判据：

| 观测 | 结论 |
|---|---|
| 有 `plen > 0` 的槽 | Runner 在往 PD FIFO 投真实包 → 驱动应改走 PD FIFO |
| 全部 `plen == 0` | 只有预填空槽 → Runner 不投包，继续找路径 |

这是真正的二值判据，且这次有源码依据（CFE 就是这么收包的）。

## 六、红线

未碰 mtd0/mtd2，未 ubiformat、切槽、冷启。
