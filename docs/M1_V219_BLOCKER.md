# M1 v2.1.9 阻塞清单（精确到寄存器 / 函数名）

**日期**：2026-12-11
**触发**：铁律第 6 条 —— M1 `data_path_init` 已用尽 2 轮实质编译 + 实机验证，仍遇未公开硬件行为，停止并输出阻塞清单。
**设备状态**：已恢复原厂 OpenWrt 21.02.7（Linux `4.1.51`，`TEWA-OpenWrt` 提示符），mtd 布局完整。**零 flash 写入，零 mtd1/mtd2 触碰，零槽位切换。**

---

## 一、已闭环（有硬件实证，不再重做）

| 项 | 判据 | 证据 |
|---|---|---|
| Runner 微码真正写入 INST SRAM | `swap_match=8/8`，got/expect 逐字一致 | `INST@82c10000 after load: 16008006 000000fc 000000fc 24008006 -> OURS (bswapped)` |
| 微码写入的两个必要条件 | 缺一即失败 | ① `writeq` 64 位单次存储 ② 先清 `rnr_enable` bit0 |
| Runner core 在执行 | `PC_STS@5c` 持续递增 | `00001126 → 00001595 → 00001e55` |
| UBUS slave/master | 读回全部正确 | `VPB=82d00000/ffe00000 APB=82e00000/ffe00000`，`mstr0 en=00000001` |
| tuple 表 99.6% 覆盖 | `1121 replayed, 3 skipped (GPON fuse), 1 skipped (no window)` | 从 v2.1.8 的 466 条静默丢弃降到 1 条 |
| QM 复位 | assert=0 / release=`0x3fff` | `QM reset released before ucode load (rst=00003fff)` |

---

## 二、未闭环：数据面零流量（精确阻塞点）

### 阻塞点 1（首要）：SBPM 分配请求永不回复

```
XRDP HWSNAP SBPM alloc=000fc000 arply=00000000 gnrply=00004000 cnrply=00000000 frply=00000000
```

- 驱动向 `SBPM_BN_ALLOC`（`0x82d99004`）写入 `0x000fc000`（`SBPM_ALLOC_SA(30) << 14`）
- `SBPM_BN_ALLOC_RPLY`（`0x82d99008`）**永远读到 `0`**
- `gnrply`（`0x82d99028`）读回 `0x4000` —— 这是 CFE 遗留的静态值，不是对本次请求的响应
- 对照：`GTPKT` 冻结在 `0x0000da02`，与 ping 前完全一致，说明没有任何一帧被硬件发出

**结论**：SBPM 空闲链表从未初始化，分配器无 buffer 可发，因此请求被静默丢弃。

**缺失的调用**（rdpa.ko 地址已定位）：

```
ag_drv_sbpm_regs_init_free_list_set(core=0, bn_last=0x7ff, group=0, dir=0)
   @ rdpa.ko 0x10d5c0
   写入值 = (dir<<31) | (bn_last<<14) | (group<<30) | core
          = (0<<31) | (0x7ff<<14) | (0<<30) | 0
          = 0x01FFC000
   写入地址 = SBPM_REGS_ADDRS[0] + 0x00  →  0x82d99000
```

调用点：`_data_path_init` 的 `0x74c5c`（`bbh_tx_init` 之后）。

### 阻塞点 2：FPM 缓冲池未初始化

```
ag_drv_fpm_init_mem_set()   @ rdpa.ko 0xc5e30   调用点 0x73f10
ag_drv_fpm_init_mem_get()   @ rdpa.ko 0xc5eb8   调用点 0x73f20 / 0x73f5c（轮询至 0xf001 次）
ag_drv_fpm_pool1_en_set(1)  @ rdpa.ko 0xc5f38   调用点 0x73f80
```

厂商在此处插入 100 次 `__const_udelay(0x8958)` 的等待循环，说明 FPM 初始化有**明确的硬件就绪时延**，不是立即完成。当前驱动完全没有这段。

