# 真正的缺口：驱动从不写 ring->base[0] 的 READ INDEX（反汇编铁证）

> 时间：2026-12-09
> 来源：docs/XRDP_514_Freeze_Disasm_Findings.md §2.6（rdpa.ko 反汇编铁证）
> 证据等级：强（指令级反汇编）+ 驱动源码交叉核对

---

## 一、反汇编铁证：原厂怎么写 READ INDEX

rdp_cpu_ring_read_idx_ddr_sync @ 0x7acc8：

```
7aeb8: ldr x3, [x4, #104]     ; x3 = ring->base（虚拟地址）
7aebc: ldr w1, [x4, #8]       ; num_of_entries
7aec0: ldrh w2, [x3]          ; base[0] 当前值
7aec8: rev16 x2, x2           ; 16 位 BE 解码
7aecc: add w2, w7, w2, uxth   ; accum_inc + base[0]
7aed0: and w1, w1, w2         ; & (num_entries-1)
7aed4: rev16 x1, x1           ; 转回 16 位 BE
7aed8: strh w1, [x3]          ; ★ 写 READ INDEX 到 base[0]
```

另一条 rdp_cpu_ring_read_packet_refill @ 0x79d10：
`strh w7, [x5, x2]` —— 同样写到 ring->base + 表偏移。

**结论：READ INDEX 写在 `ring->base[0]`（16 位 BE），触发条件是 accum_inc 达到 num_entries/4。**

## 二、CPU RX ring 的实际 base

探针实测（v1.0.18）：
```
cpuring-obj@0116c0b8: entries=1024 esz=16 type=0
                     mem=0127e4c0 base=0127e368 ri=57 wi=57
```

所以 READ INDEX 应写到 **`base[0] = 0x0127e368`**（不是描述符数组 mem=0x0127e4c0）。

## 三、驱动做了什么（缺口）

xrdp_rx_ridx_advance()（v1.0.12 起被改成只读）：
```c
/* v1.0.12: read-only. Never write into rx_ring -- it is DRAM and
 * +0x0C lands inside descriptor 0. Just count transitions. */
if (++priv->rx_ridx_accum < RX_RIDX_PUSH_EVERY)  // = 256
    return;
priv->rx_ridx_head = priv->rx_idx;   // 只记软件变量
priv->rx_ridx_pushes++;
priv->rx_ridx_accum = 0;
```

**门槛 256 算对了（1024>>2），但到门槛后只更新软件变量，从没有 writew 到硬件 base[0]。**

实测印证：`ridx_push=1`（计数到了）、`ridx_head=0000`，但 Runner 的 read_idx 不推进。

## 四、为什么之前写 0x0C 失败（v1.0.11）

v1.0.11 写的是 `priv->rx_ring + 0x0C` = `0x0127e4c0 + 0x0C` = `0x0127e4cc`，
即描述符数组 mem 的中间——**完全写错地址**。
正确地址是 `base[0] = 0x0127e368`，两者相差 344 字节（0x158）。

这个 344 字节缺口在 M1_Gap344_Analysis.md 里早就记录了，
但当时没把它和反汇编的 ring->base[0] 联系起来。

## 五、这与 playbook 的关系

playbook §3.2 说写 0xdfc 证伪——那是 RDD_CPU_RX_LAST_READ_INDEX，
与这里的 ring->base[0] READ INDEX **不是同一个东西**。
两者都叫 read index，但一个是 Runner core 寄存器，一个是 ring 结构的成员。

v1.0.6 把 0xdfc 和 feed ring 一起证伪时，可能误伤了 base[0] 这条真正的路径。

## 六、红线内的修复（v1.0.21）

修改 xrdp_rx_ridx_advance()：到门槛时，按反汇编把结果写回 base[0]：

```c
old = readw(base) 经 BE16 解码;
new = ((accum_inc + old) & (entries-1)) 转回 BE16;
writew(new, base);      // base = 0x0127e368，需经 cfe_pool 映射
```

其中 base 地址从 ring object 的 ROBJ_BASE_PHYS(0x28) 字段读，
或直接 ioremap 0x0127e368（落在 xrdp-cfe-pool 16MiB 范围内）。

**不写 TX 寄存器、不碰 PD FIFO、不写 0xdfc、不碰 mtd**——纯 DRAM 环头写入，红线内。

## 七、二值判据

修好后跑 13MB scp：

| 指标 | 修复有效 | 无效 |
|---|---|---|
| ri（Runner 写索引） | 持续增长 | 仍停在 57 |
| retok | > 9000 | 仍在 100~199 |
| scp 退出码 | 0 | 255 |
| rx_bad_phys | 0 | — |

## 八、不确定性

这是基于反汇编的推断，仍有风险：
1. ring->base 在反汇编里是虚拟地址，驱动侧对应的映射需确认
2. accum_inc 的初值和 16 位回绕细节需与 7acc8 完全对齐
3. 之前 v1.0.11 写 0x0C 失败，教训是必须先确认地址

所以 v1.0.21 应先加**只读探针**确认 base[0] 的当前值及其随 retok 的变化，
再决定是否写入。不直接盲写。

## 九、状态

M1 未闭环。这是 playbook 内部未解点被反汇编解答后的明确方向。
红线未碰。
