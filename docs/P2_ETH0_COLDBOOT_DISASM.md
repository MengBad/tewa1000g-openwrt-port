# P2：冷启千兆 eth0 反汇编取证报告（原厂 4.1.51 取证法复刻）

> 时间：2026-12-15 · **纯离线取证**（文件读取 + grep，零上机、零 COM3、零光猫、零 CT210 编译、零 git commit）
> 目标：复刻 cb5 的「原厂 4.1.51 反汇编取证法」，查清阻止冷启千兆满 MTU `eth0` 的两组精确寄存器序列
> 证据等级标注：**[源码实证]** = GPL 源码/头文件明确定义；**[反汇编实证]** = 有 `objdump` 指令行支撑；**[实测]** = 真机日志/dmesg；**[推断]** = 依据惯例推理，未实证
> 红线：不改驱动源码、不编译、不 commit、不碰 mtd/槽位/TX 熔断

---

## 0. 结论（结论前置）

1. **冷启时 CFE 已经完整跑过 EGPHY 上电 + PHY link 检测，PHY/MAC 寄存器不是缺口。** 实测冷启日志 CFE 阶段打印 `Poll PHY Status register` → `PHY Status= 1` → `ZQ Cal HP PHY`（`docs/logs/m1_cb5_coldboot.log:99-143`）。`PHY Status=1` = 外部 GMII/EGPHY 已 link。**A 问题的答案：EGPHY/UNIMAC 在冷启由 CFE 初始化好了，不需要补写寄存器**；`p0 stuck at 00000000` 不是"MAC 没起"，而是 Runner/UBUS 数据面没把帧推进 UNIMAC TX 路径。

2. **`p0 stuck` 的精确语义**：`XRDP v0.14 PROBE: no UNIMAC port moved GTPKT ... (p0 stuck at 00000000)` 是驱动自检探针（`0006-...coldboot-v108.patch:1821`）读 UNIMAC MIB 的 `GRPKT/GTPKT`。冷启 `GTPKT=0`、而历史 ram 引导可达 `GTPKT=0xda02`、overlay 冷启 `RX=0/TX=21`。**TX 计数冻结在数据面，不在 MAC 层**。

3. **B 问题是架构级硬墙，不是"补几个寄存器"能解。** 原厂 4.1.51 收包走 `rdpa/BDMF` 闭源框架（`rdpa_cpu_send_sysb` / `runner_ring_create_delete` / `bdmf_*`），与自研 mainline 驱动直读 CFE 遗留 DRAM ring + hrtimer 轮询**根本不是同一抽象层**（`M1_RUNNER_INIT_PATH.md:225-254`，第 119 轮决定性结论）。`rdpa_gpl.ko`/`bdmf` 闭源不可移植。**「只补 EGPHY+UNIMAC+Runner 微码就能冷启即通」——证伪**：历史 v2.1.8 微码 8/8 写成功、UBUS 读回正确、核在跑（PC_STS 递增），`GRPKT/GTPKT` 仍冻结（`M1_V218_BREAKTHROUGH.md`、`M1_V220_V221_RESULT.md`）。

4. **本次复刻取证法得出的最关键新结论**：eth0 数据面**不存在一组可照抄的原厂裸寄存器序列**——原厂根本没有裸寄存器数据面路径，全在 BDMF 对象模型里。cb5 对 PMC 能成功，是因为 PMC 上电序列恰好是裸 `ReadBPCMRegister/WriteBPCMRegister` keyhole 操作；eth0 数据面没有这种"裸序列"可抄。

5. **推荐最小实施路径**：不补 PHY/MAC 寄存器（无效），而是做**只读诊断补丁**坐实 CFE 状态残留假设，再据结果二选一（详见 §7）。按红线本轮不实施。

---

## 1. 取证材料盘点（本地已有原厂 4.1.51 资产）

