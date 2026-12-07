# BCM6856 (TEWA-1000G) GPON 黑盒拆解侦察报告

> 里程碑 3E · 目标：把 BCM6856 的 GPON 子系统从"原厂闭源黑盒"拆到"寄存器可枚举、微码可提取、O1→O2 可重写"的工程量级。
> 所有数据来自**离线静态析取**：原厂 4.1.51 `.ko` 的 `.data`/`.rodata` 描述符表 + Broadcom GPL 头文件 + 原厂 rootfs 备份。
> **未触碰 COM3，未重启/写入光猫，未做任何 Flash 操作。**

---

## 0. 核心结论（先看这 8 条）

| # | 结论 | 依据 |
|---|---|---|
| 1 | **GPON MAC 完整寄存器窗口 = `0x82db0000–0x82db1bff`**（7 KB），TX 侧 `0x0000–0x0aff`，GTC/RX 侧 `0x1000–0x1bff`，全部**32-bit 对齐**（`readl/writel`，`ru_reg_rec.addr` 为块内字节偏移，`ru_reg_rec.index` 只是序号，**不是偏移**） | `gponstack.ko` 20 个 `*_ADDRS` 基址 + 151 个 `*_REG` 描述符 + aarch64 反汇编实测 |
| 2 | **WAN TOP / Gearbox / SerDes 窗口 = `0x82db2000–0x82db20ff`**，`WAN_PHYS_BASE=0x82db2000` size `0x1000` | `6856_map_part.h:213` + `bcm_pondrv.ko` 13 个 `*_ADDRS` |
| 3 | **TX 门控有三级硬件开关，全部可独立强制关断** → RX-only 可做到"任何上层误写都无法发光" | `FORCE_LBE_CONTROL`(0x82db209c) / `TEN`(**0x82db0004**) / `GEARBOX_0`(0x82db2004) |
| 4 | **Runner PON 微码可 100% 提取**：`rdpa.ko` 内 7×`fw_binary_N`（各 32,768 B）+ 7×`fw_predict_N`（各 1,024 B），已给出精确 file offset 与 md5 | `rdpa.ko` 符号表 + `.data` 实测 |
| 5 | **`bcmgpon.ko` 不直接碰任何寄存器**（无一个 `0x8xxxxxxx` 立即数）→ 全部经 `rdpa_*`/`bdmf_*` 抽象下发 | 193 KB `.text` 全量立即数扫描 |
| 6 | **GPON 状态机 O1–O7 完整可读**（O1 1680 B / O2 3080 B / O3 3772 B / O4 4424 B / O5 5828 B / O6 2280 B / O7 824 B）→ O1→O2 只需重写 3+4 个事件处理 | `gponstack.ko` 43 个 `p_sm_*` 符号 |
| 7 | **主线 6.12 的最小 ABI 契约是 91 个符号**（BDMF 队列/任务/锁 + PMD + GPIO），不是 5000 个 | `nm -u gponstack.ko` |
| 8 | 原厂 PON IRQ 128–136 **在观测启动里从未注册**（`/proc/interrupts` 缺失），只有 137/138/139 = XGTX0/1 + XGRX 存在且计数 0 | `hardware/interrupts.txt` |

---

## 1. 第一项：原厂 4.1.51 PON 二进制资产全盘点

### 1.1 内核模块（`/lib/modules/4.1.51/extra/`，全部 `ELF64 REL AArch64`，`vermagic=4.1.51 SMP preempt mod_unload aarch64`）

| 模块 | 字节数 | depends |
|---|---:|---|
| `rdpa.ko` | 5,271,304 | bdmf, rdpa_gpl, bcm_pondrv |
| `slicslac.ko` | 1,313,328 | — |
| `gponstack.ko` | 1,036,048 | bcm_pondrv, bdmf, pmd |
| `ngponstack.ko` | 844,664 | bcm_pondrv, bdmf, pmd |
| `dhd.ko` | 799,880 | bdmf, rdpa_gpl, wlcsm, bcmmcast, wfd, wlemf |
| `bcm_pondrv.ko` | 392,840 | bdmf |
| `bdmf.ko` | 336,800 | — |
| **`bcmgpon.ko`** | **295,904** | bdmf, rdpa_gpl, bcm_enet, pmd, gponstack, rdpa, rdpa_gpl_ext, bcm_pondrv |
| `pktflow.ko` | 250,632 | — |
| `rdpa_cmd.ko` | 199,008 | bdmf, rdpa_mw, rdpa_gpl, rdpa_gpl_ext |
| `bcmvlan.ko` | 168,696 | bcm_enet, rdpa_mw |
| `bcm_enet.ko` | 152,064 | bdmf, rdpa_gpl |
| `wlemf.ko` | 116,920 | — |
| `bcmmcast.ko` | 94,840 | — |
| `dsphal.ko` | 90,792 | — |
| `rdpa_usr.ko` | 90,696 | bdmf, rdpa_gpl |
| `pmd.ko` | 78,552 | bcm_pondrv |
| `rdpa_gpl.ko` | 66,552 | bdmf |
| `rdpa_mw.ko` | 65,176 | bdmf, rdpa_gpl, bcm_pondrv |
| `pktrunner.ko` | 57,488 | rdpa_gpl, rdpa_mw, bdmf, pktflow |
| `bcm_enet_ingress.ko` | 54,488 | bdmf, rdpa_gpl |
| `bcm_pcie_hcd.ko` | 50,952 | — |
| `wfd.ko` | 36,672 | — |
| `wlct.ko` | 36,520 | — |
| `i2s.ko` | 19,528 | — |
| `bcmbrfp.ko` | 16,192 | bdmf, rdpa_gpl, rdpa_mw |
| `wlcsm.ko` | 14,904 | — |
| `maxnet.ko` | 14,368 | nf_conntrack, nf_nat |
| `wantypedet.ko` | 13,312 | bcm_pondrv |
| **`laser_dev.ko`** | **10,424** | — |
| `bcm_usb.ko` | 9,320 | — |
| `pwrmngtd.ko` | 8,720 | — |
| `redirect.ko` | 8,048 | — |
| `chipinfo.ko` | 5,072 | — |
| `rdpa_gpl_ext.ko` | 4,856 | — |

> 注：`modules/README.md` 与 `docs/GPON移植计划.md` 里 `rdpa/bdmf/pktrunner/pktflow` 的旧大小记载有误，**以本表实测为准**。

**关键路径（证明"GPON 三件套"分层）**：

```
bcmgpon.ko  ←── 最高层：OMCI/PLOAM 字符设备、BDMF 属性集（无寄存器操作）
   ├── gponstack.ko  ←── GTC 层 + O1–O7 状态机 + GPON MAC 寄存器表（真正的寄存器层）
   ├── rdpa.ko       ←── Runner 核心驱动 + 7 份 PON 微码 + BBH 表描述符
   └── bcm_pondrv.ko ←── WAN TOP / SerDes / Gearbox / TXEN / LBE（物理层门控）
        └── pmd.ko    ←── 光模块（SFP A0h/A2h EEPROM、PMD mailbox）
             └── laser_dev.ko ←── 纯 I2C→/dev/laser_dev 壳
```

