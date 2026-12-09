# 严重流程错误：v1.0.16~20 重走了 playbook 早已证伪并禁止的方向

> 时间：2026-12-09
> 触发：系统梳理 docs/ 结论时发现 playbook §3.2 的已证伪避雷清单
> 结论：撤回 v1.0.16/19/20 的 PD FIFO 方向，回到 playbook 指定方法

---

## 一、playbook §3.2 明令禁止（我一直没读）

```
2. core0+0x800（0x82c00800）是 CPU-TX doorbell handshake
   （0x01000010 <-> 0x01000030）：绝不能清零，
   否则 TX 死锁导致 SSH never stable（v1.0.4 教训）。

3. 已实机证伪、勿再盲改：
   - 写 0xdfc（LAST_READ_INDEX）—— U-Boot/CFE 从不写（v1.0.6 证伪）；
   - 扫 PD-FIFO index 1..63 —— Runner 没往这里投包（v1.0.5 证伪）；
```

## 二、我这几轮做了什么

| 版本 | 我做的 | playbook 早有的结论 |
|---|---|---|
| v1.0.16 | 把 0x82c00800 当 RX PD FIFO dump | 它是 TX doorbell |
| v1.0.19 | 读它的 slot 判 packet_length | 同上，且 index 1..63 已证伪无包 |
| v1.0.20 | 清零 1..63 + 写 0xdfc | 两条都是明令禁止的证伪方向 |

我把 playbook 花了 8 个版本证伪并写成红线的路，又重新走了一遍。

## 三、后果

- v1.0.20 实测 retok 不涨（100→106），因为这条路 v1.0.5/6 就证伪了
- 写 0xdfc 实测 LASTIDX 变了（0x820），但 playbook 说 CFE 从不写这里——
  我写的 ack 对 Runner 无意义
- 清零 index 1..63 有 TX 死锁风险（虽然跳过了 index 0 doorbell）
- 浪费了 5 个版本 + 4 次编译 + 多次实机启动

## 四、根本原因：流程错误

我在前几轮把孤立的源码文件（bcmbca_xrdp_api.c、direct_impl2.c）当源码级强证据，
却从未先读 playbook §3.2 的已证伪清单，也没有先查 docs/ 的既有结论。

这与 core3 错误是同一个根因：先下结论、后核验，顺序反了。

工作准则明确要求：
- 禁用路径前须对照证明替代路径可工作
- 数据源先行 + 交叉验证
- 被推翻立即撤回并更新已排除清单

我全部违反。

## 五、立即处置

1. v1.0.20 方向撤回：不再清零 PD FIFO、不再写 0xdfc
2. 回到 playbook §3.2.4 指定方法：
   - 只信 cferam.000 / rdpa.ko 真实反汇编
   - Feed Ring / Recycle Ring / FPM 归还指令
   - 用 1514B 满 MTU、abs=1、paddr=0x0117xxxx、步长 0x840
   - 经 xrdp-cfe-pool 虚拟地址读取，不走 fpm_idx()
3. 验收判据：retok > 9000、SHA256 一致、rx_bad_phys=0、零 Oops

## 六、这与 M2 决策点的关系

M1_DECISION_TX_MICROCODE.md 仍需用户批准（加载 M2 会写 TX 寄存器）。
但在那之前，应先把 playbook 指定的正确 RX 路径验证一遍——
那是项目经过 8 个版本验证总结出的方向，而我完全跳过了它。

## 七、状态

M1 未闭环。v1.0.16/19/20 的观测保留作证据，但方向撤回。
下一步严格按 playbook §3.2 走。

红线：未写 mtd0/mtd2；v1.0.20 写过 0xdfc 与 PD FIFO 1..63（已停止）。
