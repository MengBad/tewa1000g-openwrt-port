# M1 微码验证判据（可直接执行）

> 时间：2026-12-09
> 目的：验证 `0x82c10000` 处是否为我们的微码
> 成本：**只读 8 个字，一次上电即可**

---

## 一、预期值（从 fw_binary_0.bin 提取）

`uboot/net_port/fw/fw_binary_0.bin` 前 8 个 LE32：

```
[0] 0x06800016      [1] 0xfc000000
[2] 0xfc000000      [3] 0x06800024
[4] 0xfc000000      [5] 0xfc000000
[6] 0x0a0bf806      [7] 0xad3bc000
```

### 1.1 字节序说明

`microcode_loader.c` 用的是：

```c
writel(__builtin_bswap32(v), (void *)(RNR_INST_CORE0 + i * 4));
```

即**写前做 32 位字节交换**。所以实机读回（`readl`）应等于交换后的值：

```
[0] 0x16008006      [1] 0x000000fc
[2] 0x000000fc      [3] 0x24008006
[4] 0x000000fc      [5] 0x000000fc
[6] 0x06f80b0a      [7] 0x00c03bad
```

### 1.2 但注意

**如果微码是 CFE 加载的，字节序可能不同。**

所以验证时两种都对比：

| 情形 | 含义 |
|---|---|
| 读回 == bswap 值 | 我们的 loader 格式（虽然从未被调用，但可能 CFE 用同样格式） |
| 读回 == 原值 | CFE 用了不同字节序 |
| 两者都不匹配 | **微码不是我们的** |

---

## 二、探针代码（可直接加入驱动）

```c
/* v1.0.18: verify whether 0x82c10000 holds our firmware.
 *
 * U-Boot never loads Runner microcode: microcode_loader.c is not in any
 * Makefile and bcmbca_xrdp_rnr_bringup() has zero call sites;
 * data_path_6856.c only list 0x82c10000 in an MMU table with attribute
 * 0xfc000000, it never writes an instruction.  So whatever executes there
 * came from CFE and has never been checked.
 *
 * Read-only comparison against fw_binary_0.bin's first eight words.
 */
static void xrdp_inst_verify(struct net_device *ndev)
{
    /* fw_binary_0.bin first 8 LE32 words */
    static const u32 fw[8] = {
        0x06800016, 0xfc000000, 0xfc000000, 0x06800024,
        0xfc000000, 0xfc000000, 0x0a0bf806, 0xad3bc000,
    };
    struct bcm6856_xrdp_priv *priv = netdev_priv(ndev);
    void __iomem *inst;
    int i, swap_match = 0, raw_match = 0;
    u32 got[8];

    if (!priv->rnr_inst)
        return;

    inst = priv->rnr_inst;
    for (i = 0; i < 8; i++) {
        got[i] = readl(inst + i * 4);
        if (got[i] == __builtin_bswap32(fw[i]))
            swap_match++;
        if (got[i] == fw[i])
            raw_match++;
    }

    netdev_warn(ndev,
        "XRDP v1.0.18 INST @82c10000: %08x %08x %08x %08x %08x %08x %08x %08x\n",
        got[0], got[1], got[2], got[3], got[4], got[5], got[6], got[7]);
    netdev_warn(ndev,
        "XRDP v1.0.18 INST expect(bswap): %08x %08x %08x %08x %08x %08x %08x %08x\n",
        __builtin_bswap32(fw[0]), __builtin_bswap32(fw[1]),
        __builtin_bswap32(fw[2]), __builtin_bswap32(fw[3]),
        __builtin_bswap32(fw[4]), __builtin_bswap32(fw[5]),
        __builtin_bswap32(fw[6]), __builtin_bswap32(fw[7]));
    netdev_warn(ndev,
        "XRDP v1.0.18 INST verdict: swap_match=%d/8 raw_match=%d/8 -> %s\n",
        swap_match, raw_match,
        (swap_match >= 6 || raw_match >= 6)
            ? "firmware IS ours"
            : "firmware NOT ours -- CFE loaded something else");
}
```

需要在 `priv` 里加：

```c
void __iomem *rnr_inst;   /* ioremap of RNR_INST_CORE0 (0x82c10000), 32 KiB */
```

并在 probe 里：

```c
priv->rnr_inst = devm_ioremap(dev, 0x82c10000UL, 0x8000);
```

---

## 三、判据总结

| 结果 | 含义 | 下一步 |
|---|---|---|
| `swap_match >= 6` | 微码是我们的 | 环方向继续 |
| `raw_match >= 6` | 微码是 CFE 的，字节序不同 | 环方向继续，但注意 CFE 与 rdpa 差异 |
| **两者都不匹配** | **微码不是我们的** | **先解决微码加载，再谈环** |

---

## 四、为什么这是当前最高优先级

前面已经确认：

1. U-Boot 不加载微码（`microcode_loader.c` 未编译未调用）
2. `data_path_6856.c` 只做 MMIO 映射，不写内容
3. CFE 自己的复位日志显示失败（`failed Toggle reset of XRDP core to zero`）

**如果微码也不对，那 v1.0.8~v1.0.17 全部工作在错误的基线上。**

这个检查只读 8 个字，成本几乎为零，但能决定后续方向。

---

## 五、附带发现

`fw_binary_0.bin` 8192 个 32 位字中，**1115 个不是 `0xfc000000`**。

`0xfc000000` 看起来是 NOP 填充。所以真正有内容的指令约 1115 条 ——
与 `microcode_loader.c` 里 `wr_ok` 计数（只写非 NOP 字）的设计吻合。

---

## 六、状态

环境阻塞（PVE `/mnt/data` I/O 挂死，负载 35.5，CT210 无 banner）。

判据已就绪，等环境恢复后与其他三个实验一次跑完。
