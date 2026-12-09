# M1 严格按 playbook 复核：所有指定路径已实现，问题在 Runner 不投递

> 时间：2026-12-09
> 方法：不碰任何硬件，只读 playbook §3.2 + 当前驱动源码 + 既有实测日志
> 遵守：未碰 PD FIFO / 0xdfc / core3（均已证伪或禁止）

---

## 一、playbook §3.2.4 指定的正确路径，驱动已完整实现

| 要求 | 驱动实现 | 位置 |
|---|---|---|
| 1514B 满 MTU、abs=1 | xrdp_rx_resolve 三池 4 掩码 | bcm6856_xrdp_eth.c:904 |
| paddr=0x0117xxxx，步长 0x840 | RX_POOL_PHYS=0x011aa000，FEED_HEADROOM=0x140 | :306,1964 |
| 经 xrdp-cfe-pool 虚拟地址 | reg[2] cfe-pool，rx-pool 优先避免重叠 | :922-926 |
| 不走 fpm_idx() | abs=1 分支直接 memcpy | :2799 |
| feed ring 补缓冲（rdpa 反汇编）| xrdp_feed_refill_one，v1.0.10 修 REV32 | :2000+ |

**结论：playbook 规定的 RX 路径，代码层面全部就位。**

## 二、那为什么还是不通

实测（v1.0.20，未碰禁止方向前的原始数据）：

```
retok=199  feed_refilled=199  feed_wr=199  feed_pushes=1
ri=wi=57 恒定（11 秒）
GRPKT=55k+（UMAC 在收）
drop_inval 每秒 +19万（驱动空扫）
```

关键观察：

1. **retok == feed_refilled == 199** —— 每交付一个包就 refill 一个，1:1
2. **feed_pushes=1** —— write index 只推过一次
3. **ri=wi=57** —— CPU RX ring 读索引 = 写索引，环里没有待处理描述符

这说明：驱动把启动时残留的约 199 个描述符处理完并归还后，
**Runner 再没有往 CPU RX ring 投新的描述符**。

feed ring 补了缓冲也没用——因为 Runner 不投描述符，补的缓冲无人消费。

## 三、与原始 514 冻结的关系

原始现象 retok 卡在 514 = 512+2（feed ring 容量 512）。
现在 retok 卡在 199（不同数字，因为缓冲区池大小/配置变了）。
**本质是同一现象：可用缓冲耗尽后 Runner 停止投递。**

playbook 说根因是 feed 环没补 —— 但我 v1.0.9 补了 feed，refill 计数在涨，
仍然停。要么是补的 feed 描述符 Runner 不认（格式/索引问题），
要么是 Runner 侧另有使能条件。

## 四、playbook 内部的未解点

v1.0.10 注释明确写：

```
The hardware read pointer offset has NOT been located in the disassembly yet
```

即驱动无法判断 feed ring 是否被 Runner 消费，只能靠 inflight 上限防止写爆。
**这是 playbook 指定路径里唯一没被完全解析的环节**——
如果 feed ring 的读指针/写指针没正确推进，补进去的缓冲 Runner 看不到。

## 五、下一步（两个方向，都需谨慎）

方向 A（红线内，优先）：在 rdpa.ko 反汇编里**定位 feed ring 的读指针偏移**，
确认驱动推 write index 的方式（+0x06）是否正确、Runner 读的是哪个字段。
这是纯静态分析，不碰硬件。

方向 B（需批准）：加载 M2 微码替换 CFE 微码（M1_DECISION_TX_MICROCODE.md），
会写 TX 寄存器，需用户明确批准。

**先做方向 A**。

## 六、状态

M1 未闭环。驱动 RX 路径按 playbook 已完整实现，
瓶颈收敛到 feed ring 指针协议（playbook 自己标注的未解点）。

红线：未碰 mtd0/mtd2/TX 寄存器/PD FIFO/0xdfc/core3。
