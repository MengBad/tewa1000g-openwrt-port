# 决定性源码证据：CFE 在 PON 模式下确实从 PD FIFO 收包

> 时间：2026-12-09
> 来源：reverse_src/xrdp/bcmbca_xrdp_api.c + Makefile（CFE 原始源码，非反汇编推测）
> 证据等级：**强**（源码级，可复核）

---

## 一、Makefile 确定编译分支

```makefile
ifdef CONFIG_BCMBCA_XRDP_PON
    KBUILD_CPPFLAGS += -DXRDP_SBPM -DGEN45
    obj-y += rdp_drv_sbpm.o
else # DSL
    KBUILD_CPPFLAGS += -DXRDP_DIRECT
endif
```

TEWA-1000G 是 PON 光猫 → **走 `XRDP_SBPM` 分支**。

## 二、SBPM 分支的收包函数（源码原文）

```c
static int GetPdFromRamFifo(uint32_t *word0, uint32_t *word1,
                            uint32_t *word2, uint32_t *word3)
{
    uint32_t *desc_addr = (uint32_t *)RDD_SRAM_PD_FIFO_PTR(0);
    static int idx;

    INV_RANGE((uintptr_t)desc_addr, (64 * 16));

    desc_addr += idx;
    *word1 = swap4bytes(readl(desc_addr + 1));
    *word0 = swap4bytes(readl(desc_addr));
    *word2 = swap4bytes(readl(desc_addr + 2));
    *word3 = swap4bytes(readl(desc_addr + 3));

    if (*word1 == 0)
        return -1;

    writel(0, desc_addr + 3);   /* 清零归还 */
    writel(0, desc_addr + 2);
    writel(0, desc_addr);
    writel(0, desc_addr + 1);
    idx = (idx + 4) % (RDD_SRAM_PD_FIFO_SIZE * 4);
    return 0;
}
```

### 2.1 参数

```c
RDD_SRAM_PD_FIFO_SIZE = 64
RDD_SRAM_PD_FIFO_PTR(0) = rdp_runner_core_addr[0] + 0x800 = 0x82c00800
```

`idx` 是 uint32_t 指针索引，每次 +4，模 256。
字节偏移 = idx*4，取值 0,16,32,...,1008 —— **64 个槽，步长 16 字节**。

### 2.2 描述符格式（源码 union）

```c
union {
  struct { uint32_t word0; uint32_t word1; };
  struct {                       /* sbpm 视图，跨 word0+word1 */
    uint32_t reserved0:14;
    uint32_t bn0:18;             /* SBPM buffer number */
    uint32_t reserved2:1;
    uint32_t is_chksum_verified:1;
    uint32_t packet_length:14;   /* 包长度 */
    uint32_t abs:1;
    uint32_t reserved1:15;
  } sbpm;
};
union {
  uint32_t word2;
  struct { reason:6; data_offset:7; reserved3:12; source_port:5; ... } lan;
};
uint32_t word3;
```

## 三、这解释了上轮观察到的槽

```
slot00 w0=10000001 w1=00010000 w2=10010101 w3=00010000
```

解码：

```
bn0           = (0x10000001 >> 14) & 0x3FFFF = 0x4000 = 16384
packet_length = (0x00010000 >> 2)  & 0x3FFF  = 0
```

**`packet_length = 0` → 这是预填的空槽，不是收到的包。**

但关键：**CFE 只判 `word1 == 0` 就当有效**，长度为 0 的槽会被 copy 0 字节。
所以 Runner 初始化时会预填一批 bn0 已分配、长度为 0 的槽，
真正收包时才填入 packet_length。

## 四、修正后的结论

| 项 | 修正后 |
|---|---|
| PD FIFO 是不是收包路径 | **是**（源码证实，PON 走 SBPM 分支）|
| 上轮看到的 3 个非零槽 | 预填空槽（packet_length=0），不是包 |
| 我 v1.0.16 探针的有效判据 | `r1\|\|r2` **太宽松**，应按 CFE 用 `word1 != 0` 且看 packet_length |
| 下一步 | **在 scp 流量期间 dump PD FIFO**，看 packet_length 是否非零 |

## 五、下一步实验设计

关键问题：**有流量时，PD FIFO 里会出现 packet_length > 0 的槽吗？**

如果会 → 驱动应改走 PD FIFO（这次有源码依据）。
如果不会 → Runner 根本没在用 PD FIFO 投递，需要找别的路径。

方法：加一个 debugfs 触发或周期打印，在 scp 期间 dump：
- PD FIFO 全部 64 槽的 word0/word1（解码 bn0 和 packet_length）
- 统计 packet_length > 0 的槽数

这是二值判据，一次实验定论。

## 六、红线

未碰 mtd0/mtd2，未 ubiformat、切槽、冷启。