### 1.1 cb5 取证法模板（风格基准）
- `docs/M1_CB5_PMC_DISASM_AND_DUAL_DOMAIN.md` —— cb5 成功范式：结论前置 → 证据等级 → 精确地址/反汇编原文 → 实现 → 编译门禁 → 未上机止损 → 待验证项。本报告沿用该结构。
- 反汇编产物：`_patch/cfe_re/cferam.dis`（CFE，329,232 行）、`_patch/pon_p2/pondrv.dis`（24,033 行）、CT210 `/tmp/pmc_all.dis`（4,103 行，cb5 用，含 `pmc_xrdp_init`),各 `.dis`。

### 1.2 原厂 ETH 相关二进制（4.1.51，本地多份副本）
| 模块 | 本地路径（其一） | 用途 |
|---|---|---|
| `rdpa.ko` | `01_router-openwrt_光猫与路由器/backups_关键备份与镜像/rootfs_orig/lib/modules/4.1.51/extra/rdpa.ko` | 数据面 `drv_qm_init`/`ag_drv_dqm_*`/`bbh_*`/`sbpm`，**历史已反汇编** |
| `bcm_enet.ko` | 同上 `extra/bcm_enet.ko` | 原厂收包路径，**历史已反汇编（第119轮）** |
| `bcm_enet_ingress.ko` | 同上 | 收包 ingress |
| `rdpa_gpl.ko`/`rdpa_gpl_ext.ko`/`bdmf` 依赖 | 同上 | **闭源，不可移植** |

### 1.3 GPL 源码（EGPHY/UNIMAC 精确序列来源）
- `hardware/bcm6856_src/bcm963xx/6856_map_part.h` —— 物理地址宏（MDIO/QEGPHY/UNIMAC/RGMII）
- `hardware/bcm6856_src/phy/hwapi_mac.h`、`mac_drv*.h` —— UNIMAC 硬件 API
- `hardware/bcm6856_src/enet_impl7/enet.c`、`enet_shared/bcmmii*.h` —— MDIO 访问/寄存器
- `uboot/net_port/drivers/net/bcmbca/bcm_ethsw_phy.c` —— **`gphy_powerup()` 完整上电序列（关键）**
- `uboot/net_port/drivers/net/bcmbca/phy/phy_drv_dsl_phy.c` —— QPHY/SPHY 控制位掩码
- `hardware/bcm6856_src/xrdp/data_path_6856.c` —— CFE 1132 条寄存器元组（含 EGPHY/UNIMAC 初始化实测值）

### 1.4 `/proc/kcore` / `vmlinux` 现状
- 脚本在（`_patch/kcore*.py`、`vmwork/kcore_phdr.py`），但**无 eth0 专用持久化 kcore dump**。
- 历史结论（[实测] `M1_SOFTWARE_PATHS_EXHAUSTED.md:179-193`、`M1_STOCK_FIRMWARE_CONTROL.md:56-61`）：kcore 可读 DRAM，但 CFE ring 所在的 `0x01000000..0x01ffffff` 是 `nomap` 保留区（`m1_cb5_coldboot.log:452` 声明 `xrdp-cfe-pool@01000000` nomap），内核/kcore 都读不到；`/dev/mem` 被 `CONFIG_STRICT_DEVMEM` 拦截。**kcore 路线对 eth0 数据面已封死**，只能靠源码 + 已有反汇编。

---

## 2. 已证伪路径（禁止重试，逐条带实测证据）