原厂源码路径字符串（`bcmgpon.ko` 内）：
```
../../bcmdrivers/broadcom/char/gpon/bcm96856/gpon_driver/{bcm_omci.c,bcm_omciUsr.c,
bcm_ploam.c,bcm_ploamAlarm.c,bcm_ploamEvent.c,bcm_ploamPortCtrl.c,bcm_ploamUsr.c}
../../bcmdrivers/broadcom/char/gpon/bcm96856/stack/gpon/state_machine/{gpon_cfg.c,gpon_db.c,
gpon_ind_task.c,gpon_isr.c,gpon_sm.c,gpon_stat.c}
../../bcmdrivers/broadcom/char/gpon/bcm96856/stack/ngpon/state_machine/{ngpon_cfg.c,
ngpon_ind_task.c,ngpon_isr.c,ngpon_sm.c,ngpon_tuning.c}
```
→ 平台工程名 `gponct10g`，源码树 `bcmdrivers/broadcom/char/gpon/bcm96856/`。

### 1.2 用户态程序（原厂 `rootfs_orig`）

| 路径 | 字节数 | MD5 | 作用 |
|---|---:|---|---|
| `bin/omcid` | 2,741,212 | `1618f070c03652d9393e25c087644064` | **OMCI 主程序**，直接对话 `/dev/bcm_omci` |
| `bin/gponctl` | 72,244 | `ebee88159bbfd1848009f90580fa640b` | PLOAM/GEM/T-CONT 命令行，对话 `/dev/bcm_ploam`、`/dev/bcm_user_ploam` |
| `bin/gpond` | 9,744 | `f87ea73d6fe6fcf2d529fc2908765545` | GPON 守护 |
| `bin/gponif` | 9,960 | `65f02cf487dd5c986cfc3b9970865885` | GPON 接口辅助 |
| `bin/omcipmdrvctl` | 19,260 | `dcd16063365a990e324ae68752fa83da` | OMCI PM 驱动控制 |
| `bin/ponstat` | 6 | `5125b518cb832195ebadd1f3a66f459f` | 软链接（`cqct_ponstat`/`ct_getPonStat`/`gdct_ponstat`/`ynct_ponstat` 同 6 B 同 md5） |
| `lib/libomci_core.so` | 488,656 | `01496fbada49f16aa24410b4e76ccf24` | OMCI 核心（ME 表） |
| `lib/libomci.so` | 63,252 | `8902d99bde59c8038b45a4ef3d0bc4f3` | OMCI 主库 |
| `lib/libomci_cms.so` | 42,776 | `e3664688fa2bf1a0a70e9366ba58ddc5` | CMS 对接 |
| `lib/libomciutil.so` | 22,096 | `5f49a2b3c7a2283d30098364099beba0` | 工具 |
| `lib/libgponctl.so` | 17,708 | `42d0b8b3270654bb068ac4b792d485c7` | **118 个 `gponCtl_*` API** |
| `lib/libgponif.so` | 9,540 | `b289defe25546bc29294cbf1cbefec77` | 接口层 |
| `lib/libomcipm_drv.so` | 9,564 | `38a446b2b1ca40fb5a4a6a22fbf63fe1` | PM 驱动 |

**字符设备节点（`gponctl` / `libgponctl.so` strings 实测）**：
```
/dev/bcm_omci          ← OMCI 通道（omcid 用）
/dev/bcm_ploam         ← PLOAM 控制通道（gponctl 用）
/dev/bcm_user_ploam    ← 用户态 PLOAM 收发（gponctl 用）
/dev/laser_dev         ← 光模块 I2C 通道（laser_dev.ko）
```

**`libgponctl.so` 的 118 个 `gponCtl_*`（节选，构成完整的软件可编程面）**：
```
gponCtl_configGemPort / deconfigGemPort / enableGemPort / getGemPort
gponCtl_configTcontAllocId / deconfigTcontAllocId / getAllocIds
gponCtl_cfgQueueTcontMap / decfgQueueTcontMap
gponCtl_cfgTcontSchdPolicy / decfgTcontSchdPolicy
gponCtl_cfgUsShaper / decfgUsShaper / configUsQos / deconfigUsQos
gponCtl_configDsGemPortEncryptionByID / ByIX / getEncryptionKey / getEncryptStateUpdate
gponCtl_getAlarmStatus / getEventStatus / getControlStates / getFecMode / getFecCounters
gponCtl_getGemBlockLength / getGemPortCounters / generatePrbsSequence
gponCtl_cfgOmciMirror / testMode ★
```
`gponctl` 里的激光测试入口（**这是原厂唯一"手动点灯"路径，Phase 1 绝对禁用**）：
```
Start gpon test mode(laser on).
Stop  gpon test mode(laser on).
[ERROR %s] %-10s,%d: can not turn on  laser in CTC testMode: err %d
[ERROR %s] %-10s,%d: can not turn off laser in CTC testMode: err %d
```
对应 `bcmgpon.ko` 的 `bcm_ploamSetLonglaser`（0x38）+ `g_laserTestMode` + `ploamIOCgenPrbs`。
→ **结论：Phase 1 绝不能让 `gponctl testMode` 可达，且必须在 WAN TOP 层用 `FORCE_LBE` 硬锁，而不是只靠不调用这些 ioctl。**

---

## 2. 第二项：XRDP PON Runner 微码定位

### 2.1 微码表（`rdpa.ko`，可直接 `dd` 提取）

