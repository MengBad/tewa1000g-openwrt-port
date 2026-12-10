# M1 v2.2.0 / v2.2.1 两轮实测报告（硬熔断停机）

**日期**：2026-12-11
**触发**：用户批准的 v2.2.0 任务书规定"最多 2 轮实质编译+实机验证"，两轮已用尽，13 MB 门禁未通，停机。
**设备状态**：已恢复原厂 OpenWrt 21.02.7（Linux `4.1.51`，`TEWA-OpenWrt`）。**零 flash 写入，零 mtd0/mtd1/mtd2 触碰，零槽位切换。**

---

## 一、两轮结果总览

| 轮次 | 版本 | 构建 | 上机 | 13 MB 门禁 | 结论 |
|---|---|---|---|---|---|
| 1 | v2.2.0 | rc=0 | 是 | 未跑到 | 四块初始化全部执行，数据面仍不通 |
| 2 | v2.2.1 | rc=0（首次 ICE 后重编） | 是 | 未跑到 | **严重回归**，UBUS 路由被写坏 |

---

## 二、第 1 轮（v2.2.0）实测数据

串口 dmesg 原文：

```
XR2: FPM GLOBAL_CFG 00010000 -> 00010010 (init_mem set)
XR2: FPM init_mem ready after 100 waits (cfg=00010000)
XR2: FPM GLOBAL_CFG 00010000 -> 00010000 (pool1 enabled)
XR2: QM UBUS slv @82140000 VPB=deadbeaf/deadbeaf APB=deadbeaf/deadbeaf DQM=deadbeaf/deadbeaf
XR2: SBPM free list @82d99000 81ffc000 -> 81ffc000 (2047 bufs)
XR2: SBPM alloc=000fc000 rply=00000000 gnrply=00004000
XR2: BBH/UNIMAC CMD=018000d7 MODE=00000039
XR2: UNIMAC max_pkt=00000028 frm_len=00010003 (left as CFE set)
```

### 2.1 FPM —— 不需要编程（已证）

- 写 bit4 后读回 `00010010`，但 100 次轮询后**自动回落到 `00010000`** → bit4 是自清零命令位，硬件自己会清
- bit16（`pool1_en`）**进入时就已经是 1** → CFE 交接时池已使能
- 结论：FPM 三项在 BCM6856 上无需驱动介入，v2.2.1 已改为只读报告

### 2.2 QM —— 地址 `0x82140000` 不存在（已证伪）

六个字全部读回 `0xdeadbeaf`。这是 Broadcom 的未映射访问标记。`QM_BLOCK + 0x4000` 的推算对这颗芯片不成立。

### 2.3 SBPM —— 写入落地但分配器无回复（部分进展）

- 写 `0x01FFC000` 后读回 `0x81FFC000`：低位正确，**bit31 由硬件置上**（"free list valid"）→ 存储确实落地、块接受了它
- `BN_ALLOC_RPLY` 仍为 `0`
- **GTPKT 从 `0xda02` 变成 `0xda03`，GRPKT 同步 +1** → TX 通路能走通一帧，但只走一帧就冻结

### 2.4 数据面判据（全部未达）

```
ping 192.168.1.2 → 100% packet loss
GTPKT 冻结在 0xda03，GRPKT 冻结在 0xda3c
drop_inval=16748 持续增长
```

---

## 三、第 2 轮（v2.2.1）实测数据 —— 严重回归

按第 1 轮结论做了三处修正：QM 改指 `0x82d98000`（v2.1.8 已证明可读写的窗口）、FPM 改为只读、SBPM 补上 `init_free_list_get` 轮询与分配探针。

结果串口 dmesg 原文：

```
XRDP v1.0.16 PDFIFO slot63 VALID w0=deadbeaf w1=deadbeaf w2=deadbeaf w3=deadbeaf plen=12203
XRDP v1.0.16 PDFIFO done: slots_with_data=64/64 -> Runner IS delivering here; driver should follow PD FIFO
XRDP v1.0.18 INST@82c10000 got   : afbeadde afbeadde afbeadde afbeadde afbeadde afbeadde afbeadde afbeadde
XRDP v1.0.18 INST verdict: swap_match=0/8 raw_match=0/8 -> firmware NOT ours -- CFE loaded something else
XRDP v0.10 SWEEP: no OWN position moved GTPKT on any of the 8 slots
XRDP eth0 opened (v2.2.1, ...)
```

