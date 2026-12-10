# M1 v2.1.8 决定性突破：Runner 微码真正写入 INST SRAM

**日期**：2026-12-10
**结论**：`0x82c10000` INST SRAM 写入不生效的根因已定位并实测修复。**但数据面仍无流量**，M1 未闭环。
**设备状态**：已恢复原厂 OpenWrt 21.02.7（`4.1.51`），零 flash 写入，零变砖。

---

## 1. 结论先行

| 项 | 状态 | 证据 |
|---|---|---|
| INST SRAM 可写 | **闭环** | `swap_match=8/8`，got/expect 逐字一致 |
| 微码加载 | **闭环** | `INST@82c10000 after load: 16008006 ... -> OURS (bswapped)` |
| Runner core 在执行 | **闭环** | `PC_STS@5c` 持续递增 `00001126 → 00001aa2` |
| UBUS 配置 | **闭环** | `VPB=82d00000/ffe00000 APB=82e00000/ffe00000`，`mstr0 en=00000001` |
| eth0 数据面 | **未闭环** | `GRPKT/GTPKT` 冻结，ARP 不通，13MB 门禁未跑 |

---

## 2. 根因（两个独立条件，缺一不可）

### 2.1 主因：INST SRAM 是 64 位宽，必须一次 `writeq`

v2.1.7 及之前一直把每个 32 位指令字拆成两条 `iowrite32()`：

```c
iowrite32(__swab32(lo), mmio + inst_off + i);      /* 低半字 */
iowrite32(__swab32(hi), mmio + inst_off + i + 4);  /* 高半字 */
```

Runner 指令 SRAM 宽 64 位，半字写入永不提交，读回一直是 CFE 遗留的 `0x000000fc`（= NOP 的 bswap）。厂商 `drv_rnr_load_microcode`（rdpa.ko `0x8bc68`）反汇编为：

```
rev32 x1, x1              ; 对 64 位寄存器整体做 rev32
str   x1, [x3, w4, uxtw #3]   ; 一次 64 位存储
```

改为 `writeq()` 后实测通过：

```c
w = ((u64)__swab32(hi) << 32) | __swab32(lo);
writeq(w, mmio + inst_off + i);
```

### 2.2 前置条件：必须先停核（`RNR_REGS[core]+0x00` bit0 = 0）

CFE 交接时 `rnr_enable` 已经是 `0x0102bb01`（bit0 = 1，核在取指）。核正在执行时，硬件拒绝主机写 INST/CNTXT，但允许写 MEM 数据 SRAM —— 这正是 v2.1.8c 测到的非对称现象：

```
wrote a5a5c3c3 -> MEM0=a5a5c3c3   CNTXT0=a5a5c3c3   INST=000000fc
```

先 `writel(before & ~1u, RNR_REGS[0])` 停核，INST 立刻变可写：

```
rnr_enable core0 0102bb01 -> 0102bb00 (stopped before ucode)
SRAM probe INST@82c10000 wrote a5a5c3c3 11223344 read a5a5c3c3 11223344 -> WRITABLE
```

厂商顺序印证：`_data_path_init` 在**末尾**才调用 `ag_drv_rnr_regs_rnr_enable_set(core, 1)`，即 load_microcode 之后。

---

## 3. 关键实测证据（v2.1.8g，串口 dmesg 原文）

```
XR2: QM reset released before ucode load (rst=00003fff)
XR2: UBUS slave windows set (VPB=82d00000/ffe00000 APB=82e00000/ffe00000)
XR2: UBUS master enabled (mstr0 en=00000001)
XR2: rnr_enable core0 0102bb01 -> 0102bb00 (stopped before ucode)
XR2: SRAM probe INST@82c10000 wrote a5a5c3c3 11223344 read a5a5c3c3 11223344 -> WRITABLE
XR2: SRAM probe wrote a5a5c3c3 -> MEM0=a5a5c3c3 CNTXT0=a5a5c3c3 MEM1=a5a5c3c3
XR2: SRAM probe INST+8 w32 11223344 -> 11223344
XR2: SRAM probe INST+16 w64 -> a5a5c3c3 11223344
XR2: Runner microcode loaded for 8 cores (firmware from /lib/firmware/brcm)
XR2: INST@82c10000 after load: 16008006 000000fc 000000fc 24008006 -> OURS (bswapped)
XR2: rnr_enable restored 0102bb00 -> 0102bb01
XR2: datapath rebuilt from 1132 tuples
```

open 探针（核已在跑，读端口归核所有，故读到总线默认值，非加载失败）：