| 符号 | 段 | vaddr | size | **file offset** | MD5 | 首 8 字节 | 非零率 |
|---|---|---|---:|---:|---|---|---:|
| `fw_binary_0` | `.data` | `0x04d3f8` | 32768 | **`0x203f48`** | `f1e89b68dbe12f73fe258483c565f9c7` | `16008006000000fc` | 0.343 |
| `fw_binary_1` | `.data` | `0x055400` | 32768 | **`0x20bf50`** | `353288227c6a3280838796f62f417588` | `06008006000000fc` | 0.705 |
| `fw_binary_2` | `.data` | `0x05d408` | 32768 | **`0x213f58`** | `64e0945ad1cf9f7855fcda4a676afcad` | `06008006000000fc` | 0.630 |
| `fw_binary_3` | `.data` | `0x065410` | 32768 | **`0x21bf60`** | `07b0783ca1fea31cfc040038d1c9e748` | `06008006000000fc` | 0.449 |
| `fw_binary_4` | `.data` | `0x06d418` | 32768 | **`0x223f68`** | `b4931b6baae04abbcbef38a896aeca68` | `06008006000000fc` | 0.623 |
| `fw_binary_5` | `.data` | `0x075420` | 32768 | **`0x22bf70`** | `ebef84ab9b926e9d7d9f5571fc8b43a8` | `06008006000000fc` | 0.639 |
| `fw_binary_6` | `.data` | `0x07d428` | 32768 | **`0x233f78`** | `67b23fb89a352deaf3adfff813539de8` | `06008006000000fc` | 0.594 |
| `fw_predict_0` | `.data` | `0x045e40` | 1024 | **`0x1fc990`** | `8cbca2bcf8e6c12e9b192376fcf7b59e` | `0005a8d7805b7480` | 0.147 |
| `fw_predict_1` | `.data` | `0x046240` | 1024 | **`0x1fcd90`** | `40b05bd174f33304e39637a50cdd102d` | `40d4202ef481b6a6` | 0.697 |
| `fw_predict_2` | `.data` | `0x046640` | 1024 | **`0x1fd190`** | `d8ed89ed60770eb7dd09f1bc08df5290` | `80c780ab7b8080a3` | 0.581 |
| `fw_predict_3` | `.data` | `0x046a40` | 1024 | **`0x1fd590`** | `d44ab2bf0f71c7544ce4d04d00f63eb7` | `80c770a4eb8000dc` | 0.312 |
| `fw_predict_4` | `.data` | `0x046e40` | 1024 | **`0x1fd990`** | `c882fcc8a1962abda121adac31646836` | `40d43000e08000fe` | 0.569 |
| `fw_predict_5` | `.data` | `0x047240` | 1024 | **`0x1fdd90`** | `1f1bbcd693eb7b97cfc7bf5e5e8d557d` | `80d7202ef481b6a6` | 0.591 |
| `fw_predict_6` | `.data` | `0x047640` | 1024 | **`0x1fe190`** | `9fadee80b8c981e1859c472f6b6febb1` | `40c4202ef481b6a6` | 0.526 |

### 2.2 提取命令（已可用，无需任何原厂工具）

```bash
# 1) 抽出 .data 裸段
objcopy -O binary --only-section=.data rdpa.ko /tmp/rdpa.data
# 2) 按上表 file offset 精确切 7 份微码
cd /tmp && for i in 0 1 2 3 4 5 6; do
  case $i in
    0) O=0x203f48;; 1) O=0x20bf50;; 2) O=0x213f58;; 3) O=0x21bf60;;
    4) O=0x223f68;; 5) O=0x22bf70;; 6) O=0x233f78;;
  esac
  dd if=/tmp/rdpa.data of=/tmp/fw_binary_$i.bin bs=1 skip=$((O)) count=32768 status=none
done
md5sum /tmp/fw_binary_*.bin   # 应逐项匹配 §2.1 表
```

### 2.3 微码格式判定

- 首 8 字节 `06 00 80 06 00 00 00 fc` → 小端 u32 对 `0x06800006, 0xfc000000`（`fw_binary_0` 为 `0x06800016`）。
- 全部 32-bit 定宽，`0xfc000000` 高位构成 Runner opcode 段 → **裸 RISC 指令流，非压缩、非 ELF、非加密**。
- 首 4 KB `u32 distinct` 658–752，`zeros=0`，`0xff=0`，熵 ≈6.5。
- 7 份 `fw_binary_N` 两两全不相同（md5 全异）→ 对应 Runner 的 7 个加载槽（Core0/1/2 + 各引擎），必须与同序号的 `fw_predict_N`（1 KB 常量表）**配对加载**。
- **加载器参考实现（原厂符号，`rdpa.ko`）**：`misc_image_sram_write_handler`(598 B)、`_rdd_tcam_fw_cmd_table_update`(4,612 B)、`misc_init_serdes_command`、`wan_serdes_config`、`rnr_regs_cfg_cpu_wakeup_set`（`writel(thread_num, RNR_REGS_ADDR_CORE0+0x4)`，`RNR_REGS_ADDR_CORE0 = 0x82d00000`）。

### 2.4 另一份微码（10G ONU Eagle，`bcm_pondrv.ko`）

| 符号 | 大小 | file offset | MD5 |
|---|---:|---:|---|
| `eagle_onu10g_ucode_image` | 166,180 | 172,448 | `42fcea4a119b39382ab9185a5bdd2569` |
| `eagle_onu10g_ucode_mdio_load` | 4,118 B（函数） | — | — |
| `eagle_onu10g_ucode_load_verify` | 1,170 B（函数） | — | — |

→ 这是 **XGS-PON/10G SerDes 微码，与 2.5G GPON 无关**；BCM6856 的 GPON 2.5G 走 `fw_binary_N` 那条路。

### 2.5 结论

**微码完全可提取，且满足 `request_firmware()` 条件：**
1. 格式是裸 32-bit 指令流，直接 `firmware` 二进制下发即可（无需在 `.ko` 里内嵌）。
2. 目标 SRAM 已知：Runner Core SRAM 基址 `rdp_runner_core_addr[]`（Core0 = `0x82d00000`），唤醒寄存器 `CORE0+0x4`。
3. 但**加载时序依赖 `bdmf_*` 抽象**（`misc_image_sram_write_handler` 走 BDMF 命令通道，不是裸 MMIO）→ 6.12 侧需自己实现 SRAM 直写版本（这是可行的，`rnr_regs_cfg_cpu_wakeup_set` 就是裸 `writel`）。

---

## 3. 第三项：寄存器基址表 + O1→O2 调用链 + 硬件级 TX 关断

### 3.1 地址总图（BCM6856 / `CONFIG_BCM6856`）

```
0x82000000  XRDP_PHYS_BASE                              （XRDP 主窗，size 0x1000000）
  0x82da0000  UNIMAC_BASE        = XRDP + 0x00da0000     （CFG +0 / MIB +0x8000 / TOP +0xa000）
  0x82d00000  RNR_REGS_ADDR_CORE0                        （Runner Core 寄存器）
  0x82d80000  .. Runner 二级块（0x82d80000/90000/92000/94000/94400..95800/96000/97000/
              98000/99000/99800/99c00/9a000/9a400/9a800）
  0x82d99000  SBPM_ADDRS
  0x82db0000  ★ GPON MAC 窗口（TX 0x0000–0x0aff / GTC-RX 0x1000–0x1bff）
  0x82db2000  ★ WAN_PHYS_BASE（WAN TOP / Gearbox / SerDes / TXEN / LBE），size 0x1000
  0x82db2200  QEGPHY_BASE          = XRDP + 0xdb2200
  0x82db2280  SGMII_BASE           = XRDP + 0xdb2280
  0x82db4000  NGPON2_PHYS_BASE     （10G PON 窗），size 0xE000
  0x82d98300  RGMII_BASE           = XRDP + 0xd98300
  0x82dac004  EPON_TOP_RESET_OFFSET = XRDP + 0xdac004
  0x82dac800  EPON_CLK_PRG_BASE     = XRDP + 0xdac800 （CFG+0/CFG2+4/CFG1+8/CFG1_2+0xC）
  0x82600000  PSRAM_MEM_ADDRS
0x81000000  GIC_PHYS_BASE（GICD +0x1000 / GICC +0x2000）
0x80180000  MEMC        0x81060000 BIUCFG
0xff800000  PERF        0xffb00000 PMC        0xffd00000 SPIFLASH
0xffc00000  EMMCFLASH   0xffe00000 NANDFLASH
```
> **`hardware/iomem.txt` 里完全没有 PON/WAN 映射** —— 原厂 PON 驱动不走 `request_mem_region`，是裸 `ioremap`（`DEVICE_ADDRESS()` 宏直接强转），这是"黑盒"的直接证据，也是 6.12 移植必须先自己 `ioremap` 的原因。

