# TEWA-1000G（Broadcom BCM6856）原生 OpenWrt 移植 + GPON 光口 RX-only 工程

> **设备**：天邑 TEWA-1000G（`TY968560D9CT`，Broadcom BCM6856 双核 Cortex-A53 @1.5GHz + 512MB RAM + 256MB NAND）
>
> **当前状态**：主线 OpenWrt `25.12`（Linux `6.12.120`）千兆 `eth0` 纯 RAM 实机已通；GPON 光口推进到 **Phase 1.7 `v0.4.0-phase1.7-rxonly`** —— 五重硬件 TX 熔断（含 SerDes TX lane 物理断电）、2.488G RX-only SerDes 初始化、I2C 只读光功率监控、8 个 debugfs 节点（新增 `serdes_pmi` 只读 PMI 诊断）、可选 `serdes_rx_45=1` 白名单纯 RX 45 步子集、`/usr/bin/gpon-watch` 一键 SSH 监控、正式 `kmod-bcm6856-gpon-rx` 软件包（`PKG_RELEASE:=4`）。PMI 间接总线协议与 95 步 A/B/C 分类见 `docs/GPON_P2_SerDes_PMI_Protocol.md` 与 `docs/GPON_P2_SerDes_Classify.md`。

---

## 一、里程碑状态表

| # | 里程碑 | 版本 | 状态 | 关键实测证据 |
|:--:|---|:---:|:---:|---|
| 1 | **OpenWrt `25.12` 千兆 `eth0`** | `v1.0.0` | ✅ 已通 | 纯 RAM 启动；`ping` `<1ms`；LuCI HTTP `200 OK`；SSH/SCP 双向可用；预留 `16 MiB` `no-map` 区 |
| 2 | **U-Boot `2025.10` v3** | `v3` | ✅ 已通 | 纯 RAM 加载，串口 `ping 192.168.1.2 is alive` |
| 3 | **GPON Phase 1.7（RX-only）** | `v0.4.0-phase1.7-rxonly` | ✅ 已构建 | 五重硬件 TX 熔断（含 `MISC_2` bit7/bit9 SerDes TX 断电）· 2.488G RX-only SerDes · I2C 只读光功率 · 8 个 debugfs 节点（新增 `serdes_pmi`）· 可选 `serdes_rx_45` 白名单 RX 子集 · `gpon-watch` · `kmod-bcm6856-gpon-rx` r4 · PMI 协议破译 + 95 步 A/B/C 分类 |
| 4 | 光口 O1→O2 下行同步 | — | ⏳ 待接纤实测 | 驱动与安全边界已就绪，等待按 §四 的只读指南验证 |
| 5 | 原厂 OpenWrt `21.02.7` 全硬件移植（历史基线） | `v12/v13` | ✅ 归档 | 4 口千兆 LAN + 双频 WiFi + USB + NAT + 中文 LuCI + JFFS2 持久化，双次冷启动通过（详见 `docs/FINAL_REPORT_owrt_v12.md`） |

### 1.1 三层安全边界（本项目所有阶段共用）

1. **硬件熔断优先**：任何 PON/SerDes/Runner 初始化之前，先写并回读验证全部熔断；验证失败即拒绝加载（`-EIO`）。
2. **永不执行发光路径**：原厂 `ngpon_wan_top_enable_transmitter` / `set_lbe_invert` / `MISC_2.TX_H_PWRDN=0` / `MISC_3.LASER_OE=1` / `MISC_2.PMD_TX_DISABLE=0` 一律不实现、不调用。
3. **只读监控**：debugfs 全部 `0444`；唯一可写的 `tx_killswitch` 只接受 `1`（重新拉紧熔断），永不放开。

---

## 二、GPON Phase 1.6 交付物

### 2.1 五重硬件 TX 熔断（`killswitch_assert()` + `killswitch_verify()`）

| 熔断 | 寄存器 | 地址 | 操作 | 回读判据 |
|:--:|---|---|---|---|
| 1 | `WAN_TOP FORCE_LBE_CONTROL` | `0x82db209c` | 写 `0x0000000D` | `(v&0x0d)==0x0d && (v&0x02)==0` |
| 2 | `GPON MAC TEN` | `0x82db0004` | 清 bit0 `TXEN` + bit7 `MISCTXEN` | `(v&0x81)==0` |
| 3 | `WAN_TOP GEARBOX_0` | `0x82db2004` | 置 bit0/bit1（TXPG + TXFIFO 复位） | `(v&0x3)==0x3` |
| 4 | `WAN_TOP EARLY_TXEN_CFG` | `0x82db2030` | 置 bit26 `EARLY_TXEN_BYPASS` | `(v&bit26)!=0` |
| 5a | `GPON MISCAC2` | `0x82db00e0` | 清 bit0 `PLOAMU` | `(v&1)==0` |
| **5b** | **`WAN_TOP MISC_2`** | **`0x82db2048`** | **置 bit7 `PMD_LN_TX_H_PWRDN=1`（TX lane 断电）+ bit9 `PMD_TX_DISABLE=1`；清 bit8 `PMD_LN_RX_H_PWRDN=0`（RX lane 保持上电）** | `(v&0x280)==0x280 && (v&0x100)==0` |
| 附加 | `WAN_TOP MISC_3` | `0x82db204c` | 清 bit7 `LASER_OE` | `(v&0x80)==0` |

