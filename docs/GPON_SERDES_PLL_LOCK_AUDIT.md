# GPON SerDes PLL_LOCK (0xd128)=0x0000 根因审计与修复报告

> 目标：修复 `PLL_LOCK reg=0xd128 : 0x0000 (bit8=0)` / `state=O1-Initial` /
> `RCVR_STATUS=0x1 (LOF=1)`；书桌原地（无光纤）应能锁相。
> 方法：全部以原厂 `bcm_pondrv.ko` 反汇编 + 实机 COM3 只读读数为准，严禁猜测。
> 版本：`v0.4.3-phase1.10-cb6` → `v0.4.4-phase1.11-cb6`。
> 日期：2026-12-15。

---

## 0. 结论前置

> **实测更新（2026-12-15，见 §5）**：v0.4.4 已成功热推并加载，写效果回显（`0xd080=0xc000` / `0xd092=0xab04` / `0xd070=0x5003`）与 `MISC_2=0x004002be`、`SERDES_PLL=0x00000005` 证实寄存器写入已按预期落位；但实机读回 **`PLL_LOCK (0xd128)=0x000b`（bit8=0）**、`CAL_STATUS=0x0000`，**PLL 仍未锁**。下文“w2==w3 写成 0 是直接根因”的假设已被实机证伪为不充分，原文保留作审计轨迹，最新结论以 §5 为准。

**根因（反汇编 + 实机双证）**：`rx45[]` 中所有「原厂 `w2=w3`（写数据=掩码）」的 PMI 步骤，
在 v0.4.3 里被错误地填成了 `val=0x0000`。其中最致命的是两条 `0xd154`（PMD PLL 复位释放）：
原厂在 `0x13100/0x13108` 和 `0x134c8/0x134d0` 明确 `mov w3,#0x2000; mov w2,w3`，
即写 bit13=1 把 PMD core PLL 拉出复位；v0.4.3 写 0，等于**一直把 PLL 按在复位态**，
所以无论插不插光纤，`0xd128` 恒为 0，`CAL_STATUS(0xd01e)=0`、SerDes core 完全没起来。

**次要根因**：`serdes_rx_only_init()` 未配置 `WAN_SERDES_PLL.LCREF_SEL(bit2)`
（原厂 `set_pll_refclk@0x121b4` 置位）与 `MISC_2.RX_OSR_MODE=4`
（原厂 GPON 2.488G `wan_init@0x12958` OR `0x400000`），实机读数分别为
`SERDES_PLL=0x001`（bit2=0）、`MISC_2=0x286`（RX_OSR=0）。

**修复**：① rx45 全部 `w2==w3` 项改为 `val=aux`；② Step5 默认 RX_OSR=4；
③ Step9 补 `LCREF_SEL`；④ Step6 补齐 POR/CORE_DP 复位释放（前置已做）；
⑤ debugfs/serdes_pmi 增加只读回显 `0xd080/0xd092/0xd070` 验证写入生效。

**安全红线**：全程未写 `dev=0x900`、未写 TX 黑名单 `d0b1/b2/b4/b6/b7/b8/b9`、
五重 TX 硬件熔断与 GEARBOX TXPG/TXFIFO 复位锁保持 LOCKED。

---

## 1. Step A — 原厂反汇编离线审计（铁证）

素材：`D:\UserData\666\_patch\pon_p2\pondrv.dis`（由 `bcm_pondrv.ko` aarch64-objdump，24033 行），
分类表 `docs/GPON_P2_SerDes_Classify.md`，文档 `docs/GPON_P2_SerDes_Findings.md`。

### 疑点 1：PMI 邮箱写格式 —— 当前实现【正确】，无需改

`writePONSerdesReg`@`0x11910` 关键指令（pondrv.dis L17391-17443）：

```
11914 uxth  w1, w1          ; reg16 = (u16)w1
11918 mvn   w3, w3          ; w3 = ~aux
11924 orr   w1, w1, w0,lsl #16  ; LP1 = (dev<<16)|reg16
1192c uxth  w3, w3          ; data16 = (~aux)&0xffff
11944 str   w1, [x4,#4]     ; write PMI_LP1_ADDR
11954 ldrh  w1, [x29,#44]   ; low16 of current LP2
11958 orr   w2, w1, w2,lsl #16  ; LP2 high16 = val
1196c ldr   w1, [x29,#44]
11970 and   w1, w1, #0xffff0000  ; keep high16
11974 orr   w3, w1, w3      ; LP2 low16 = (~aux)&0xffff
11978 str   w3, [x2,#8]     ; write PMI_LP2_DATA
11988/119a4 orr w1,#1/#2    ; LP0: WRITE(bit0)=1, EN(bit1)=1 -> strobe
119c0/119d8 and w0,#~2/~1   ; clear EN then WRITE
```

结论：原厂 `PMI_LP2 = (val<<16) | ((~mask)&0xffff)`，
与 `bcm6856_gpon_rx.c:553` 的 `((u32)val << 16) | ((~mask) & 0xffff)` **完全一致**。
PMI 写格式不是根因。字段定义见 Findings §2.6（LP2[31:16]=WRDATA、[15:0]=MASKDATA）。

### 疑点 2：MISC_2 复位与模式位 —— 【缺失核心 RSTB + RX_OSR + LCREF】

原厂 `wan_init.isra.0`@`0x12610`（pondrv.dis L18202-18415）：

- `0x12694 and w3,#0xffffff7f` → 清 MISC_2 bit7（TX_H_PWRDN 方向，冷启先置）
- `0x1279c-0x127fc`：在 `set_pll_refclk()` 之后连续
  `orr #0x20 (POR_H_RSTB) | #0x10 (CORE_1_DP_H_RSTB) | #0x08 (CORE_0_DP_H_RSTB)
   | #0x04 (LN_H_RSTB) | #0x02 (LN_DP_H_RSTB)` —— 全部 active-high 复位释放。
  v0.4.3 只置了 `0x04|0x02`，漏了 `0x20|0x10|0x08`（POR + 两个 core datapath）。
- `0x12958 orr w0,#0x7000`：MISC_2 bits20-22（RX_OSR_MODE 低 3 位）置 1；
  GPON 2.488G 的值 = `0x400000`（4<<20）。v0.4.3 的 `rx_osr_mode` 默认 -1，
  导致冷启值 0 保留（实机 `MISC_2=0x286`，RX_OSR=0）。

`set_pll_refclk`@`0x120c8`（pondrv.dis L17893-17966）：

- 默认分支 `0x12104 orr #0x400`、`0x1211c and #~0x100`、`0x12134 and #~0x4`、
  `0x1214c and #~0x1`；
- GPON 分支（`w0==2`，`0x12168`）`0x12188 and #~0x200`、`0x121a0 orr #0x100`、
  **`0x121b4 orr #0x4`（LCREF_SEL）**、`0x121d0 orr #0x1`（REFIN_EN）。
  v0.4.3 只置 REFIN_EN，漏了 LCREF_SEL（实机 `SERDES_PLL=0x001`）。

### 疑点 3：WAN_TOP / GEARBOX / RESCAL —— 无缺关键释放位，GEARBOX TX 锁保持

- `GEARBOX_0=0x00010303`（bit0/bit1 TXPG/TXFIFO reset 置位）—— 实机确认持续锁定，**未动**。
- `RESCAL_CFG=0x00008000`（RSTB=1, PWRDN=0）—— Step7/8 已实现。
- `MISC_0=0x80`、`MISC_1=0x0` —— 无新证据要求改动，保持原值。
- `WAN_SERDES_PLL` 见疑点 2（补 LCREF_SEL）。

### 疑点 4：rx45[] 之外的纯 RX 步骤 —— 核心 bug 就在 rx45[] 参数本身

`Classify.md` §4 给出 45 步纯 RX 白名单。审计发现：**所有 `w2=w3` 的步骤，
v0.4.3 都把 val 填成 0**（`Classify.md` 用 `val=w3` 标注，驱动却写了 0）。
逐条反汇编核对（pondrv.dis）：

| reg16 | 反汇编地址 | 原厂实参 | v0.4.3 填入 | v0.4.4 修复 | 功能 |
|---|---|---|---|---|---|
| `0xd154` | `13100/13108`, `134c8/134d0` | `w2=w3=0x2000` | `val=0x0000` | `val=0x2000` | **PLL 复位释放（bit13）** ★根因 |
| `0xd001` | `12f50/12f58`, `1302c/13034` | `w2=w3=0x4 / 0x1` | 0 | `0x4 / 0x1` | 通用控制 |
| `0xd003` | `13054/1305c` | `w2=w3=0xf0` | 0 | `0xf0` | 通用控制 |
| `0xd02b` | `130b8/130c0` | `w2=w3=0xffff8000` | 0 | `0xffff8000` | 数据通路掩码 |
| `0xd07c` | `130d0/1348c` | `w2=w3=0x100` | 0 | `0x100` | RX 控制（GPON 分支） |
| `0xd081` | `13148/13150` | `w2=w3=0x2` | 0 | `0x2` | RX 数字配置 |
| `0xd010` | `13174/1317c` | `w2=w3=0x200` | 0 | `0x200` | RX 时钟 |
| `0xd040` | `139d0/139d8` | `w2=w3=0x80` | 0 | `0x80` | 公共 PLL/分频 |

`rx_pi_spacing`@`0x12070`（写 `0xd004/0xd007/0xd009`）与
`rx_sigdet_dis`@`0x12240`（写 `0xd0c1/0xd0c2/0xd0c3`）：
按 Classify.md §0.2 均属 B 类 RX 辅助。本轮**未纳入** rx45（保持保守），
因为 dx 段 minors 未被本轮证据直接关联到 PLL lock；若 v0.4.4 实测仍不锁，
下一轮再单变量加入 `rx_pi_spacing`（纯 RX，非 TX 黑名单）。

TX 黑名单复核：rx45 中无任何 `d0b1/b2/b4/b6/b7/b8/b9`，无 `dev=0x900`，
`pmi_serdes_write16_checked()` 双重拒绝（dev≠0x800 或命中黑名单 → `-EPERM`）。

---

## 2. Step B — 实机只读诊断（COM3 BRIDGE v4, cb6 + v0.4.3）