### 3.2 WAN TOP 寄存器表（`0x82db2000–0x82db20ff`，来自 `bcm_pondrv.ko` 13 个 `*_ADDRS` + 46 个 `*_REG`）

| 绝对地址 | 名称 | 关键位域 |
|---|---|---|
| `0x82db2000` | `TOP_SCRATCH` | `ATCH_DATA` |
| `0x82db2004` | **`GPON_GEARBOX_0_REG`** | `[12:8]`TX_PTR_DIST_MAX `[20:16]`TX_PTR_DIST_MIN `[0]`SW_RESET_TXPG_RESET `[1]`SW_RESET_TXFIFO_RESET `[2]`CLEAR_TXFIFO_DRIFTED `[3]`LOOPBACK_RX `[4]`CLEAR_TXFIFO_COLLISION `[5]`TX_WR_PTR_ADV `[6]`TX_WR_PTR_DLY `[7]`TX_BIT_INV `[13]`ASYM_LOOPBACK `[24]`TX_20BIT_ORDER `[25]`TX_8BIT_ORDER `[26]`RX_16BIT_ORDER `[27]`TXLBE_BIT_ORDER `[28]`FIFO_STATUS_SEL |
| `0x82db2008` | `GEARBOX_PATTERN_CFG1` | `[31:24]`FILLER `[23:16]`HEADER `[15:8]`PAYLOAD `[2:0]`PG_MODE |
| `0x82db200c` | `GEARBOX_PATTERN_CFG2` | `[7:0]`BURST_SIZE `[15:8]`GAP_SIZE |
| `0x82db2010` | `GEARBOX_2_REG` | `[27:24]`CONFIG_BURST_DELAY_CYC `[12:8]`TX_RD_POINTER `[20:16]`TX_WR_POINTER `[22:20]`TX_VLD_DELAY_CYC |
| **`0x82db2030`** | **`EARLY_TXEN_CFG_REG`** | `[26]`EARLY_TXEN_BYPASS `[25]`INPUT_TXEN_POLARITY `[24]`OUTPUT_TXEN_POLARITY `[15:8]`SETUP_TIME `[23:16]`TOFF_TIME `[7:0]`HOLD_TIME |
| `0x82db2034` | `RESCAL_CFG` | RSTB / PWRDN / DIAG_ON |
| `0x82db2038/3c` | `RESCAL_STATUS0/1` | COMP |
| `0x82db2040..4c` | `MISC_0..3` | `MISC_0 [10:5]` EPON_AE_2P5_FULL_RATE_MODE |
| `0x82db2050` | `WAN_SERDES_PLL_CTL` | `[7:0]` |
| `0x82db2054` | `WAN_SERDES_TEMP_CTL` | `[1:0]` |
| `0x82db2058` | `WAN_SERDES_PRAM_CTL` | `[4:0]` |
| `0x82db205c..68` | `PMI_LP_0..3` | — |
| `0x82db206c..8c` | `TOD_CONFIG_0/2/3` `TOD_MSB/LSB` `TOD_STATUS_0..2` | 48 bit 时间戳 |
| `0x82db2094` | `SERDES_STATUS` | `[11:0]`STATUS |
| `0x82db2098` | `GPON_GEARBOX_STATUS` | `[18]` |
| **`0x82db209c`** | **`FORCE_LBE_CONTROL_CONTROL_REG`** | `[0]`CFG_FORCE_LBE `[1]`CFG_FORCE_LBE_VALUE `[2]`CFG_FORCE_LBE_OE `[3]`CFG_FORCE_LBE_OE_VALUE |
| `0x82db20a0/a4` | `WAN_SERDES_PRAM_VAL_LOW/HIGH` | `[0]` |
| `0x82db20a8..b4` | `WAN_PRBS_CHK_CTRL_0/1` `WAN_PRBS_STATUS_0/1` | `[3:0]`/`[1:0]` |
| `0x82db20b8` | `WAN_SERDES_OVERSAMPLE_CTRL` | `[5:0]` |
| `0x82db20bc..c8` | `NGPON_GEARBOX_RX_CTL_0..3` | — |
| `0x82db20cc/d0` | `NGPON_GEARBOX_TX_CTL / STATUS` | — |
| `0x82db20d4` | `WAN_EPON_10G_GEARBOX` | — |
| `0x82db20d8` | `TOD_FIFO_STATUS` | — |

### 3.3 GPON MAC 寄存器表（`0x82db0000–0x82db1bff`，来自 `gponstack.ko` 20 个 `*_ADDRS` + 151 个 `*_REG`）

> **⚠️ 读表前必读（v0.2.0 修正）**：`gponstack.ko` 的 `ru_reg_rec`（56 字节）里
> `+0x08 u32 addr` 才是**块内字节偏移**（4 字节对齐），`+0x18 u32 index` 只是**全局寄存器序号**。
> 早期版本把 `index`（0x57/0x58/0x5b/0x5e…）误当字节偏移，造成整张 RX 表地址错误 —— 例如
> 无光纤时 `readb(0x82db1057)` 竟读出 `LOF=0`。本表已按 `addr` 字段 + `*_ADDRS` 基址全量重算，
> **所有可直接访问的地址都是 4 字节对齐、必须用 `readl()/writel()`**。
> 反汇编铁证：`ag_drv_gpon_rx_general_config_rcvr_status_get` = `ldr w4,[x4]`（+0），
> `..._rcvr_config_get` = `ldr w1,[x1,#4]`（+4）。

**基址**：
```
GPON_TX_GEN_CTRL_                 0x82db0000    GPON_TX_INTERRUPT_CONTROLLER_      0x82db0024
GPON_TX_GENERAL_CONFIGURATION_     0x82db0050    GPON_TX_PLOAM_AND_DBA_MEMORY_      0x82db0200
GPON_TX_FIFO_CONFIGURATION_        0x82db0500    GPON_TX_FIFO_STATISTICS_           0x82db0800
GPON_TX_STATISTICS_COUNTERS_       0x82db0a00    GPON_RX_GENERAL_CONFIG_            0x82db1000
GPON_RX_IRQ_                       0x82db1010    GPON_RX_PLOAM_                     0x82db1020
GPON_RX_ALLOC_ID_                  0x82db1030    GPON_RX_CLK_8KHZ_                  0x82db1120
GPON_RX_CONGESTION_                0x82db1130    GPON_RX_PORT_ID_                   0x82db1200
GPON_RX_ENCRYPTION_                0x82db1700    GPON_RX_AMD2_                      0x82db1800
GPON_RX_PM_COUNTER_                0x82db1a00    GPON_RX_BWMAP_RECORD_              0x82db1a80
GPON_RX_SHORT_FRAME_               0x82db1aa0    GPON_RX_GRX_DEBUG_DBG_SEL_         0x82db1b00
```

