# v1.0.20 实测：PD FIFO 消费者已运行，但 Runner 仍不投包（消费者假设被证伪）

> 时间：2026-12-09
> 方法：v1.0.20 启用 xrdp_rx_pd_fifo，13MB scp 期间抓 HWSNAP POLL/SBPM + depth
> 证据等级：**实测**

---

## 一、v1.0.20 做了什么

把 v1.0.6 禁用的 `xrdp_rx_pd_fifo()` 去掉 `__maybe_unused`，
并在 NAPI poll 开头调用它（无包返回 0，再走原 CPU RX ring）。

## 二、关键证据：消费者确实执行了

```
LASTIDX=00000820        <- 之前一直是 00000000
```

`0x0820 = 0x0800 + 0x20 = 0x0800 + idx*16 (idx=2)`
正是驱动写的 `writew(0x0800 + pd_fifo_idx*16, core0+0xdfc)`。

**证明 `xrdp_rx_pd_fifo()` 真的在跑**：清零槽、写回读索引。

## 三、但仍无包

```
retok: 100 -> 100 -> 106      (只 +6，来自 CPU RX ring，非 PD FIFO)
ri=wi=61 恒定
PDFIFO depth: live=1 plen_gt0=0 empty=63/64   (0 个有效包)
scp rc=255                    (13MB 仍失败)
eth0 RX: 74 -> 113 包         (只 +39)
```

**消费者在跑、ack 在写，Runner 仍不投真实包。消费者/ack 假设被证伪。**

---

## 四、排除清单（完整）

| 假设 | 状态 | 依据 |
|---|---|---|
| SBPM BN 泄漏 | 排除 | v1.0.8 修了仍卡 |
| feed ring refill | 排除 | 无效 |
| 字节序 | 排除 | v1.0.10 修了仍卡 |
| 读索引位置 | 排除 | v1.0.11 地址空间错 |
| 归还格式 | 排除 | v1.0.13/14 单变量对照 |
| CPU RX ring 投递 | 排除 | ri=wi 恒定 |
| PD FIFO 是投递路径 | 排除 | 0 个 plen>0 的槽 |
| Runner 死机 | 排除 | PCSTS 持续变化 |
| UMAC 不收包 | 排除 | GRPKT=55k+ |
| 微码是我们的 | 排除 | INST 0/8 |
| **消费者没接上/需要 ack** | **本轮排除** | LASTIDX 在写但仍无包 |

---

## 五、最终的困境

所有已知机制都排除了。当前事实：

```
UMAC 收到包（GRPKT 55k+）
Runner 在执行（PCSTS 变）
但 Runner 不把包投到 CPU 可见的任何已知路径
（CPU RX ring 空、PD FIFO 只有空槽）
→ 驱动无论怎么读都拿不到包
```

**这不是驱动的问题，是 Runner 微码/CFE 配置的问题。**

CFE 的 U-Boot 能跑 27.8MB，说明 CFE 有自己的一套完整收包机制。
而 Linux 驱动继承了 CFE 初始化的 Runner（微码不是我们的），
却无法使用 CFE 的收包路径。

---

## 六、剩余方向（都很大）

1. **加载我们自己的 Runner 微码**（M2 的 runner loader），
   替换 CFE 的微码，让它按 rdpa 的方式投递到 CPU RX ring。
   - 这是 M2 已有的能力，但从未在 M1 上启用
   - 需要先确认 `runner_load=1` 能通过 killswitch 校验
2. **找到 CFE 微码的收包出口** —— 反汇编 CFE 微码，
   看它到底把包 DMA 到哪里（可能是某个我们没扫的地址）
3. **放弃在 Linux 侧收包，改走 CFE 直通** —— 架构级改动

方向 1 最有希望，因为它把 M2 和 M1 连起来，且 M2 代码已就绪。

---

## 七、红线

未碰 mtd0/mtd2，未 ubiformat、切槽、冷启；镜像在 RAM 运行。
