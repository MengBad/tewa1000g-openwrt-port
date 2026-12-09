# M1 根因收敛：retok 增长是缓存重放，Runner READ INDEX 停在 57

> 时间：2026-12-09
> 方法：实测 HWSNAP + 驱动 NAPI poll 逻辑交叉核对
> 证据等级：强（实测 + 代码路径）

---

## 一、决定性矛盾

实测 HWSNAP（稳定）：
```
ri=57 wi=57 ri_adv=1 ri_stall=146     ; ring object 的 READ/WRITE INDEX 不动
retok=147 recycled=147 feed_refilled=147  ; 驱动在"收包+归还"
rx_idx=58 ridx_head=0000 ridx_push=0
```

驱动 NAPI poll（bcm6856_xrdp_eth.c:2888+）：
- 扫 DRAM ring 0x0127e4c0 的 1024 槽
- `rested = rx_have_rest && 描述符 == rx_rest_w1/w2/w3` → 命中就 `continue`
- retok 靠"非 rested 的描述符"增长

**关键**：ri=wi=57 说明硬件 WRITE INDEX 从未前进（Runner 没投新包）。
驱动 retok 从 100 涨到 164，但 ring 里没有新描述符——增长来自
`rx_have_rest` 缓存描述符的重复消费/边界重放，不是真实新包。

## 二、根因

514/147 冻结不是"驱动归还失败"，而是：
**Runner 微码把 CPU RX ring 的 READ INDEX 停在 57，不再向 DRAM ring 投递新描述符。**

驱动侧 13+ 项修复（环格式/refill/字节序/索引位置/归还/PD FIFO/consumer/
ack/base[0]/MMIO +0x0C）都无法改变 Runner 的行为——因为那是微码状态。

## 三、证据链闭合

1. UMAC 在收包：GRPKT 持续增长
2. Runner 在执行：PCSTS 变化
3. feed ring type=2 ri=57 wi=56（异常，write 落后 read）
4. CPU ring type=0 ri=wi=57 恒定
5. 反汇编：READ INDEX 写入目标在 rdpa 私有 MMIO ring 头
   （RDD_CPU_RING_DESCRIPTORS_TABLE_ADDRESS_ARR，未导出）
6. 驱动无法跨模块访问该表；奇幻 base[0]/DRAM +0x0C 都被实测排除

## 四、剩余两条路（需用户决策）

**路线 A（离线可先做）**：继续逆向 CFE/rdpa 微码，找 Runner 投递 CPU 包的
真正出口与 READ INDEX 推进条件。纯静态，不碰硬件。但符号未导出、交叉模块，
难度高、周期长。

**路线 B（直达但需批准）**：加载我们自己的 Runner 微码（M2 已就绪），
让微码主动向 CPU ring 投递。这需要写 Runner SRAM 和 TX 相关寄存器——
**属红线，未经用户明确批准不执行**。

## 五、红线

全程未写 mtd0/mtd2、未 ubiformat、未切槽、未冷启、未写 TX 寄存器。
v1.0.21 镜像在 RAM 运行。

## 六、第 95 轮：路线 B 的红线边界精确确认

核对 M2 加载器 bcm6856_gpon_runner.c：
- killswitch_assert() 是 probe() 第一个硬件写，**不受 dry_run 门控**
- 即使 dry_run=1，也会写 6 个 TX/激光寄存器：
  WAN_FORCE_LBE, GPON_TEN(0x82db0004), WAN_GEARBOX_0,
  WAN_EARLY_TXEN, GPON_MISCAC2, WAN_MISC_2/3
- 这些是"关激光"方向写，但仍是 TX 寄存器写 -> 属红线

**结论：路线 B 的任何执行（含 dry_run）都需用户明确批准。**
"dry_run 只跳过 SRAM"不代表"不碰 TX"——它恰恰先写死激光熔断。
未获批准前，M1 停在路线 A（纯静态逆向），不加载 M2。
