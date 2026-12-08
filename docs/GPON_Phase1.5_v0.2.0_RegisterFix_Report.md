# GPON Phase-1.5 `v0.2.0-phase1.5-rxonly` 寄存器偏移修正与打包报告

日期：2026-12-08
范围：路线 3 · 线 A（GPON MAC 真实 32-bit 寄存器偏移 + Phase 1.5 驱动 + OpenWrt 25.12 软件包）
红线遵守：未触碰 COM3 / 光猫 / Flash / Windows 网卡 IP / wincu；CT 210 全程 `-j4`；未 `git gc`，未提交任何 `.bin` / `.secrets`。

---

## 1. 决定性根因：`ru_reg_rec.index` 被误当作字节偏移

`gponstack.ko` 用 56 字节的 `ru_reg_rec` 描述每个寄存器：

| 结构体偏移 | 字段 | 真实语义 |
|---|---|---|
| `+0x08` | `u32 addr` | **块内字节偏移**（4 字节对齐）← 唯一正确的访问偏移 |
| `+0x18` | `u32 index` | **全局寄存器序号**（0x57/0x58/0x5b/0x5e…）← 只是序号 |

Phase-1 把 `index` 当成字节偏移，于是：

- 用 `readb(0x82db1057)` 想读 `RCVR_STATUS`，实际读的是 `GPON_RX_GENERAL_CONFIG` 块 `+0x57` 处的无关字节 → **无光纤也读出 `LOF=0`**
- 用 `readb(0x82db1058)` 想读 `RCVR_CONFIG`，实际读 `+0x58`
- 用 `writeb(0x82db0001)` 想清 `TEN.TXEN`，实际写的是 **`TDLY` 的第二个字节** → 破坏 `BDLY` 却**从未碰到真正的发射使能**

**反汇编铁证**（用 toolchain 里的 `aarch64-openwrt-linux-objdump`；CT210 自带 objdump 报 `can't disassemble for architecture UNKNOWN`）：

```
ag_drv_gpon_rx_general_config_rcvr_status_get:   ldr  w4, [x4]        ; 偏移 +0x000
ag_drv_gpon_rx_general_config_rcvr_config_get:   ldr  w1, [x1, #4]    ; 偏移 +0x004
```

两者都是 32-bit `ldr` + `ubfx` 位域解码 → 证明正确访问是 **4 字节对齐的 `readl()`**。

结构体其余字段（实证）：`+0x00 u64` 无用、`+0x1c u32 width`、`+0x20 u32 字段数`、`+0x30 u32 = 2`；
`ru_reg_field`：`+0x08 u32 mask`、`+0x10 u32 width`、`+0x14 u32 bitpos`。

---

## 2. 旧错地址 → 新真地址 对照表

### 2.1 RX / GTC 侧

| 寄存器 | 旧错地址（`index` 误用） | **真实地址（4B 对齐）** | 位域 |
|---|---|---|---|
| `RCVR_STATUS` | `0x82db1057` (readb) | **`0x82db1000`** (readl) | `[0]`LOF `[1]`FEC_STATE `[2]`LCDG_STATE `[11:8]`BIT_ALIGN |
| `RCVR_CONFIG` | `0x82db1058` | **`0x82db1004`** | `[0]`DES_DISABLE `[1]`FEC_DISABLE `[2]`RX_DISABLE `[3]`LOOPBACK_ENABLE `[4]`FEC_FORCE `[5]`FEC_ST_DISC `[6]`SQUELCH_DIS `[7]`SOP_RESET `[8]`DIN_POLARITY |
| `LOF_PARAMS` | `0x82db1059` | **`0x82db1008`** | `[3:0]`DELTA `[7:4]`ALPHA |
| `RANDOMSD` | `0x82db105a` | **`0x82db100c`** | 随机种子 |
| `GRXISR` | `0x82db106b` | **`0x82db1010`** | `[0]`RXFIFO `[1]`TDMFIFO `[2]`AES `[3]`ACCFIFO `[4]`LOFCHNG `[5]`LCDGCHNG `[6]`FECCHNG `[7]`TOD `[8]`FWI |
| `GRXIER` | `0x82db106c` | **`0x82db1014`** | 同上位布局 |
| `GRXITR` | `0x82db106d` | **`0x82db1018`** | `[8:0]`IST |
| `RX_PLOAM_ONU_ID` | `0x82db107e` | **`0x82db1020`** | `[7:0]`ONU_ID `[8]`ONU_ID_DISABLE |
| `RX_PLOAM_PARAMS` | `0x82db107f` | **`0x82db1028`** | `[0]`CRC_OVERRD `[1]`IDLE_FILTER `[2]`FAPL |