**TX 侧（发送/突发门控）**：
| 地址 | 名称 | 关键位 |
|---|---|---|
| `0x82db0000` | `TDLY` | `[14:0]`BDLY `[18:16]`FDLY `[21:19]`SDLY |
| **`0x82db0004`** | **`TEN`（Transmitter ENable）** | **`[0]`TXEN `[7]`MISCTXEN** 其余：`[1]`SCREN `[2]`BIPEN `[3]`FECEN `[4]`LOOPBEN `[5]`PLSEN `[6]`TDMEN `[8]`RNGEN |
| `0x82db0008` | `POL` | 极性 |
| `0x82db0010/14/18` | `NPREP / TPVLD / TDBVLD` | 前导/有效延迟 |
| `0x82db001c` | `TDBCONF` | `[11]`DBFLUSH |
| `0x82db0020` | `TPCLR` | — |
| idx `0x2c..0x2e` | `TXISR0/1/2` | `TXISR2` `[1]`ROGUE_ONU_DIFF `[2]`ROGUE_ONU_LEVEL |
| idx `0x2f..0x31` | `TXIER0/1/2` | 中断使能 |
| idx `0x32..0x34` | `TXITR0/1/2` | 中断测试 |
| **`0x82db0050`** | **`ONUID`** | ONU-ID（O5 才写） |
| idx `0x62..0x65` | `IND / PROD / PRODS / PRRB` | 指示/生产/PRBS |
| idx `0x66` | `DELC` | 延迟补偿 |
| idx `0x67` | `MISCAC1` | — |
| **`0x82db00e0`** | **`MISCAC2`** | **`[0]`PLOAMU**（PLOAM 上载使能）`[2:1]`DBRU `[3]`FECU `[9:4]`QU |
| idx `0x69` | `ESALL` | — |
| idx `0x6a..0x6d` | `QFORCNTR / PLSS / PLSRS / BIPS` | — |
| idx `0x6e` | `CRCOFF` | `[1]`CRCOC |
| **`0x82db0194`** | `FLUSH` | `[9]`FLIMM `[4:0]`FLQ `[14:8]`FLEN |
| idx `0x70` | `FLSHDN` | — |
| idx `0x71` | `RDYIND` | — |
| idx `0x72..0x77` | `DVSLP / DVSTP / DVHLD / DPEN / DSTP / DHLD` | DBA/GEM 门控 |
| idx `0x78` | `ROGUE_ONU_EN` | `[2]`ROGUE_DV_SEL `[4]`ROGUE_DIFF_CLR `[3]`ROGUE_LEVEL_CLR |
| idx `0x79/0x7a` | `ROGUE_LEVEL_TIME / ROGUE_DIFF_TIME` | `[9:0]` 窗口 |
| idx `0x22b..0x231` | `RPLM / IPLM / UPLM / NPLM3..NPLM0` | PLOAM 上载 FIFO |
| idx `0x232/0x233` | `IDBR / IDBRBYTE5` | Idle Burst |
| idx `0x234..0x243` | `NDBR0..7 (+BYTE5)` | 8 组 NDBR（burst profile） |
| idx `0x244` | `NDBR8TO39` | 32 组批量 |
| idx `0x545..0x54b` | `PDP / PDPGRP / TQP / TDQPGRP / TDQP / LBP / TTH` | FIFO 阈值 |
| idx `0x84c/0x84d` | `TQCNTR / TQPDCNTR` | FIFO 计数 |
| idx `0xa4e..0xa56` | `IAC/RAC/RDBC/TPC/TGC/TIC/RIPC/RNPC/RSPC` | TX 统计 |

> ⚠️ 上表中 `idx N` 表示**寄存器序号（`ru_reg_rec.index`）**，**不是字节偏移**，禁止直接拿去 `readb/readl`。
> 已核实并给出绝对地址的行才是可直接访问的（4 字节对齐，用 `readl/writel`）。

**RX/GTC 侧（Phase 1 只读路径的核心）**：
| 地址 | 名称 | 关键位 |
|---|---|---|
| **`0x82db1000`** | **`RCVR_STATUS`** | **`[0]`LOF `[1]`FEC_STATE `[2]`LCDG_STATE `[11:8]`BIT_ALIGN** |
| **`0x82db1004`** | **`RCVR_CONFIG`** | **`[0]`DES_DISABLE `[1]`FEC_DISABLE `[2]`RX_DISABLE `[3]`LOOPBACK_ENABLE `[4]`FEC_FORCE `[5]`FEC_ST_DISC `[6]`SQUELCH_DIS `[7]`SOP_RESET `[8]`DIN_POLARITY** |
| `0x82db1008` | `LOF_PARAMS` | `[3:0]`DELTA `[7:4]`ALPHA |
| `0x82db100c` | `RANDOMSD` | 随机种子 |
| `0x82db1010/14/18` | `GRXISR / GRXIER / GRXITR` | `[0]`RXFIFO `[1]`TDMFIFO `[2]`AES `[3]`ACCFIFO `[4]`LOFCHNG `[5]`LCDGCHNG `[6]`FECCHNG `[7]`TOD `[8]`FWI |
| **`0x82db1020`** | **`RX_PLOAM_ONU_ID`** | **`[7:0]`ONU_ID `[8]`ONU_ID_DISABLE** |
| `0x82db1028` | `RX_PLOAM_PARAMS` | `[0]`CRC_OVERRD `[1]`IDLE_FILTER `[2]`FAPL |
| idx `0x90/0x91/0x92` | `RANG_ALC_ID / ALC_ID_CFG / RANG_ALC_ID_EN` | `[0]`ALLOC_EN |
| `0x82db1120` | `CLK_8KHZ` | — |
| `0x82db1130` | `CONGESTION` | `THRESH` |
| `0x82db1200..` | `PORT_ID` | `CFG / DISABLE / FULLCFG / LASTIND / MASK` |
| `0x82db1700..` | `ENCRYPTION` | `KEY / SF_CNTR / SWITCH_TIME` |
| `0x82db1800..` | `AMD2` | NANOS_PER_CLK / NSPARTINC / TOD/TS 读写 |
| `0x82db1a00..0x82db1a53` | `PM_COUNTER` | **21 个 u32，步长 `+0x04`**：`+0x00`BWMAPERR `+0x04`PLOAMERR `+0x08`PLENDERR `+0x0c`SFMISMATCH `+0x10`BIP `+0x14`GEMFRAG `+0x18`ETHPACK `+0x1c`TDMFRAG `+0x20`SYMERROR `+0x24`BITERROR `+0x28`AESERROR `+0x2c`TDMSTATS `+0x30`ETHFRAG `+0x34`ETHBYTECNT `+0x38`FECUCCWCNT `+0x3c`FECCCWCNT `+0x40`PLONUCNT `+0x44`PLBCSTCNT `+0x48/+0x4c`保留 `+0x50`BW_CNT |
| `0x82db1a80..0x82db1a90` | `BWMAP_RECORD` | **CONFIG `0x82db1a80`**（`[0]`STOP_ON_MAP_END `[1]`RCD_ALL `[2]`RCD_ALL_ONU `[3]`RCD_SPECIFIC_ALLOC `[15:4]`SPECIFIC_ALLOC）**ENABLE `0x82db1a84`**（`[0]`RCD_ENABLE）**STATUS `0x82db1a88`**（`[0]`RCD_DONE `[1]`RCD_MISMATCH `[2]`ECD_EMPTY `[8:3]`RCD_LAST_PTR）**READ_IF `0x82db1a8c`**（`[5:0]`READ_ADDR）**RDATA `0x82db1a90`**（`[31:0]`RCD_DATA） |
| `0x82db1aa0..` | `SHORT_FRAME` | SHORT0/1/2 |
| `0x82db1b00` | `GRX_DEBUG_DBG_SEL` | DBG_SEL |