| # | 地址/假设 | 结论 | 证据 |
|---|---|---|---|
| 1 | `0x82140000`（QM UBUS slv 猜测） | **不存在**，六字全 `deadbeaf` | `M1_V220_V221_RESULT.md:39-41`（v2.2.0 实测） |
| 2 | `0x82d98000` / `+0x14/+0x18`（写 QM 参数） | **UBUS 路由根，写坏即全盘失效**，`swap_match` 8/8→0/8、PDFIFO 全 `deadbeaf` | `M1_V220_V221_RESULT.md:59-81`（v2.2.1 严重回归） |
| 3 | v2.1.8 手工写的 `0x82d98004..0x82d98010` | **是 UBUS slave 窗口基址/掩码，非 QM**；真正值 `VPB=82d00000/ffe00000 APB=82e00000/ffe00000` 已闭环 | `M1_V219_BLOCKER.md:69`、`M1_V218_BREAKTHROUGH.md:16` |
| 4 | Runner 微码写不进 → 是数据面根因 | **证伪**：v2.1.8 `writeq` 64 位 + 先清 `rnr_enable` 后 8/8 写成功、核在跑，数据面仍冻结 | `M1_V218_BREAKTHROUGH.md:3-15, 97-103` |
| 5 | `rnr_enable`/QM reset/FPM/SBPM/BBH 初始化缺失 | **部分证伪**：全部补上后 `GTPKT` 仅从 `0xda02`→`0xda03`（一帧），`BN_ALLOC_RPLY` 恒 0 | `M1_V220_V221_RESULT.md:22-56`、`M1_V219_BLOCKER.md:24-49` |
| 6 | 字节序/位宽/加载顺序/DTS 窗口/WC 映射/UBUS 未配置 | 累计 11 类全部证伪 | `M1_V218_BREAKTHROUGH.md:107-121` |
| 7 | "补 EGPHY+UNIMAC+微码即可冷启通" | **本报告证伪**：EGPHY CFE 已 link，微码已成功写，仍 p0 stuck | 见 §4/§5 + `M1_RUNNER_INIT_PATH.md:225-254` |

> `f9f1fa2`/`v2.1.8–v2.2.3` 三个 UBUS DQM 候选地址（`0x82140000`、`0x82d98000`、`0x82d98014/+0x18`）全部落在上表 #1/#2/#3，**均已实测证伪**。

---

## 3. A 部分：冷启 UNIMAC + EGPHY + Switch/Port 初始化（精确物理地址 + 序列）

### 3.1 物理地址总表 [源码实证]

来源 `6856_map_part.h:3504-3512`、`硬件地址汇总.md:12-30`、`bcm963xx` 头：

```
XRDP_BASE              = 0x82000000
RGMII_BASE             = XRDP_BASE + 0xd98300 = 0x82d98300   ; RGMII 配置
WAN_MISC_BASE          = XRDP_BASE + 0xdb2000 = 0x82db2000   ; WAN 杂项
QEGPHY_BASE            = XRDP_BASE + 0xdb2200 = 0x82db2200   ; ★ 四口 EGPHY 控制
SGMII_BASE             = XRDP_BASE + 0xdb2280 = 0x82db2280
UNIMAC_BASE            = XRDP_BASE + 0x00da0000 = 0x82da0000 ; ★ 以太网 MAC
  UNIMAC_CFG_BASE      = 0x82da0000   （配置寄存器）
  UNIMAC_MIB_BASE      = 0x82da8000   （统计计数器，GRPKT/GTPKT 在此）
  UNIMAC_TOP_BASE      = 0x82daa000   （顶层控制）
MDIO_PHYS_BASE         = PERF_PHYS_BASE(0xff800000) + 0x2060 = 0xff802060  ; PERF 块 MDIO
UBUS_MAPPED_PHYS_BASE  = 0x83000000
  MST_PORT_NODE_B53    = 0x83020000 （CPU 端口）
  MST_PORT_NODE_DQM    = 0x830a4000
  MST_PORT_NODE_QM     = 0x830ac000
```

> 说明：`QEGPHY_BASE` 曾记录在 `硬件地址汇总.md` 未单列，本次从 `6856_map_part.h:3506` 补全为 `0x82db2200`。此地址**紧邻 GPON TX 熔断窗口 `0x82db0000..0x82db1bff`**（`M1_CB5_COLDBOOT_VERIFICATION.md:86-92`），属红线区，`0x82db2000/0x82db2200` 在其外，只读安全、写入需谨慎。