采集时间：2026-12-15 13:48，脚本 `poc/diag_readonly.py`。
原文：`docs/logs/m1_cb6_stepb_diag_v043.txt`。

### 关键读数（v0.4.3，修复前）

```
serdes_pmi:
  PLL_LOCK    reg=d128 : 0x0000 (PLL_LOCK bit8=0)
  CAL_STATUS  reg=d01e : 0x0000 (cal_done=0)
  CDR_INTEG   reg=d005 : 0x0000 (0 signed, RX PPM)
wan_top (regs):
  RESCAL_CFG   (0x0034) = 0x00008000
  RESCAL_ST0   (0x0038) = 0x06c00013
  MISC_0       (0x0040) = 0x00000080
  MISC_1       (0x0044) = 0x00000000
  MISC_2       (0x0048) = 0x00000286   <- RX_OSR(bits20-23)=0, POR/CORE_DP 未释放
  MISC_3       (0x004c) = 0x00000000   <- LASER_OE=0
  SERDES_PLL   (0x0050) = 0x00000001   <- LCREF_SEL(bit2)=0
  SERDES_STATUS(0x0094) = 0x00000002
  GEARBOX_0    (0x0004) = 0x00010303   <- TX reset 锁保持
  FORCE_LBE    (0x009c) = 0x0000000d
tx_killswitch:
  overall killswitch_verify=1  TX_DISABLED: YES
  TEN=0x00000000  MISCAC2 PLOAMU=0  MISC_3 LASER_OE=0
GPON RX:
  RCVR_STATUS (0x1000)=0x00000001 (LOF=1)
```

结论：SerDes PLL/CDR 完全未锁（三个 PMI 状态字全 0）；五重熔断 100% LOCKED，
TX 侧绝对安全。`MISC_2=0x286` 与 `SERDES_PLL=0x1` 精确印证 Step A 的另一处缺失。

---

## 3. Step C1 — 源码修复（v0.4.4-phase1.11-cb6）

文件：`openwrt_packages/bcm6856-gpon-rx/src/bcm6856_gpon_rx.c`。

1. `DRV_VER` 升版 `v0.4.4-phase1.11-cb6`，头部增加 v0.4.4 修复说明。
2. `rx45[]`：8 类 `w2==w3` 项全部 `val=aux`（核心 `d154` ×2 = `0x2000`）。
3. `serdes_rx_only_init()` Step5：`rx_osr_mode` 默认 4（GPON 2.488G，可 `rx_osr_mode=` 覆盖）。
4. Step6：补齐 `POR_H_RSTB|CORE_0_DP_H_RSTB|CORE_1_DP_H_RSTB`（前置已改，本报告确认）。
5. Step9：`WAN_SERDES_PLL |= REFIN_EN | LCREF_SEL`。
6. `serdes_pmi_show()` 增加只读回显 `0xd080(RX_DIG_80)/0xd092(RX_CFG_92)/0xd070(RX_COMMON70)`，
   用于验证 PMI 写入是否真的落到 SerDes。
7. 新增宏 `WAN_PLL0_LCREF_SEL=bit2`、`WAN_PLL0_REFOUT_EN=bit1`、`MISC2_*_H_RSTB=bit3/4/5`。

**红线复核（源码 grep）**：`dev=0x900`、TX 黑名单仅在注释与拒绝函数出现；
rx45 表内无 TX 寄存器；`killswitch_assert()` / `GEARBOX_TX_RESET` 逻辑未改；
`MISC3_LASER_OE` 仍强制 0。

---

## 4. Step C2 — CT210 编译（make -j4，严禁 j8）

- 宿主：`root@10.0.0.221`（密钥 `id_ed25519_openwrt_migrate`），目录 `/root/gpon_phase1_build`。
- 内核：`linux-6.12.120`，交叉编译 `aarch64-openwrt-linux-musl-`。
- 旧源码备份：`bcm6856_gpon_rx.c.v043.bak`（md5 `3855310e...`）。
- 命令：`make clean && make -j4`（BUILD_RC=0，无 error）。
- strip：`aarch64-openwrt-linux-musl-strip --strip-debug`，179096 → 52872 字节。
- 产物：`bcm6856_gpon_rx.ko`
  - SHA256 = `f4bfa06ffaa7ca1fd2b6f29f4e98e3fa3638f9f0e9e89ad8d36f17f9454aabcc`
  - MD5 = `a032f340ae3dd0cf0f653e0cbd042e7f`
  - `strings` 含 `v0.4.4-phase1.11-cb6`。

---

## 5. Step C3 — 热推送 + 书桌原地验真（已完成）

采集时间：2026-12-15 14:07–14:13（设备本地时钟 2026-12-06 13:07，OpenWrt 未同步 RTC）。
通道：`COM3` `BRIDGE v4 (GPIO6=RX, GPIO7=TX)`，`115200 8N1`；全程未 SSH、未碰 CT 210、未动 `mtd*`、未改 Windows 网卡 IP、未用 wincu。
原始日志：`docs/logs/m1_cb6_v044_push_verify.log`、`docs/logs/m1_cb6_v044_verify_pass2.log`。

### 5.1 推送与安装（双端身份一致）

| 项目 | 本机 | 光猫 `/tmp/v044.ko` | 光猫 `/lib/modules/6.12.120/bcm6856_gpon_rx.ko` |
|---|---|---|---|
| 大小 | 52,872 B | 52,872 B | 52,872 B |
| MD5 | `a032f340ae3dd0cf0f653e0cbd042e7f` | `a032f340ae3dd0cf0f653e0cbd042e7f` | `a032f340ae3dd0cf0f653e0cbd042e7f` |
| SHA256 | `f4bfa06ffaa7ca1fd2b6f29f4e98e3fa3638f9f0e9e89ad8d36f17f9454aabcc` | 同左 | 同左 |

- 传输：`gzip -9`（16,187 B）→ 32,374 hex 字符，分 169 行 × 192 字符 `printf '%s\n' '…' >> /tmp/v044.hex` 写入（每 40 行校验字节数，最终 32,543 B 精确匹配）；BusyBox `awk` 解码 + `gunzip` 还原。每行均确认 `root@OpenWrt:~#` 提示符。
- 覆盖前备份旧模块：`/tmp/bcm6856_gpon_rx.ko.prev`，MD5 `d989a2383daa274b74481c0b0b6fe39f`（48,976 B，v0.4.3）。
- 模块配置：`cat /etc/modules.d/90-bcm6856-gpon-rx` → `bcm6856_gpon_rx serdes_rx_45=1`（与期望完全一致，未改写）。
- 热重载：`rmmod bcm6856_gpon_rx 2>/dev/null; insmod /lib/modules/6.12.120/bcm6856_gpon_rx.ko serdes_rx_45=1` → **`INSMOD_RC=0`**；`lsmod` 显示 `bcm6856_gpon_rx 32768 0`；`/sys/module/bcm6856_gpon_rx/parameters/serdes_rx_45` = `1`；`status` 首行 `driver: v0.4.4-phase1.11-cb6`。
- 旧版本已卸载：dmesg `[2060.981712] … removed (TX remains hard-disabled)`；新版本 `[2061.046985] … probe begin (v0.4.4-phase1.11-cb6)`。

### 5.2 `serdes_pmi` 实机原文（3 次采样：0s / +3s / +9s，读数完全一致）

```
SerDes PMI read-only diagnostics (dev=0x800, WRITE never set)
  PLL_LOCK    reg=d128 : 0x000b (PLL_LOCK bit8=0)
  CAL_STATUS  reg=d01e : 0x0000 (cal_done=0)
  CDR_INTEG   reg=d005 : 0x0000 (0 signed, RX PPM)
  RX_DIG_80   reg=d080 : 0xc000 (cal_done=0)
  RX_CFG_92   reg=d092 : 0xab04 (cal_done=0)
  RX_COMMON70 reg=d070 : 0x5003 (cal_done=0)
```

判读：
- **`PLL_LOCK (0xd128)=0x000b`，bit8=0**：未锁。与 v0.4.3 的 `0x0000` 相比，低 4 位从 0 变为 `0xb`，说明 PMD 域已脱离全零状态，但 `bit8` 仍为 0、`CAL_STATUS` 仍为 `0x0000`，PLL 校准/锁定未完成。
- **写效果回显与 `rx45[]` 末次写入逐位一致**：`0xd080=0xc000`（对应 `{0xd080,0xc000,0xffffffff}`）、`0xd092=0xab04`（`{0xd092,0xab04,0xffffffff}`）、`0xd070=0x5003`（`{0xd070,0x5003,0xffffffff}`），证明 PMI 邮箱写通路与掩码语义正确、写入确实落到 SerDes；`0xd128` 的 `0x000b` 不是“读不到/全零”的假象。
- `CDR_INTEG (0xd005)=0x0000`：RX PPM 仍为 0。

### 5.3 `regs`（wan_top）实机原文

```
== WAN TOP @0x82db2000 ==
  FORCE_LBE    (0x009c) = 0x0000000d
  GEARBOX_0    (0x0004) = 0x00010303
  EARLY_TXEN   (0x0030) = 0x07181803
  SERDES_STATUS(0x0094) = 0x00000002
  RESCAL_CFG   (0x0034) = 0x00008000
  RESCAL_ST0   (0x0038) = 0x06c00013
  RESCAL_ST1   (0x003c) = 0x00000010
  MISC_0       (0x0040) = 0x00000080
  MISC_1       (0x0044) = 0x00000000
  MISC_2       (0x0048) = 0x004002be
  MISC_3       (0x004c) = 0x00000000
  SERDES_PLL   (0x0050) = 0x00000005
== GPON TX @0x82db0000 ==
  TDLY         (0x0000) = 0x00000bb8
  TEN          (0x0004) = 0x00000000  TXEN=0 MISCTXEN=0
  POL          (0x0008) = 0x00000000
  ONUID        (0x0050) = 0x00000000
  MISCAC2      (0x00e0) = 0x00000000  PLOAMU=0
== GPON RX @0x82db1000 ==
  RCVR_STATUS  (0x1000) = 0x00000001
  RCVR_CONFIG  (0x1004) = 0x00000060
  LOF_PARAMS   (0x1008) = 0x00000022
  RANDOMSD     (0x100c) = 0x1a5ba5b1
  GRXISR       (0x1010) = 0x00000000
  GRXIER       (0x1014) = 0x00000000
  GRXITR       (0x1018) = 0x00000000
  PLOAM_ONU_ID (0x1020) = 0x00000100  ONU_ID=0 DISABLE=1
  PLOAM_PARAMS (0x1028) = 0x00000002
== BWMAP RECORD @0x82db1a80 ==
  CONFIG       (0x1a80) = 0x00000000
  ENABLE       (0x1a84) = 0x00000000
  STATUS       (0x1a88) = 0x00000004
  READ_IF      (0x1a8c) = 0x00000000
  RDATA        (0x1a90) = 0xffffffff
```

