# v1.0.11 实测证伪：+0x0C 不是 DRAM 描述符表上的读索引

> 实测：2026-12-09，v1.0.11 initramfs 纯 RAM 上机
> 日志：`docs/logs/m1_v111_scp13mb.log`
> 结论：**v1.0.11 失败，且证伪了我自己上一轮的推断**

---

## 一、实测结果

```
[SCP] rc=1 elapsed=19.5s
client_loop: send disconnect: Connection reset
squashfs.ubi.bin.v111: Broken pipe
[SUMMARY] remote_sha_ok=False elapsed=19.5s scp_rc=1
```

四版连败：v1.0.8 19.2s / v1.0.9 20.3s / v1.0.10 19.3s / **v1.0.11 19.5s**。

---

## 二、新增计数器的实测值（决定性）

```
XRDP HWSNAP POLL rx_idx=58 retok=516 retbad=0 recycled=516 have_rest=1
  badphys=0 feed_ok=1 feed_refilled=516 feed_pushes=4 feed_wr=4
  ridx_push=2 ridx_accum=4 ridx_head=012f
```

### 2.1 写入确实发生了

`ridx_push=2` —— `xrdp_rx_ridx_advance()` 被调用了，并且成功推了 2 次硬件写。
（516 次消费 / 256 阈值 = 2 次，与阈值逻辑自洽）

### 2.2 但写入的值不对

`ridx_head=0x012f = 303`，而 `rx_idx = 58`。

推送时 `priv->rx_idx` 走的是 0→511→...（第 1 次推送应在 256 左右，第 2 次应在 512 左右），
读回来却是 303。**这说明读回的不是我刚写的值，而是那块地址上原本就有的别的东西。**

### 2.3 根因：地址空间完全搞错

| | 地址 | 空间 |
|---|---|---|
| 驱动 `rx_ring` | `0x0127e4c0` + offset | **DRAM**（devm_memremap 的 rx_pool 偏移） |
| rdpa 的 `ring_base` | `runner_core_addr[core] + table[core]` | **MMIO**（`0x82c00000` 附近） |

证据：

```
驱动 :292  #define RX_RING_PHYS      0x0127e4c0UL
驱动 :303  DTS reserves 0x011aa000..0x013c0000 no-map   <- DRAM
驱动 :222  #define RNR_MEM_CORE0_PHYS 0x82c00000UL        <- MMIO
驱动 :432  #define RNR_CFE_PD_FIFO   0x800                <- core0+0x800
```

我把 rdpa 在 **MMIO 0x82c00000 空间**上的读索引写进了 **DRAM 0x0127e4c0 空间**的描述符表里。
`rx_ring + 0x0C` 落在第 0 个描述符的中段（`0x0127e4cc`），写进去等于篡改了描述符内容，
Runner 看到的描述符被破坏，于是同样停止投递。

**这解释了为什么 `retok` 从 514 变成 516 然后照样冻住** —— 多了 2 个包，然后是同样的死法。

---

## 三、这轮证伪的价值

1. **排除了一个错误方向**：`+0x0C` 在 DRAM 描述符表上不是读索引。
2. **确认阈值逻辑本身没问题**：`ridx_push=2` 与 `516/256=2` 完全吻合，
   说明 `RX_RIDX_PUSH_EVERY = entries/4` 这个推导是对的。
3. **锁定了真正的缺口**：要写读索引，必须写到 **MMIO 0x82c00000 空间**，
   而不是 DRAM 描述符表。驱动目前**完全没有映射那块 MMIO 的环形头区域**。

---

## 四、下一步需要的证据

必须搞清楚：Runner 往 CPU 投递的这条环，其 **MMIO 头**在 `0x82c00000 + ?`。
候选：

- `0x82c00800`（`RNR_CFE_PD_FIFO`，PD FIFO 基址，驱动已知）
- `0x82c40780`（CFE CPU-TX ring，已知）
- 某个由 `RDD_CPU_RING_DESCRIPTORS_TABLE_ADDR_ARR` 决定的偏移

关键：`RDD_CPU_RING_DESCRIPTORS_TABLE_ADDR_ARR` 是 rdpa 的 `.data` 表，
在 `0x32890`（`XRDP_514_Freeze_Disasm_Findings.md` §2.1），运行时才填真实值。
**驱动必须在实机上把这张表读出来**，而不是继续猜。

---

## 五、停止规则

playbook §5.3：连续盲改上限 2 轮。
实际已 **4 轮**（v1.0.8 / 1.0.9 / 1.0.10 / 1.0.11）。

**v1.0.11 之后必须停止一切驱动写入型改动**，除非先在实机上只读拿到：
1. `RDD_CPU_RING_DESCRIPTORS_TABLE_ADDR_ARR[0..7]` 的实际值
2. `RDD_CPU_RING_DESCRIPTORS_TABLE_ADDR_ARR[0]` 与 `rx_ring` 的距离关系
3. 该 MMIO 头里 `+0x00 / +0x06 / +0x0C` 的原始值

在此之前，M1 保持未闭环。