> **bit8 绝不能被置 1**：`PMD_LN_RX_H_PWRDN=1` 会切断 RX lane 电源，接收侧直接失效。RX-only 的正确组合是 **TX 断电 + RX 上电**。

### 2.2 2.488G RX-only SerDes 初始化（`init_serdes=1`，默认开）

`serdes_rx_only_init()` 实现蓝图 §1.5 中**已确证**的步骤：

| 步 | 操作 | 说明 |
|:--:|---|---|
| 1-2 | `MISC_2` TX 断电 + PMD TX 禁用 | 与熔断 5b 同一网络，双保险 |
| 3 | `MISC_3.LASER_OE=0` | 激光输出恒关 |
| 4 | `MISC_2.RX_H_PWRDN=0` | RX lane 上电 |
| 5 | `MISC_2.RX_MODE` / `RX_OSR_MODE` | **仅在显式传 `rx_mode=`/`rx_osr_mode=` 时应用**；原厂 2.488G 值未确证，默认不动硬件原值 |
| 6 | `MISC_2.LN_H_RSTB=1` / `LN_DP_H_RSTB=1` | 释放 lane / datapath 复位 |
| 7 | `RESCAL_CFG.RSTB=1, PWRDN=0` | 启动 SerDes 重校准 |
| 8 | 轮询 `RESCAL_STATUS0` 收敛 | **有界**：200 × 1 ms = 200 ms 上限，绝不死循环 |
| 9 | `WAN_SERDES_PLL_CTL.PLL0_REFIN_EN=1` | PLL 参考时钟使能 |

**明确跳过**（`dmesg` 会打印原因，绝不静默）：原厂 `writePONSerdesReg` × 95、`rx_pi_spacing`、`rx_sigdet_dis` —— 其 PCS SerDes MDIO 传输层（前导码 `0x53e3`）与逐寄存器取值尚未确证，盲放可能触达 TX lane。

**函数返回前强制执行 `killswitch_assert()`**，确保没有任何 SerDes 步骤把发射器留在武装状态。

### 2.3 I2C 只读光功率（`debugfs/optical`，0444）

- 若 `CONFIG_I2C` 启用，`i2c_get_adapter(0..2)` 逐个探测，对 `0x51`（SFF-8472 A2h）与 `0x50`（A0h）做**纯读**事务。
- 唯一上线字节是任何 I2C 读都必需的一字节偏移指针，**不写任何 I2C 寄存器**。
- 换算：`Temp 0x60`（有符号 /256 °C）、`Vcc 0x62`（×100 µV）、`TX_Bias 0x64`（×0.002 mA）、`TX_Power 0x66`（×0.1 µW）、`RX_Power 0x68`（×0.1 µW + 近似 dBm，纯整数 log10 查表，无浮点）。
- **`TX_Bias` 是本项目最关键的一条铁证**：RX-only 下 raw 必须为 `0` → `0.000 mA`；若非零会直接打印 `WARNING: laser is biased!`。
- 未检测到 adapter 或从机时优雅输出 `I2C bus/slave not detected (N/A - safe fallback)` + 扫描到的 adapter 数，**绝不 Oops**。
- 已知背景：本机光引擎是**板载 Broadcom PMD + `pmd_fw_img.bin` mailbox 方案**，并非标准可插拔 SFF-8472 EEPROM，因此 `0x51` 无应答属预期，此时该节点即走 N/A 分支。

### 2.4 debugfs 节点（7 个）

| 节点 | 权限 | 内容 |
|---|:---:|---|
| `status` | 0444 | TX 熔断总判、O1/O2 判定、LOF/FEC/LCDG/BIT_ALIGN、21 个 PM 计数器 |
| `regs` | 0444 | WAN TOP（含 RESCAL / MISC_0..3 / PLL）+ GPON TX/RX + BWMAP 全量实时值 |
| `tx_killswitch` | 0644 | 五重熔断逐位回读；**写 `1` 只重新熔断，永不放开** |
| `rx_sync` | 0444 | GTC PSync/Superframe 同步 + PLOAM/PM 交叉验证 |
| `ploamd` | 0444 | `RX_PLOAM` ONU_ID/PARAMS + PLOAM 相关 PM |
| `bwmap` | 0444 | `BWMAP_RECORD` CONFIG/ENABLE/STATUS/READ_IF/RDATA |
| **`optical`** | 0444 | SFF-8472 A2h DOM 只读（Temp/Vcc/TX_Bias/TX_Power/RX_Power） |