判读：
- **`MISC_2 (0x0048)=0x004002be`**（旧 `0x00000286`）：`RX_OSR_MODE=4`（bit22 置位）与 `POR/CORE0DP/CORE1DP/LN/LNDP` 复位释放位（bits 1..5）均已生效，同时 TX 侧 `PMD_LN_TX_H_PWRDN=1`、`PMD_TX_DISABLE=1` 保持。
- **`SERDES_PLL (0x0050)=0x00000005`**（旧 `0x00000001`）：`REFIN_EN` 与 `LCREF_SEL`（bit2）均已置位。
- `GEARBOX_0 (0x0004)=0x00010303` 保持 TXPG/TXFIFO 复位锁；`MISC_3=0x00000000`（`LASER_OE=0`）；`TEN=0`、`MISCAC2=0`。
- 尽管 `MISC_2`/`SERDES_PLL` 均已按设计改到位，**PLL_LOCK 仍为 0x000b**，说明“仅修 `w2==w3` 写值 + `RX_OSR` + `LCREF_SEL` + 复位释放”不足以让书桌原地锁相，需下一轮继续定位（候选：`rx45` 之外的 PCS/RX 数字配置或校准触发步骤、PMD 校准握手）。

### 5.4 `tx_killswitch` + `gpon-watch` 实机原文

```
TX_DISABLED: YES
  FUSE 1  FORCE_LBE   @0x82db209c = 0x0000000d  (need (v&0x0d)==0x0d && (v&0x02)==0)
    CFG_FORCE_LBE=1 CFG_FORCE_LBE_VALUE=0 CFG_FORCE_LBE_OE=1 CFG_FORCE_LBE_OE_VALUE=1
  FUSE 2  TEN         @0x82db0004 = 0x00000000  (need TXEN=0 MISCTXEN=0)
    TXEN=0 MISCTXEN=0
  FUSE 3  GEARBOX_0   @0x82db2004 = 0x00010303  (need TXPG/TXFIFO reset bits set)
  FUSE 4  EARLY_TXEN  @0x82db2030 = 0x07181803  (need BYPASS bit26 set)
  FUSE 5a MISCAC2     @0x82db00e0 = 0x00000000  PLOAMU=0 (need 0)
  FUSE 5b MISC_2      @0x82db2048 = 0x004002be
    PMD_LN_TX_H_PWRDN (bit7)  = 1 (need 1 = TX lane unpowered)
    PMD_LN_RX_H_PWRDN (bit8)  = 0 (need 0 = RX lane powered)
    PMD_TX_DISABLE    (bit9)  = 1 (need 1 = PMD TX off)
    PMD_LN_H_RSTB     (bit2)  = 1
    PMD_LN_DP_H_RSTB  (bit1)  = 1
  EXTRA   MISC_3      @0x82db204c = 0x00000000  LASER_OE=0 (need 0)
  overall killswitch_verify=1
```

```
BCM6856 GPON RX-only monitor        v0.4.4-phase1.11-cb6
   overall : LOCKED  (killswitch_verify=1, TX_DISABLED=YES)
   TX_Bias  (0x64) = 0.000 mA  (0 uA)  <-- LASER NOT BIASED (expected for RX-only)
     PLL_LOCK    reg=d128 : 0x000b (PLL_LOCK bit8=0)
     CAL_STATUS  reg=d01e : 0x0000 (cal_done=0)
   state   : O1-Initial
   RCVR_STATUS : 0x00000001  LOF=1 LCDG=0 FEC=0 BIT_ALIGN=0
```

判读：**五重 TX 硬件熔断全部 LOCKED，`overall : LOCKED`，`TX_Bias = 0.000 mA`**；`MISC_3=0`、`LASER_OE=0`、`TEN=0`、`MISCAC2=0`、`GEARBOX_0=0x00010303`。`state=O1-Initial`、`LOF=1` 符合无下行光/未锁相的现状。`optical` 另读得 `Temp=28.90 C`、`Vcc=3.261 V`、`TX_Power=0.0 uW`、`RX_Power=0.0 uW`。

### 5.5 `dmesg` 实机原文（热重载后新增段，`grep bcm6856-gpon-rx`）

```
[ 2060.965793] bcm6856-gpon-rx: TX laser HARD-DISABLED (FORCE_LBE=0000000d TEN=00000000 GEARBOX=00010303 EARLY=07181803 MISCAC2=00000000 MISC_2=00000286 MISC_3=00000000)
[ 2060.981712] bcm6856-gpon-rx: removed (TX remains hard-disabled)
[ 2061.046985] bcm6856-gpon-rx: probe begin (v0.4.4-phase1.11-cb6)
[ 2061.054610] bcm6856-gpon-rx: cb5: PMB cfg=10003f14 num_regs=256
[ 2061.061621] bcm6856-gpon-rx: cb5: WAN dev=1013 caps=00001c06 zones=6
[ 2061.098703] bcm6856-gpon-rx: cb5: WAN zone0=2c001d20 on=0 good=0 rst=1 st=0
[ 2061.106761] bcm6856-gpon-rx: TX laser HARD-DISABLED (FORCE_LBE=0000000d TEN=00000000 GEARBOX=00010303 EARLY=07181803 MISCAC2=00000000 MISC_2=00000286 MISC_3=00000000)
[ 2061.122679] bcm6856-gpon-rx: SerDes resets released MISC_2=004002be (POR/CORE0DP/CORE1DP/LN/LNDP)
[ 2061.133605] bcm6856-gpon-rx: SerDes RESCAL settle: 1 ms, STATUS0=06c00013 STATUS1=00000010
[ 2061.142927] bcm6856-gpon-rx: SerDes RX-only subset done (MISC_2=004002be MISC_3=00000000 RESCAL_CFG=00008000 PLL=00000005)
[ 2061.155013] bcm6856-gpon-rx: SKIPPED vendor steps 10-12 (writePONSerdesReg x95 / rx_pi_spacing / rx_sigdet_dis): transport and values unconfirmed, TX-reachable -- not replayed
[ 2061.171702] bcm6856-gpon-rx: TX laser HARD-DISABLED (FORCE_LBE=0000000d TEN=00000000 GEARBOX=00010303 EARLY=07181803 MISCAC2=00000000 MISC_2=004002be MISC_3=00000000)
[ 2061.187004] bcm6856-gpon-rx: serdes_rx_45=1: applying 46 whitelisted B-class PMI steps
[ 2061.198757] bcm6856-gpon-rx: TX laser HARD-DISABLED (FORCE_LBE=0000000d TEN=00000000 GEARBOX=00010303 EARLY=07181803 MISCAC2=00000000 MISC_2=004002be MISC_3=00000000)
[ 2061.214646] bcm6856-gpon-rx: RX enabled (RCVR_CONFIG=00000060 LOF_PARAMS=00000022 RCVR_STATUS=00000001 LOF=1)
[ 2061.261720] bcm6856-gpon-rx: firmware brcm/bcm6856_pon_fw_0.bin not present (r=-12); RX-only needs no FW
[ 2061.271694] bcm6856-gpon-rx: loaded RX-ONLY (5 hardware TX fuses verified; no upstream code)
```

判读：
- **0 Oops / 0 Kernel Panic / 0 PMI write error**：`dmesg | grep -ci 'PMI.*fail\|REFUSE PMI\|write error'` = `0`；`grep -i gpon | grep -iE 'oops|panic|BUG:|Call Trace'` = `0`。`dmesg | grep -c bcm6856-gpon-rx` = 31（启动期 v0.4.3 共 15 行 + 热重载 16 行）。全文 `grep -iE 'Oops|Kernel panic|BUG: '` 仅 1 条为 `printk: debug: ignoring loglevel setting.`（子串误命中）；另有启动期 `[0.783455] Call trace` 位于 `bcm6856_xrdp_probe → devm_memremap → memremap`（XRDP 驱动 probe 的 WARN，随后打印 `CFE low TX window 00010000 not mapped (-6)` 并继续启动），与 `bcm6856_gpon_rx` 无关，非本次引入。
- 驱动启动序列全部按 v0.4.4 设计执行：`SerDes resets released MISC_2=004002be`、`PLL=00000005`、`applying 46 whitelisted B-class PMI steps`、`RX enabled`、`loaded RX-ONLY (5 hardware TX fuses verified)`。
- `firmware brcm/bcm6856_pon_fw_0.bin not present (r=-12); RX-only needs no FW` 属 RX-only 预期提示，非错误。

### 5.6 结论与判定表

| 验收项 | 判据 | 实测 | 结果 |
|---|---|---|---|
| `.ko` 双端身份 | 52,872 B / MD5 `a032f340…` / SHA256 `f4bfa06f…` | 本机、`/tmp`、`/lib/modules` 三处一致 | **PASS** |
| 模块配置 | `bcm6856_gpon_rx serdes_rx_45=1` | 原文一致 | **PASS** |
| 热重载 | `INSMOD_RC=0`，版本 `v0.4.4-phase1.11-cb6` | 通过，`serdes_rx_45=1` | **PASS** |
| PMI 写效果回显 | `0xd080/0xd092/0xd070` 出现且等于末次写入值 | `0xc000`/`0xab04`/`0x5003` | **PASS** |
| `MISC_2` / `SERDES_PLL` | `RX_OSR=4`、复位释放、`LCREF_SEL=1` | `0x004002be`、`0x00000005` | **PASS** |
| **`PLL_LOCK` bit8** | 应为 `1` | **`0x000b`，bit8=0**；3 次采样（0/+3/+9 s）不变 | **FAIL（未锁）** |
| `CAL_STATUS` | `cal_done=1`（`0x4800`） | `0x0000`，`cal_done=0` | **FAIL（未校准）** |
| TX 五重熔断 | `overall : LOCKED`、`TX_DISABLED=YES` | 全部熔断 LOCKED | **PASS** |
| `TX_Bias` | `0.000 mA` | `0.000 mA (0 uA)`，`TX_Power=0.0 uW` | **PASS** |
| 稳定性 | 0 Oops / 0 Panic / 0 PMI write error | 0 / 0 / 0；模块相关无异常 | **PASS** |