### 2.2 TX 侧

| 寄存器 | 旧错地址 | **真实地址** | 位域 |
|---|---|---|---|
| `TDLY` | `0x82db0000` | **`0x82db0000`** | `[14:0]`BDLY `[18:16]`FDLY `[21:19]`SDLY |
| **`TEN`** | **`0x82db0001`** | **`0x82db0004`** | `[0]`TXEN `[1]`SCREN `[2]`BIPEN `[3]`FECEN `[4]`LOOPBEN `[5]`PLSEN `[6]`TDMEN `[7]`MISCTXEN `[8]`RNGEN |
| `POL` | `0x82db0002` | **`0x82db0008`** | 极性 |
| `NPREP` / `TPVLD` / `TDBVLD` | `0x82db0003/04/05` | **`0x82db0010/14/18`** | 前导/有效延迟 |
| `TDBCONF` | `0x82db0006` | **`0x82db001c`** | `[11]`DBFLUSH |
| `TPCLR` | `0x82db0007` | **`0x82db0020`** | — |
| `ONUID` | `0x82db0061` | **`0x82db0050`** | ONU-ID |
| **`MISCAC2`** | **`0x82db0068`** | **`0x82db00e0`** | `[0]`PLOAMU `[2:1]`DBRU `[3]`FECU `[9:4]`QU |
| `FLUSH` | `0x82db006f` | **`0x82db0194`** | `[9]`FLIMM `[4:0]`FLQ `[14:8]`FLEN |

### 2.3 PM 计数器（`0x82db1a00`，21 × u32，步长 `+0x04`）

```
+0x00 BWMAPERR   +0x04 PLOAMERR  +0x08 PLENDERR  +0x0c SFMISMATCH
+0x10 BIP        +0x14 GEMFRAG   +0x18 ETHPACK   +0x1c TDMFRAG
+0x20 SYMERROR   +0x24 BITERROR  +0x28 AESERROR  +0x2c TDMSTATS
+0x30 ETHFRAG    +0x34 ETHBYTECNT +0x38 FECUCCWCNT +0x3c FECCCWCNT
+0x40 PLONUCNT   +0x44 PLBCSTCNT  +0x48/+0x4c 保留 +0x50 BW_CNT
```

### 2.4 BWMAP_RECORD（`0x82db1a80`）

| 偏移 | 寄存器 | 位域 |
|---|---|---|
| `0x82db1a80` | `CONFIG` | `[0]`STOP_ON_MAP_END `[1]`RCD_ALL `[2]`RCD_ALL_ONU `[3]`RCD_SPECIFIC_ALLOC `[15:4]`SPECIFIC_ALLOC |
| `0x82db1a84` | `ENABLE` | `[0]`RCD_ENABLE |
| `0x82db1a88` | `STATUS` | `[0]`RCD_DONE `[1]`RCD_MISMATCH `[2]`ECD_EMPTY `[8:3]`RCD_LAST_PTR |
| `0x82db1a8c` | `READ_IF` | `[5:0]`READ_ADDR |
| `0x82db1a90` | `RDATA` | `[31:0]`RCD_DATA |

### 2.5 WAN TOP（`0x82db2000` 窗口）