```
XRDP v1.0.18 INST@82c10000 got   : 000000fc 000000fc 000000fc 000000fc ...
XRDP v1.0.18 INST@82c10000 expect: 16008006 000000fc 000000fc 24008006 ...
```

Runner 确实在执行（`PC_STS` 递增）：

```
GCTRL=0102bb01 CWAKE=00000001 PCSTS=00001126
GCTRL=0102bb01 CWAKE=00000001 PCSTS=00001483
GCTRL=0102bb01 CWAKE=00000001 PCSTS=00001aa2
```

数据面冻结：

```
HWSNAP GRPKT=0000da3b GRBYT=01de9de0 ... GTPKT=0000da02 GTBYT=003680d6   (多次采样完全相同)
HWSNAP POLL rx_idx=0 retok=4 retbad=4 ... drop_inval=16732 badphys=0
SWEEP: no OWN position moved GTPKT on any of the 8 slots; the CPU-TX thread is not polling this ring
```

---

## 4. 已证伪假设（累计 11 个，勿重试）

| # | 假设 | 证伪方式 |
|---|---|---|
| 1 | 字节序错误 | bswap 算法本身正确，8/8 匹配 |
| 2 | 32 位 vs 64 位存储宽度 | **部分成立**：64 位才是正解，但单靠它不够 |
| 3 | 加载顺序（tuple 前/后） | v2.1.1 与 v2.1.7 顺序都试过，均失败 |
| 4 | Runner 未处于复位 | `rst=00003fff` 已释放，结果不变 |
| 5 | 写入后被覆写 | 同指针写后立即读仍是旧值 |
| 6 | 固件未打包进 initramfs | `request_firmware` 在 0.472 s 成功 |
| 7 | DTS 窗口太小 | 扩到 1 MB 后仍失败 |
| 8 | 映射重叠 | 改成单映射后仍失败 |
| 9 | WC 内存属性别名 | 去掉 WC 别名后仍失败 |
| 10 | UBUS 未配置 | **证伪**：VPB/APB/mstr 全部读回正确 |
| 11 | 复位门控 SRAM 写口 | 释放复位后仍不可写；真正门控是 `rnr_enable` |

---

## 5. 仍未闭环：数据面无流量

微码已在核内执行，但 `GRPKT/GTPKT` 完全冻结。剩余缺口（`_data_path_init` 中尚未移植的部分）：

1. `drv_qm_init`（rdpa.ko `0x8a900`）—— QM 队列管理器初始化，含 `ag_drv_qm_ubus_slave_set`
2. `ag_drv_qm_rnr_group_cfg_set` × 8 —— Runner 分组配置
3. `ag_drv_fpm_init_mem_set` / `pool1_en_set` —— FPM 缓冲池
4. `ag_drv_sbpm_regs_init_free_list_set` × 2 —— SBPM 空闲链表
5. `bbh_rx_cfg` / `bbh_tx_init` —— BBH 收发通道
6. `ag_drv_unimac_rdp_rx_max_pkt_size_set` / `frm_len_set` —— UNIMAC 帧长
7. Linux 自持 `dma_alloc_coherent` RX/TX ring（当前 RX 仍读 CFE 残留池，`drop_inval=16732`）

另需注意：`0x82c10000` 在核运行时不可由主机读回，任何"加载校验"必须在停核窗口内完成。

---

## 6. 本轮代码改动

`mainline_6.12_patches/0006-bcm6856-xrdp-eth-diagnostic-driver.patch`：
- `xr2_write_one_core_ucode()`：INST 改为 `writeq()` 一次 64 位写入
- `xr2_load_runner_ucode()`：新增 `rnr_regs` 参数，加载前清 `rnr_enable` bit0
- `xr2_restore_datapath()`：加载后恢复 `rnr_enable`；新增 SRAM 分区写读探针与加载后立即回读
- `MAPnamed()`：由数字索引改为 `platform_get_resource_byname()`

`mainline_6.12_patches/0004-arm64-dts-bcmbca-add-tewa-1000g.patch`：
- xrdp 节点扩为 6 个 reg 窗口（含 `ubus-mstr` 0x82d96000+0x2000、`ubus-slv` 0x82d98000+0x1000）

---

## 7. 未做（红线未触碰）

- 未写 `mtd0` / `mtd1` / `mtd2`
- 未执行 `ubiformat`
- 未切换 CFE 启动槽
- 未触碰 `v9/v13`、`v5root`、`owrt_v9`、`opticaldetect`
- 13 MB 门禁从未运行（前置条件不满足）
