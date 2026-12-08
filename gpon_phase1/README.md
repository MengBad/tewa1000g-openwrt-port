# BCM6856 GPON Phase 1.7 — RX-only 只读光口驱动 `v0.4.0`

> 目标：在**不写 Flash、不碰 COM3、不碰光猫**的前提下，用主线 Linux `6.12.120`
> 从零构建一个**物理上无法发光**的 GPON 下行侦测驱动。
>
> 静态依据：[`docs/BCM6856_GPON_Blackbox_Recon.md`](../docs/BCM6856_GPON_Blackbox_Recon.md)、
> [`docs/BCM6856_GPON_Phase2_Blueprint.md`](../docs/BCM6856_GPON_Phase2_Blueprint.md)、
> [`docs/GPON_P2_SerDes_Findings.md`](../docs/GPON_P2_SerDes_Findings.md)、
> [`docs/GPON_P2_PMD_Findings.md`](../docs/GPON_P2_PMD_Findings.md)。

## 目录内容

| 文件 | 作用 |
|---|---|
| `extract_pon_fw.py` | 从原厂 `rdpa.ko` 提取 14 份 Runner PON 微码（7×32 KB + 7×1 KB），逐项 MD5 校验 |
| `FIRMWARE_MANIFEST.txt` | 14 份微码的 offset/size/MD5 + 版权边界声明 |
| `firmware/` | 提取出的 `.bin`（**不提交 git**，见 `firmware/.gitignore`） |
| `bcm6856_gpon_rx.c` | Phase-1.7 RX-only 驱动源码（`v0.4.0-phase1.7-rxonly`；8 节点含 `serdes_pmi`、可选 `serdes_rx_45`）|
| `Makefile` | 外部模块编译（不改主内核树） |
| `bcm6856_gpon_rx.ko` | 编好的内核模块（编译后填入） |

## 1. 微码提取（可复现）

```bash
python3 extract_pon_fw.py --strict
# 14/14 MD5 OK；输出 firmware/ 与 FIRMWARE_MANIFEST.txt
```

- 来源：`tewa1000g-openwrt-port/modules/rdpa.ko`（5,271,304 B，`4.1.51 SMP preempt mod_unload aarch64`）
- 偏移是**绝对文件偏移**（已 4/4 验证，非 `.data` 段内相对）
- 命名：`bcm6856_pon_fw_0..6.bin`（Runner Core 指令流）+ `bcm6856_pon_predict_0..6.bin`（配对常量表）
- 配对规则：`fw_N` 必须与 `predict_N` 同序号配对加载
- 运行时路径：`/lib/firmware/brcm/bcm6856_pon_fw_0.bin` 等

**版权边界**：`.bin` 派生自 Broadcom 闭源 `rdpa.ko`，仅供自有硬件本地离线研究。
**只提交脚本与清单，不提交 `.bin`。**

## 2. 驱动安全设计（铁律）

### 2.1 五重硬件 TX 熔断

`probe()` 的第一条硬件写就是五重激光器熔断，在任何其他初始化之前：

