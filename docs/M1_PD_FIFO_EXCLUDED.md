# 决定性结论：PD FIFO 不是投递路径（源码判据 + 实测确认）

> 时间：2026-12-09 09:45 UTC
> 方法：v1.0.19 `xrdp_pdfifo_depth()`，13MB scp 期间连续采样
> 证据等级：**实测 + 源码交叉验证**

---

## 一、判据设计（依据 CFE 源码）

CFE 的 `GetPdFromRamFifo`（PON/SBPM 分支）判据：

```c
if (*word1 == 0) return -1;          /* 空 */
packet_length = (word1 >> 2) & 0x3FFF
```

v1.0.19 用同样位域解码，统计 `plen > 0` 的槽。

## 二、实测结果

13MB scp 期间，每 1 秒采样一次，共 6 次，结果完全一致：

```
PDFIFO depth: live=3  empty=61/64  -> only pre-filled empty slots
```

逐槽明细（144 条 empty-pre 行，0 条 PKT 行）：

```
slot00 empty-pre bn0=49152 plen=0 w0=30000001 w1=00010000
slot01 empty-pre bn0=16392 plen=0 w0=10020201 w1=00010000
slot02 empty-pre bn0=16400 plen=0 w0=10040401 w1=00010000
```

**关键：`PDFIFO slot.*PKT` 匹配 0 条。**

即：即使 13MB 流量在跑，PD FIFO 里也**没有任何 `packet_length > 0` 的槽**。

## 三、结论

**PD FIFO 不是 Runner→CPU 的投递路径。**

这排除了一个主要候选。之前 v1.0.16 探针报 `slots_with_data=3` 是误判——
那 3 个槽是预填空槽（bn0 已分配、长度 0），不是包。

## 四、当前完整的排除清单

| 候选路径 | 状态 | 依据 |
|---|---|---|
| CPU RX ring | 排除 | ri=wi=57 恒定，11 秒不动 |
| PD FIFO | **本轮排除** | 0 个 plen>0 的槽 |
| Runner 死机 | 排除 | PCSTS 持续变化 |
| UMAC 不工作 | 排除 | GRPKT=55k+ |
| 微码是我们的 | 排除 | INST 0/8 匹配 |

## 五、剩下的可能

包到了 UMAC（GRPKT 高），Runner 在执行（PCSTS 变），但两条已知的 CPU 路径都没包。

剩余可能：

1. **Runner 微码根本不实现 CPU 投递** —— 它是 CFE 的固件，可能只做 PON 侧处理，
   而 CFE 自己用别的机制（如直接 DMA 到特定地址）收包。
2. **需要额外的使能配置** —— 某寄存器未置位导致 Runner 不投递。
3. **第三条路径未知** —— 如 BBH/egress 侧、或 SBPM 直接交付。

## 六、探针计数 bug（诚实记录）

输出里 `plen_gt0=-58` 是负数，因为代码写成了 `live - empties`（3-61），
而不是单独统计 `plen>0` 的数量。

**这不影响结论**：真正有效的证据是 `PDFIFO slot.*PKT` 匹配 0 条——
如果有 plen>0 的槽，代码会打印 PKT 行，实际一条都没有。

下一版会修正计数。

## 七、红线

未碰 mtd0/mtd2，未 ubiformat、切槽、冷启；镜像在 RAM 运行。
