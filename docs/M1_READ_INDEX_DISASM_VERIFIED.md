# READ INDEX 反汇编复核：用真实 rdpa.ko 验证 base[0] 写入

> 时间：2026-12-09
> 方法：CT210 上用 OpenWrt aarch64 objdump 反汇编哈希匹配的 rdpa.ko
> 证据等级：**强**（指令级，可复核）

---

## 一、样本一致性（三处哈希全同）

```
17d07cb5d3564c5fd0c78f58e4711690  /root/gpon/models/rdpa.ko
17d07cb5d3564c5fd0c78f58e4711690  /root/pon_p2/rdpa.ko
17d07cb5d3564c5fd0c78f58e4711690  本地 modules/rdpa.ko
```

与 docs/XRDP_514_Freeze_Disasm_Findings.md 记录的样本哈希一致。

## 二、逐条复核 0x7aeb8~0x7aed8

objdump 实际输出：

```
7aeb8: f9403483  ldr  x3, [x4, #104]    ; x3 = ring->base
7aebc: b9400881  ldr  w1, [x4, #8]      ; num_of_entries
7aec0: 79400062  ldrh w2, [x3]          ; base[0] 当前值（16位）
7aec4: 51000421  sub  w1, w1, #0x1      ; num_entries - 1
7aec8: dac00442  rev16 x2, x2           ; BE16 解码
7aecc: 0b2220e2  add  w2, w7, w2, uxth  ; accum_inc + base[0]
7aed0: 0a020021  and  w1, w1, w2        ; & (num_entries-1)
7aed4: dac00421  rev16 x1, x1           ; 转回 BE16
7aed8: 79000061  strh w1, [x3]          ; 写 READ INDEX 到 base[0]
```

**结论：文档记录准确。READ INDEX 确实写在 `ring->base[0]`，16 位 BE。**

## 三、对 M1 的意义

v1.0.21 的只读 RINGHDR 探针读的就是 base[0]（从 ring object ROBJ_BASE_PHYS 取 base）。
这次复核确认探针读的地址是对的。

驱动 `xrdp_rx_ridx_advance()` 从 v1.0.12 起只计数不写硬件；
若 base[0] 确实是 READ INDEX，则写入它是 playbook 未走完的最后一步。

但**写入前必须先实测 base[0] 的语义**——这正是 v1.0.21 只读探针的目的。
串口不在，实验仍阻塞。

## 四、诚实边界

这次复核只证明反汇编记录准确，不证明：
1. 驱动的 ring object base 字段就等于反汇编里的 ring->base（虽同名且地址值 0x0127e368 合理）
2. base[0] 当前是否真是 READ INDEX（需实机看它是否随 retok 变化）
3. 写入它能否解决 514 冻结（需 v1.0.22 实测）

## 五、红线

本次纯静态反汇编，未碰任何硬件、未写任何寄存器。
