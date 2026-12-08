# M1 根因终判 — 两套环模型混用（Lead 独立取证）

> 取证时间：2026-12-09
> 取证者：DSH Lead（**只读**：仅 grep/read patch 与文档，未碰 COM3、未写 Flash）
> 状态：**M1 未闭环**

---

## 一、驱动实际在读哪个环

mainline_6.12_patches/0006-bcm6856-xrdp-eth-diagnostic-driver.patch：

```
434:+#define RX_RING_ENTRIES      1024UL
435:+#define RX_RING_ENTRY_SZ     16UL
449:+#define RX_POOL_RING_OFF     (RX_RING_PHYS - RX_POOL_PHYS)
789:+	void __iomem *rx_ring;	/* rx_pool + RX_POOL_RING_OFF */
```

轮询入口（:2568-2589）：

```c
while (done < budget && scanned < RX_RING_ENTRIES) {
    void __iomem *ent = priv->rx_ring +
        (priv->rx_idx & (RX_RING_ENTRIES - 1)) * RX_RING_ENTRY_SZ;
    u32 r1 = readl(ent + 4);
    ...
    sl = priv->rx_idx & (RX_RING_ENTRIES - 1);
    priv->rx_idx = (priv->rx_idx + 1) & (RX_RING_ENTRIES - 1);
    scanned++;
```

**结论**：驱动读的是 **1024 × 16 B 的 CPU RX ring**（RX_POOL_RING_OFF 处），
**不是** CFE GetPdFromRamFifo() 用的 PD FIFO（core0 + 0x800，64 × 16 B）。

---

## 二、驱动却套用了 PD FIFO 的归还协议

同文件 :2614-2622 注释原文：

```
v0.16 simply continued without touching the slot, so the driver
re-flagged the same descriptor on every 1024-slot walk
(rx_bad_phys 1 -> 2 -> 3 is the re-visit).  Clear the whole
16 bytes instead: that is the exact retire protocol used by
Broadcom's own GPL consumer,
  bcmbca_xrdp_api.c:GetPdFromRamFifo()
    writel(0, desc_addr + 3); writel(0, desc_addr + 2);
    writel(0, desc_addr);     writel(0, desc_addr + 1);
and it makes the slot reusable by the Runner again.
```

**这就是根因**：GetPdFromRamFifo() 的清零协议是给 **PD FIFO** 设计的
（CFE 源码 rdd_data_structures.h:85-86，RDD_SRAM_PD_FIFO_PTR(core_id) = core_id + 0x800）。
驱动把它套用到 **CPU RX ring** 上——两个环的槽位语义、归属方、回收责任全不同。

---

## 三、实测数字与这个判定完全自洽

v1.0.10 dmesg（串口取得，见 docs/M1_Test_Record.md）：

```
rx_idx=76 retok=514 recycled=514 badphys=0 have_rest=1
feed_ok=1 feed_refilled=514 feed_pushes=4 feed_wr=2
GRPKT=0000daac  (持续增长)
```

逐项解释：

| 观测 | 用「环模型混用」解释 |
|---|---|
| retok=514 冻住 | 514 包后 CPU RX ring 的可用槽耗尽 |
| rx_idx=76 冻住 | 驱动推进到 76 槽后，后续槽全是 rested 指纹，全部 continue |
| have_rest=1 | 开环时采样到的「空槽指纹」被记录，且判定条件 matches*2 > 1024 成立 |
| GRPKT 持续涨 | **UMAC 侧收包正常**，包进了 Runner，但 Runner 不再往 CPU RX ring 投递 |
| feed_refilled=514 | refill 确实在跑，但灌的是**错误模型的环**，对 CPU RX 无帮助 |
| badphys=0 | 不是地址解析错误，是归属错误的静默失败 |

**rx_idx=76 这个数字特别有说服力**：它既不是 0 也不是 1024，而是停在中途 ——
正是「前面 76 个槽被当作已交付推过去了，之后整段环被 rested 指纹淹没」的形状。

---