**结论**：v0.4.4 的交付（推送、校验、配置、热加载、寄存器写入生效、TX 熔断）全部 PASS；但书桌原地 **PLL 未锁**（`PLL_LOCK=0x000b`、`CAL_STATUS=0x0000`、`state=O1-Initial`），因此“修 `w2==w3` 写值即可锁相”的假设不成立，需在下一轮继续定位 PLL 校准/锁定条件。

**`approvals_allowed`：真**（本报告所有动作均在 COM3 串口与 `/tmp`、`/lib/modules` 可回滚范围内完成；回滚方式：`rmmod bcm6856_gpon_rx; cp /tmp/bcm6856_gpon_rx.ko.prev /lib/modules/6.12.120/bcm6856_gpon_rx.ko; insmod … serdes_rx_45=1`）。

---

## 6. 红线与授权记录

- 未写 `dev=0x900`；未写 `d0b1/b2/b4/b6/b7/b8/b9`；未解除五重 TX 熔断。
- 未碰 `mtd0/mtd2/mtd3/mtd4`；未改 Windows 网卡 IP；未用 wincu；未用 `make -j8`；**未 SSH 登录 CT 210**。
- 全程串口诊断 + 仅写 `/tmp` 与 `/lib/modules` 的 `.ko`（可回滚）；COM3 已关闭释放。


### 6.1 Master Plan v3 / v0.4.5-phase1.12-cb6（书桌 1/2，未锁）

- ponDrv 120d4/120e0 判断 selector==2，来自 12e68 配置字节 +2，经 12628、1277c 传递，不等于已证实本板参数为 2。12188 AND fffffbff 清 bit10 而非 bit9；121a0/121b8/121d0 分别置 8、2、0，121e0 延时参数 0x68dbc（约 100 us）。原厂字段字符串配合 getter 17fb4..17fcc：PLL0 bits0/1/2、PLL1 bits8/9/10 各为 REFIN_EN、REFOUT_EN、LCREF_SEL，其余未见 getter 使用，不改。LCREF_SEL=1 选对侧 LCREF。按此候选在 MISC_2 释放前设置，未强制重新拉低复位。原厂 1279c..127fc 分次释放 20/10/08/04/02，本版仍合并释放。RESCAL_ST0=06c00013，不能替代锁定判据。
- GPON_V045_DIFF.md 列 95 个主函数静态调用点和 5 个辅助直接写点，非 95 步顺序脚本。四元组匹配 43/46；rx45 第2项 d050 实参来自配置 +6，不能假设为零；第28、32项 d07c/d08d 全掩码清零无直接对应。130e4 与 13494 是 0/100 掩码 100 的二选一，12ef8 与 1356c 是 0/2 掩码 3 的二选一。13a60 的 d127=9/f 要求 w25==1（13860），不无条件补写。d080 的 c040、0、c074、c000 是不同路径，不能当作校准脉冲串；d092、d0a1 同样需按选择器还原。未新增 PMI 写。
- 13124/13500 延时参数 c49c08（约 3 ms）后读取 d128，1318c 才调用 rx_pi_spacing（d004，另调用动态偏移函数），13198 再约 100 us，rx_sigdet_dis 在 131e4/13320 分支写 d0c1/2/3。不能据此认定它们是初次 PLL 锁定前提。chk_pll_locked 的直接调用在 11d3c/11e0c，不是 GPON 主函数的线性终点；11ad8 检 bit8，11b08 全16位比较 4800，各最多 1000 次，延时参数 53e3。低四位 0xb 仅证实位 3/1/0 置位，未取得对应字段定义；CORE_DP_S_RSTB、PLL_CAL/VCO 触发及 MISC_0/1、GEARBOX RX 复位必要性未证实，不试写。动态配置和嵌套偏移函数仍未完全还原，停在首轮。
- CT210 /root/gpon045.3H2JiJhq make -j4 + strip --strip-debug，STAGING_DIR 未定义警告，CT/Windows SHA256 a161ad93c7c94b2fa382407d977c09d1cdcecef853ab28b15835ebb715ca1ce1，Windows/设备 MD5 616b8798c238a5c9b2626e802289e4c2。COM3 从 tmpfs 热载，serdes_rx_45=1。立即、+3s、延后复采均未锁。PLL=105 不足以锁相。全 dmesg 过滤 Oops/Panic/PMI 写错误无命中。配置 bcm6856_gpon_rx serdes_rx_45=1，S99gpon-fiber-logger 存在，进程 2309 存活。UBIFS upper，故未覆盖 /lib/modules，原 v044 MD5 a032f340ae3dd0cf0f653e0cbd042e7f 前后一致；重启不会保留 v045。临时副本清理，COM3 已释放。approvals_allowed：仅本轮授权的串口、CT 编译和 RAM 验证，无刷写/切槽/发光/提交授权。

### 6.2 实机原文（完整会话见 logs/v045bench.log）

```text
driver: v0.4.5-phase1.12-cb6
SerDes PMI read-only diagnostics (dev=0x800, WRITE never set)
  PLL_LOCK    reg=d128 : 0x000b (PLL_LOCK bit8=0)
  CAL_STATUS  reg=d01e : 0x0000 (cal_done=0)
  CDR_INTEG   reg=d005 : 0x0000 (0 signed, RX PPM)
  RX_DIG_80   reg=d080 : 0xc000 (cal_done=0)
  RX_CFG_92   reg=d092 : 0xab04 (cal_done=0)
  RX_COMMON70 reg=d070 : 0x5003 (cal_done=0)
== WAN TOP @0x82db2000 ==
  FORCE_LBE    (0x009c) = 0x0000000d
  GEARBOX_0    (0x0004) = 0x00010303
  EARLY_TXEN   (0x0030) = 0x07181803
  SERDES_STATUS(0x0094) = 0x00000002
  RESCAL_CFG   (0x0034) = 0x00008000
  RESCAL_ST0   (0x0038) = 0x06c00013
  RESCAL_ST1   (0x003c) = 0x00000010
  MISC_0       (0x0040) = 0x00000080
  MISC_1       (0x0044) = 0x00000000
  MISC_2       (0x0048) = 0x004002be
  MISC_3       (0x004c) = 0x00000000
  SERDES_PLL   (0x0050) = 0x00000105
== GPON TX @0x82db0000 ==
  TDLY         (0x0000) = 0x00000bb8
  TEN          (0x0004) = 0x00000000  TXEN=0 MISCTXEN=0
  POL          (0x0008) = 0x00000000
  ONUID        (0x0050) = 0x00000000
  MISCAC2      (0x00e0) = 0x00000000  PLOAMU=0
== GPON RX @0x82db1000 ==
  RCVR_STATUS  (0x1000) = 0x00000001
  RCVR_CONFIG  (0x1004) = 0x00000060
  LOF_PARAMS   (0x1008) = 0x00000022
  RANDOMSD     (0x100c) = 0xc491491c
  GRXISR       (0x1010) = 0x00000000
  GRXIER       (0x1014) = 0x00000000
  GRXITR       (0x1018) = 0x00000000
  PLOAM_ONU_ID (0x1020) = 0x00000100  ONU_ID=0 DISABLE=1
  PLOAM_PARAMS (0x1028) = 0x00000002
== BWMAP RECORD @0x82db1a80 ==
  CONFIG       (0x1a80) = 0x00000000
  ENABLE       (0x1a84) = 0x00000000
  STATUS       (0x1a88) = 0x00000004
  READ_IF      (0x1a8c) = 0x00000000
  RDATA        (0x1a90) = 0xffffffff
TX_DISABLED: YES
  FUSE 1  FORCE_LBE   @0x82db209c = 0x0000000d  (need (v&0x0d)==0x0d && (v&0x02)==0)
    CFG_FORCE_LBE=1 CFG_FORCE_LBE_VALUE=0 CFG_FORCE_LBE_OE=1 CFG_FORCE_LBE_OE_VALUE=1
  FUSE 2  TEN         @0x82db0004 = 0x00000000  (need TXEN=0 MISCTXEN=0)
    TXEN=0 MISCTXEN=0
  FUSE 3  GEARBOX_0   @0x82db2004 = 0x00010303  (need TXPG/TXFIFO reset bits set)
  FUSE 4  EARLY_TXEN  @0x82db2030 = 0x07181803  (need BYPASS bit26 set)
  FUSE 5a MISCAC2     @0x82db00e0 = 0x00000000  PLOAMU=0 (need 0)
  FUSE 5b MISC_2      @0x82db2048 = 0x004002be
    PMD_LN_TX_H_PWRDN (bit7)  = 1 (need 1 = TX lane unpowered)
    PMD_LN_RX_H_PWRDN (bit8)  = 0 (need 0 = RX lane powered)
    PMD_TX_DISABLE    (bit9)  = 1 (need 1 = PMD TX off)
    PMD_LN_H_RSTB     (bit2)  = 1
    PMD_LN_DP_H_RSTB  (bit1)  = 1
  EXTRA   MISC_3      @0x82db204c = 0x00000000  LASER_OE=0 (need 0)
  overall killswitch_verify=1
gpon-watch
==============================================================
 BCM6856 GPON RX-only monitor        v0.4.5-phase1.12-cb6
 2026-12-06 13:17:10   host: OpenWrt
==============================================================

-- TX kill-switch (5 hardware fuses) -------------------------
   overall : LOCKED  (killswitch_verify=1, TX_DISABLED=YES)
   FUSE 1  FORCE_LBE   @0x82db209c = 0x0000000d  (need (v&0x0d)==0x0d && (v&0x02)==0)
   FUSE 2  TEN         @0x82db0004 = 0x00000000  (need TXEN=0 MISCTXEN=0)
   FUSE 3  GEARBOX_0   @0x82db2004 = 0x00010303  (need TXPG/TXFIFO reset bits set)
   FUSE 4  EARLY_TXEN  @0x82db2030 = 0x07181803  (need BYPASS bit26 set)
   FUSE 5a MISCAC2     @0x82db00e0 = 0x00000000  PLOAMU=0 (need 0)
   FUSE 5b MISC_2      @0x82db2048 = 0x004002be
   EXTRA   MISC_3      @0x82db204c = 0x00000000  LASER_OE=0 (need 0)

-- Optical module (SFF-8472 DOM, read-only) ------------------
   Temp     (0x60) = 29.17 C
   Vcc      (0x62) = 3.261 V  (3261400 uV)
   TX_Bias  (0x64) = 0.000 mA  (0 uA)  <-- LASER NOT BIASED (expected for RX-only)
   TX_Power (0x66) = 0.0 uW  dBm=N/A
   RX_Power (0x68) = 0.0 uW  dBm=N/A (no downstream light)

-- SerDes PMI (read-only) ------------------------------------
     PLL_LOCK    reg=d128 : 0x000b (PLL_LOCK bit8=0)
     CAL_STATUS  reg=d01e : 0x0000 (cal_done=0)
     CDR_INTEG   reg=d005 : 0x0000 (0 signed, RX PPM)

-- GTC sync (O1 / O2) ----------------------------------------
   state   : O1-Initial
   RCVR_STATUS : 0x00000001  LOF=1 LCDG=0 FEC=0 BIT_ALIGN=0
   PM[1]=PLOAMERR=0x00000000  PM[0]=BWMAPERR=0x00000000
   PM[16]=PLONUCNT=0x00000000 PM[17]=PLBCSTCNT=0x00000000

-- PLOAM ------------------------------------------------------
   ONU_ID=0x00  ONU_ID_DISABLE=1
   PM PLOAMERR  (0x1a04) = 0
   PM PLONUCNT  (0x1a40) = 0
   PM PLBCSTCNT (0x1a44) = 0
   PM PLENDERR  (0x1a08) = 0
   ploam_rx_raw: empty (fifo_count=0)

-- BWMAP ------------------------------------------------------
   ENABLE  = 0x00000000  RCD_ENABLE=0
   STATUS  = 0x00000004  RCD_DONE=0 RCD_MISMATCH=0 ECD_EMPTY=1 LAST_PTR=0

--------------------------------------------------------------
 read-only snapshot; the laser stays hard-disabled by the driver
--------------------------------------------------------------
```