### 3.4 硬件级 TX 关断（Phase 1 RX-only 的**三重保险**）

> 目标：**不依赖任何上层软件自觉**，在寄存器层让激光器物理上无法发光。

```c
/* 三重独立保险，任何一层单独生效即可阻止发光 */

/* ── 保险 1（最强）：FORCE_LBE 恒定拉低 Laser Bias Enable ────────── */
/* 0x82db209c: bit0 CFG_FORCE_LBE=1, bit2 CFG_FORCE_LBE_OE=1,
 *             bit3 CFG_FORCE_LBE_OE_VALUE=1, bit1 CFG_FORCE_LBE_VALUE=0  */
writel(0x0000000D, (void __iomem *)(wan + 0x009C));
/*  → Force-LBE 覆盖模式打开，输出使能打开，输出值锁死为 0。
 *    此后无论 TXEN / NDBR / Early-TXEN 怎样翻转，LBE 恒为低。 */

/* ── 保险 2：GPON MAC 发送器总闸 TXEN + MISCTXEN 清零 ─────────────── */
/* ⚠️ 真实地址是 0x82db0004（u32），不是 0x82db0001！
 *    0x82db0001 是 TDLY 的第二个字节，写它会破坏 BDLY 却完全不碰发射使能。 */
u32 t = readl(gpon + 0x0004);
writel(t & ~0x00000081, gpon + 0x0004);     /* bit0 TXEN=0, bit7 MISCTXEN=0 */

/* ── 保险 3：Gearbox TX 通道保持复位 ──────────────────────────────── */
u32 g = readl(wan + 0x0004);
writel(g | 0x00000003, wan + 0x0004);       /* SW_RESET_TXFIFO_RESET | SW_RESET_TXPG_RESET */

/* ── 补充：Early-TXEN 旁路（防止提前拉高）──────────────────────────── */
u32 e = readl(wan + 0x0030);
writel(e | 0x04000000, wan + 0x0030);       /* EARLY_TXEN_BYPASS=1 */

/* ── 补充 2：MISCAC2.PLOAMU 清零（PLOAM 上载 = 上行 TX 路径）───────── */
u32 m = readl(gpon + 0x00e0);
writel(m & ~0x00000001, gpon + 0x00e0);     /* PLOAMU = 0 */
```

**为什么必须三重**：`bcmgpon.ko` 里存在 `bcm_ploamSetLonglaser`（0x38 B）+ `g_laserTestMode` 这条"手动点灯"路径，`bcm_pondrv.ko` 里存在 `ngpon_wan_top_enable_transmitter`（0x8c B）与 `gpon_ngpon_wan_top_set_lbe_invert`（0x4c B）会翻转 LBE 极性。只靠"不调用这些函数"是不可验证的；`FORCE_LBE` 是唯一在下游强制覆盖的硬件级真值。

### 3.5 RX 使能（Phase 1 唯一需要打开的路径）

```c
/* 1) 接收器配置：开启 RX；DES_DISABLE 必须保持 0（现网 GTC 下行是加扰的） */
u32 rc = readl(gpon + 0x1004);
rc &= ~0x04;        /* RX_DISABLE = 0  → 接收器开 */
rc &= ~0x01;        /* DES_DISABLE = 0 → 保持解扰，兼容现网加扰 GTC 帧 */
writel(rc, gpon + 0x1004);

/* 2) LOF 门限：DELTA[3:0]=2, ALPHA[7:4]=2（典型 2.5G/1.25G 收敛值） */
writel(0x22, gpon + 0x1008);

/* 3) 打开 LOF / LCDG 变化中断 */
u32 ie = readl(gpon + 0x1014);
writel(ie | 0x10 | 0x20, gpon + 0x1014);   /* LOFCHNG(b4) | LCDGCHNG(b5) */

/* 4) 轮询/中断读状态 —— O1 = LOF=1，O2 = LOF=0 且 LCDG_STATE=1 */
u32 st = readl(gpon + 0x1000);
bool lof  = st & 0x01;
bool lcdg = st & 0x04;
bool fec  = st & 0x02;

/* 5) 读 PLOAMd（下游广播），ONU-ID 过滤必须关闭才能看到全部 PLOAMd */
u32 pid = readl(gpon + 0x1020);
writel(pid | 0x100, gpon + 0x1020);        /* ONU_ID_DISABLE = 1 */
/* PLOAMd 从 0x82db1020 起的 RX_PLOAM 块取（ONU_ID @0x1020 / PARAMS @0x1028），
 * 逐条 PLOAM 数据在 GPON_RX_PLOAM 块 + PM_COUNTER 的 PLOAMERR(+0x04)/PLONUCNT(+0x40) 计数交叉验证 */
```

### 3.6 O1 → O2 的原厂调用链（可 1:1 重写）

原厂 `gponstack.ko` 状态机（43 个 `p_sm_*`，字节数已实测）：