## 四、为什么 v1.0.9 / v1.0.10 的 feed ring 修复没有帮助

rdd_ring_init（rdpa.ko，反汇编实证）写 feed ring MMIO 头：

```
54454: ldr  w2, [x0, x1, lsl #2]      ; 表项
54464: add  x3, x3, #0xc
5446c: strh w4, [x3, x2]             ; +0x0C
5449c: add  x3, x3, #0x6
544a4: strh w25, [x3, x2]            ; +0x06 <- 写索引
```

**没有任何 read_idx 字段**。原厂 rdpa.ko 的 feed ring 满环判定靠**私有 shadow 读指针**
（76c10: ldrh w6, [x19, #2016]），该指针由 recycle 线程从**另一个**硬件位置同步。

驱动无从得知 Runner 的消费进度，所以 v1.0.10 用「未推送窗口 ≤ 256」做保守限流，
写满一圈后 inflight 重新从 0 起算，限流失效，开始覆盖 Runner 尚未消费的槽。

**更重要的是：即使 feed ring 完全正确，也只对 rdpa 双环模型有意义。
驱动走的是 CPU RX ring，喂 feed ring 属于「给错误的环供水」。**

---

## 五、CFE 为什么能一口气收 27.8 MB

CFE 走的是**完全不同**的路径（bcmbca_xrdp_api.c:117-140，仓库内 GPL 源码）：

```c
static int GetPdFromRamFifo(...)
{
    uint32_t *desc_addr = (uint32_t *)RDD_SRAM_PD_FIFO_PTR(0);  /* core0+0x800 */
    ...
    desc_addr += idx;
    *word1 = swap4bytes(readl(desc_addr + 1));
    ...
    writel(0, desc_addr + 3); writel(0, desc_addr + 2);
    writel(0, desc_addr);     writel(0, desc_addr + 1);
    idx = (idx + 4) % (RDD_SRAM_PD_FIFO_SIZE * 4);
    return 0;
}
```

| 环节 | CFE 做法 | 驱动做法 | 是否一致 |
|---|---|---|---|
| 取包来源 | PD FIFO core0+0x800（64×16B） | CPU RX ring rx_pool+off（1024×16B） | 否 |
| 归还协议 | 就地清零该 FIFO 槽 4 个字 | 把 PD FIFO 协议套用到 RX ring 槽 | 协议错配 |
| 消费回执 | 另一路径写 core0+0xdfc = 本次 slot 地址低 16 位 | 未实现 | 否 |
| feed ring | **完全不用** | 大量 refill | 多余的环 |

---

## 六、结论与建议

**M1 的根因不是 refill 写错字节序，而是环模型整体错配。**
v1.0.9 / v1.0.10 在错误的模型上做微观修正（D1/D2/D3），无论修得多准都不会通关。

三条候选路径（需 RE Agent 用更多反汇编证据裁决，见 docs/XRDP_Ring_Model_Verdict.md）：

- **路径 A**：驱动改走 PD FIFO（core0+0x800，64×16B），照 GetPdFromRamFifo 取包 + 清零归还
  + 写 0xdfc 回执。**这是 CFE 已验证能跑 27.8 MB 的路径。**
- **路径 B**：驱动继续走 CPU RX ring，但补齐 CPU RX ring **自己的**回收协议
  （rdp_cpu_ring_read_packet_refill @0x79d10 写 READ INDEX 到 +0x0C）。
- **路径 C**：放弃 ring 直读，改用 Runner 的 recycle 双环完整实现（工作量最大，最接近 rdpa）。

**当前判定倾向于路径 A**：它是 CFE 唯一实证能满速收包的路径，且只需 64 槽、无需 feed ring、
无需猜读指针。但必须由 RE Agent 用 0x76ed4 附近 recycle 判定与
RDD_SRAM_PD_FIFO_PTR 完整证据链确认后，才允许改驱动。

**在 RE 结论落地前，不再修改驱动代码**（遵守 playbook §5.3「同一假设实机失败后禁止连续盲改超过 2 轮」；
实际已连续 3 轮失败）。