### 3.2 EGPHY 上电精确序列 [源码实证：`bcm_ethsw_phy.c:288-316`]

`gphy_powerup(phy_base, wkard_timeout, sphy_ctrl, qphy_ctrl, phy_test_ctrl)`：

```
1) if (qphy_ctrl && wkard_timeout!=0):  qphy_init_power_workaround()   (:202-233)
2) if (qphy_ctrl):  qgphy_powerup(phy_id, ...)                          (:175-199)
      ctrl  &= ~(IDDQ_BIAS | EXT_PWR_DOWN | PHYAD_BASE)                ; 清掉掉电/地址
      ctrl  |=  RESET | (phy_id << PHYAD_BASE_SHIFT)                    ; 置复位+phy地址
      ctrl  &= ~IDDQ_GLOBAL_PWR                                        ; 开全局电源
      写 qphy_ctrl ; udelay(1000)
      ctrl  &= ~RESET ; 写 qphy_ctrl ; udelay(1000)                     ; 释放复位
3) phy_id += 4
4) if (sphy_ctrl): 同构 sgphy_powerup()                                 (:146-173)
5) bcm_ethsw_phy_read_reg(phy_base, 0x2)   ← Dummy read，规避上电后首次 MDIO 读写失效 (:307-308)
6) qphy_fixup()/sphy_fixup() → phy_adjust_afe()                          (:271-284)
```

**QPHY 控制位域** [源码实证：`phy_drv_dsl_phy.c:43-57`]：

```
RESET          = 1<<11   (0x800)
EXT_PWR_DOWN   = 0xf<<1
IDDQ_BIAS      = 1<<0
IDDQ_GLOBAL_PWR= 0xf<<6
PHYAD_BASE     = 0x1f<<12
REF_CLK_FREQ   = 0x3<<17  (50MHz = 2<<17)
CK25_DIS       = 1<<10
```

**MDIO 读写** [源码实证：`bcm_ethsw_phy.c:15-70`，`bcm_ethsw.h:49-66`]：
- `mdio_cmd` 格式：`(phy_id<<21)&0x1f<<21 | (reg<<16)&0x1f<<16 | (CMD<<26) | data`
- `CMD`: C22_WRITE=1, C22_READ=2；`BUSY=bit29`，`FAIL=bit28`
- MDIO 寄存器基址由 DTS 资源 `"switchmdio-base"` 提供（`bcm_ethsw_impl1.c:215-218`），**本地源码未硬编码物理值** [待确认：运行时从 DTS 读]。

### 3.3 UNIMAC 初始化 [源码实证：`phy/hwapi_mac.h`、`硬件地址汇总.md:51-72`]

关键 API：`mac_hwapi_init_emac()` / `set_configuration()` / `set_speed()` / `set_duplex()` / `set_rxtx_enable()` / `set_sw_reset()` / `set_rx_max_frame_len()` / `set_tx_max_frame_len()` / `get_mac_status()`。

UNIMAC_CFG 关键偏移：`+0x08 RDP_CMD`（启收发）、`+0x44 RDP_MODE`（速率/双工）、`+0x608 RDP_RX_MAX_PKT_SIZE`、`+0x14 RDP_FRM_LEN`。MIB：`+0x28 GRPKT`、`+0x2c GRBYT`。

### 3.4 冷启实测状态 —— A 问题的决定性证据 [实测]

`docs/logs/m1_cb5_status_collect.log`、`m1_cb5_coldboot.log`：

```
[CFE 阶段]  Poll PHY Status register / PHY Status= 1 / ZQ Cal HP PHY      ← CFE 已完成 EGPHY 上电+link
[Linux]     dev=100a zone0=2c001d20 on=0 good=0 rst=1 st=0                 ← PMC 双域上电已跑
            dev=1013 zone0=2c001920 on=0 good=0 rst=1 st=0
[驱动]      XRDP v0.14 PROBE: no UNIMAC port moved GTPKT (p0 stuck at 00000000)
[/proc/net/dev] eth0: RX=0 TX=21
[ip link]   eth0 UP,LOWER_UP mtu 1500 master br-lan state UNKNOWN
[UNIMAC]    CMD=018000d7 MODE=00000039 max_pkt=0x28 frm_len=0x10003 (CFE 遗留值)
```

