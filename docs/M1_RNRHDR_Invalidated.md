# v1.0.12 RNRHDR 数据无效：打印标签地址与实际读取地址不一致

> 时间：2026-12-09
> 方法：重读 v1.0.12 已有日志（`docs/logs/m1_v112_serial_full.log`），未新上机
> 结论：**那 4 行 RNRHDR 全都是错的，不能作为证据使用**

---

## 一、源码实际做了什么

`_patch/v112src/bcm6856_xrdp_eth.c` 的 `xrdp_rnr_ringhdr_probe()`：

```c
static const u32 offs[] = { 0x000, 0x800, 0x900, 0xC00, 0x1000 };

if (!priv->global)
    return;

for (i = 0; i < ARRAY_SIZE(offs); i++) {
    void __iomem *h = priv->global + offs[i];        /* ← 实际读取基址 */

    for (k = 0; k < 8; k++)
        w[k] = be16_to_cpup((const __be16 *)(h + k * 2));

    netdev_warn(ndev,
        "XRDP v1.0.12 RNRHDR %08x: ...\n",
        0x82c00000u + offs[i],                       /* ← 打印的标签 */
        ...);
```

**`priv->global` 映射的是 `RNR_GLOBAL_PHYS = 0x82d00000`，不是 `0x82c00000`。**

所以：

| 打印标签 | 实际读取地址 |
|---|---|
| `0x82c00000` | `0x82d00000` |
| `0x82c00800` | `0x82d00800` |
| `0x82c00900` | `0x82d00900` |
| `0x82c00c00` | `0x82d00c00` |

**标签和地址差 0x100000（1 MiB）。整批数据全在错误的区域上。**

---

## 二、这解释了实测里的两对「完全相同」

```
82c00000: 01bb ba00 0000 ba00 0000 ba00 0000 ba00
82c00800: 01bb ba00 0000 ba00 0000 ba00 0000 ba00   ← 与上一行完全一致

82c00900: ddda ba00 ddda ba00 ddda ba00 ddda ba00
82c00c00: ddda ba00 ddda ba00 ddda ba00 ddda ba00   ← 与上一行完全一致
```

两对间隔分别是 `0x800` 和 `0x300`，**不是统一周期**。

若这是真实的环头分布，不可能出现这种巧合；
若读的是同一片有重复模式的 RNR 全局寄存器区，就完全说得通。

---

## 三、受影响与不受影响的结论

### 3.1 作废（原本基于 RNRHDR 的推论）

- ❌ 「`0x82c00000` 与 `0x82c00800` 是同一块 PD FIFO 的镜像视图」
- ❌ 「MMIO 里没有 `num_entries` 字段」
- ❌ 「`0x82c00000` 空间不是环形头」

这些**全部基于错误地址的数据**，必须撤回。

### 3.2 仍然有效

| 结论 | 依据 | 状态 |
|---|---|---|
| `ri/wi` 在 DRAM ring object，不在 MMIO | ring object 读取成功（`0x0116c0b8`，`cfe_pool` 映射内） | ✅ 有效 |
| `mem == RX_RING_PHYS` | `0x0127e4c0` 直接比对 | ✅ 有效 |
| `feed-hdr@01175a18` 读的是 `base` | 源码 `priv->feed_base = base` | ✅ 有效 |
| `base+0x0C = 0x0800` | 同上，`cfe_pool` 映射内 | ✅ 有效 |
| `ri_adv=1 / ri_stall=513` | 读 `ri` 的路径正确 | ✅ 有效 |

**关键区别**：`cfe_pool` 的读取（ring object、feed-hdr）走的是正确映射，数据可信；
`global` 的读取（RNRHDR）走错了区域，数据不可信。

---

## 四、v1.0.15 的探针不受影响

v1.0.15 的 SCAN 探针用的是 `pool`（即 `cfe_pool`），**不是 `global`**：

```c
const u8 *w = pool + mem_off + i;      /* pool = cfe_pool */
```

所以它的数据会是可信的。

而那个有 bug 的 `xrdp_rnr_ringhdr_probe()` 已经在 v1.0.13 里被**整个删除**。

---

## 五、教训

1. **打印的地址必须来自实际指针**，不能手写常量。这个 bug 让 4 行数据全部失真，
   而我当时还基于它做了「MMIO 不是环头」的推论。
2. **成对相同的输出是危险信号**，应立刻怀疑映射/偏移，而不是当作硬件特性。
3. **重读旧数据能发现新错误** —— 这次没有上机，仅靠重新核对源码就推翻了自己的结论。

---

## 六、M1 状态

**未闭环。**

有效结论：`ri/wi` 在 DRAM、`mem` 对应正确、`base+0x0C` 是 maxf 不是 entries。

待验证：环头到底在哪（v1.0.15 SCAN 走 `cfe_pool`，数据可信）。

未执行：`ubiformat`、切槽、冷启。`mtd0`/`mtd2` 全程未碰。
