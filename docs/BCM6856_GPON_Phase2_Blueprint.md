# BCM6856 GPON Phase 2 — 全开源工程蓝图（离线静态逆向成果）

> 里程碑：路线 3 · 线 B · 100% 离线静态逆向。分析对象：TEWA-1000G（`TY968560D9CT`）原厂固件
> `D:\UserData\666\01_router-openwrt_光猫与路由器\backups_关键备份与镜像\rootfs_orig\`。
> 工具：PVE CT210 `aarch64-openwrt-linux-musl-objdump` + 自写 ELF/描述符解析脚本；全程未碰 COM3 / 光猫 / Flash / Windows 网卡 IP / wincu。
>
> 本文是**汇总蓝图**，三块的完整证据链（反汇编行、符号偏移、全部位域、C 骨架）见配套详细文档：
> - 块 1：[GPON_P2_SerDes_Findings.md](GPON_P2_SerDes_Findings.md)
> - 块 2：[GPON_P2_PMD_Findings.md](GPON_P2_PMD_Findings.md)
> - 块 3：[GPON_P2_Runner_Findings.md](GPON_P2_Runner_Findings.md)
>
> 前置：[BCM6856_GPON_Blackbox_Recon.md](BCM6856_GPON_Blackbox_Recon.md)（Phase 1 静态侦察）、`gpon_phase1/`（Phase 1 RX-only 驱动 + 14 份微码）。

---

## 0. 全局安全模型（贯穿 Phase 2）

Phase 1 已在真机证明（`openwrt_boot51_v100_gpon.log`）：`bcm6856_gpon_rx.ko` 加载后三道 TX 熔断硬件锁死，`TX_DISABLED: YES / killswitch_verify=1`，全节点零 Oops。Phase 2 的**铁律**：

1. 任何 PON/SerDes/Runner 初始化之前，先执行并回读验证三重 TX 熔断（`FORCE_LBE@0x82db209c=0x0d`、`TEN@0x82db0004&=~0x81`（**注意：不是 0x82db0001，那是 TDLY 的第二字节**）、`GEARBOX_0@0x82db2004|=0x3`、`EARLY_TXEN@0x82db2030 bit26`、`MISCAC2@0x82db00e0 bit0 PLOAMU=0`）。
2. **永不执行**原厂发光/测距/突发/序列号发送路径：`ngpon_wan_top_enable_transmitter`(`bcm_pondrv`@0x1d0)、`gpon_ngpon_wan_top_set_lbe_invert`(@0x178)、`MISC_2.PMD_LN_TX_H_PWRDN=0`、`MISC_3.LASER_OE=1`、`MISC_2.PMD_TX_DISABLE=0`。
3. Runner 微码加载只在**隔离环境**（假 OLT / 光衰环回 / 无不间断上行）做，加载本身不发光，但必须先确认 Runner TX 通道处于复位。
4. 写操作全部通过裸 `readl/writel` + 回读校验；每一步可单独回退。

---

## 1. 块 1 — SerDes 2.488G GPON RX-only 锁相初始化（来自 `bcm_pondrv.ko`）

### 1.1 破解的描述符布局（方法论突破）
`bcm_pondrv.ko`（392,840 B）用 `ru_reg_rec`/`ru_field_rec` 描述寄存器。实测布局（ET_REL，st_value=段内偏移）：
- **FIELD 描述符（0x30 B）**：`mask@+0x18`(u32 LE)、`width@+0x20`(u32)、`lsb/shift@+0x24`(u32)。
- **REG 描述符（0x48 B）**：`blkoff@+0x18`(u32)，绝对地址 = 对应 `*_ADDRS` 指针 + blkoff。
- 解析脚本：`D:\UserData\666\_patch\pon_p2\parse_fields.py`。

### 1.2 ★ 用户点名确认：MISC_2 两道 lane 电源位（精确 bit）
`MISC_ADDRS = 0x82db2040`，`MISC_2` blkoff=0x08 → **绝对地址 0x82db2048**。

| 字段 | 精确 bit (mask) | width | RX-only 取值 | 含义 |
|---|---|---|---|---|
| **`MISC_2_PMD_LN_TX_H_PWRDN`** | **bit7 (0x80)** | 1 | **=1** | **TX lane 硬件断电**（写 1 关断 TX lane 电源） |
| **`MISC_2_PMD_LN_RX_H_PWRDN`** | **bit8 (0x100)** | 1 | **=0** | **RX lane 断电**（写 0 = RX lane 上电） |

原始描述符证据（parse_fields.py dump，fo=0x1a308/0x1a2d8）：
```
MISC_2_PMD_LN_TX_H_PWRDN: mask=0x00000080 width=1 lsb=7
MISC_2_PMD_LN_RX_H_PWRDN: mask=0x00000100 width=1 lsb=8
```

### 1.3 WAN TOP 关键寄存器位域全集（基址 0x82db2000）
| 寄存器 | 地址 | 关键字段（bit/mask/width） |
|---|---|---|
| MISC_0 | 0x82db2040 | `PMD_LANE_MODE` bits16-31(0xffff0000,w16)；`EPON_AE_2P5_FULL_RATE_MODE` bit12(0x1000)；REFIN/REFOUT/ONU2G/MDIO 诸位 |
| MISC_1 | 0x82db2044 | `PMD_CORE_0/1_MODE` |
| **MISC_2** | **0x82db2048** | `TX_H_PWRDN` bit7(0x80)；`RX_H_PWRDN` bit8(0x100)；`PMD_TX_DISABLE` bit9(0x200)；`LN_H_RSTB` bit2(0x4)；`LN_DP_H_RSTB` bit1(0x2)；`EXT_LOS` bit6(0x40)；`RX_MODE` bit0(0x1)；`TX_MODE` bits16-17(0x30000,w2)；`RX_OSR_MODE` bits20-23(0xf00000,w4)；`TX_OSR_MODE` bits12-15(0xf000,w4) |
| MISC_3 | 0x82db204c | `LASER_MODE` bits2-4(0x1c,w3)；`LASER_INVERT` bit1(0x2)；`LASER_OE` bit7(0x80)；WAN_INTERFACE_SELECT 等 |
| RESCAL_CFG | 0x82db2034 | `PWRDN` bit13(0x2000)；`RSTB` bit15(0x8000)；`DIAG_ON` bit14(0x4000)；`CTRL` bits0-12(0x1fff) |
| WAN_SERDES_PLL_CTL | 0x82db2050 | `PLL0_REFIN_EN` bit0；`REFOUT_EN` bit1；`LCREF_SEL` bit2 |
| PMI_LP_0/1/2/3 | 0x82db205c/60/64/68 | `EN` bit1；`WRITE` bit0；`ADDR` bits0-31；`WRDATA` bits16-31；`MASKDATA` bits0-15；`ACK` bit16；`ERR` bit17；`RDDATA` bits0-15 |
| SERDES_STATUS | 0x82db2094 | `PMI_LP_ACKNOWLEDGE` bit7(0x80)；`PMI_LP_ERROR` bit8(0x100)；STATUS[11:0]（CDR/lock） |
| FORCE_LBE_CONTROL | 0x82db209c | `CFG_FORCE_LBE` bit0；`VALUE` bit1；`OE` bit2；`OE_VALUE` bit3 |

### 1.4 初始化调用链
```
pon_drv_gpon_init @0x12e18 (0xe18 B)
  ├─ UtilGetChipRev
  ├─ wan_init.isra.0 @0x12610           ★ WAN_TOP/SerDes 初始化
  │    ├─ sgb_rescal_init @0x11e88      (RESCAL 校准 + readPONSerdesReg 轮询)
  │    ├─ set_pll_refclk @0x120c8       (PLL 参考时钟)
  │    ├─ ag_drv_early_txen_txen_set @0x14d90  ← TX 相关，RX-only 跳过
  │    └─ 直接 MMIO 写 MISC_0/1/2/3
  ├─ writePONSerdesReg @0x11910 × 95    ★ PMD 内部寄存器（MDIO 类，前导码 0x53e3）
  ├─ readPONSerdesReg @0x119f8 × 5
  ├─ rx_pi_spacing @0x12070              (RX PI 相位)
  └─ rx_sigdet_dis @0x12240 × 2          (RX 信号检测)
