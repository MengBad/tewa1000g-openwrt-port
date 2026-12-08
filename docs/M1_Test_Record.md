# M1 实测记录（截至 2026-12-09 06:50）

> 四版全部失败，每版都拿到新的证伪证据。这是真实进度记录，不是美化版。

---

## 一、四版对照

| 版本 | 改动 | scp 结果 | 断流 | 关键发现 |
|---|---|---|---|---|
| v1.0.8 | 修 SBPM BN 泄漏 | FAIL | 19.2 s | 泄漏是真 bug，但不是主因 |
| v1.0.9 | 新增 feed ring refill | FAIL | 20.3 s | refill 跑了但没用 |
| v1.0.10 | 修 D1/D2/D3 字节序等 | FAIL | 19.3 s | `feed_refilled=514` 证明 refill 在跑，`retok` 仍冻 |
| v1.0.11 | 新增 CPU RX READ INDEX 推进 | FAIL | 19.5 s | `ridx_push=2` 证明写了，但 `ridx_head=0x012f` ≠ `rx_idx=58` |

日志：`docs/logs/m1_v109_scp13mb.log`、`m1_v109_wedge_serial.log`、`m1_v110_scp13mb.log`、`m1_v111_scp13mb.log`

---

## 二、v1.0.11 的关键证伪（最有价值的一次）

### 2.1 实测计数器

```
rx_idx=58  retok=516  recycled=516  have_rest=1  badphys=0
feed_ok=1  feed_refilled=516  feed_pushes=4  feed_wr=4
ridx_push=2  ridx_accum=4  ridx_head=012f
```

### 2.2 两个数字互相矛盾

- `ridx_push=2`：写入确实发生（516 次消费 / 256 阈值 = 2 次，逻辑自洽）
- `ridx_head=0x012f = 303`：读回值，但 `rx_idx` 只有 58

**如果我写进去的是 `rx_idx`，读回就该接近推送时刻的值（256 或 512），不可能是 303。**

### 2.3 根因：地址空间搞错

```
驱动 rx_ring  = 0x0127e4c0 + off   <- DRAM（devm_memremap 的 rx_pool 偏移）
rdpa ring_base = 0x82c00000 + off  <- MMIO
```

`rx_ring + 0x0C` = `0x0127e4cc`，这是**第 0 个描述符的中段**。
我把 MMIO 的读索引写进了 DRAM 的描述符表，直接篡改了描述符内容。

这就是为什么 `retok` 从 514 只涨到 516 就继续冻 —— 多收了 2 个包，然后被破坏的描述符彻底堵死。

---

## 三、已被证伪的方向（不要重走）

| 方向 | 证伪版本 | 证据 |
|---|---|---|
| 写 `0xdfc`（LAST_READ_INDEX） | v1.0.6 | U-Boot/CFE 从不写此寄存器 |
| 扫 PD-FIFO index 1..63 | v1.0.5 | Runner 不往这里投包 |
| `rest_w0` 四字比对 | v1.0.7 | 破坏 SSH 握手 |
| SBPM TX 泄漏 | v1.0.8 | 修了仍卡 514 |
| feed ring refill（含 D1/D2/D3 修正） | v1.0.9 / v1.0.10 | `feed_refilled=514` 但 `retok` 不动 |
| **`rx_ring + 0x0C` 当读索引** | **v1.0.11** | **`ridx_head=0x012f` ≠ `rx_idx=58`，地址空间错** |

---

## 四、v1.0.12 的方向：只读探测，不再猜

v1.0.12 **不写任何东西**，只在 open 时 dump Runner MMIO 候选环形头：

```
0x82c00000 + { 0x000, 0x800, 0x900, 0xC00, 0x1000 }
每个读 8 个 16 位大端字
```

目的：让真实硬件告诉我们
1. 哪一段是 CPU RX 环的 MMIO 头
2. 该头里 `+0x00 / +0x06 / +0x0C` 的实际值
3. `num_entries` 是否等于驱动的 1024

拿到这些之后，才有资格谈「往哪里写读索引」。

---

## 五、停止规则状态

playbook §5.3 规定连续盲改上限 2 轮。
实际已 4 轮写入型改动（v1.0.8~v1.0.11）**全部失败**。

v1.0.12 起**转为只读探测**，符合停止规则精神：
在拿到新的硬件观测证据前，不再做任何写入型驱动改动。

---

## 六、M1 状态

**未闭环。** 13 MB 满 MTU 单次 scp 尚未通关一次。
因此：
- 未执行 `ubiformat /dev/mtd1`
- 未切槽（CFE `c`）
- 未做冷启验机
- `mtd0` / `mtd2` 全程未触碰
