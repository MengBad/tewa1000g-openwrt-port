# 更正：core3 RX 发现是错误的，core0+0x800 才是实测有效的 RX 描述符表

> 时间：2026-12-09
> 触发：写 v1.0.21 前核验 direct_impl2.c 的可信度，发现早有反证
> 结论：撤回 M1_CORE3_RX_DISCOVERY.md 的核心结论

---

## 一、我错在哪

上一轮我把 vmwork/direct_impl2.c（U-Boot DIRECT 模式实现）里的
RX_COPY_PD = core3+0x2680 当成 CFE 的真实收包表，
并断言驱动读 core0 是错的。

这是错的。docs/UBoot网卡问题完整档案.md:82-90 明确记载：

```
2.2 RX 描述符地址（已修正）
症状：Synchronous Abort -> bcmbca_xrdp_recv -> invalidate_dcache_range
根因：用了 RDD_CPU_RX_COPY_PD_FIFO_TABLE_ADDRESS_ARR 的 core3+0x2680，
      但那是 RDD 软件路径专用表，CFE 下全为 0。
修复：改用实测有数据的 RNR_MEM_CORE0 + 0x800（0x82c00800），
      实测内容 01000010 00000100 01010110...（真实 RX 描述符）
```

core3+0x2680 早就试过，CFE 下全为 0，还会 Synchronous Abort。
direct_impl2.c 是被这次修复取代的过时代码，不是当前有效实现。

## 二、驱动读 core0 是对的

文档明确说 0x82c00800 有真实 RX 描述符，且实测内容
01000010 00000100 01010110... 正是我 v1.0.16/19 看到的值。

| 上一轮结论 | 更正 |
|---|---|
| 驱动读错核心（应读 core3）| 错。驱动读 core0 是文档验证过的正确路径 |
| DTS 没映射 core3 是问题 | 错。不需要 core3 |
| v1.0.21 应读 core3 | 取消，这条是死路（CFE 下全 0 + abort） |

## 三、仍未解决的矛盾

文档说 0x01000010... 是真实 RX 描述符，
但我按 CFE 的 GetPdFromRamFifo 位域解码 w1=0x00010000 得 packet_length=0，
且 v1.0.19 实测 0 个 plen>0 的槽。

两种可能：
1. 文档里真实描述符的说法本身是当时的误判（整字非零不等于有包，
   这正是工作准则警告的陷阱）
2. 0x82c00800 的位域不是 GetPdFromRamFifo 的那套，我的解码错了

这个矛盾需要继续查，但不能用已证伪的 core3 方向。

## 四、这一步的教训

我在上一轮把 direct_impl2.c 当源码级强证据，
但这一轮被项目自己的文档推翻。
原因：没有先查 docs/ 里有没有相关结论就采信了一个孤立的源码文件。
工作准则要求数据源先行 + 交叉验证，我这次是先下结论后核验，顺序反了。

## 五、状态

v1.0.21（core3 方向）取消。
M1 仍未闭环。剩余方向回到：加载 M2 微码（需批准）或继续查 CFE 描述符格式。

红线未碰：未写 mtd0/mtd2/TX 寄存器，未 ubiformat、切槽、冷启。