### 7. v0.4.6-phase1.13-cb6 / GPON 单分支 RAM 试验

原厂 bcm_pondrv.ko ELF：wan_type=1 经 12e40 减一，13c40 重定位 +6c8 的首个有符号半字跳至 132d8，再到 12e60；13c30 重定位 +78e0 对应 GPON_2_1_params = 01 02 02 01 20 00 00 00。wan_init(1,2,2)，返回后 w19=1 w20=2 w21=1 w22=32 w23=0 w24=0 w25=2。并非所有静态地址都执行。

原厂 WAN 顺序（仅供核对，不等于本轮写集）：12630 RESCAL=8000 等约100us 读状态；12b28 GPON_BLOCK+0 依次置27/26、清25、置24，+c 高半字节选1；12c00..12698 +68 低位选1、清2、置3、清6:4及7；126cc..12748 MISC2 清20h、00f00000、30000、f000、200、1（含 TX 禁用清除，绝不照搬）；12928 RX_OSR=4、另一域=7；12780 refclk(2) 见 §6.1；1279c..12800 分步释放；12838 MISC0|2、MISC1 原值写再清低16；128b0..12910 MISC3 清7、4:2选2、置6（不照搬）。

原厂主函数 PMI 顺序（pc dev reg val mask 旧表号；非白名单不执行）：
```
12ea8 0800 d0b9 0000 0004 -
12ec4 0900 d0b9 0004 0004 -
135a0 0800 d0b1 0038 00f8 -
135b4 0800 d0b2 0001 0001 -
135c8 0800 d0b4 5077 ffff -
135dc 0800 d0b6 0001 0021 -
135f0 0800 d0b7 432c ffff -
13604 0800 d0b8 8c70 ffff -
12ef8 0800 d08d 0000 0003 1
12f0c 0800 d0b2 000a 001e -
12f20 0800 d050 0000 0007 -
13730 0800 d080 c074 ffff 38
12f4c 0800 d070 5003 ffff 3
12f60 0800 d001 0004 0004 4
12f74 0800 d003 0000 0300 5
12f88 0800 d001 0000 0040 6
12f9c 0800 d017 0000 000f 7
12fb0 0800 d017 0000 0f00 8
12fc4 0800 d017 0000 3000 9
12fd8 0800 d017 0000 c000 10
12fec 0800 d001 0000 0080 11
13000 0800 d002 02b2 ffff 12
13014 0800 d018 0000 000f 13
13028 0800 d018 0000 0300 14
1303c 0800 d001 0001 0001 15
13050 0800 d003 0000 0002 16
13064 0800 d003 00f0 00f0 17
13078 0800 d041 0007 000f 18
1308c 0800 d042 0003 0007 19
130a0 0800 d02b 0000 3e00 20
130b4 0800 d02b 0100 01ff 21
130c8 0800 d02b 8000 8000 22
130e4 0800 d07c 0000 0100 -
134b0 0800 d0a1 006c 007f 29
134c4 0800 d092 0004 0007 30
134d8 0800 d154 2000 2000 31
等待约3ms，13130 读 d128
13158 0800 d081 0002 0002 25
1316c 0800 d0a0 0000 ffff 26
13180 0800 d010 0200 0200 27
```
1318c rx_pi_spacing(32,0)：d004=0800/0800，调用 set_clk90_offset、set_clkp1_offset（嵌套动态写未完全展开），d004=0/7800；约100us 后读 d01a、d01e，131e4 rx_sigdet_dis 写 d0c1=61/61、d0c2=0/77、d0c3=40/c0；136a8..13718 GPON+0xc 调指针、+0 bit1 脉冲约10us，不回放。chk_pll_locked 仅在 FracN_10G 的 11d3c/11e0c 调用，不是本路径终点。d127 不在本路径。

11c3c..11cf8 支持 d0b7/b8 参与 FracN；未找到该芯片头文件证明整组模拟位义和 800 纯 RX 归属，保持拦截。39 次中去掉 900 和 d0b* 共9次，保留30次，每次重申熔断并实读 bus0/51h/64h。d154 后附加等待3ms，保护检查及日志使时序不同于原厂。CT210 make -j4，SHA256 201049ebb7b172a972d0a713a2fb4fc75145df0b25062ec7d9d7130eea2aa7b0。仅 RAM 1轮。d080=c074 生效；d092 掩码仅7，ab04 的高位来自既有状态，热载不能等同冷复位。未锁；没有证据支持第二轮放开模拟寄存器。完整日志 logs/v046bench.log。

