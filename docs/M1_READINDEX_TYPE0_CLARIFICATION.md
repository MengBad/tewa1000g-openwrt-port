# M1 反汇编澄清：CPU RX ring (type=0) 的 READ INDEX 写在 +0x0C，不是 base[0]

> 时间：2026-12-09
> 方法：objdump 反汇编哈希匹配的 rdpa.ko（17d07cb5...），函数 rdp_cpu_ring_read_idx_ddr_sync @ 0x7acc8
> 证据等级：强（指令级）

---

## 一、关键：ring->type 决定写入路径

```
7ace8: ldrb w2, [x2, #20]      ; w2 = ring->type (offset 0x14)
7acf0: cmp w2, #0x1
7acf4: b.eq 7aea8              ; type==1 -> 走 base[0] 路径 (strh [x3])
7ad00: cbz w2, 7ad98           ; type==0 -> 走 +0x0C 路径
```

实测（v1.0.18 cpuring-obj）：**CPU RX ring type=0**。
所以 CPU RX ring **走 +0x0C 路径，不走 base[0]**。

这解释了 v1.0.21 为何看到 base[0] 恒为 0 —— 它读的是 type==1 才用的字段。
上一轮"base[0] 假设证伪"结论正确，但根因是 type 分支，不是"反汇编不适用"。

## 二、type==0 的 READ INDEX 写入指令

函数内所有 strh：
```
7ad7c: strh w1, [x3, #12]      ; ★ type==0 分支：写 ring+0x0C
7ae34: strh w6, [x3, x2]       ; type==0 另一路径：写地址表目标
7aed8: strh w1, [x3]           ; type==1 分支：base[0]（不适用于 CPU RX）
```

**v1.0.11 写 rx_ring+0x0C 方向是对的**，但实测失败
（ridx_head=0x012f ≠ rx_idx=58），原因见下。

## 三、v1.0.11 为何失败：地址空间混淆

反汇编里 x3 的来源：
```
7addc: add x3, x6, w4, uxtw #4   ; x3 = x6 + core*16
```
x6 来自 7adbc `ldr x6,[x10, w2, sxtw #3]` —— 从地址表读出的**内核虚拟地址**，
即 MMIO ring 头，不是 DRAM 里的 ring object。

v1.0.11 写的是 `priv->rx_ring + 0x0C`，而 priv->rx_ring 是 DRAM 映射
（0x0127e4c0）。**写错了地址空间**——应写 MMIO ring 头对应位置。

## 四、修正后的方向（v1.0.22 候选）

1. 找到 CPU RX ring 的 MMIO 头地址（x3 的值）
2. 到门槛（num_entries/4 = 256）时，按 7ae04-7ae18 算法算 BE16 值写入 [x3+#12]
3. 仍是二值判据：写后 ri 是否推进、retok 是否 > 9000

在拿到 x3 的实测值前**不写任何东西**（只读定位）。

## 五、不变的事实

- 13+ 假设已排除，问题在 Runner→CPU 投递
- UMAC 收包、Runner 执行、CPU 两环无持续投递
- 剩余：定位 MMIO ring 头 +0x0C，或加载自己的微码（M2，需批准）

## 六、红线

纯静态反汇编，未碰硬件。
