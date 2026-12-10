# M1 v2.0.0（XR2 datapath rebuild）硬墙阻塞清单 — 硬熔断停机报告

> 报告时间：2026-12-10 16:40 CST | 依据：playbook §5.3「防空转硬熔断」
> 结论：**M1 第 2 轮实质编译+实机验证已用完，仍未闭环。按铁律停止 M1 盲改，不再进行第 3 轮。**

---

## 一、两轮实质编译 + 实机验证记录（硬熔断计数已满）

| 轮次 | 编译 | 实机 | 结果 |
|---|---|---|---|
| 第 1 轮 | `make -j4 target/linux/compile` **FAIL**（RC=2） | 未上机 | 根因：补丁 hunk 头 `@@ -0,0 +1,4721 @@` 与实际 4742 行不符，`git apply` 截断 C 文件于 `free_netdev(ndev);`，缺 `}` → `expected declaration or statement at end of input`。已修 `+1,4742`，全 hunk 自检通过。 |
| 第 2 轮 | `make -j4 V=s target/linux/compile` **PASS**（RC=0，0 error，驱动 `.o` 261504 B @08:28:49）+ 完整镜像 RC=0（27817992 B @08:32:50，含 `v2.0.0` / `XR2: datapath rebuilt` 字符串） | 纯 RAM TFTP 引导 v2.0.0，驱动加载成功、**13MB scp 门禁未执行（SSH 不通）** | **FAIL**：`SSH never stable`；串口铁证见下。 |

---

## 二、实机铁证（`docs/logs/m1_v200_scp13mb.log`）

1. 引导完全成功：TFTP Image.v200(27817992 B)/dtb/uboot 全部 `loadb OK`，`[booti] launched`。
2. 驱动 v2.0.0 加载成功、零 Oops/零 panic：
   `XRDP eth0 opened (v2.0.0, BE descriptors, SBPM TX, xrdp_debug=0)`
3. eth0 被 br-lan 纳管、进 forwarding：`br-lan: port 1(eth0) ... entered forwarding state`。
4. **致命证据 A（Runner 微码不属于本驱动）**：
   ```
   XRDP v1.0.18 INST@82c10000 got   : 81ffc000 000fc000 00000000 810fc000 ...
   XRDP v1.0.18 INST@82c10000 expect: 16008006 000000fc 000000fc 24008006 ...
   XRDP v1.0.18 INST verdict: swap_match=0/8 raw_match=0/8 -> firmware NOT ours -- CFE loaded something else
   ```
5. **致命证据 B（TX 数据面无消费者）**：
   `XRDP v0.10 SWEEP: no OWN position moved GTPKT on any of the 8 slots; the CPU-TX thread is not polling this ring`
6. **致命证据 C（RX 交付路径无数据）**：
   `XRDP v1.0.16 PDFIFO done: slots_with_data=0/64 -> FIFO empty; delivery path is still the CPU RX ring`
7. 结果：eth0 无 IP 可达性，`ssh root@192.168.1.1` 连接超时，`ping 192.168.1.2` 无回包，**13,107,200 B scp -O 门禁未能启动**（前置 SSH 即失败）。

---

## 三、精确到寄存器 / 函数的阻塞点

| # | 阻塞项 | 精确位置 | 证据级别 | 说明 |
|---|---|---|---|---|
| B1 | **Runner 微码非本驱动加载** | `INST @ 0x82c10000`（core0 微码窗口，`rev32` 8B×8 抽样）；函数：`xr2_restore_datapath()`（`bcm6856_xrdp_eth.c`，本补丁 line ~4571）只回放 1132 条 MMIO tuple，**没有加载 Runner 14 核 INST/PRED 微码** | 实机串口（L24–L26） | `swap_match=0/8 raw_match=0/8`。`init_data[]` 只配寄存器，不含微码镜像；`rdp_core_to_image_map={0,3,2,1,4,5,6,6}` 的 INST/PRED 写入（`INST=0x82c10000+0x20000*i`）从未在 Linux 驱动中执行。Runner 跑的是 CFE 遗留的微码，其 RX/TX 环布局与本驱动不一致 → `firmware NOT ours`。 |
| B2 | **CPU-TX 环无消费者** | `BBH_TX`/PD ring `0x82c40780`（CFE 遗留）；函数 `xrdp_tx_probe_rings()` / `xrdp_tx_publish_cfe()`；`UNIMAC CMD @ 0x82da0008`、`UMC_CMD` bit | 实机串口（L27） | 8 槽 OWN sweep 全部不动 GTPKT。微码线程未运行 / 未指向本驱动的 TX 环。 |
| B3 | **RX 交付路径空** | CPU RX ring `0x0127e4c0`（`RX_RING_PHYS`）+ PD-FIFO（`0x82c0xxxx`）；函数 `bcm6856_xrdp_rx_scan()` / `xrdp_rx_resolve()` | 实机串口（L23） | `slots_with_data=0/64`。审计已确认本驱动 RX 环仍来自 CFE 残留池（`devm_memremap 0x011aa000` 内偏移），**不满足 playbook「Linux 自有 dma_alloc_coherent RX/TX ring」铁律**。 |
| B4 | **架构层未满足** | playbook §3.2-4 / 铁律 #2 | 静态审计（`m1-audit`） | `xr2_restore_datapath()` 只做 reset assert(0x82100004)→tuple 回放→release(0xffffffff)→CPU_WAKEUP(0x82d00004)，未分配 Linux 自有描述符环，未把 rx_scan/poll/feed 迁到新环。这是架构级缺口，非一行可修。 |

