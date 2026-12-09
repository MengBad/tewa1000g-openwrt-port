# 已撤回：见 docs/M1_CORE3_RETRACTED.md

> 本文结论（驱动读错核心、应改读 core3+0x2680）已被 docs/UBoot网卡问题完整档案.md:82-90 推翻。
> core3+0x2680 在 CFE 下全为 0 且会导致 Synchronous Abort，早有修复记录改用 core0+0x800。
> 驱动读 core0 是对的。本文保留仅作过程记录，**不要按本文实施 v1.0.21**。

---
# 重大发现：CFE 收包在 core3 的 RX_COPY_PD，驱动一直读错地方

> 时间：2026-12-09
> 来源：vmwork/direct_impl2.c（CFE DIRECT 模式的 CPU-RX 实现）
> 证据等级：强（CFE 源码 + CFE 运行日志）

---

## 一、决定性证据

direct_impl2.c 注释引用 CFE 实际运行日志：

```
CFE runs the Runner in DIRECT mode. Its own log states:
    cpu_tx_ring_init: TX ring initialized. PD ring at 0000000082c40780
0x82c40780 = RNR_MEM_ADDRS[2] (0x82c40000) + 0x780
```

CFE 跑的是 DIRECT 模式。之前读 Makefile 猜 PON 走 SBPM 是错的——CFE 实际用 DIRECT。

## 二、CFE 真正的 CPU-RX 收包函数

```c
int bcmbca_xrdp_recv(uint8_t **buffer, uint16_t *length, uint8_t *rx_port)
{
    static int idx;
    volatile u32 *fifo = (volatile u32 *)RX_COPY_PD;   // core3 + 0x2680
    fifo += idx;
    w0 = bswap32(readl(fifo+0));
    w1 = bswap32(readl(fifo+1));
    w2 = bswap32(readl(fifo+2));
    if (w1 == 0) return -EAGAIN;
    writel(0, fifo+0..3);        // 清零归还
    idx = (idx + 4) % 64;
    pkt_len = (w1 >> 16) & 0x3FFF;    // 注意位域！
    data_off = (w2 >> 6) & 0x7F;
    pkt = (u8*)(uintptr_t)w0;         // w0 直接是物理地址
    memcpy(*buffer, pkt + data_off, pkt_len);
}
```

地址（rdpa.ko .data 解码）：

```
RNR_MEM_CORE0 = 0x82c00000
RNR_MEM_CORE2 = 0x82c40000   (CPU-TX)
RNR_MEM_CORE3 = 0x82c60000   (CPU-RX)
RX_COPY_PD  = core3 + 0x2680 = 0x82c62680  <- CPU-RX 收包表
RX_PD_TABLE = core3 + 0x3240 = 0x82c63240
```

## 三、驱动错在哪（三个错误）

| 项 | 驱动（core0 PD FIFO） | CFE DIRECT（core3） | 差异 |
|---|---|---|---|
| 基址 | 0x82c00800 (core0+0x800) | 0x82c62680 (core3+0x2680) | 错核心 |
| pkt_len 位域 | (w1 >> 2) & 0x3fff | (w1 >> 16) & 0x3fff | 错位域 |
| 数据来源 | SBPM bn / abs 物理地址 | w0 直接物理地址 | 错解析 |

驱动从 v1.0.4 起一直读 core0 的 PD FIFO，而 CFE 微码把 CPU-RX 放在 core3。
这是 12 个版本排除所有机制后仍拿不到包的根本原因——从来没读过正确的表。

## 四、为什么之前探针都看到空槽

v1.0.16/19 探针读 core0+0x800（0x82c00800），那是 TX doorbell/空闲索引表，
不是 CPU-RX 收包表。真正的表在 core3+0x2680，驱动从未映射 core3 窗口。
DTS 只映射 core0/core1/global/sbpm/unimac，没有 core3（0x82c60000）。

## 五、下一步（需编译，红线内）

v1.0.21：
1. DTS 增加 core3 映射（0x82c60000, 0x1000）
2. 驱动 ioremap core3
3. 新增 xrdp_rx_core3() 按 CFE bcmbca_xrdp_recv 协议读 RX_COPY_PD：
   - 基址 core3+0x2680；pkt_len=(w1>>16)&0x3fff
   - pkt=(u8*)w0（物理地址）；清零 4 word；idx=(idx+4)%64
4. NAPI poll 里新路径优先、无包回退

注意：只读 core3 SRAM 和包缓冲物理地址，不写任何 TX 寄存器，不碰 mtd，
属于红线内的 RAM 调试。

## 六、对 M1 决策点的影响

之前认为唯一希望是加载 M2 微码（要写 TX 寄存器，需批准）。
现在有了一个不碰 TX 寄存器的方向：直接读 core3 收包表。应优先尝试。

## 七、待验证的假设（可能再次被证伪）

1. CFE 微码是否真的往 core3 RX_COPY_PD 投包？direct_impl2.c 是 U-Boot 侧实现，
   需确认 CFE 阶段同样如此。
2. 包缓冲 w0 是物理地址，驱动能否直接读？（地址范围与缓存一致性）

二值判据：core3 RX_COPY_PD 是否有 w1!=0 且 pkt_len>0 的槽。

## 八、红线

未碰 mtd0/mtd2，未 ubiformat、切槽、冷启；未写 TX 寄存器。