```text
driver: v0.4.6-phase1.13-cb6
SerDes PMI read-only diagnostics (dev=0x800, WRITE never set)
  PLL_LOCK    reg=d128 : 0x000b (PLL_LOCK bit8=0)
  CAL_STATUS  reg=d01e : 0x0000 (cal_done=0)
  CDR_INTEG   reg=d005 : 0x0000 (0 signed, RX PPM)
  RX_DIG_80   reg=d080 : 0xc074 (cal_done=0)
  RX_CFG_92   reg=d092 : 0xab04 (cal_done=0)
  RX_COMMON70 reg=d070 : 0x5003 (cal_done=0)
== WAN TOP @0x82db2000 ==
  FORCE_LBE    (0x009c) = 0x0000000d
  GEARBOX_0    (0x0004) = 0x00010303
  EARLY_TXEN   (0x0030) = 0x07181803
  SERDES_STATUS(0x0094) = 0x00000002
  RESCAL_CFG   (0x0034) = 0x00008000
  RESCAL_ST0   (0x0038) = 0x06c00013
  RESCAL_ST1   (0x003c) = 0x00000010
  MISC_0       (0x0040) = 0x00000080
  MISC_1       (0x0044) = 0x00000000
  MISC_2       (0x0048) = 0x004002be
  MISC_3       (0x004c) = 0x00000000
  SERDES_PLL   (0x0050) = 0x00000105
== GPON TX @0x82db0000 ==
  TDLY         (0x0000) = 0x00000bb8
  TEN          (0x0004) = 0x00000000  TXEN=0 MISCTXEN=0
  POL          (0x0008) = 0x00000000
  ONUID        (0x0050) = 0x00000000
  MISCAC2      (0x00e0) = 0x00000000  PLOAMU=0
== GPON RX @0x82db1000 ==
  RCVR_STATUS  (0x1000) = 0x00000001
  RCVR_CONFIG  (0x1004) = 0x00000060
  LOF_PARAMS   (0x1008) = 0x00000022
  RANDOMSD     (0x100c) = 0x26d16d12
  GRXISR       (0x1010) = 0x00000000
  GRXIER       (0x1014) = 0x00000000
  GRXITR       (0x1018) = 0x00000000
  PLOAM_ONU_ID (0x1020) = 0x00000100  ONU_ID=0 DISABLE=1
  PLOAM_PARAMS (0x1028) = 0x00000002
== BWMAP RECORD @0x82db1a80 ==
  CONFIG       (0x1a80) = 0x00000000
  ENABLE       (0x1a84) = 0x00000000
  STATUS       (0x1a88) = 0x00000004
  READ_IF      (0x1a8c) = 0x00000000
  RDATA        (0x1a90) = 0xffffffff
TX_DISABLED: YES
  FUSE 1  FORCE_LBE   @0x82db209c = 0x0000000d  (need (v&0x0d)==0x0d && (v&0x02)==0)
    CFG_FORCE_LBE=1 CFG_FORCE_LBE_VALUE=0 CFG_FORCE_LBE_OE=1 CFG_FORCE_LBE_OE_VALUE=1
  FUSE 2  TEN         @0x82db0004 = 0x00000000  (need TXEN=0 MISCTXEN=0)
    TXEN=0 MISCTXEN=0
  FUSE 3  GEARBOX_0   @0x82db2004 = 0x00010303  (need TXPG/TXFIFO reset bits set)
  FUSE 4  EARLY_TXEN  @0x82db2030 = 0x07181803  (need BYPASS bit26 set)
  FUSE 5a MISCAC2     @0x82db00e0 = 0x00000000  PLOAMU=0 (need 0)
  FUSE 5b MISC_2      @0x82db2048 = 0x004002be
    PMD_LN_TX_H_PWRDN (bit7)  = 1 (need 1 = TX lane unpowered)
    PMD_LN_RX_H_PWRDN (bit8)  = 0 (need 0 = RX lane powered)
    PMD_TX_DISABLE    (bit9)  = 1 (need 1 = PMD TX off)
    PMD_LN_H_RSTB     (bit2)  = 1
    PMD_LN_DP_H_RSTB  (bit1)  = 1
  EXTRA   MISC_3      @0x82db204c = 0x00000000  LASER_OE=0 (need 0)
  overall killswitch_verify=1
gpon-watch
==============================================================
 BCM6856 GPON RX-only monitor        v0.4.6-phase1.13-cb6
 2026-12-06 13:24:19   host: OpenWrt
==============================================================

-- TX kill-switch (5 hardware fuses) -------------------------
   overall : LOCKED  (killswitch_verify=1, TX_DISABLED=YES)
   FUSE 1  FORCE_LBE   @0x82db209c = 0x0000000d  (need (v&0x0d)==0x0d && (v&0x02)==0)
   FUSE 2  TEN         @0x82db0004 = 0x00000000  (need TXEN=0 MISCTXEN=0)
   FUSE 3  GEARBOX_0   @0x82db2004 = 0x00010303  (need TXPG/TXFIFO reset bits set)
   FUSE 4  EARLY_TXEN  @0x82db2030 = 0x07181803  (need BYPASS bit26 set)
   FUSE 5a MISCAC2     @0x82db00e0 = 0x00000000  PLOAMU=0 (need 0)
   FUSE 5b MISC_2      @0x82db2048 = 0x004002be
   EXTRA   MISC_3      @0x82db204c = 0x00000000  LASER_OE=0 (need 0)

-- Optical module (SFF-8472 DOM, read-only) ------------------
   Temp     (0x60) = 29.45 C
   Vcc      (0x62) = 3.261 V  (3261400 uV)
   TX_Bias  (0x64) = 0.000 mA  (0 uA)  <-- LASER NOT BIASED (expected for RX-only)
   TX_Power (0x66) = 0.0 uW  dBm=N/A
   RX_Power (0x68) = 0.0 uW  dBm=N/A (no downstream light)

-- SerDes PMI (read-only) ------------------------------------
     PLL_LOCK    reg=d128 : 0x000b (PLL_LOCK bit8=0)
     CAL_STATUS  reg=d01e : 0x0000 (cal_done=0)
     CDR_INTEG   reg=d005 : 0x0000 (0 signed, RX PPM)

-- GTC sync (O1 / O2) ----------------------------------------
   state   : O1-Initial
   RCVR_STATUS : 0x00000001  LOF=1 LCDG=0 FEC=0 BIT_ALIGN=0
   PM[1]=PLOAMERR=0x00000000  PM[0]=BWMAPERR=0x00000000
   PM[16]=PLONUCNT=0x00000000 PM[17]=PLBCSTCNT=0x00000000

-- PLOAM ------------------------------------------------------
   ONU_ID=0x00  ONU_ID_DISABLE=1
   PM PLOAMERR  (0x1a04) = 0
   PM PLONUCNT  (0x1a40) = 0
   PM PLBCSTCNT (0x1a44) = 0
   PM PLENDERR  (0x1a08) = 0
   ploam_rx_raw: empty (fifo_count=0)

-- BWMAP ------------------------------------------------------
   ENABLE  = 0x00000000  RCD_ENABLE=0
   STATUS  = 0x00000004  RCD_DONE=0 RCD_MISMATCH=0 ECD_EMPTY=1 LAST_PTR=0

--------------------------------------------------------------
 read-only snapshot; the laser stays hard-disabled by the driver
--------------------------------------------------------------
[ 3089.104086] bcm6856-gpon-rx: GPON 30/30 PMI guards passed, DOM bias zero after each write
[ 3089.112147] bcm6856-gpon-rx: RX enabled (RCVR_CONFIG=00000060 LOF_PARAMS=00000022 RCVR_STATUS=00000001 LOF=1)
[ 3089.148139] bcm6856-gpon-rx: firmware brcm/bcm6856_pon_fw_0.bin not present (r=-12); RX-only needs no FW
[ 3089.157517] bcm6856-gpon-rx: loaded RX-ONLY (5 hardware TX fuses verified; no upstream code)
sleep 3; cat serdes_pmi
SerDes PMI read-only diagnostics (dev=0x800, WRITE never set)
  PLL_LOCK    reg=d128 : 0x000b (PLL_LOCK bit8=0)
  CAL_STATUS  reg=d01e : 0x0000 (cal_done=0)
  CDR_INTEG   reg=d005 : 0x0000 (0 signed, RX PPM)
  RX_DIG_80   reg=d080 : 0xc074 (cal_done=0)
  RX_CFG_92   reg=d092 : 0xab04 (cal_done=0)
  RX_COMMON70 reg=d070 : 0x5003 (cal_done=0)
gpon-watch | grep -E 'overall|TX_Bias'
overall : LOCKED  (killswitch_verify=1, TX_DISABLED=YES)
   TX_Bias  (0x64) = 0.000 mA  (0 uA)  <-- LASER NOT BIASED (expected for RX-only)
cd ~; unset H K


```

## 8. v0.4.7-phase1.14-cb6 书桌无光锁相 PASS

CT210 /root/bench47.izxqZ7kN make -j4 KCFLAGS=-DGPON_RAM_047，strip 后 54600 B，三端 SHA256 e6900c54de1430db7b6006d2936f11f372bf520881b129390b6b787da2454f79。仅限本次 RAM 构建；常规编译不含专项八项。ELF rx45 符号456 B，38项全 dev=800，授权写入在索引0..6及8。50*(199+17196/262144)=9953.279876709 MHz。频率吻合支持分频解释，不证明所有位定义。组合变量：200us POR，20/10/08/04/02 释放，八项分频相关写入，d154 后 msleep(5)。不将成功单独归因于某一项。d092 ab04→a804，仅变化0300，并非高位全清。未追加 PI/sigdet，未写900。首轮即锁，3秒和延后复采通过。全 dmesg 错误过滤无命中。书桌通过不等于光纤同步或持久化。原始日志 logs/v047bench.log。