### 阻塞点 3：QM 未初始化

```
drv_qm_init                 @ rdpa.ko 0x8a900    —— 内部先调 ag_drv_qm_ubus_slave_set @ 0xe2ef8
ag_drv_qm_rnr_group_cfg_set × 8  @ rdpa.ko 0xe2408   调用点 0x745b4 / 0x745d8 / 0x745f8 …
drv_qm_system_init          @ rdpa.ko 0x89f40
drv_qm_update_queue_tables  @ rdpa.ko 0x89c60
```

`drv_qm_init` 内部把 6 个 UBUS slave 参数一次性写入 `0x82d00000 + 0x4000 = 0x82d04000`（`add x2, x2, #0x40, lsl #12` 后依次 `str` 到 `+0x04/+0x08/+0x0c/+0x10/+0x14/+0x18`）。**注意这与 v2.1.8 里手工写的 `0x82d98004..0x82d98010` 是两套不同寄存器**，v2.1.8 只做了后者。

### 阻塞点 4：BBH TX/RX 未初始化

```
bbh_rx_cfg   @ rdpa.ko 0x71cd8
bbh_tx_init  @ rdpa.ko 0x727c0   调用点 0x74c38（紧跟 SBPM free-list 之前）
```

`bbh_tx_init` 从 `.data` 的 `0x1f8` 偏移读 4 组 u16 门限并累加成 8 个 u16 表项写入栈结构，随后 `memset(0x118)` + 逐字段填充。这段是纯数据构造，需要按其布局还原。

### 阻塞点 5：UNIMAC 帧长未设置

```
ag_drv_unimac_rdp_rx_max_pkt_size_set
ag_drv_unimac_rdp_frm_len_set
ag_drv_unimac_misc_unimac_top_unimac_misc_unimac_ext_cfg1_set
```

当前 `UMAC_CMD=018000d7 MODE=00000039`，无法判断帧长是否已由 CFE 设定为 1500 以上。

### 阻塞点 6：Linux 自持 DMA ring 尚未建立

铁律第 2 条要求的 `dma_alloc_coherent` RX/TX ring 仍未落地。当前 RX 仍读 CFE 残留池：

```
drop_inval=16884   （每轮 +152，持续增长）
retbad=4  ri_stall=3
```

`0x0127e4c0` 是 CFE 残留环，铁律明确禁止在其上打补丁。

---

## 三、下一轮的最小可验证路径（建议顺序）

1. **只加 SBPM free-list 一行**：`writel(0x01FFC000, priv->sbpm + 0x00)`，在 `bbh_tx_init` 等价位置（即 tuple 回放之后、`rnr_enable` 恢复之前）。单变量验证 `SBPM arply` 是否开始变化。
2. 若 arply 开始响应，再加 FPM 三步（`init_mem_set` → 轮询 `init_mem_get` → `pool1_en_set`）。
3. 之后才是 QM 与 BBH。QM 的 UBUS 参数在 `0x82d04000`，不是 v2.1.8 写的 `0x82d98000`。
4. 每一步都必须先确认 `GTPKT` 是否开始递增 —— 那才是数据面唯一可信判据。

---

## 四、本轮证伪的假设（新增）

| # | 假设 | 证伪方式 |
|---|---|---|
| 12 | 补全 DTS 窗口即可让数据面起来 | v2.1.9 覆盖率达 99.6%，`GTPKT` 仍冻结 |
| 13 | `rnr_enable` 恢复后核会自动收包 | `PC_STS` 递增但 `GRPKT` 冻结在 `0000da3b` |

---

## 五、红线确认

- 未写 `mtd0` / `mtd1` / `mtd2`
- 未执行 `ubiformat`
- 未切换 CFE 启动槽
- 未触碰 `v9/v13`、`v5root`、`owrt_v9`、`opticaldetect`
- 13 MB 门禁未运行（前置条件不满足）
- `0x82db0000..0x82dbffff`（GPON TX）全程被硬熔断跳过，3 条 tuple 被主动丢弃
