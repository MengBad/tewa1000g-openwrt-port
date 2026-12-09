# 实测：Runner 微码在运行（PCSTS 持续变化）

> 时间：2026-12-09
> 来源：HWSNAP SBPM 行连续 6 次采样（无流量空闲态）
> 证据等级：**实测**

---

## 一、观测

```
1312s  PCSTS=0000005a   FIFO=01000010
1313s  PCSTS=00001aed   FIFO=01000010
1314s  PCSTS=000015ad   FIFO=01000010
1315s  PCSTS=00001051   FIFO=01000010
1316s  PCSTS=00000bd8   FIFO=01000010
1317s  PCSTS=0000062b   FIFO=01000010
```

同时恒定：

```
alloc=000fc000  arply=00000000  gnrply=00004000  cnrply=0  frply=0
GCTRL=0102bb01  CWAKE=00000000  UMAC_CMD=018000d7  MODE=00000039
```

## 二、PCSTS 变化意味着什么

`PCSTS` 读自 `priv->global + RNR_PC_STS`，是 Runner 的 PC 状态寄存器。
它在持续变化 → **Runner 微码正在执行**。

这是重要证据：**Runner 没有死机**。

之前有假设认为 Runner 可能跑飞或停止，现在可以排除——它在跑。

## 三、但仍未投包

`FIFO=01000010` 恒定（空闲态），且上轮 scp 期间 CPU RX ring 的 `ri=wi=57` 不动。

所以状态是：

```
Runner 在执行（PCSTS 变）          ✅
UMAC 在收包（GRPKT=55k+）          ✅
CPU RX ring 没包（ri=wi 恒定）     ❌
PD FIFO 是否投真实包               ❓ v1.0.19 要回答
```

## 四、对假设空间的收窄

| 假设 | 状态 |
|---|---|
| Runner 死机/跑飞 | **排除**（PCSTS 在变）|
| UMAC 不工作 | **排除**（GRPKT 很高）|
| CPU RX ring 是投递路径 | **几乎排除**（ri=wi 恒定）|
| PD FIFO 是投递路径 | 待 v1.0.19 判定 |

## 五、下一步

v1.0.19 的 `xrdp_pdfifo_depth()` 会给出最终答案：
PD FIFO 里是否有 `packet_length > 0` 的槽。

## 六、红线

未碰 mtd0/mtd2，未 ubiformat、切槽、冷启。