```text
[ 3791.971466] bcm6856-gpon-rx: POR 200us release 20/10/08/04/02 verified
[ 3792.643561] bcm6856-gpon-rx: GPON 38/38 PMI guards passed, DOM bias zero after each write
RC=0
driver: v0.4.7-phase1.14-cb6
SerDes PMI read-only diagnostics (dev=0x800, WRITE never set)
  PLL_LOCK    reg=d128 : 0x010b (PLL_LOCK bit8=1)
  CAL_STATUS  reg=d01e : 0x4800 (cal_done=1)
  CDR_INTEG   reg=d005 : 0xa03a (-24518 signed, RX PPM)
  RX_DIG_80   reg=d080 : 0xc074 (cal_done=0)
  RX_CFG_92   reg=d092 : 0xa804 (cal_done=0)
  RX_COMMON70 reg=d070 : 0x5003 (cal_done=0)
  FRAC_B7     reg=d0b7 : 0x432c (cal_done=0)
  FRAC_B8     reg=d0b8 : 0x8c70 (cal_done=0)
  CTRL_B9     reg=d0b9 : 0x0000 (cal_done=0)
== WAN TOP @0x82db2000 ==
  FORCE_LBE    (0x009c) = 0x0000000d
  GEARBOX_0    (0x0004) = 0x00010303
  EARLY_TXEN   (0x0030) = 0x07181803
  SERDES_STATUS(0x0094) = 0x00000015
  RESCAL_CFG   (0x0034) = 0x00008000
  RESCAL_ST0   (0x0038) = 0x06c00013
  RESCAL_ST1   (0x003c) = 0x00000010
  MISC_0       (0x0040) = 0x00000080
  MISC_1       (0x0044) = 0x00000000
  MISC_2       (0x0048) = 0x004002be
  MISC_3       (0x004c) = 0x00000000
  SERDES_PLL   (0x0050) = 0x00000105
== GPON TX @0x82db0000 ==
  TDLY         (0x0000) = 0x00000bb8
  TEN          (0x0004) = 0x00000000  TXEN=0 MISCTXEN=0
  POL          (0x0008) = 0x00000000
  ONUID        (0x0050) = 0x00000000
  MISCAC2      (0x00e0) = 0x00000000  PLOAMU=0
== GPON RX @0x82db1000 ==
  RCVR_STATUS  (0x1000) = 0x00000001
  RCVR_CONFIG  (0x1004) = 0x00000060
  LOF_PARAMS   (0x1008) = 0x00000022
  RANDOMSD     (0x100c) = 0x0d3f932f
  GRXISR       (0x1010) = 0x00000000
  GRXIER       (0x1014) = 0x00000000
  GRXITR       (0x1018) = 0x00000000
  PLOAM_ONU_ID (0x1020) = 0x00000100  ONU_ID=0 DISABLE=1
  PLOAM_PARAMS (0x1028) = 0x00000002
== BWMAP RECORD @0x82db1a80 ==
  CONFIG       (0x1a80) = 0x00000000
  ENABLE       (0x1a84) = 0x00000000
  STATUS       (0x1a88) = 0x00000004
  READ_IF      (0x1a8c) = 0x00000000
  RDATA        (0x1a90) = 0xffffffff
TX_DISABLED: YES
  FUSE 1  FORCE_LBE   @0x82db209c = 0x0000000d  (need (v&0x0d)==0x0d && (v&0x02)==0)
    CFG_FORCE_LBE=1 CFG_FORCE_LBE_VALUE=0 CFG_FORCE_LBE_OE=1 CFG_FORCE_LBE_OE_VALUE=1
  FUSE 2  TEN         @0x82db0004 = 0x00000000  (need TXEN=0 MISCTXEN=0)
    TXEN=0 MISCTXEN=0
  FUSE 3  GEARBOX_0   @0x82db2004 = 0x00010303  (need TXPG/TXFIFO reset bits set)
  FUSE 4  EARLY_TXEN  @0x82db2030 = 0x07181803  (need BYPASS bit26 set)
  FUSE 5a MISCAC2     @0x82db00e0 = 0x00000000  PLOAMU=0 (need 0)
  FUSE 5b MISC_2      @0x82db2048 = 0x004002be
    PMD_LN_TX_H_PWRDN (bit7)  = 1 (need 1 = TX lane unpowered)
    PMD_LN_RX_H_PWRDN (bit8)  = 0 (need 0 = RX lane powered)
    PMD_TX_DISABLE    (bit9)  = 1 (need 1 = PMD TX off)
    PMD_LN_H_RSTB     (bit2)  = 1
    PMD_LN_DP_H_RSTB  (bit1)  = 1
  EXTRA   MISC_3      @0x82db204c = 0x00000000  LASER_OE=0 (need 0)
  overall killswitch_verify=1
gpon-watch
==============================================================
 BCM6856 GPON RX-only monitor        v0.4.7-phase1.14-cb6
 2026-12-06 13:36:03   host: OpenWrt
==============================================================

-- TX kill-switch (5 hardware fuses) -------------------------
   overall : LOCKED  (killswitch_verify=1, TX_DISABLED=YES)
   FUSE 1  FORCE_LBE   @0x82db209c = 0x0000000d  (need (v&0x0d)==0x0d && (v&0x02)==0)
   FUSE 2  TEN         @0x82db0004 = 0x00000000  (need TXEN=0 MISCTXEN=0)
   FUSE 3  GEARBOX_0   @0x82db2004 = 0x00010303  (need TXPG/TXFIFO reset bits set)
   FUSE 4  EARLY_TXEN  @0x82db2030 = 0x07181803  (need BYPASS bit26 set)
   FUSE 5a MISCAC2     @0x82db00e0 = 0x00000000  PLOAMU=0 (need 0)
   FUSE 5b MISC_2      @0x82db2048 = 0x004002be
   EXTRA   MISC_3      @0x82db204c = 0x00000000  LASER_OE=0 (need 0)

-- Optical module (SFF-8472 DOM, read-only) ------------------
   Temp     (0x60) = 29.17 C
   Vcc      (0x62) = 3.261 V  (3261400 uV)
   TX_Bias  (0x64) = 0.000 mA  (0 uA)  <-- LASER NOT BIASED (expected for RX-only)
   TX_Power (0x66) = 0.0 uW  dBm=N/A
   RX_Power (0x68) = 0.0 uW  dBm=N/A (no downstream light)

-- SerDes PMI (read-only) ------------------------------------
     PLL_LOCK    reg=d128 : 0x010b (PLL_LOCK bit8=1)
     CAL_STATUS  reg=d01e : 0x4800 (cal_done=1)
     CDR_INTEG   reg=d005 : 0xa072 (-24462 signed, RX PPM)

-- GTC sync (O1 / O2) ----------------------------------------
   state   : O1-Initial
   RCVR_STATUS : 0x00000001  LOF=1 LCDG=0 FEC=0 BIT_ALIGN=0
   PM[1]=PLOAMERR=0x00000000  PM[0]=BWMAPERR=0x00000000
   PM[16]=PLONUCNT=0x00000000 PM[17]=PLBCSTCNT=0x00000000

-- PLOAM ------------------------------------------------------
   ONU_ID=0x00  ONU_ID_DISABLE=1
   PM PLOAMERR  (0x1a04) = 0
   PM PLONUCNT  (0x1a40) = 0
   PM PLBCSTCNT (0x1a44) = 0
   PM PLENDERR  (0x1a08) = 0
   ploam_rx_raw: empty (fifo_count=0)

-- BWMAP ------------------------------------------------------
   ENABLE  = 0x00000000  RCD_ENABLE=0
   STATUS  = 0x00000004  RCD_DONE=0 RCD_MISMATCH=0 ECD_EMPTY=1 LAST_PTR=0

--------------------------------------------------------------
 read-only snapshot; the laser stays hard-disabled by the driver
--------------------------------------------------------------
sleep 3; cat serdes_pmi
SerDes PMI read-only diagnostics (dev=0x800, WRITE never set)
  PLL_LOCK    reg=d128 : 0x010b (PLL_LOCK bit8=1)
  CAL_STATUS  reg=d01e : 0x4800 (cal_done=1)
  CDR_INTEG   reg=d005 : 0xa018 (-24552 signed, RX PPM)
  RX_DIG_80   reg=d080 : 0xc074 (cal_done=0)
  RX_CFG_92   reg=d092 : 0xa804 (cal_done=0)
  RX_COMMON70 reg=d070 : 0x5003 (cal_done=0)
  FRAC_B7     reg=d0b7 : 0x432c (cal_done=0)
  FRAC_B8     reg=d0b8 : 0x8c70 (cal_done=0)
  CTRL_B9     reg=d0b9 : 0x0000 (cal_done=0)
gpon-watch | grep -E 'overall|TX_Bias'
overall : LOCKED  (killswitch_verify=1, TX_DISABLED=YES)
   TX_Bias  (0x64) = 0.000 mA  (0 uA)  <-- LASER NOT BIASED (expected for RX-only)
cd ~; unset H K


延后复采
SerDes PMI read-only diagnostics (dev=0x800, WRITE never set)
  PLL_LOCK    reg=d128 : 0x010b (PLL_LOCK bit8=1)
  CAL_STATUS  reg=d01e : 0x4800 (cal_done=1)
  CDR_INTEG   reg=d005 : 0xa038 (-24520 signed, RX PPM)
  RX_DIG_80   reg=d080 : 0xc074 (cal_done=0)
  RX_CFG_92   reg=d092 : 0xa804 (cal_done=0)
  RX_COMMON70 reg=d070 : 0x5003 (cal_done=0)
  FRAC_B7     reg=d0b7 : 0x432c (cal_done=0)
  FRAC_B8     reg=d0b8 : 0x8c70 (cal_done=0)
  CTRL_B9     reg=d0b9 : 0x0000 (cal_done=0)
```

## 9. v0.4.7-phase1.14-cb6 持久化 + 软件冷启 PASS（COM3 实机）

本节记录 2026-12-15（光猫 RTC `2026-12-06 12:38~12:39 GMT`）经 COM3 独占完成的持久化、logger 最小保护修补与纯软件 `sync; reboot` 复测。全程未登录 CT210、未改 mtd/CFE 切槽、未动 Windows 网卡；只经串口向光猫 UBIFS overlay 写入 v0.4.7 模块与修补后的 logger 脚本。原始串口日志另存 `logs/v047_coldboot_com3.log`、`logs/v047_postboot_com3.log`、`logs/v047_push_verify.log`（仅本地存档，不入 Git）。

### 9.1 持久化与双端摘要

- 本地产物 `D:\UserData\666\vmwork\bcm6856_gpon_rx_v047.ko`：54,600 B，MD5 `c78d9fc32932882acc19435e4c48a459`，SHA256 `e6900c54de1430db7b6006d2936f11f372bf520881b129390b6b787da2454f79`。
- 推送前磁盘模块仍是 v0.4.4：52,872 B，MD5 `a032f340ae3dd0cf0f653e0cbd042e7f`（此前内存中的 v0.4.7 只是 RAM 构建）。先经 COM3 `cp` 备份到 `/root/bcm6856_gpon_rx.ko.v044.bak`，大小 52,872 B、MD5 与旧模块一致。
- 以 gzip(mtime=0)+hex 共 16,763 B（hex 33,526 字符，175 行×192 字符）分块写入 `/tmp/v047.hex`，每 40 行核对 `wc -c <`；awk 解码 gunzip 到 `/tmp/v047.ko` 后远端三值 54,600 B / MD5 c78d… / SHA256 e690… 与本地一致；`cp` 到 `/lib/modules/6.12.120/bcm6856_gpon_rx.ko && sync` 后再次核对大小与两个摘要一致；删除 `/tmp/v047*`，重启后磁盘模块仍为 54,600 B、MD5 `c78d9fc32932882acc19435e4c48a459`，旧备份仍在 `/root`。
- `/etc/modules.d/90-bcm6856-gpon-rx` 原文 `bcm6856_gpon_rx serdes_rx_45=1`。重启后模块参数实测 `serdes_rx_45=1`、`init_serdes=1`、`enable_rx=1`。

### 9.2 gpon-fiber-logger 最小保护修补

光猫实际 `/usr/sbin/gpon-fiber-logger.sh`（1,643 B，MD5 `43c5c2e491059eb038b8aaed4f0460c1`）在无光/`LOF=1` 持续 30 s 后会执行旧逻辑 `rmmod bcm6856_gpon_rx; insmod ... serdes_rx_45=1`。v0.4.7 已在启动时由 modprobe 以 `serdes_rx_45=1` 加载并锁相，该旧重插只会在插纤途中无谓打断模块。先备份为 `/root/gpon-fiber-logger.sh.v047.bak`（MD5 与原文一致），再安装最小修补版（1,950 B，MD5 `cf52cd8d6c9a52adfc4527dd6493917d`，SHA256 `ff6e2f33c876a8aa8e5af978ef4028de18fbea1fd3162389dccf8bd5b0e512dd`，`sh -n` 通过），并 `sync`、重启 logger 服务。仅当同时满足 `serdes_rx_45=1` 且 `PLL_LOCK` 行含 `bit8=1` 时跳过自动重插并记日志 `=== AUTO-SWITCH SKIPPED serdes_rx_45=1 PLL_LOCK bit8=1 ===`；其余情况保留原重插逻辑。`/etc/init.d/gpon-fiber-logger`（202 B）与 `/etc/rc.d/S99gpon-fiber-logger` 软链未改。冷启后 `AUTO_SWITCH=0`、`SKIPPED=0`：因本次无下行光（RX_Power 0.0 uW）根本未进入 30 s 重插分支，保护分支未在实光条件下触发，仅通过语法与安装校验。