| 熔断 | 寄存器 | 地址 | 操作 | 回读判据 |
|:--:|---|---|---|---|
| 1（最强） | `WAN_TOP FORCE_LBE_CONTROL` | `0x82db209c` | 写 `0x0000000D` → `CFG_FORCE_LBE=1`/`OE=1`/`OE_VALUE=1`/**`VALUE=0`**，LBE 恒低 | `(v&0x0d)==0x0d && (v&0x02)==0` |
| 2 | `GPON MAC TEN`（**u32，不是 `0x82db0001`**） | `0x82db0004` | 清 bit0 `TXEN` + bit7 `MISCTXEN` | `(v&0x81)==0` |
| 3 | `WAN_TOP GEARBOX_0` | `0x82db2004` | 置 bit0/bit1，保持 TX FIFO/PG 复位 | `(v&0x3)==0x3` |
| 4 | `WAN_TOP EARLY_TXEN_CFG` | `0x82db2030` | 置 bit26 `EARLY_TXEN_BYPASS` | `(v & 0x04000000)!=0` |
| 5a | `GPON MISCAC2` | `0x82db00e0` | 清 bit0 `PLOAMU`（PLOAM 上载 = 上行 TX 路径） | `(v&1)==0` |
| **5b（Phase 1.6 新增）** | **`WAN_TOP MISC_2`** | **`0x82db2048`** | **置 bit7 `PMD_LN_TX_H_PWRDN=1`（TX lane 硬件断电）+ bit9 `PMD_TX_DISABLE=1`（PMD 发送器禁用）；清 bit8 `PMD_LN_RX_H_PWRDN=0`（RX lane 保持上电）** | `(v&0x280)==0x280 && (v&0x100)==0` |
| 附加 | `WAN_TOP MISC_3` | `0x82db204c` | 清 bit7 `LASER_OE` | `(v&0x80)==0` |

> ⚠️ **bit8 绝不能被置 1**。`PMD_LN_RX_H_PWRDN=1` 会切断 RX lane 电源，接收侧直接失效。
> RX-only 的正确组合是 **TX 断电 + RX 上电**，两者方向相反，不要写反。
>
> ⚠️ **bit7 是「写 1 断电」而非「写 1 上电」**。描述符实测：`MISC_2_PMD_LN_TX_H_PWRDN: mask=0x00000080 width=1 lsb=7`，
> 与 `RX_H_PWRDN`（bit8）同名同向，均为「power down」。

### 2.2 回读校验与拒载

`killswitch_verify()` 要求全部熔断位同时成立，任一失败 → `probe()` 返回 `-EIO`，**模块拒绝加载**：

```
(lbe & 0x0d) == 0x0d  &&  (lbe & 0x02) == 0
&& (ten & 0x81) == 0
&& (gbx & 0x03) == 0x03
&& (early & 0x04000000) != 0
&& (miscac2 & 0x01) == 0
&& (misc2 & 0x280) == 0x280  &&  (misc2 & 0x100) == 0
&& (misc3 & 0x80) == 0
```

### 2.3 无 TX 代码

全文件**无任何** TX 发光/测距/突发/序列号发送代码。只有寄存器读 + O1→O2 下行同步侦测。
实测审计：`readb`/`writeb` 计数 `0`，`readl`/`writel` 计数 `108`（全部 32-bit 对齐）。

### 2.4 卸载与 debugfs 写入

- `remove()` 时再次触发熔断，绝不把激光器留在武装状态。
- `tx_killswitch` 节点写 `1` 只会**重新拉紧**熔断，永不放开（写其他任何字符返回 `-EPERM`）。

## 2.5 2.488G RX-only SerDes 初始化（`init_serdes=1`，默认开）

`serdes_rx_only_init()` 只实现蓝图 §1.5 中**已确证**的步骤：

| 步 | 操作 | 备注 |
|:--:|---|---|
| 1-2 | `MISC_2` TX 断电 + PMD TX 禁用 | 与熔断 5b 同一网络，双保险 |
| 3 | `MISC_3.LASER_OE=0` | 激光输出恒关 |
| 4 | `MISC_2.RX_H_PWRDN=0` | RX lane 上电 |
| 5 | `MISC_2.RX_MODE` / `RX_OSR_MODE` | **仅在显式传 `rx_mode=` / `rx_osr_mode=` 时应用**；原厂 2.488G 取值未确证，默认不动硬件原值 |
| 6 | `MISC_2.LN_H_RSTB=1` / `LN_DP_H_RSTB=1` | 释放 lane / datapath 复位 |
| 7 | `RESCAL_CFG.RSTB=1, PWRDN=0` | 启动 SerDes 重校准 |
| 8 | 轮询 `RESCAL_STATUS0` 收敛 | **有界**：200 × 1 ms = 200 ms 上限，绝不死循环 |
| 9 | `WAN_SERDES_PLL_CTL.PLL0_REFIN_EN=1` | PLL 参考时钟使能 |

**明确跳过**（`dmesg` 会打印原因，绝不静默）：

- 原厂 `writePONSerdesReg` × 95：其 PCS SerDes MDIO 传输层（前导码 `0x53e3`）与逐寄存器取值尚未确证，盲放可能触达 TX lane。
- `rx_pi_spacing` / `rx_sigdet_dis`：同上。

**函数返回前强制执行 `killswitch_assert()`**，确保没有任何 SerDes 步骤把发射器留在武装状态。

## 2.6 I2C 只读光功率（`debugfs/optical`）

- `CONFIG_I2C` 启用时，`i2c_get_adapter(0..2)` 逐个探测，对 `0x51`（SFF-8472 A2h）与 `0x50`（A0h）做**纯读**事务。
- 唯一上线字节是任何 I2C 读都必需的一字节偏移指针，**不写任何 I2C 寄存器**。
- 换算：`Temp 0x60`（有符号 /256 °C）、`Vcc 0x62`（×100 µV）、`TX_Bias 0x64`（×0.002 mA）、`TX_Power 0x66`（×0.1 µW）、`RX_Power 0x68`（×0.1 µW + 近似 dBm，纯整数 log10 查表，无浮点）。
- **`TX_Bias` 是最关键的铁证**：RX-only 下 raw 必须为 `0` → `0.000 mA`；非零会直接打印 `WARNING: laser is biased!`。
- 未检测到 adapter 或从机时优雅输出 `I2C bus/slave not detected (N/A - safe fallback)` + 扫描到的 adapter 数，**绝不 Oops**。
- 已知背景：本机光引擎是**板载 Broadcom PMD + `pmd_fw_img.bin` mailbox 方案**（`pmd.ko` + `laser_dev.ko`），并非标准可插拔 SFF-8472 EEPROM，因此 `0x51` 无应答属预期，此时该节点走 N/A 分支。

## 3. debugfs 只读接口（7 个节点）

挂载 debugfs 后位于 `/sys/kernel/debug/bcm6856_gpon_rx/`：

| 节点 | 权限 | 内容 |
|---|:---:|---|
| `status` | 0444 | TX_DISABLED 总判、O1/O2 判定、LOF/FEC/LCDG/BIT_ALIGN、21 个 PM 计数器 |
| `regs` | 0444 | WAN TOP（含 RESCAL / MISC_0..3 / PLL）+ GPON TX/RX + BWMAP 全量实时值 |
| `tx_killswitch` | 0644 | 五重熔断逐位回读（写 `1` = 重新熔断，仅此一种写被接受） |
| `rx_sync` | 0444 | GTC PSync/Superframe 同步、PLOAM/PM 计数交叉验证 |
| `ploamd` | 0444 | `RX_PLOAM` ONU_ID/PARAMS + PLOAM 相关 PM 计数 |
| `bwmap` | 0444 | `BWMAP_RECORD` CONFIG/ENABLE/STATUS/READ_IF/RDATA |
| `optical` | 0444 | SFF-8472 A2h DOM 只读：Temp / Vcc / TX_Bias / TX_Power / RX_Power |

## 3.1 寄存器偏移（v0.2.0 修正，v0.3.0 沿用）

`gponstack.ko` 的 `ru_reg_rec`（56 B）中 `+0x08 u32 addr` 是**块内字节偏移**，
`+0x18 u32 index` 只是**全局寄存器序号**。Phase-1 曾把 `index` 当偏移，导致：

| 寄存器 | 旧错地址（`index` 误用） | **真实地址（4 字节对齐）** |
|---|---|---|
| `RCVR_STATUS` | `0x82db1057` (readb) | **`0x82db1000`** (readl) |
| `RCVR_CONFIG` | `0x82db1058` | **`0x82db1004`** |
| `LOF_PARAMS` | `0x82db1059` | **`0x82db1008`** |
| `RANDOMSD` | `0x82db105a` | **`0x82db100c`** |
| `GRXISR/GRXIER/GRXITR` | `0x82db106b/6c/6d` | **`0x82db1010/14/18`** |
| `RX_PLOAM_ONU_ID` | `0x82db107e` | **`0x82db1020`** |
| `RX_PLOAM_PARAMS` | `0x82db107f` | **`0x82db1028`** |
| `TEN` | `0x82db0001` | **`0x82db0004`** |
| `ONUID` | `0x82db0061` | **`0x82db0050`** |
| `MISCAC2` | `0x82db0068` | **`0x82db00e0`** |

反汇编铁证：`ag_drv_gpon_rx_general_config_rcvr_status_get` = `ldr w4,[x4]`（+0），
`..._rcvr_config_get` = `ldr w1,[x1,#4]`（+4），均为 32-bit 对齐访问。

### 3.2 WAN TOP 寄存器（Phase 1.6 新增）

| 寄存器 | 偏移 | 绝对地址 | 关键位域 |
|---|---|---|---|
| `GEARBOX_0` | `0x0004` | `0x82db2004` | `SW_RESET_TXPG_RESET` b0、`SW_RESET_TXFIFO_RESET` b1 |
| `EARLY_TXEN_CFG` | `0x0030` | `0x82db2030` | `EARLY_TXEN_BYPASS` b26 |
| `RESCAL_CFG` | `0x0034` | `0x82db2034` | `PWRDN` b13、`DIAG_ON` b14、`RSTB` b15、`CTRL[12:0]` |
| `RESCAL_STATUS0` | `0x0038` | `0x82db2038` | `COMP/DONE/VALID/STATE/PON/CTRL_DFS/PREV_COMP_CNT` |
| `RESCAL_STATUS1` | `0x003c` | `0x82db203c` | `CURR_COMP_CNT` |
| `MISC_0` | `0x0040` | `0x82db2040` | `PMD_LANE_MODE[31:16]`、`EPON_AE_2P5_FULL_RATE_MODE` b12 |
| `MISC_1` | `0x0044` | `0x82db2044` | `PMD_CORE_0/1_MODE` |
| **`MISC_2`** | **`0x0048`** | **`0x82db2048`** | **`TX_H_PWRDN` b7、`RX_H_PWRDN` b8、`TX_DISABLE` b9、`LN_H_RSTB` b2、`LN_DP_H_RSTB` b1、`EXT_LOS` b6、`RX_MODE` b0、`TX_MODE[17:16]`、`RX_OSR_MODE[23:20]`、`TX_OSR_MODE[15:12]`** |
| `MISC_3` | `0x004c` | `0x82db204c` | `LASER_MODE[4:2]`、`LASER_INVERT` b1、**`LASER_OE` b7** |
| `WAN_SERDES_PLL_CTL` | `0x0050` | `0x82db2050` | `PLL0_REFIN_EN` b0、`PLL0_REFOUT_EN` b1、`LCREF_SEL` b2 |
| `SERDES_STATUS` | `0x0094` | `0x82db2094` | `PMI_LP_ACK` b7、`PMI_LP_ERR` b8、`STATUS[11:0]`（CDR lock） |
| `FORCE_LBE_CONTROL` | `0x009c` | `0x82db209c` | `CFG_FORCE_LBE` b0、`VALUE` b1、`OE` b2、`OE_VALUE` b3 |

`PMI_LP_0..3`（`0x82db205c/60/64/68`）是 PMD mailbox，本驱动**从不写入**。

## 4. 编译

### 4.1 正式内核软件包（推荐，OpenWrt 25.12，已实测通过）

包位于 OpenWrt 树内 `package/kernel/bcm6856-gpon-rx/`（本地副本：
`tewa1000g-openwrt-port/openwrt_packages/bcm6856-gpon-rx/`）：

```
package/kernel/bcm6856-gpon-rx/
├── Makefile                     # KernelPackage 定义，产出 kmod-bcm6856-gpon-rx
└── src/
    ├── Makefile                 # obj-m += bcm6856_gpon_rx.o
    └── bcm6856_gpon_rx.c
```

```bash
# CT210 内：
cd /root/work/openwrt-25.12
printf 'CONFIG_PACKAGE_kmod-bcm6856-gpon-rx=m\n' >> .config   # 首次需要
make package/kernel/bcm6856-gpon-rx/compile -j4               # 严禁 -j8
# 产物：
#   build_dir/.../bcm6856-gpon-rx/bcm6856_gpon_rx.ko
#   bin/targets/bcm4908/generic/packages/kmod-bcm6856-gpon-rx-6.12.120-r2.apk
```

**AUTOLOAD 故意留空** → 模块按需 `insmod`/`modprobe` 加载，不会影响其他启动功能。
（若要开机自启，在 `KernelPackage` 里加 `AUTOLOAD:=$(call AutoLoad,90,bcm6856_gpon_rx,1)` 重编。）

### 4.2 独立外部模块构建（快速迭代用）

```bash
# 在 PVE 宿主：
pct exec 210 -- bash -lc 'mkdir -p /root/gpon_phase1_build'
# 上传源码/Makefile 到 /root/gpon_phase1_build/ 后：
pct exec 210 -- bash -lc 'cd /root/gpon_phase1_build && make -j4 -C <KDIR> M=$(pwd) ARCH=arm64 \
  CROSS_COMPILE=/root/work/openwrt-25.12/staging_dir/toolchain-aarch64_cortex-a53_gcc-14.3.0_musl/bin/aarch64-openwrt-linux-musl- modules'
pct exec 210 -- bash -lc 'modinfo /root/gpon_phase1_build/bcm6856_gpon_rx.ko | grep vermagic'
```

验收：`vermagic=6.12.120 SMP mod_unload aarch64`，零 Error / 零 Warning。

### 4.3 已编译产物（`v0.3.0-phase1.6-rxonly` 实测）

| 文件 | 大小 | MD5 | SHA256 |
|---|---:|---|---|
| `gpon_phase1/bcm6856_gpon_rx.ko` | 153,704 B | `e4fe470ad46790bcd0f458de6dc918cf` | `0a871d6d3587a0f56324dc2a159b38fbc75692a179fd7cc099e9cc579136da35` |
| `mainline_6.12/openwrt_initramfs/bcm6856_gpon_rx.ko` | 153,704 B | 同上（同一文件） | 同上 |
| `releases/openwrt-25.12-tewa1000g/packages-test/kmod-bcm6856-gpon-rx-6.12.120-r2.apk` | 13,159 B | `4d971c223396e51e52426b4ba67906ba` | `cb5f9fcde7ed9519509af3c73ab98f1e49012c0225c265cc5be2baced3b42a96` |

apk 内部 ko 已 strip（39,024 B，sha256 `c925c551c618c0124674684fa4b97fd3b817258a92bf137b23480f9d6fb8f750`），
`vermagic=6.12.120 SMP mod_unload aarch64`；包元数据 `version: 6.12.120-r2`、
`depends: kernel=6.12.120~ace213a54ce658eb9e2286dc9d96c0c1-r1`，**无 `/etc/modules.d/*`（不自启）**。

未定义符号 28 个，全部为标准内核 API：`i2c_get_adapter`、`i2c_put_adapter`、`i2c_transfer`、
`debugfs_create_dir`、`debugfs_create_file`、`debugfs_remove_recursive`、`devm_ioremap`、
`platform_driver_register`/`_unregister`、`platform_device_register_simple`/`_unregister`、
`request_firmware`/`release_firmware`、`of_find_compatible_node`、`seq_printf`/`seq_read`/`seq_lseek`、
`single_open`/`single_release`、`__arch_copy_from_user`、`__check_object_size`、`__const_udelay`、
`__fortify_panic`、`__stack_chk_fail`、`_printk`、`memset`、`param_ops_int`。无私有依赖。

## 5. module 参数

| 参数 | 默认 | 说明 |
|---|:---:|---|
| `enable_rx` | `1` | 打开接收器（`RX_DISABLE=0`），并保持 `DES_DISABLE=0` 以兼容现网加扰 GTC 帧 |
| `lof_params` | `0x22` | 写入 `LOF_PARAMS` 的值（`DELTA[3:0]` / `ALPHA[7:4]`） |
| `init_serdes` | `1` | 是否执行 2.488G RX-only SerDes 初始化（§2.5） |
| `rx_mode` | `-1` | `MISC_2.PMD_RX_MODE` 覆盖；`-1` = 不动硬件原值 |
| `rx_osr_mode` | `-1` | `MISC_2.PMD_RX_OSR_MODE` 覆盖；`-1` = 不动硬件原值 |
| `dry_run` | `0` | `1` = 完全不写硬件，仅打印；用于安全自检 |

`request_firmware("brcm/bcm6856_pon_fw_0.bin")` 仅**检查存在性**，不灌入 Runner（RX-only 不需要微码）。

## 6. 硬件寄存器基址

- GPON MAC：`0x82db0000`，窗口 `0x1c00`
- WAN TOP：`0x82db2000`，窗口 `0x1000`
- O1 = `LOF=1`；O2 = `LOF=0 且 LCDG_STATE=1`（全程 TX 熔断不解除）

## 7. 上机验证与安全红线

完整的上机顺序、期望观测矩阵与流氓 ONU 安全红线见
[仓库根 README 的「现网光纤只读 O1→O2 实测指南」](../README.md#三现网光纤只读-o1o2-实测指南)。

最小验证三步：

```bash
insmod /lib/modules/6.12.120/bcm6856_gpon_rx.ko
cat /sys/kernel/debug/bcm6856_gpon_rx/tx_killswitch   # 必须 overall killswitch_verify=1
cat /sys/kernel/debug/bcm6856_gpon_rx/optical          # TX_Bias 必须 0.000 mA
```