### 3.1 根因：往 `0x82d98000` 写 QM UBUS 参数把路由本身写坏了

- v2.1.8 的 `0x82d98004..0x82d98010` 写的是 **UBUS slave 窗口基址/掩码**（VPB base `0x82d00000` / APB base `0x82e00000`），这是**地址路由的根**
- v2.2.1 把 QM 的 `0x82140000/0x82100000/0x82180000` 写进同一组寄存器，等于**把 VPB/APB/DQM 三条路由整体改指向别处**
- 后果：`0x82c10000`（INST）不再经由原路由解码，读回 `0xafbeadde`（`deadbeaf` 的字节反转），PDFIFO 64 个槽全变 `deadbeaf`
- 微码 `swap_match` 从 8/8 掉到 0/8，v2.1.8/v2.1.9 的成果被这一处写入抵消

**这是一个已证伪的方向，不要再把任何 QM 参数写进 `0x82d98000`。**

### 3.2 这轮同时证明了一件事

`PDFIFO done: slots_with_data=64/64 -> Runner IS delivering here` —— 当路由被改坏、主机读到的全是 `deadbeaf` 时，PDFIFO 槽"看起来"全满。这说明 **PDFIFO 的 `deadbeaf` 读回值不是有效数据**，之前把 `slots_with_data=0/64` 当作"FIFO 空"的判断同样需要重新审视：两种极端都可能是未映射读数的假象。

---

## 四、13 MB 门禁状态

**从未运行。** 前置条件（`ping` 0% 丢包、`GTPKT` 递增）在两轮中均未满足，按红线不得进入 `scp`，更不得 `ubiformat`。

---

## 五、两轮累计确认的寄存器级事实

| 地址 | 结论 | 证据 |
|---|---|---|
| `0x82a00000` FPM | 存在，可读写，无需编程 | `GLOBAL_CFG=00010000`，bit16 已置 |
| `0x82140000` | **不存在** | 六字全 `deadbeaf` |
| `0x82d99000` SBPM | 存在，接受 free-list 写入 | `0x01FFC000` → `0x81FFC000` |
| `0x82d99004` BN_ALLOC | 写入被接受 | `alloc=000fc000` |
| `0x82d99008` BN_ALLOC_RPLY | 恒 0 | 两轮 1000+ 次轮询无回复 |
| `0x82d98000` UBUS SLV | **地址路由根，写坏即全盘失效** | v2.2.1 `swap_match` 8/8 → 0/8 |
| `0x82c10000` INST | 路由正常时可写可读 | v2.1.8/v2.1.9 的 8/8 |

---

## 六、剩余方向（供后续决策，均未验证）

1. **SBPM 分配器无回复**：`BN_ALLOC` 写入被接受、`RPLY` 恒 0。可能是 SBPM 需要先建立 buffer→PSRAM 映射（`0x82600000` PSRAM 窗口），也可能是 `SBPM_ALLOC_SA=30` 这个 source-agent 编号对 ETH-only 场景不成立。**尚未证实。**
2. **QM 真实地址未知**：`0x82140000` 已证伪，`0x82d98000` 已证伪（会破坏路由）。需要从 rdpa.ko 的 `QM_ADDRS` 使用点重新反推，不能再猜。
3. **Linux 自持 `dma_alloc_coherent` ring** 仍未落地，铁律第 2 条的核心要求未完成。
4. **PDFIFO 判据需重新设计**：`deadbeaf` 两种极端都会污染 `slots_with_data` 计数。

---

## 七、红线确认

- 未写 `mtd0` / `mtd1` / `mtd2`，未执行 `ubiformat`，未切换 CFE 槽位
- 未触碰 `v9/v13`、`v5root`、`owrt_v9`、`opticaldetect`
- `0x82db0000..0x82dbffff`（GPON TX）全程硬熔断，tuple 回放主动丢弃 3 条
- 未提交任何二进制；CT 210 全程 `make -j4`