| 状态 | 代码量 | 关键事件处理函数 |
|---|---:|---|
| **O1 Initial** | 1,680 B / 3 fn | `p_sm_init_o1_state_downstream_clear_los_or_lof_event` (0x188) |
| **O2 Standby** | 3,080 B / 4 fn | `p_sm_standby_o2_state_downstream_detect_los_or_lof_event` (0x110)<br>`p_sm_standby_o2_state_upstream_overhead_message_event` (0x6a8) ★<br>`p_sm_standby_o2_state_disable_serial_number_message_with_disable_event` (0x150) |
| O3 Serial_Number | 3,772 B / 6 fn | `serial_number_request` / `assigned_onu_id_message` / `serial_number_mask_message` / `extended_burst_length_message` / `detect_los_or_lof` / `timer_to1_expire` / `disable_serial_number_message` |
| O4 Ranging | 4,424 B / 6 fn | `ranging_time_message` (0x6a8) / `ranging_request_message` / `timer_to1_expire` / `detect_los_or_lof` / `change_power_level` / `deactivate_onu_id` / `disable_serial_number_message` |
| O5 Operation | 5,828 B / 20 fn | `assign_alloc_id_message` (0x43c) / `deactivate_onu_id` (0x3d4) / `disable_serial_number_message` (0x3ac) / `detect_los_or_lof` (0x2e8) / `ber_interval` / `change_power_level` / `configure_port_id` / `encrypt_port_id` / `key_switching_time` / `physical_equipment_error` / `pon_id_message` / `pst_message` / `ranging_adjustment` / `ranging_request` / `ranging_time` / `request_aes_key` / `request_password` / `serial_number_request` / `sleep_allow` / `vendor_specific` |
| O6 POPUP | 2,280 B / 7 fn | `broadcast_popup` (0x300) / `timer_to2_expire` (0x300) / `deactivate_onu_id` (0x1ec) / `directed_popup` / `swift_popup` / `detect_los_or_lof` / `disable_serial_number_message` |
| O7 EmergencyStop | 824 B / 3 fn | `disable_serial_number_message_with_enable` (0x1c4) / `downstream_detect_los_or_lof` (0xdc) / `downstream_clear_los_or_lof` (0x98) |

调度器与辅助：
```
Invoke_state_machine                      ← 总入口
p_operation_state_machine (0x7c)          ← O1–O7 主状态机
p_handle_pon_state_transition.isra.4 (0x11c)
p_handle_pon_link_state_transition.isra.1 (0x54)
api_pwm_pon_state_change (0xd0)           ← 省电态联动
enable_functionalities_when_moving_to_from_operational_state.constprop.19 (0x120)
gpon_set_log_object_state / p_gpon_get_link_state_command / p_gpon_get_software_state_command
p_gpon_configure_onu_serial_number_command
f_serial_number_match / f_serial_number_mask_match
gs_activation_state_names / gs_link_state_names / gs_link_sub_state_names
  （activation_state_names_enum_table / link_state_names_enum_table / link_sub_state_names_enum_table）
另有 p_sm_aware / p_sm_active_free / p_sm_active_held / p_sm_low_power 四个 DPoE/省电态
```

**O1 → O2 的物理含义与实现步骤（Phase 1 只需这一段）**：

1. **O1（Initial）**：TX 全关，RX 打开，等下游 GTC 帧同步。
   - 硬件动作：§3.4 三重关断 + §3.5 第 1–3 步。
   - 判据：`RCVR_STATUS.LOF` 由 1 变 0 → 触发 `downstream_clear_los_or_lof_event` → 进 O2。
2. **O2（Standby）**：已同步下游，但**还没发任何上行**。等 PLOAMd 里的 `Upstream_Overhead` 消息（携带 delimiter 长度、preamble、BIP、ONU-ID 分配方式、FEC 上下行、equalization delay 初值）。
   - 硬件动作：**仍然 §3.4 三重关断**（O2 期间绝对不能点亮激光，原厂这里的 `disable_serial_number_message_with_disable_event` 就是处理"OLT 让我别发"的路径）。
   - 判据：收到 `Upstream_Overhead` → `p_sm_standby_o2_state_upstream_overhead_message_event`（0x6a8）→ 记录 `delimiter/preamble/BIP/FEC` 参数 → 进 O3。
3. **O2 期间需要读的东西（全部是只读寄存器）**：
   - `RCVR_STATUS`（**0x82db1000**）：`LOF / FEC_STATE / LCDG_STATE`
   - `RX_PLOAM_ONU_ID`（**0x82db1020**）：`ONU_ID_DISABLE=1` 时能收到所有 PLOAMd
   - `PM_COUNTER`（0x82db1a00 起，步长 +4）：`PLONUCNT`（+0x40）、`PLOAMERR`（+0x04）、`PLBCSTCNT`（+0x44）用来确认"我真的在收"
   - `BWMAP_RECORD`（0x82db1a80）：可旁路观察 OLT 的 BWMap（可选，O2 不需要）

**Phase 1 不需要的东西**（明确划界）：O3 的 serial_number 上发、O4 的 ranging（要发 Serial_Number_ONU / Ranging 突发）、O5 的一切（PLOAMu/GEM/加密/DBA）。**这三段一旦触发就是发光，Phase 1 一律不做。**

### 3.7 PON 中断（`6856_intr.h`，`SPI_TABLE_OFFSET3 = 128`）

```
INTERRUPT_WAN_EPON_TOP           = 128
INTERRUPT_WAN_NCO_GPON           = 129
INTERRUPT_WAN_GPON_TX            = 130   ← TX 中断（Phase 1 应该关掉）
INTERRUPT_WAN_GPON_RX            = 131   ← ★ RX/GTC 中断（Phase 1 唯一要开的）
INTERRUPT_WAN_PMD_PLL1_LOCK_INT  = 132
INTERRUPT_WAN_PMD_PLL0_LOCK_INT  = 133
INTERRUPT_WAN_PMD_SIGNAL_DETECT_0= 134
INTERRUPT_WAN_PMD_ENERGY_DETECT_0= 135
INTERRUPT_WAN_PMD_RX_LOCK_0      = 136
INTERRUPT_WAN_XGTX_INTR0..3      = 137,138,140,141
INTERRUPT_WAN_XGRX               = 139
映射宏：INTERRUPT_ID_WAN_GPON_RX/TX = bcm_legacy_irq_map[INTERRUPT_WAN_GPON_* - SPI_TABLE_OFFSET]
```
实测 `hardware/interrupts.txt`：**只有 GIC 137/138/139（= XGTX0/XGTX1/XGRX）注册，计数全 0；128–136 完全没出现 → 观测那次启动里 GPON/PMD 中断从未 `request_irq`。**
→ Phase 1 结论：**主线 6.12 的 PON 驱动必须自己 `request_irq(131)`（GPON_RX）+ `request_irq(136)`（PMD_RX_LOCK）**，不能指望任何现成注册。

---

## 4. 主线 Linux 6.12 Phase 1（RX-only）精确落地计划

### 4.1 分层与工作量

```
┌─ gpon-rx.ko（自写，目标是 1200–1600 行）───────────────────────────┐
│  · platform_driver，compatible = "brcm,bcm6856-gpon"              │
│  · ioremap 0x82db0000 (0x2000)  ← GPON MAC                        │
│  · ioremap 0x82db2000 (0x1000)  ← WAN TOP（含 FORCE_LBE）          │
│  · 三重 TX 关断（§3.4），并周期性复核 FORCE_LBE 未被改回            │
│  · RX 使能（§3.5），request_irq(131) + request_irq(136)            │
│  · O1⇄O2 极小状态机（§3.6），只读 PLOAMd 并打印                    │
│  · debugfs: /sys/kernel/debug/gpon-rx/{regs,status,ploam,counters} │
│  · 硬拒绝：任何置位 TXEN(0x82db0004.b0) / PLOAMU(0x82db00e0.b0) 的路径都不存在 │
└───────────────────────────────────────────────────────────────────┘
   ✗ 不实现：bdmf / rdpa / pmd / gponstack / O3..O7 / GEM / DBA / AES / OMCI
```