### 2.5 已编译产物（`v0.3.0`，实测）

| 文件 | 大小 | MD5 | SHA256 |
|---|---:|---|---|
| `gpon_phase1/bcm6856_gpon_rx.ko` | 153,704 B | `e4fe470ad46790bcd0f458de6dc918cf` | `0a871d6d3587a0f56324dc2a159b38fbc75692a179fd7cc099e9cc579136da35` |
| `mainline_6.12/openwrt_initramfs/bcm6856_gpon_rx.ko` | 153,704 B | 同上（同一文件） | 同上 |
| `releases/openwrt-25.12-tewa1000g/packages-test/kmod-bcm6856-gpon-rx-6.12.120-r2.apk` | 13,159 B | `4d971c223396e51e52426b4ba67906ba` | `cb5f9fcde7ed9519509af3c73ab98f1e49012c0225c265cc5be2baced3b42a96` |

- `vermagic=6.12.120 SMP mod_unload aarch64`
- apk 内 ko 已 strip（39,024 B，sha256 `c925c551c618c0124674684fa4b97fd3b817258a92bf137b23480f9d6fb8f750`）
- 包元数据：`name: kmod-bcm6856-gpon-rx`、`version: 6.12.120-r2`、`arch: aarch64_cortex-a53`、`depends: kernel=6.12.120~ace213a54ce658eb9e2286dc9d96c0c1-r1`
- **无 `/etc/modules.d/*`** → 确认不自启，按需 `insmod`/`modprobe`
- 构建：CT210 `make package/kernel/bcm6856-gpon-rx/compile -j4`，**0 Error / 0 Warning**

---

## 三、现网光纤只读 `O1→O2` 实测指南

> **前提**：全部操作在自有设备的纯 RAM 环境内；不写 Flash、不改 CFE、不发送任何上行。
> **判据**：全过程 `TX_DISABLED: YES` 必须始终成立。

### 3.1 上机顺序

```bash
# 1) 加载前先记录基线（无驱动时读不到，此步仅确认模块未自动加载）
lsmod | grep -c bcm6856_gpon_rx          # 期望 0

# 2) 加载（probe 的第一条硬件写即五重熔断）
insmod /lib/modules/6.12.120/bcm6856_gpon_rx.ko
dmesg | grep -E "bcm6856-gpon-rx" | tail -20

# 3) 第一件事：确认熔断
cat /sys/kernel/debug/bcm6856_gpon_rx/tx_killswitch
#   期望 overall killswitch_verify=1，且 FUSE 5b 三行分别为 1 / 0 / 1

# 4) 接纤后观察同步（不接纤应稳定为 O1）
watch -n1 'cat /sys/kernel/debug/bcm6856_gpon_rx/rx_sync'
#   O1-Initial  -> LOF=1
#   O2-Standby  -> LOF=0 且 LCDG_STATE=1

# 5) 光功率只读（Bias 必须是 0）
cat /sys/kernel/debug/bcm6856_gpon_rx/optical
#   TX_Bias (0x64) = 0.000 mA  <-- LASER NOT BIASED (expected for RX-only)
#   RX_Power (0x68) = ... 若 N/A 说明 PMD mailbox 未应答，属预期

# 6) 卸载时必须再次熔断
rmmod bcm6856_gpon_rx && dmesg | tail -3
```

### 3.2 期望观测矩阵

| 观测点 | 无纤（O1） | 接纤（O1→O2） | 异常含义 |
|---|---|---|---|
| `RCVR_STATUS` LOF | `1` | `0` | 恒 `1` → 无下行光或 SerDes 未锁 |
| `LCDG_STATE` | `0` | `1` | `LOF=0` 但 `LCDG=0` → 帧头未对齐 |
| `TX_Bias` | `0.000 mA` | `0.000 mA` | **非 0 → 立即停机**，说明激光被加偏置 |
| `tx_killswitch` | `verify=1` | `verify=1` | **任何 `0` → 立即 `rmmod` 并复查接线** |
| `SERDES_STATUS[11:0]` | 任意 | CDR lock 位稳定 | 抖动 → 光衰过大或速率不匹配 |

### 3.3 流氓 ONU 安全红线（必读）

接在**现网 PON 树**上时，一个错误的上行突发会干扰同树所有用户。因此：