**判读**：
- CFE 已做 EGPHY 上电（`PHY Status=1`）、UNIMAC MAC 已配置（CMD/MODE/max_pkt 非 0）。**A 类寄存器在冷启不是缺口，补写无增量。**
- `p0 stuck at 0` + `state UNKNOWN` 是**数据面**症状（Runner 没把帧送到 UNIMAC TX），不是 PHY link 或 MAC enable 问题。
- 唯一值得读回确认的未决点：`on=0/good=0`（`2c001d20` 的 PWR_ON_STATE 位），历史 TFTP 引导下读也是类似值，语义需重解（`M1_CB5_PMC_DISASM_AND_DUAL_DOMAIN.md:199-204`）；但即使域显示 `on=0`，CFE PHY link=1 已证明硬件实际可用。

---

## 4. B 部分：真正干净的 ETH 数据面（UBUS/QM/DQM/BBH/Runner 路径）

### 4.1 原厂数据面真实架构 [反汇编实证，第119轮]

`M1_RUNNER_INIT_PATH.md:225-254`：反汇编原厂 `bcm_enet.ko`（152,064 B），重定位显示收包路径：

```
rdpa_cpu_send_sysb          ← 通过 rdpa CPU 对象收发（BDMF 抽象）
rdpa_cpu_int_disable/clear  ← 用中断，不是轮询
runner_ring_create_delete   ← 运行时创建 ring
mux_set_rx_index            ← rdpa mux 管理
enetx_rx_isr                ← RX ISR
bdmf_attrelem_*/bdmf_put    ← 全部 BDMF 对象模型
```

对比自研 mainline 驱动：直读 CFE 遗留 DRAM ring（`0x0127e4c0`）+ 1ms hrtimer 轮询 + 手写描述符解码。**结论原文："二者是完全不同的数据面架构。我们模拟的不是 bcm_enet 实际使用的路径。"**

### 4.2 原厂 `_data_path_init` 的缺失初始化链 [反汇编实证]

`M1_FINAL_BLOCKER_V217.md:62-80`、`M1_V219_BLOCKER.md`：原厂 `rdpa.ko` 的 `_data_path_init`（`.text+0x73ad0`）在微码加载前做整套 `init_data[]` 未覆盖的初始化：

| 顺序 | 调用 | rdpa.ko 偏移 | 作用 | 状态 |
|---|---|---|---|---|
| 1-4 | `ag_drv_ubus_slv_vpb/apb_base/mask_set` | — | UBUS 窗口 | v2.1.8 已闭环（`0x82d98004..`） |
| 5-6 | `ag_drv_ubus_mstr_en_set` ×2 | — | UBUS 主端口使能 | 已闭环 `mstr0 en=1` |
| 7 | `drv_qm_init` | 0x8a900 | QM 完整初始化 | 真实地址未知（见下） |
| 8 | `ag_drv_qm_rnr_group_cfg_set` ×8 | 0xe2408 | Runner 分组 | 未移植 |
| 9 | `ag_drv_fpm_init_mem_set`/`pool1_en_set` | 0xc5e30/0xc5f38 | FPM 池 | **BCM6856 无需介入**（bit 自清零、池已使能） |
| 10 | `ag_drv_sbpm_regs_init_free_list_set` ×2 | 0x10d5c0 | SBPM 空闲链表 | 写落地但 `RPLY` 恒 0 |

### 4.3 数据面关键物理地址（反汇编实证，`M1_V222_RDPA_STATIC_RE.md`）