| 偏移 | 寄存器 | 位域 |
|---|---|---|
| `0x82db209c` | `FORCE_LBE` | `[0]`CFG_FORCE_LBE `[1]`CFG_FORCE_LBE_VALUE `[2]`CFG_FORCE_LBE_OE `[3]`CFG_FORCE_LBE_OE_VALUE |
| `0x82db2004` | `GEARBOX_0` | `[0]`SW_RESET_TXPG_RESET `[1]`SW_RESET_TXFIFO_RESET |
| `0x82db2030` | `EARLY_TXEN_CFG` | `[26]`EARLY_TXEN_BYPASS |
| `0x82db2094` | `SERDES_STATUS` | `[11:0]`STATUS |

### 2.6 20 个块基址（全部确认）

```
GPON_TX_GEN_CTRL                 0x82db0000   GPON_TX_INTERRUPT_CONTROLLER   0x82db0024
GPON_TX_GENERAL_CONFIGURATION    0x82db0050   GPON_TX_PLOAM_AND_DBA_MEMORY   0x82db0200
GPON_TX_FIFO_CONFIGURATION       0x82db0500   GPON_TX_FIFO_STATISTICS        0x82db0800
GPON_TX_STATISTICS_COUNTERS      0x82db0a00   GPON_RX_GENERAL_CONFIG         0x82db1000
GPON_RX_IRQ                      0x82db1010   GPON_RX_PLOAM                  0x82db1020
GPON_RX_ALLOC_ID                 0x82db1030   GPON_RX_CLK_8KHZ               0x82db1120
GPON_RX_CONGESTION               0x82db1130   GPON_RX_PORT_ID                0x82db1200
GPON_RX_ENCRYPTION               0x82db1700   GPON_RX_AMD2                   0x82db1800
GPON_RX_PM_COUNTER               0x82db1a00   GPON_RX_BWMAP_RECORD           0x82db1a80
GPON_RX_SHORT_FRAME              0x82db1aa0   GPON_RX_GRX_DEBUG_DBG_SEL      0x82db1b00
```

---

## 3. 驱动 `v0.2.0-phase1.5-rxonly`

源码：`tewa1000g-openwrt-port/gpon_phase1/bcm6856_gpon_rx.c`（709 行，MD5 `7ec1eac7d04722165c1d4ba5152e9997`）

- 全部 GPON MAC / WAN TOP 访问改为 `readl()` / `writel()` + 上表真实地址；**零 `readb` / `writeb`**（实测计数 0）。
- **五重 TX 熔断**，`probe()` 第一条硬件写即执行并回读校验，失败 `-EIO` 拒绝加载：
  1. `FORCE_LBE@0x82db209c = 0x0D`（VALUE=0，LBE 恒低）
  2. `TEN@0x82db0004` 清 `TXEN|MISCTXEN`
  3. `GEARBOX_0@0x82db2004 |= 0x3`（TX FIFO/PG 复位）
  4. `EARLY_TXEN@0x82db2030 |= bit26`（BYPASS）
  5. `MISCAC2@0x82db00e0` 清 `PLOAMU`（新增，PLOAM 上载也是 TX 路径）
- 模块参数：`enable_rx=1`（开 `RX_DISABLE=0`，保持 `DES_DISABLE=0` 兼容现网加扰 GTC）、`lof_params=0x22`、`dry_run=0`。
- debugfs `/sys/kernel/debug/bcm6856_gpon_rx/`：`status`、`regs`、`rx_sync`、`ploamd`、`bwmap`（均 0444 只读）、`tx_killswitch`（0644，唯一接受写 `1` = 重新熔断）。
- DT `compatible = "brcm,bcm6856-gpon-rx"`；DTB 无该节点时自动 `platform_device_register_simple` 自注册，保证 `probe()`（也就是熔断）一定执行。
- `remove()` 再次熔断。

`writel` 全量审计（7 处，全部只关不开）：

```
257: writel(FORCE_LBE_SAFE_VAL, wan + WAN_FORCE_LBE);
261: writel(v & ~TEN_TX_DISABLE_MASK, gpon + GPON_TEN);
265: writel(v | GEARBOX_TX_RESET, wan + WAN_GEARBOX_0);
269: writel(v | EARLY_TXEN_BYPASS, wan + WAN_EARLY_TXEN);
273: writel(v & ~MISCAC2_PLOAMU, gpon + GPON_MISCAC2);
316: writel(cfg, gpon + GPON_RCVR_CONFIG);      // 仅清 RX_DISABLE/DES_DISABLE
318: writel((u32)lof_params & 0xff, gpon + GPON_LOF_PARAMS);
```