### 9.3 纯软件重启与五项硬判据

COM3 发送 `sync; reboot`，串口依次输出 `BTRM V1.0`、`CFE version 1.0.38-163.156 for BCM96856 (64bit,SP,LE)`、`Decompression LZMA Image OK!`、`Linux version 6.12.120 ... #0 SMP Sun Dec 6 12:28:04 2026`；未进入 CFE 交互、未改启动槽。首个采集脚本只等 `root@OpenWrt:~#` 提示符，而本次启动停在 `Please press Enter to activate this console.`，故超时退出（exit 3，非启动失败）；随后补发一个回车即出现 `root@OpenWrt:~#`，`id` 为 `uid=0(root)`，`cat /proc/uptime` 为 `357.68` s（重启前为 `4672.35` s），确认是本次重启后的新内核会话。以下为冷启后只读采集原文。

**判据 1 — 驱动版本持久化为 v0.4.7：**
```text
$ head -n 8 /sys/kernel/debug/bcm6856_gpon_rx/status
driver: v0.4.7-phase1.14-cb6
TX_DISABLED: YES (killswitch_verify=1)
rx_state: O1-Initial(unlocked)
  RCVR_STATUS @0x82db1000 = 0x00000001
  LOF=1 FEC_STATE=0 LCDG_STATE=0 BIT_ALIGN=0
  RCVR_CONFIG @0x82db1004 = 0x00000060  RX_DISABLE=0 DES_DISABLE=0 FEC_DISABLE=0
  SERDES_STATUS @0x82db2094 = 0x015
```

**判据 2 — PLL0 上电锁相且校准完成：**
```text
$ cat /sys/kernel/debug/bcm6856_gpon_rx/serdes_pmi
SerDes PMI read-only diagnostics (dev=0x800, WRITE never set)
  PLL_LOCK    reg=d128 : 0x010b (PLL_LOCK bit8=1)
  CAL_STATUS  reg=d01e : 0x4800 (cal_done=1)
  CDR_INTEG   reg=d005 : 0xa008 (-24568 signed, RX PPM)
  RX_DIG_80   reg=d080 : 0xc074 (cal_done=0)
  RX_CFG_92   reg=d092 : 0xa804 (cal_done=0)
  RX_COMMON70 reg=d070 : 0x5003 (cal_done=0)
  FRAC_B7     reg=d0b7 : 0x432c (cal_done=0)
  FRAC_B8     reg=d0b8 : 0x8c70 (cal_done=0)
  CTRL_B9     reg=d0b9 : 0x0000 (cal_done=0)
```
说明：`serdes_pmi` 中除 PLL_LOCK/CAL_STATUS 外的 `cal_done=0` 是驱动按 `val==0x4800` 打印的通用标签，不是错误计数。

**判据 3 — 五重 TX 熔断 LOCKED 且 TX_Bias 为 0：**
```text
$ cat /sys/kernel/debug/bcm6856_gpon_rx/tx_killswitch
TX_DISABLED: YES
  FUSE 1  FORCE_LBE   @0x82db209c = 0x0000000d  (need (v&0x0d)==0x0d && (v&0x02)==0)
    CFG_FORCE_LBE=1 CFG_FORCE_LBE_VALUE=0 CFG_FORCE_LBE_OE=1 CFG_FORCE_LBE_OE_VALUE=1
  FUSE 2  TEN         @0x82db0004 = 0x00000000  (need TXEN=0 MISCTXEN=0)
    TXEN=0 MISCTXEN=0
  FUSE 3  GEARBOX_0   @0x82db2004 = 0x00010303  (need TXPG/TXFIFO reset bits set)
  FUSE 4  EARLY_TXEN  @0x82db2030 = 0x07181803  (need BYPASS bit26 set)
  FUSE 5a MISCAC2     @0x82db00e0 = 0x00000000  PLOAMU=0 (need 0)
  FUSE 5b MISC_2      @0x82db2048 = 0x004002be
    PMD_LN_TX_H_PWRDN (bit7)  = 1 (need 1 = TX lane unpowered)
    PMD_LN_RX_H_PWRDN (bit8)  = 0 (need 0 = RX lane powered)
    PMD_TX_DISABLE    (bit9)  = 1 (need 1 = PMD TX off)
    PMD_LN_H_RSTB     (bit2)  = 1
    PMD_LN_DP_H_RSTB  (bit1)  = 1
  EXTRA   MISC_3      @0x82db204c = 0x00000000  LASER_OE=0 (need 0)
  overall killswitch_verify=1

$ gpon-watch   （摘录，省略分隔线、重复注释与空行）
  BCM6856 GPON RX-only monitor        v0.4.7-phase1.14-cb6
 2026-12-06 12:39:07   host: OpenWrt
   overall : LOCKED  (killswitch_verify=1, TX_DISABLED=YES)
   Temp     (0x60) = 29.17 C
   Vcc      (0x62) = 3.261 V  (3261400 uV)
   TX_Bias  (0x64) = 0.000 mA  (0 uA)  <-- LASER NOT BIASED (expected for RX-only)
   TX_Power (0x66) = 0.0 uW  dBm=N/A
   RX_Power (0x68) = 0.0 uW  dBm=N/A (no downstream light)
     PLL_LOCK    reg=d128 : 0x010b (PLL_LOCK bit8=1)
     CAL_STATUS  reg=d01e : 0x4800 (cal_done=1)
     CDR_INTEG   reg=d005 : 0xa0b4 (-24396 signed, RX PPM)
   state   : O1-Initial
   RCVR_STATUS : 0x00000001  LOF=1 LCDG=0 FEC=0 BIT_ALIGN=0
   ploam_rx_raw: empty (fifo_count=0)
```

**判据 4 — 驱动 dmesg 无 Oops/Panic/PMI 错误：**
```text
[   14.935338] bcm6856-gpon-rx: probe begin (v0.4.7-phase1.14-cb6)
[   15.030441] bcm6856-gpon-rx: POR 200us release 20/10/08/04/02 verified
[   15.097113] bcm6856-gpon-rx: serdes_rx_45=1: applying 38 whitelisted B-class PMI steps
[   15.703419] bcm6856-gpon-rx: GPON 38/38 PMI guards passed, DOM bias zero after each write
[   15.711474] bcm6856-gpon-rx: RX enabled (RCVR_CONFIG=00000060 LOF_PARAMS=00000022 RCVR_STATUS=00000001 LOF=1)
[   15.747313] bcm6856-gpon-rx: firmware brcm/bcm6856_gpon_fw_0.bin not present (r=-12); RX-only needs no FW
[   15.756695] bcm6856-gpon-rx: loaded RX-ONLY (5 hardware TX fuses verified; no upstream code)
$ dmesg | grep -c bcm6856-gpon-rx
57
$ dmesg | grep -iE 'oops|panic|BUG:|Call trace|PMI step or TX guard failed|guard failed|REFUSE PMI'
[    0.000000] printk: debug: ignoring loglevel setting.
[    0.783679] Call trace:
[    8.831026] bcm6856-xrdp-eth 82140000.ethernet eth0: XRDP v0.14 PROBE B skipped: CFE low window not mapped (0x26fa panic fixed)
OOPS_PANIC=0
PMI_FAIL=0
GPON_ERR=0
```
全文另有一条与 GPON 无关的启动告警：`[0.674746] WARNING: CPU: 0 PID: 1 at memremap+0x208/0x210`，调用栈 `memremap → devm_memremap → bcm6856_xrdp_probe`，随后 XRDP 打印 `CFE low window not mapped`；属既有 XRDP 探针 WARN，不在 `bcm6856-gpon-rx` 日志内。

**判据 5 — 2.4G Wi-Fi 与 gpon-fiber-logger 自启存活：**
```text
$ iwinfo | head -n 14
phy1-ap0 ESSID: "OpenWrt-TEWA1000G"
         Access Point: 02:68:56:00:10:01
         Mode: Master  Channel: 6 (2.437 GHz)  HT Mode: NOHT
         Tx-Power: 20 dBm  Link Quality: 70/70
         Encryption: none
         Type: nl80211  HW Mode(s): 802.11g/b
         Hardware: nl80211 [Generic MAC80211]
$ ps | grep -E 'gpon-fiber|gpon-watch' | grep -v grep
 2310 root      1360 S    /bin/sh /usr/sbin/gpon-fiber-logger.sh
-rwxr-xr-x    1 root     root           202 Dec  6 12:29 /etc/init.d/gpon-fiber-logger
lrwxrwxrwx    1 root     root            27 Dec  6 12:29 /etc/rc.d/S99gpon-fiber-logger -> ../init.d/gpon-fiber-logger
-rwxr-xr-x    1 root     root          1950 Dec  6  2026 /usr/sbin/gpon-fiber-logger.sh
```
logger 日志每 5 s 持续追加，如 `[2026-12-06 12:39:13] overall : LOCKED ... TX_Bias (0x64) = 0.000 mA ... PLL_LOCK reg=d128 : 0x010b (PLL_LOCK bit8=1) ... state : O1-Initial | RCVR_STATUS : 0x00000001 LOF=1 ...`；`AUTO_SWITCH=0`。

### 9.4 结论与边界

五项全部通过：纯软件重启后从磁盘加载的确实是 v0.4.7-phase1.14-cb6，PLL0 无光冷启锁相（d128=0x010b、d01e=0x4800），五重 TX 熔断保持 LOCKED、TX_Bias=0.000 mA，驱动 dmesg 57 条且无 Oops/Panic/PMI 错误，2.4G AP 与 logger 自启存活。边界：本次是软件 `reboot` 而非断电冷启；无下行光，`RX_Power=0.0 uW`，GTC 仍 `O1-Initial / LOF=1`、PLOAM 为空，只证明无光锁相与持久化，不等于 O2 同步或业务打通。回滚：`cp /root/bcm6856_gpon_rx.ko.v044.bak /lib/modules/6.12.120/bcm6856_gpon_rx.ko && sync && reboot`；如需还原 logger：`cp /root/gpon-fiber-logger.sh.v047.bak /usr/sbin/gpon-fiber-logger.sh && sync && /etc/init.d/gpon-fiber-logger restart`。COM3 已关闭释放。