---

## 四、已排除 / 已修（非当前阻塞）

- ✅ 编译类：dangling `#include "xr2_init_data.h"`（已删）、op 解码错（op4=SLEEP/op5=SET_CORE_ADDR/op6=STOP/op7=MEMSET_ADAPTIVE_32，已按 vendor `access_logging.c` 修正）、MEMSET_32 size 单位（vendor 宏按 u32 元素数，已修）、hunk 行数头（4721→4742）、`devm_ioremap` 判错（保持 NULL 判据）。
- ✅ 红线类：5 个 TX 熔断寄存器（`TEN@0x82db0004`、`MISCAC2@0x82db00e0`、`FORCE_LBE@0x82db209c`、`GEARBOX_0@0x82db2004`、`EARLY_TXEN@0x82db2030`、`MISC_2@0x82db2048`、`MISC_3@0x82db204c`）全部 0 命中；新增 `0x82db0000–0x82dbffff` 硬过滤确保 ETH-only。
- ✅ 硬件安全：全程纯 RAM TFTP 引导，**零 flash 写入**（未执行 `ubiformat`、未碰 CFE `c` 切槽、未碰 `mtd0/mtd2`）。断电后设备已确认回原厂 OpenWrt 21.02.7（串口 login 正常、eth0 UP/100Mbps/bridge up），零变砖。

---

## 五、为什么这是「未公开硬件/微码硬墙」而非可继续调参

- 178 轮历史（`v1.0.4..v1.0.26`）已穷尽 CFE 残留环的所有微调，**全部证伪**；本轮按 playbook 唯一正解改用 vendor `init_data[]` 干净重建，仍卡在 Runner 微码归属（B1）。
- Runner 微码二进制由 Broadcom 私有工具链生成，仓库仅有寄存器日志 `init_data[]`（1132 条），**没有可重放的 INST/PRED 微码镜像**；`hardware/bcm6856_src/` 与 `uboot/net_port/` 均无 14 核微码 blob。要把微码在 Linux 侧重新加载，缺关键输入（微码 opcodes + runner image map 的实际内容）。
- 这是「缺未公开微码」的硬墙，符合 playbook §5.3 第 1 条「2 轮仍被硬件/未公开微码卡死立即停机」。

---

## 六、恢复与下一步（供用户决策，非本次继续动作）

1. **设备已恢复**：断电后回原厂 mtd2（OpenWrt 21.02.7），零 flash 改动、零变砖，已串口核实。
2. **M2/M3/M4 地基闭环不受影响**：M3 单测 23/166 全通过、M4 静态 READY + bash -n 6/6、M1 补丁编译 PASS、GPON 五重熔断全程锁死。
3. **M1 后续路线需用户拍板**（三选一，本次不擅自执行）：
   - A：获取 BCM6856 Runner 14 核微码二进制（INST/PRED opcodes）后，在 Linux 驱动实现 microcode loader，走真正的干净 ETH 数据面 —— 需外部输入。
   - B：接受 armvirt/QEMU 或 CFE 现有数据面跑上层 GPON 开源栈（M2/M3），M1 千兆 eth0 暂以现实链路速率降级 —— 违反满 MTU 硬判据，需用户书面豁免。
   - C：维持当前止损状态，M1 挂起，仅交付 M2/M3/M4 离线地基。