```
DQM_ADDRS[0]          = 0x82180034   (.data 0x439e8)   ← DQM 真实基址
DQM_TOKEN_FIFO_ADDRS  = 0x82180080 / 0x82180084
DQM_FPM_ADDR_REG      = +0x18 → 0x8218004c
DQM_BUF_SIZE_REG      = +0x24 → 0x82180058
DQM_BUF_BASE_REG      = +0x28 → 0x8218005c   ; 编码 (phys>>8)|((phys>>32)<<24)
QM_ADDRS[0]           = 0x82100000   (.data 0x44648)
SBPM_ADDRS[0]         = 0x82d99000   (.data 0x45210)
PSRAM_MEM_ADDRS[0]    = 0x82600000   (.data 0x44638)   ; buffer 数据
PSRAM_ADDRS[0]        = 0x82d9a800   (.data 0x44500)   ; PSRAM 控制（驱动从未映射）
RNR_INST[0]           = 0x82c10000   ; 微码 SRAM（v2.1.8 已可写 8/8）
RNR_REGS core0        = 0x82d00000
```

`ag_drv_dqm_*_set` 反汇编：`str w2,[x1,#24]`(+0x18)/`str w1,[x2,#36]`(+0x24)/`str w2,[x1,#40]`(+0x28)（`@0xaed28/0xaedc8/0xaee90`）——与 `.rodata` 偏移表双重确认。

### 4.4 数据面未闭环的精确阻塞点 [实测]

```
SBPM_BN_ALLOC_RPLY @0x82d99008 恒 0       ← 分配器无可分配 buffer
GTPKT 冻结 0xda02→0xda03（补 SBPM 后仅 1 帧）
Linux 自持 dma_alloc_coherent ring 未落地（当前读 CFE 残留池 0x0127e4c0）
rdpa_cpu_ring_create_ring / rdd_cpu_rx_initialize 不在 rdpa.ko 符号表（可能在独立 rdd 模块或已内联）
```

**根因判定**：`BN_ALLOC_RPLY=0` 最可能是 `PSRAM_ADDRS[0]=0x82d9a800`（PSRAM 控制窗口）从未被驱动映射/配置，SBPM 无 buffer 池（[推断，未实测] `M1_V222_RDPA_STATIC_RE.md:99-112`）。

---

## 5. "仅补 EGPHY+UNIMAC+Runner 微码是否够" —— 明确证伪

| 已做（历史实测） | 结果 | 数据面 |
|---|---|---|
| PMC 双域上电 0x100a..0x1013 | cb5 通过，零 abort | 仍 p0 stuck |
| EGPHY link（CFE） | `PHY Status=1` | 仍 p0 stuck |
| Runner 微码 `writeq` 8/8 写入 + 核执行 | v2.1.8 通过，PC_STS 递增 | GRPKT/GTPKT 冻结 |
| UBUS VPB/APB/mstr 全部正确 | v2.1.8 读回正确 | 仍冻结 |
| QM/FPM/SBPM/BBH 全套初始化 | v2.2.0 执行 | GTPKT 仅 +1 帧，RPLY 恒 0 |

**结论**：ETH 数据面不是"寄存器序列缺失"型问题，而是"整套闭源 BDMF/rdpa ring 管理框架缺失"型问题。补寄存器序列（无论多精确）在无 BDMF 对象模型的自研驱动里无法消费帧。**这是 cb5 取证法与 eth0 问题的本质差异**：PMC 有裸 keyhole 序列可抄；eth0 数据面没有。

---

## 6. U-Boot 为何能通、冷启为何不通 —— 概念澄清 [实测+源码]