---

## 4. OpenWrt 25.12 软件包

CT 210 路径：`/root/work/openwrt-25.12/package/kernel/bcm6856-gpon-rx/`
本地副本：`tewa1000g-openwrt-port/openwrt_packages/bcm6856-gpon-rx/`

```
Makefile          (KernelPackage，产出 kmod-bcm6856-gpon-rx；AUTOLOAD 故意留空 → 按需加载)
src/Makefile      (obj-m += bcm6856_gpon_rx.o)
src/bcm6856_gpon_rx.c
```

编译命令（实测 0 Error）：

```bash
cd /root/work/openwrt-25.12
printf 'CONFIG_PACKAGE_kmod-bcm6856-gpon-rx=m\n' >> .config
make package/kernel/bcm6856-gpon-rx/compile -j4
```

apk 元数据（`apk adbdump` 实测）：

```
name: kmod-bcm6856-gpon-rx
version: 6.12.120-r1
arch: aarch64_cortex-a53
license: GPL-2.0-only
depends: kernel=6.12.120~ace213a54ce658eb9e2286dc9d96c0c1-r1
paths: /lib/modules/6.12.120/bcm6856_gpon_rx.ko (28928 B, sha256 b418be90…)
       无 /etc/modules.d/* → 确认未自启
```

---

## 5. 产物清单

| 文件 | 大小 | MD5 | SHA256 |
|---|---:|---|---|
| `gpon_phase1/bcm6856_gpon_rx.ko` | 119,280 B | `f862dbb2d8d6b51b273d710d77a480f3` | `e1a9e79cf39f023fcfaa8390dc33a570980b2f57748952e473f548365ce88b97` |
| `mainline_6.12/openwrt_initramfs/bcm6856_gpon_rx.ko` | 119,280 B | 同上 | 同上 |
| `releases/openwrt-25.12-tewa1000g/packages-test/kmod-bcm6856-gpon-rx-6.12.120-r1.apk` | 9,311 B | `40157f46dad3a8586aa91a525c5968ee` | `76c688b76e33f0610c989cdf053d543c26ccec3229c7e32b6112ff0807858bb9` |

**vermagic**：`6.12.120 SMP mod_unload aarch64`（ko 与 apk 内 strip 后的 ko 均一致）

ko 的未定义符号仅 26 个标准内核 API（`devm_ioremap`、`platform_driver_register`、`debugfs_*`、`seq_*`、`request_firmware` 等），无任何私有依赖。

---

## 6. 同步修正的文档

- `docs/BCM6856_GPON_Blackbox_Recon.md`：§0 结论 1/3、§3.3 全表（TX/RX/PM/BWMAP）、§3.4 熔断代码（含新增第 5 道）、§3.5 RX 使能代码、§3.6 O2 只读清单、§4.1 硬拒绝说明、§4.3 上线自检清单
- `docs/BCM6856_GPON_Phase2_Blueprint.md`：`TEN@0x82db0001` → `0x82db0004`，并补 `MISCAC2@0x82db00e0`
- `gpon_phase1/README.md`：熔断由三重改五重、新增 §3.1 地址对照表、debugfs 节点补 `ploamd`/`bwmap`、§4 补正式包编译流程与产物哈希

---

## 7. 下一步（未执行）

1. 在 initramfs 镜像里装入 `bcm6856_gpon_rx.ko`，真机 `insmod` 后读 `status` / `rx_sync` / `ploamd`，观察 `RCVR_STATUS` 真实值（这才是第一次真正读到 GPON 接收器状态）。
2. 若 DTB 要正式绑定，在 `bcm6856-tewa-1000g.dts` 加：

```dts
gpon_rx: gpon@82db0000 {
        compatible = "brcm,bcm6856-gpon-rx";
        reg = <0x82db0000 0x1c00>, <0x82db2000 0x1000>;
};
```
