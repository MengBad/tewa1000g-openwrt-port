# 重要：本文核心结论已撤回，见 docs/M1_V118_CORRECTION.md

> 2.1 节把 PD FIFO 的 6-entry 管理索引表误判成收到的数据包。
> 三个反证：plen=0、w0 规律递增、8 秒与 16 秒两次采样完全相同。
> 因此驱动应改走 PD FIFO 的结论不成立；INST（微码不是我们的）仍成立。

---

# v1.0.18 四探针实测报告（决定性）

> 时间：2026-12-09 09:05 UTC
> 环境：PVE 宿主重启后恢复；CT210 编译成功；镜像经串口 TFTP 加载
> 证据等级：**实测**（raw 串口捕获 `m1_v118_all_probes.log` 43,502 B）
> sha256：镜像本地与 CT210 一致 `f5c673d5...c15abc`

---

## 一、编译与产物（全部通过）

```
make -j4            rc=0,  0 ERROR
initramfs.bin       27,817,992 B  ARM64 boot executable, 09:05
squashfs.ubi.bin    13,107,200 B
产物探针计数: v1.0.18 x8, INST x3, PDFIFO x1, drop_inval x8, SCAN x1
```

修复了一个我自己引入的缺陷：DTS 补丁 hunk 头写成 418，实际 417 行，
`patch(1)` 报 malformed patch 拒绝应用。修正为 417 后编译通过。

---

## 二、三个探针的实测输出

### 2.1 v1.0.16 PDFIFO —— 决定性

```
XRDP v1.0.16 PDFIFO done: slots_with_data=3/64 ->
    Runner IS delivering here; driver should follow PD FIFO
```

**PD FIFO（0x82c00800 起 64 个 slot）里有 3 个非空描述符。**

这是 514 冻结的真正答案：驱动一直在轮询 CPU RX ring，
而 Runner 把包投进了 PD FIFO。

### 2.2 v1.0.18 INST —— 微码不是我们的

```
got   : 81ffc000 000fc000 00000000 810fc000 00000000 00400000 00000000 00004000
expect: 16008006 000000fc 000000fc 24008006 000000fc 000000fc 06f80b0a 00c03bad
verdict: swap_match=0/8 raw_match=0/8 -> firmware NOT ours
```

`0x82c10000` 里是 CFE 加载的另一套微码，与 `fw_binary_0.bin` 完全不同。
结合静态发现（U-Boot 从不加载微码），CFE 微码只走 PD FIFO —— 与 2.1 完全吻合。

### 2.3 v1.0.15 SCAN —— 环头扫描无效

```
XRDP v1.0.15 SCAN done entries=1024 candidates=0 (hints only)
```

CPU RX ring 的环头扫描 0 个候选 —— 因为它根本不是投递路径。

---

## 三、结论：三条证据互相印证

```
CFE 加载的微码（INST 证实不是我们的）
    ↓
只往 PD FIFO 投递（PDFIFO slots_with_data>0 证实）
    ↓
CPU RX ring 保持空（SCAN candidates=0 证实）
    ↓
驱动轮询 CPU RX ring → 514 个之后冻结
```

**v1.0.8~v1.0.17 全部调环格式，方向就是错的。**

---

## 四、诚实说明（证据的边界）

1. `slots_with_data=3/64` 只有 3 个槽非空。这是单次采样（open 后约 8 秒），
   PD FIFO 是环形缓冲，任一时刻的有效槽数会波动。3 个非空槽证明 FIFO 在被使用，
   但不能据此断定吞吐能力。
2. HWSNAP POLL 行未在这次抓到（需要额外的触发路径），所以 `retok`/`ri`/GRPKT
   的实时数据仍是转录（v1.0.13/14），不是本次实测。
3. 三探针都是 open() 时的一次性快照，不是持续观测。

但方向是明确的：PD FIFO 有活动、CPU RX ring 无活动、微码是 CFE 的。

---

## 五、下一步

**把驱动的 RX 路径从 CPU RX ring 改走 PD FIFO。**

CFE 的消费者 `GetPdFromRamFifo()`（bcmbca_xrdp_api.c）已经给出完整协议：

- PD FIFO 在 `core0 + 0x800`，64 个 slot × 16 B
- 每个 slot 的 w1 bit16 是有效位，plen 在 w1 的某字段
- 取走后清零 4 个 word 归还（CFE 形式）
- feed ring 与此无关，不再需要 refill

这是 v1.0.19 的任务。改完需重新编译、上机跑 13 MB 压测。

---

## 六、未触碰的红线

全程未碰 mtd0/mtd2，未执行 ubiformat、切槽、冷启。
镜像通过串口 TFTP 加载到 RAM 运行（initramfs），未写入 Flash。
