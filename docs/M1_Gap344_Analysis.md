# 344 字节假设的修正（基于已有实测数据重读）

> 时间：2026-12-09
> 数据来源：v1.0.12 实测（`docs/logs/m1_v112_serial_full.log`），**未新上机**
> 结论：上一轮的「base 是 rdpa 风格环头」假设**证据不支持**

---

## 一、原始实测数据（已有，非新测）

```
XRDP v1.0.12 PROBE feed-obj@0116c9b8: id=16 valid=1 entries=512 esz=8
                                    maxf=2048 type=2
                                    mem=01175b80 base=01175a18 ri=51 wi=50
XRDP v1.0.12 PROBE cpuring-obj@0116c0b8: entries=1024 esz=16 type=0
                                    mem=0127e4c0 base=0127e368 ri=51 wi=51
XRDP v1.0.12 PROBE feed-hdr@01175a18: w00=0000 w02=0000 w06=0000
                                    w08=00000000 w0c=0800 w0f=00
```

---

## 二、两个 mem-base 差值不一样

```
feed ring: mem - base = 0x01175b80 - 0x01175a18 = 0x168 = 360
CPU RX   : mem - base = 0x0127e4c0 - 0x0127e368 = 0x158 = 344
```

**如果这是一层固定头部，两个环的差值应该相同。实测差 16 字节（360 vs 344）。**

这本身就是反证。

---

## 三、`base+0x0C` 的内容与 rdpa 布局不符

rdpa `rdd_ring_init`（反汇编 5446c）：

```
54464: add  x3, x3, #0xc
5446c: strh w4, [x3, x2]     ; +0x0C <- num_of_entries（16 位 BE）
```

若 `base` 是 rdpa 风格的环头，`base+0x0C` 应等于 `num_entries` = 512 = `0x0200`。

**实测 `feed-hdr@01175a18` 的 `w0c = 0x0800` = 2048**，
而 ring object 里 `maxf = 2048`。

| 位置 | 期望（rdpa 布局） | 实测 |
|---|---|---|
| `base+0x0C` | `0x0200`（512 entries） | **`0x0800`（2048 maxf）** |

**内容对不上。**

---

## 四、这推翻了什么

上一轮我提出「`base+0x158 == mem`，环头在 `base` 处」。现在两条证据都反对：

1. 两个环的 `mem-base` 差值不同（360 vs 344）→ 不像固定头部
2. `base+0x0C` 存的是 `maxf` 而非 `entries` → 不是 rdpa 布局

**该假设应当降级为「不成立或需重述」。**

---

## 五、仍然成立的部分

### 5.1 `mem` 确实等于驱动轮询地址

```
0x0127e4c0 == RX_RING_PHYS   ✓ （这个对应关系是实的）
```

### 5.2 驱动 dump 的 `feed-hdr` 读的是 `base` 不是 `mem`

源码 `bcm6856_xrdp_eth.c:2204`：`priv->feed_base = base;`

所以 `feed-hdr@01175a18` 确实是 ring object 的 `base` 字段，dump 没读错位置。

**问题在于：`base` 处的内容不符合 rdpa 环头布局。**

### 5.3 v1.0.13/14 的结论不受影响

`ri_adv=1 / ri_stall=513` 仍然成立：
读 `ri/wi` 的路径对，但 Runner 不消费这条环。

---

## 六、下一步该查什么（修正后）

不再假设「环头在 base」，改为**直接问硬件**：

1. `mem - 0x158` 与 `mem - 0x168` 两处各 dump 64 字节，横跨两个候选区域
2. 找 `0x0200`（512）或 `0x0400`（1024）这两个「entries」特征值出现在哪
3. 用 feed ring 做对照：它的 `entries=512`，若某处出现 `0x0200` 就是环头

**v1.0.15 的探针需要改**：当前只 dump `base` 和 `mem`，
应改为在 `mem-0x200 .. mem` 范围做扫描，找 entries 特征值。

---

## 七、M1 状态

**未闭环。** 六个写入型版本全败，一个只读探测版本（v1.0.12）已产出数据。

本轮价值：**用已有数据否掉了一个错误假设**，避免 v1.0.15 白跑一次。

未执行：`ubiformat`、切槽、冷启。`mtd0`/`mtd2` 全程未碰。