```
`writePONSerdesReg` 提取（脚本 `extract_serdes_writes.py`）：reg 仅 `0x800`/`0x900`（PMD 页/通道），val 形如 `0xffffd0xx`（PMD 内部寄存器地址编码，负数）。

### 1.5 ★ 2.488G GPON RX-only SerDes 初始化清单（严格剔除 TX 使能）
| 步 | 操作 | 值 | 理由 |
|---|---|---|---|
| 0 | 三重 TX 熔断（回读验证） | FORCE_LBE=0x0d,TEN&=~0x81,GEARBOX|=0x3 | 前提 |
| 1 | MISC_2 TX_H_PWRDN(bit7) | **1** | TX lane 断电 |
| 2 | MISC_2 PMD_TX_DISABLE(bit9) | 1 | PMD 发送器禁用 |
| 3 | MISC_3 LASER_OE(bit7) | 0 | 激光输出关 |
| 4 | MISC_2 RX_H_PWRDN(bit8) | **0** | RX lane 上电 |
| 5 | MISC_2 RX_MODE(bit0)+RX_OSR_MODE(bits20-23) | 原厂 2.488G 值 | RX 模式/过采样 |
| 6 | MISC_2 LN_H_RSTB(bit2)/LN_DP_H_RSTB(bit1)/POR_H_RSTB | 1 | 退出复位 |
| 7 | RESCAL_CFG：RSTB=1,PWRDN=0,启动校准 | — | SerDes 重校准 |
| 8 | 轮询 RESCAL_STATUS0.DONE/VALID | 至完成 | 校准收敛 |
| 9 | WAN_SERDES_PLL_CTL.REFIN_EN | 1 | PLL 参考时钟 |
| 10 | writePONSerdesReg RX/CDR 子集（95 步筛选） | 原厂值 | PMD CDR 2.488G |
| 11 | rx_pi_spacing / rx_sigdet_dis | 原厂值 | RX 相位/检测 |
| 12 | 读 SERDES_STATUS CDR lock + GPON RCVR_STATUS LOF | 等 LOF 0→1→0 | O1→O2 同步确认 |

**严格禁止**：`ngpon_wan_top_enable_transmitter`@0x1d0、`gpon_ngpon_wan_top_set_lbe_invert`@0x178、TX_H_PWRDN=0、LASER_OE=1、PMD_TX_DISABLE=0、95 步中 TX 相关寄存器写。

---

## 2. 块 2 — 光模块 / I2C / PMD 只读监控（来自 `pmd.ko` + `laser_dev.ko` + `pmd_fw_img.bin`）

### 2.1 光模块类型判定：Broadcom PMD 板载固件方案（非标准可插拔 SFF-8472）
- `pmd.ko` depends=bcm_pondrv，加载 `/etc/pmd_fw_img.bin`（50,968 B 高熵固件），日志 `PMD F/W DOWNLOAD DONE`、`pmd_gpon_2_1_board`/`GPON`/`XGPON1`，mailbox 消息机符号齐备。
- `laser_dev.ko`（作者 Tim Sharp，Broadcom）是对上层暴露的 **A2 DOM 兼容读字层**。
- 具体 PMD 芯片型号（BCM68900/68910 类）镜像无明文，[推测]不可确证。

### 2.2 只读监控量（SFF-8472 A2 DOM，`bcmsfp_read_word(bus, 1, off, &u16)`，失败初值 0xffff）
| 量 | A2 偏移（实证） | 换算（[推测]标准 SFF-8472） |
|---|---|---|
| 温度 | 0x60 | `raw_s16 / 256` °C |
| 电压 | 0x62 | `raw × 100e-6` V |
| TX 偏置电流 | 0x64 | `raw × 0.002` mA（RX-only raw=0 → 0 mA） |
| TX 光功率 | 0x66 | `raw × 0.1` µW；dBm=`10log10(raw)-40` |
| RX 光功率 | 0x68 | `raw × 0.1` µW；dBm=`10log10(raw)-40` |

- I2C 总线号：运行时 `opticaldet_get_xpon_i2c_bus_num(&i2c_bus)` 取得，未硬编码；slave 0x50/0x51 在 bcm_pondrv 外部模块（[推测]SFF 惯例）。
- laser_dev ioctl 常量：Temp=`0x80024f08`、V=`0x80024f05`、Bias=`0x80024f0a`（其余见 PMD findings）。
- **RX-only 判据**：Bias raw=0 → 0 mA（证明激光未加偏置）；raw==0xffff/调用失败 → N/A，勿当 65535。

### 2.3 PMD 原生底座（更深层）
- `pmd_op_i2c(op,reg,buf,len,read_flag)`@0x3900：reg 需 4 字节对齐；bcmsfp 帧 `[0]=0x07,[3]=op,[4]=reg_hi,[5]=reg_lo,[6..]=payload`。
- **出口邮箱 0x298 读 / 入口邮箱 0x29c 写**；`ru_reg_read(0x6ec)` 读 PMD 状态。
- `hm_mailbox_to_message`@0x5970 位布局：bit31=err、bit30=word、bits29..24=seq、bits23..16=len；`get_msg_type`: id≤0x7f 为 get。`pmd_msg_handler` 受 dev+0x100 spinlock 保护，须串行。
- 监控 msg id：0x7 周期温度、0x11 状态/温度、0x4 数据采集表（20 words: time/bias_min/max/mod_min/max/bias_avg/mod_avg/offset0/1/ext_temp/die_temp）、0x12 cal error、0x16 task stuck(bit0..3=Idle/laser/rssi/timer)、0x1b ESC alarm(bit0..3=burst enable/rogue/mod over current/bias over current)。

### 2.4 Phase 1.5 最小只读序列
优先复用 `laser_dev` ioctl / `bcmsfp_read_word` 读 A2 五字（不碰 PMD 原生 mailbox）；PMD 原生读温度走 msg 0x7、统计走 msg 0x4（须串行 + spinlock）。

---

## 3. 块 3 — Runner 14 份微码裸 MMIO 加载与唤醒（来自 `rdpa.ko`）

### 3.1 ★ 关键修正：SRAM 与寄存器基址
`0x82d00000 + core*0x1000` 是 **RNR_REGS_ADDRS 寄存器块**，不是指令 SRAM。`rdp_runner_core_addr[8]`（.bss+0xb2ac0）由 `drv_rnr_cores_addr_init`@0x8ba60 从 `RNR_MEM_ADDRS` 逐项 memcpy：
```
8ba88: ldr x1, [x3, x0]
8ba8c: str x1, [x4, x0]
```
Runner 各窗口基址（每核步长 0x20000）：
| 窗口 | Core0..7 基址 |
|---|---|
| RNR_MEM_ADDRS | 0x82c00000, 0x82c20000, 0x82c40000, 0x82c60000, 0x82c80000, 0x82ca0000, 0x82cc0000, 0x82ce0000 |
| RNR_INST_ADDRS | 0x82c10000, 0x82c30000, …, 0x82cf0000 |
| RNR_CNTXT_ADDRS | 0x82c18000 + 0x20000*i |
| RNR_PRED_ADDRS | 0x82c1c000, 0x82c3c000, …, 0x82cfc000 |
| RNR_REGS_ADDRS | 0x82d00000 + 0x1000*i |

### 3.2 ★ Core → 镜像槽映射（关键，非同序号！）
`rdp_core_to_image_map`@.data+0x355b0 = `{0,3,2,1,4,5,6,6}`。
- Core0→fw_binary_0、Core1→fw_binary_**3**、Core2→fw_binary_**2**、Core3→fw_binary_**1**、Core4→4、Core5→5、Core6→6、Core7→6（Core6/7 共用 slot6）。
- predict 同序号配对：`fw_predict_0/3/2/1/4/5/6/6`。
- `fw_inst_binaries`@.data+0x45e00、`fw_pred_binaries`@.data+0x45dc0（指针表）。
- 14 份二进制绝对文件偏移见 `gpon_phase1/FIRMWARE_MANIFEST.txt`。

### 3.3 加载规则（裸 MMIO 可复现）
- **微码** `drv_rnr_load_microcode`@0x8bc68：dest=RNR_INST_ADDRS[core]，src=fw_inst_binaries[slot]，8B 粒度 × 4096 次=32KB，每 8B 做 `rev32`（两个 32-bit lane 分别 bswap32）后写 SRAM：
  ```
  8bca8: cmp w0,#0x2000
  8bcac: ldr x1,[x1,x2]
  8bcb0: add x2,x2,#8
  8bcb4: rev32 x1,x1
  8bcb8: str x1,[x3,w4,uxtw #3]
  ```
  无 delay/poll。
- **预测表** `drv_rnr_load_prediction`@0x8bd48：dest=RNR_PRED_ADDRS[core]，1KB 的 u16 展开成 2KB（净效果 `u32 = h<<16`）：
  ```
  8bd78: ldrh w0,[x2],#2
  8bd80: rev32 x0,x0
  8bd84: str w0,[x1],#4
  ```
- **唤醒** `ag_drv_rnr_regs_cfg_cpu_wakeup_set`@0x109338：`writel(thread_mask, RNR_REGS_ADDRS[core]+0x4)`，core≤7、mask≤0xf：
  ```
  109358: ldr x2,[x3,w2,uxtw #3]
  10935c: str w1,[x2,#4]
  ```
  函数内无 delay/poll。
- 初始化顺序 `_data_path_init`@0x7455c：`cores_addr_init → mem_init → load_microcode → load_prediction → gen_cfg → sch_cfg`；加载后无自动全核唤醒路径。

### 3.4 Phase 2 隔离环境裸 MMIO 加载器骨架（核心）
```c
#define RNR_MEM_BASE   0x82c00000UL
#define RNR_INST_OFF   0x10000UL
#define RNR_PRED_OFF   0x1c000UL
#define RNR_REGS_BASE  0x82d00000UL
static const int core2slot[8] = {0,3,2,1,4,5,6,6};

/* 1) 先确认三重 TX 熔断 + Runner TX 通道复位（安全前提） */
assert_tx_killswitch_locked();

/* 2) 逐核加载 microcode: 8B 粒度 + rev32 */
for (core = 0; core < 8; core++) {
    u32 __iomem *dst = ioremap(RNR_MEM_BASE + core*0x20000 + RNR_INST_OFF, 0x8000);
    const u64 *src = fw_binary[core2slot[core]];   /* 32KB */
    for (i = 0; i < 4096; i++) {
        u64 w = src[i];
        u64 swapped = ((u64)bswap32((u32)w) << 32) | bswap32((u32)(w >> 32));
        writeq(swapped, dst + i);                   /* 8B 写 */
    }
    /* 3) prediction: u16 -> u32 = h<<16, 1KB -> 2KB */
    u32 __iomem *pdst = ioremap(RNR_MEM_BASE + core*0x20000 + RNR_PRED_OFF, 0x800);
    const u16 *psrc = fw_predict[core2slot[core]];  /* 1KB */
    for (j = 0; j < 512; j++)
        writel((u32)psrc[j] << 16, pdst + j);
}
/* 4) 唤醒（隔离环境内，确认无上行光后才置 mask） */
writel(thread_mask, RNR_REGS_BASE + core*0x1000 + 0x4);
/* 5) 回读校验：wakeup getter 读回 &0xf；SRAM 抽查 rev32 后首 8B */
```
**安全守则**：加载本身不发光，但唤醒 Runner 后 TX 队列可能就绪——只在假 OLT/光衰环回隔离环境执行；执行前后都回读三重熔断；绝不调用 `ngpon_wan_top_enable_transmitter`。

---

## 4. 三块交叉结论与 Phase 1.5 / Phase 2 落地顺序

1. **Phase 1.5（接纤 RX-only 同步，最低风险）**：块 1 的 RX-only SerDes 清单（TX lane bit7=1 断电 + RX lane bit8=0 上电）+ 块 2 的 laser_dev A2 DOM 只读监控（确认 Bias=0mA）+ 已有 `bcm6856_gpon_rx.ko` 的 O1→O2 侦测，验证真纤下行同步（LOF 0→1→0、PLOAMd 可读）。
2. **Phase 2（隔离环境 Runner 数据面）**：块 3 裸 MMIO 加载 14 份微码（注意 Core→slot 映射 {0,3,2,1,4,5,6,6} + rev32），假 OLT/光衰环回下唤醒，全程三重熔断 + 隔离边界。
3. **未确证项清单**（不编造，标注 [推测]）：PMD 具体芯片型号、I2C slave 地址、SFF 换算系数标定、PMD msg id 精确字段语义、laser_dev ioctl 宏名——均需真机/更多信息确认。

## 5. 证据与脚本索引
- 三块详细文档：`GPON_P2_SerDes_Findings.md` / `GPON_P2_PMD_Findings.md` / `GPON_P2_Runner_Findings.md`（本文同目录）。
- 逆向脚本（本地）：`D:\UserData\666\_patch\pon_p2\{copy.py,parse_fields.py,dis_funcs.sh,extract_serdes_writes.py}`；CT210 `/root/pon_p2/`。
- 反汇编留存：CT210 `/tmp/pondrv.dis`（24,033 行）、`/tmp/pmd.dis`、`/tmp/laser_dev.dis`（/tmp 不持久，需时重生成）。
- 原厂二进制：`D:\UserData\666\_patch\pon_p2\{bcm_pondrv.ko,pmd.ko,laser_dev.ko,rdpa.ko,pmd_fw_img.bin}`。