1. **绝不置位任何 TX 使能**：`TEN.TXEN`、`TEN.MISCTXEN`、`MISC_2.PMD_TX_DISABLE=0`、`MISC_2.PMD_LN_TX_H_PWRDN=0`、`MISC_3.LASER_OE=1` 全部禁止。本项目代码里不存在这些路径，改代码前请先读 `gpon_phase1/README.md` §2。
2. **绝不上报 `ONU_ID`**：`RX_PLOAM.ONU_ID_DISABLE` 保持 `1`，否则会与在网 ONU 的 ID 冲突。
3. **绝不发送 PLOAM / 测距 / 序列号**：`MISCAC2.PLOAMU` 恒 `0`；无 ranging、无 Serial_Number_ONU、无 dying gasp。
4. **接纤前先确认熔断**：`cat tx_killswitch` 读到 `verify=1` 才插纤；拔纤后再次确认。
5. **优先用光衰/环回而非现网分光器**：条件允许时用光衰器 + 独立分光支路，彻底隔离现网影响。
6. **一次只接一根纤**，不要在同一分光器上同时接原厂光猫与本板。
7. **出现任何 `TX_Bias != 0` 或 `verify=0` 立即 `rmmod` 并断电**，不要在带电状态排查。

---

## 四、仓库结构

```text
├── README.md                              # 本文件：里程碑 + Phase 1.6 交付 + 只读实测指南
├── docs/
│   ├── BCM6856_GPON_Blackbox_Recon.md      # Phase 1 静态侦察（寄存器真值表）
│   ├── BCM6856_GPON_Phase2_Blueprint.md    # Phase 2 离线逆向总蓝图
│   ├── GPON_P2_SerDes_Findings.md          # 块 1：SerDes 位域与初始化链
│   ├── GPON_P2_PMD_Findings.md             # 块 2：光模块 / I2C / PMD 只读协议
│   ├── GPON_P2_Runner_Findings.md          # 块 3：Runner 微码加载
│   ├── GPON_Phase1.5_v0.2.0_RegisterFix_Report.md
│   ├── OPENWRT_FLASH_GUIDE.md              # 21.02.7 历史基线的提取/构建/刷机/回退教程
│   └── FINAL_REPORT_owrt_v12.md            # 21.02.7 冷启动与持久化实测报告
├── gpon_phase1/                            # Phase 1.6 RX-only 驱动
│   ├── bcm6856_gpon_rx.c                   # v0.3.0-phase1.6-rxonly 源码
│   ├── bcm6856_gpon_rx.ko                  # 编好的模块（不提交 git）
│   ├── extract_pon_fw.py                   # 14 份微码合法提取器
│   ├── FIRMWARE_MANIFEST.txt               # offset/size/MD5 + 版权边界声明
│   └── README.md                           # 驱动设计与安全铁律
├── openwrt_packages/bcm6856-gpon-rx/        # OpenWrt 25.12 软件包（与 CT210 树内一致）
│   ├── Makefile                            # KernelPackage，PKG_RELEASE:=2
│   └── src/{Makefile, bcm6856_gpon_rx.c}
├── releases/openwrt-25.12-tewa1000g/packages-test/
│   └── kmod-bcm6856-gpon-rx-6.12.120-r2.apk
├── openwrt/                                # 21.02.7 历史基线（taskset / kmods / overlay / scripts）
└── hardware/                               # 原厂内核 .config、vermagic、MTD/UBI、设备树档案
```

---

## 五、构建

```bash
# 正式软件包（OpenWrt 25.12，推荐）
cd /root/work/openwrt-25.12
printf 'CONFIG_PACKAGE_kmod-bcm6856-gpon-rx=m\n' >> .config   # 首次需要
make package/kernel/bcm6856-gpon-rx/compile -j4               # 严禁 -j8
# 产物：
#   build_dir/.../bcm6856-gpon-rx/bcm6856_gpon_rx.ko
#   bin/targets/bcm4908/generic/packages/kmod-bcm6856-gpon-rx-6.12.120-r2.apk
```

模块参数：`enable_rx=1`、`lof_params=0x22`、`init_serdes=1`、`rx_mode=-1`、`rx_osr_mode=-1`、`dry_run=0`（`dry_run=1` 完全不写硬件，可做安全自检）。

---

## 六、免责声明

本项目所有代码与文档仅用于**个人合法自有设备**的技术研究与学习。接在现网 PON 上时，任何误发的上行突发都可能影响同树其他用户 —— 请严格遵守 §3.3 的流氓 ONU 红线。刷写嵌入式固件存在风险，操作前请完整备份 `mtd2`/`mtd3`/`mtd4`。