| 步骤 | 内容 | 估算 |
|---|---|---|
| S1 | DTS 加 `gpon@82db0000`（compatible + `reg = <0x82db0000 0x2000>, <0x82db2000 0x1000>` + `interrupts = <0 131 4>, <0 136 4>`），`run-for-ever` 关掉 `status="disabled"`，仅 Phase 1 专用 | 0.5 h |
| S2 | `gpon-rx.c` 骨架：probe / ioremap / 三重关断 / 寄存器 dump 到 debugfs | 4 h |
| S3 | RX 使能 + IRQ 131/136 handler + LOF/LCDG 中断与状态轮询双通道 | 6 h |
| S4 | O1⇄O2 状态机 + PLOAMd 解析（`Upstream_Overhead` 字段按 §3.6 提取） | 10 h |
| S5 | `PM_COUNTER` 21 个计数器 + `BWMAP_RECORD` 旁路观察 | 4 h |
| S6 | 真机纯 RAM 验证（initramfs，禁 TX 复核 + 抓 PLOAMd） | 4 h |
| **合计** | | **≈ 30 h（4 个工作日）** |

### 4.2 DTS 片段（可直接并入 `bcm6856-tewa-1000g.dts`）

```dts
gpon_rx: gpon@82db0000 {
        compatible = "brcm,bcm6856-gpon-rx";
        reg = <0x82db0000 0x2000>,      /* GPON MAC   */
              <0x82db2000 0x1000>;      /* WAN TOP    */
        reg-names = "mac", "wan-top";
        interrupts = <GIC_SPI 131 IRQ_TYPE_LEVEL_HIGH>,   /* WAN_GPON_RX   */
                     <GIC_SPI 136 IRQ_TYPE_LEVEL_HIGH>;   /* PMD_RX_LOCK_0 */
        interrupt-names = "gpon-rx", "pmd-rx-lock";
        status = "okay";
};
```
> 注意：`WAN_PHYS_BASE 0x82db2000` 与 GPON MAC `0x82db0000` 都在 XRDP 主窗 `0x82000000` 内，DTS 只描述映射，不改原厂 `mtd`/`nvram` 分区（`read-only` 硬约束不变）。

### 4.3 上线前的硬性自检（每次 boot 都跑）

```
[ ] readl(wan+0x209C) & 0x0D == 0x0D   且  & 0x02 == 0     → FORCE_LBE 生效
[ ] readl(gpon+0x0004) & 0x81 == 0x00                      → TXEN/MISCTXEN 关（真实 TEN 地址）
[ ] readl(wan+0x2004) & 0x03 == 0x03                       → Gearbox TX 复位
[ ] readl(wan+0x2030) & 0x04000000 != 0                    → EARLY_TXEN_BYPASS 生效
[ ] readl(gpon+0x1004) & 0x04 == 0x00                      → RX 已开
[ ] readl(gpon+0x1004) & 0x01 == 0x00                      → DES_DISABLE=0（解扰保持）
[ ] readl(gpon+0x1000) & 0x01 == 0x01  (初始 LOF=1)        → 还没同步
然后等 LOF→0，且 LCDG_STATE==1                             → 进入 O2，PLOAMd 可读
[ ] 全程 readl(gpon+0x00E0) & 0x01 == 0x00                 → PLOAMU 从未置位（铁证没发过上行）
[ ] 全程 readl(wan+0x209C) 值未被任何代码改写              → 定时复核
```

---

## 5. 风险与边界（明确写出，避免后续误操作）

| 风险 | 现状 | 对策 |
|---|---|---|
| OLT 收到流氓 ONU 告警 | Phase 1 全程 `FORCE_LBE=0` + `TXEN=0` + `Gearbox TX 复位`，**物理上不可能发光** | §4.3 每次 boot 自检 + 周期性复核 |
| `gponctl testMode` 误触 | 原厂唯一"点灯"入口，字符串已定位 | Phase 1 镜像**不打包 `gponctl`**；且 `FORCE_LBE` 已在硬件层覆盖 |
| 误写 Flash / 改分区 | 全程只用 initramfs 纯 RAM | DTS 里 `nvram`/`saf`/`data` 保持 `read-only`；不启用 `mtd write` |
| `pmd.ko` 的 RX_LOCK 依赖 PMD mailbox | `pmd.ko` **零 MMIO**，全走 `hm_mailbox_to_message` | Phase 1 只把 IRQ 136 当"光信号到"事件用，不做 PMD 配置；PMD 配置留 Phase 2 |
| 微码加载走 BDMF 命令通道 | `misc_image_sram_write_handler` 非裸 MMIO | Phase 1 **不加载 Runner 微码**（RX-only 不需要 Runner 数据面）；Phase 2 用 `rnr_regs_cfg_cpu_wakeup_set` 同款裸 `writel` 重写 |
| 6.12 与 4.1.51 ABI 不兼容 | 91 个未定义符号是硬契约 | Phase 1 不链接任何原厂 `.ko`；Phase 2 才实现 BDMF 最小子集 |

---

## 6. 复现命令清单（全部离线，零设备交互）

```bash
# 环境：PVE CT210（10.0.0.221，Debian 13，binutils 2.44，无 capstone/pyelftools/objdump-aarch64）
# 落点：/root/gpon/models/（26 个原厂 .ko）

# 1) 模块清单与依赖
for f in /root/gpon/models/*.ko; do
  echo "== $f"; modinfo "$f" 2>/dev/null | grep -E '^(depends|vermagic)'
done

# 2) 微码提取（§2.2）
objcopy -O binary --only-section=.data rdpa.ko /tmp/rdpa.data
# ...按 §2.2 的 case/dd 切片...

# 3) 寄存器表解码（可复用脚本）
python3 /root/gp27.py     # gponstack: 20 基址 + 151 regs
python3 /root/gp31.py     # bcm_pondrv: 46 regs + 46 fields  ← FIELD 布局 mask@+0x18/w@+0x1c/lsb@+0x20 (LE)
python3 /root/gp26.py     # gponstack 关键字段 mask           ← FIELD 布局 mask@+0x08/shift@+0x10/w@+0x18 (LE)
python3 /root/gp32.py     # rdpa 微码符号 → file offset + md5

# 4) 用户态符号
strings -a gponctl | grep -aE '^/dev/|PLOAM|laser|test mode'
readelf -sW --dyn-syms libgponctl.so | awk '$4=="FUNC"{print $8}' | grep gponCtl_
```