- 用户语境"冷启（CFE 未跑 TFTP）"：CFE 作为 BootROM 第一阶段**必然执行**（日志证实 EGPHY 上电、UBI 加载、`Booting from latest image` 都是 CFE 干的）；"冷启"= 不从 CFE TFTP 加载镜像、直接从 flash 引导。
- U-Boot 能 TFTP 27MB，是因为 `bcm6856_xrdp_start()` **不重新初始化数据面，直接复用 CFE ring**（`M1_RUNNER_INIT_PATH.md:279-289`，打印 `XRDP: reusing the CFE CPU-TX ring`）。同步轮询、单流、低速场景即可工作。
- mainline Linux 启动过程中（PCIe/DMA 枚举等）破坏了 CFE 遗留状态；自研驱动又不在 BDMF 层，于是数据面彻底断。**这是 Linux 侧架构问题，不是冷启物理层问题。**

---

## 7. 可执行最小补丁方案（不改驱动源码 / 不编译 / 本报告不实施）

> 以下为"若下一轮授权上机"的**候选路径**，按风险从低到高排列。本轮纯离线，均不执行。

### 路径 ①（推荐，只读诊断，单变量）：坐实 CFE 状态残留假设
在 coldboot 驱动 `probe()` 加**只读**寄存器快照（不改任何寄存器）：
```
读 0x82db2200 (QEGPHY_CTRL)  → 确认 RESET=0/IDDQ=0（CFE 已释放）
读 0x82da0000+0x44 (UNIMAC_MODE) + MIB GRPKT/GTPKT @0x82da8028
读 0x82d00000 (RNR GCTRL) / 0x82c10000 (INST 前 8 字)
读 0x82d98000..+0x18 (UBUS SLV 窗口)  → 确认 CFE 配置是否仍有效
```
判据：若 UBUS 窗口读回仍是 `VPB=82d00000/APB=82e00000` 且 EGPHY 已 up，则**彻底坐实"问题在 Linux 数据面架构而非冷启 PHY/MAC 寄存器"**，A 类补丁永久排除。

### 路径 ②（条件性）：若路径①发现 UBUS 窗口被 Linux 改写
按原厂顺序**恢复**（不是新写）UBUS 窗口 + 主端口使能（`M1_FINAL_BLOCKER_V217.md:85-90`），单变量验证 `GTPKT` 是否变化。**严禁**把 QM 参数写进 `0x82d98000`（已证伪 #2）。

### 路径 ③（架构级，需专门批准）：移植 rdpa_cpu ring 语义
在自研驱动实现：SBPM `PSRAM 控制窗口 0x82d9a800` 映射+配置 → `BN_ALLOC_RPLY` 驗證 → Linux `dma_alloc_coherent` 自建 RX/TX ring → 按反汇编写回 READ INDEX（`M1_READ_INDEX_BASE0.md`/`M1_READINDEX_TYPE0_CLARIFICATION.md`）。**这是多轮工程，非"最小补丁"**，须单独立项。

### 明确不做
- 不补 EGPHY/UNIMAC 寄存器写入（CFE 已初始化，无增量，且 `0x82db2000/0x82db2200` 紧邻 GPON TX 熔断红线区）。
- 不碰 `0x82140000` / `0x82d98000`（已证伪）。
- 不写任何 TX/Flash/槽位。

---

## 8. 核心发现一句话总结

**冷启 eth0 的瓶颈不在"少写了一组 EGPHY/UNIMAC 寄存器"（CFE 已把 PHY link 到 1、MAC 配好），也不在"微码没写进"（v2.1.8 已 8/8 成功），而在自研 mainline 驱动缺少原厂 rdpa/BDMF 整套闭源数据面框架——eth0 没有像 PMC 那样可照抄的裸寄存器序列，这正是 cb5 取证法在此处无法直接复刻的根本原因。**

---

## 9. 红线遵守确认

- 未碰 COM3 / 光猫 / 任何串口 / 任何硬件写入
- 未运行 CT210 编译、未打包、未刷机
- 未 `git commit` / `git push` / 改任何驱动源码
- 未碰 mtd0/mtd1/mtd2/mtd3/mtd4、未切槽、未解锁 GPON TX（五重熔断不动）
- 全程离线：文件读取 + grep，唯一写入是本报告文档
