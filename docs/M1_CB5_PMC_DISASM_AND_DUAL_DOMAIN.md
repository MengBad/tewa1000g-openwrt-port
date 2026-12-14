# cb5：原厂 PMC 上电序列反汇编取证 + 双域补丁（本轮未上机，串口桥接失效）

> 记录时间：2026-12-14
> 证据等级：**离线反汇编实证（原厂 4.1.51 `/proc/kcore`）+ CT210 编译门禁 PASS + 打包校验 PASS**；**实机冷启未执行**（串口桥接失效，见 §5）
> 状态：代码与镜像已就绪，设备保持原厂 4.1.51（`Boot image=1`），零变砖

---

## 1. 结论（结论前置）

1. **cb4 的 `rc=-5` 是自己代码的假阴性，不是硬件。** 原厂 `ReadBPCMRegister`
   (`ffffffc0003dadc8`) 与 `WriteBPCMRegister` (`ffffffc0003daf98`) 的完成判据是
   **只轮询 `BUSY(bit28)` 清零、只检查 `TIMEOUT(bit30)`**；它们
   **从不比较控制字回读，也从不检查 `SLAVE_ERR(29)`**。cb4 的 `xrdp_pmb_xfer()`
   用 `(st & ~START) != (ctrl & ~START)` 做全字段比对，把事务进行中的 BUSY 位
   当成不匹配 → 健康总线上也必然返回 `-EIO`（即 `-5`）。
2. **原厂冷启点亮 XRDP 与 WAN/GPON 走的是同一条 PMB keyhole，不是 DQM 邮箱。**
   `pmc_xrdp_init` 里没有走 `0xffb01000` 的 `PowerOnDevice` 邮箱路径；它直接
   `ReadBPCMRegister`/`WriteBPCMRegister` 操作 BPCM。`0x3da7e0` 那个邮箱分发器
   只被 `pmc_initmode`/`pmc_init` 的 PMC 固件加载路径使用，与域上电无关。
3. **精确设备号已从 `bpcm_devs[]` 表与 SVT/HVT 名称表双重确认**：
   - `xrdp` = **`0x100a`**（3 zones）
   - `xrdp_rc0..rc7` = **`0x100b` .. `0x1012`**（各 1 zone）
   - **`wan`（含 GPON）= `0x1013`**（6 zones）
4. **精确上电序列已逐条还原**（见 §2），cb5 已按此实现，并保留
   "PMB 不可用就 `-ENODEV`" 的双保险。

---

## 2. 原厂 PMC 上电精确序列（反汇编实证）

### 2.1 三个原语

```
ReadBPCMRegister(dev, word, *out)        @ ffffffc0003dadc8
    ctrl = START(31) | bus<<20 | ((dev & 0xff) * num_regs + word)
    writel(ctrl, KEYHOLE+0x10)
    poll: while (readl(KEYHOLE+0x10) & BUSY(28)) ;
    if (status & TIMEOUT(30)) return -EIO
    *out = readl(KEYHOLE+0x1c)
    —— 不比对回读，不检查 SLAVE_ERR

WriteBPCMRegister(dev, word, val)        @ ffffffc0003daf98
    writel(val, KEYHOLE+0x14)
    ctrl = START(31) | bus<<20 | WRITE(24) | ((dev & 0xff) * num_regs + word)
    writel(ctrl, KEYHOLE+0x10)
    poll BUSY clear; if TIMEOUT -> -EIO

power_on_zone(dev, zone)                 @ ffffffc0003db0a8
    word = 32 + zone*8            ; (0x80 + zone*0x20) >> 2
    ReadBPCMRegister(dev, word, &v)
    if (v & PWR_UP_REQ(10)) return          ; 已请求过就跳过
    v |= DPG_CTL_EN(8) | PWR_UP_REQ(10) | MEM_PWR_CTL_EN(11) | BLK_RESET_ASSERT(12)
    v &= ~PWR_DN_REQ(9)
    WriteBPCMRegister(dev, word, v)
    —— 不等 PWR_ON_STATE

PowerOnDevice(dev)                       @ ffffffc0003db370
    ReadBPCMRegister(dev, 1, &caps)          ; word 1 = CAPABILITIES
    zones = caps & 0xff
    for z in 0..zones-1: power_on_zone(dev, z)
```

`num_regs` 来自 `PMB_CONFIG(0xffb20100)` 的 `[29:20]`；本机实测
`cfg=0x10003f14` → `num_regs=256`。

### 2.2 `pmc_xrdp_init()` 完整顺序 @ `ffffffc0003dce48`

```
1)  PowerOnDevice(0x100a)        ; xrdp
    PowerOnDevice(0x100b..0x1012) ; xrdp_rc0..rc7
2)  sr_control(word 5) = 0x00000007   on 0x100a..0x1012
3)  sr_control(word 5) = 0x00000000   on 0x100b..0x1010
4)  sr_control(word 5) = 0x0fffffff   on 0x100a..0x1010
5)  PowerOnDevice(0x1013)        ; wan / GPON
6)  sr_control = 7 / 0 / 0x0fffffff 再次 on 0x100a..0x1010
```

失败时按 `w0` 返回码分支打印不同字符串（`0x3dd2cc`/`0x3dd2b8`/…），说明
原厂把每一步都当硬失败处理。

### 2.3 `pmc_wan_init()` @ `ffffffc0003dd450`

```
PowerOffDevice(0x1013, 0)        ; 先关
PowerOnDevice(0x1013)            ; 再开
```
即 WAN 域是**先断电再上电**的显式复位，而不是只上电。cb5 目前只做了
`PowerOnDevice`，这一点差异已记录在 §6 待验证项。

### 2.4 `bpcm_devs[]` 解码（rodata `0x6b4b80`..）

```
0x6b4b80 periph      0x6b4b88 chip_clkrst   0x6b4b98 syspll
0x6b4ba0 rdppll      0x6b4ba8 memc          0x6b4bb0 usb30
0x6b4bb8 wan         0x6b4bc0 xrdp          0x6b4bc8 xrdp_rc0
0x6b4bd8 xrdp_rc1    0x6b4be8 xrdp_rc2      0x6b4bf8 xrdp_rc3
```
配合 SVT/HVT 名称表 `ORION_0(37) / PERIPH(48) / WAN(49) / XRDP(50) /
XRDP_RC0(51) .. XRDP_RC7(58) / PCIE(59) / USB(60) / MEMC(61)`，与
`pmc_xrdp_init` 里的 `0x100a`/`0x1013` 完全对应。

---

## 3. cb5 的实现

### 3.1 XRDP 侧（`0006-bcm6856-xrdp-eth-coldboot-v108.patch`，`@@ -0,0 +1,3050 @@`）

- `xrdp_pmb_read()` / `xrdp_pmb_write()`：**严格照抄原厂判据**（BUSY 轮询 +
  只看 TIMEOUT），去掉 cb4 那个致命的全字段比对。
- `xrdp_bpcm_power_zone()` / `xrdp_bpcm_power_device()`：照抄
  `power_on_zone` / `PowerOnDevice`，zone 数取 `caps & 0xff`。
- `xrdp_pmc_bringup()`：按 §2.2 的顺序跑完整 `pmc_xrdp_init`，**包含
  `PowerOnDevice(0x1013)`**，所以 GPON 域在同一次调用里被点亮。
- `xrdp_coldboot_bringup()`：PMB 不可用即 `-ENODEV`；否则 `core0_alive = true`。
- `xmit()` 保留 `!core0_alive` 兜底，且**不再读 `core0+0x180`**（那条指令是
  cb3 时代 `xmit+0x50` 的 aborter）。
- 版本 `v1.0.9-cb5`。

### 3.2 GPON 侧（`openwrt_packages/bcm6856-gpon-rx/src/bcm6856_gpon_rx.c`）

- 新增 `cb5_wan_power_on()`：**自带完整 PMB 原语**（模块由 `kmodloader`
  加载，不能依赖 XRDP 内建驱动先跑过），对 `dev 0x1013` 做
  `PowerOnDevice` 并回读 zone0 作为判据。
- `gpon_rx_probe()` 开头、**任何 `0x82db0000` 访问之前**调用它；
  失败即 `return -ENODEV`，绝不进 `killswitch_assert()` 去读 WAN 寄存器。
- **顺序保持原厂语义**：先上电确认，再写五重 TX 熔断
  （`FORCE_LBE=0x0d` / `TEN=0` / `GEARBOX=0x00010303` /
  `EARLY_TXEN=0x07181803` / `MISCAC2=0` / `MISC_2=0x0286` / `MISC_3=0`），
  熔断仍是 `probe()` 的第一条**硬件写**，`TX_Bias = 0.000 mA` 不变。
- 版本 `v0.4.1-phase1.8-cb5`。

---

## 4. 编译与打包（CT210，全部 PASS）

| 项目 | 结果 |
|---|---|
| `make -j4 target/linux/compile` | **RC=0**，1089.56 s，0 error |
| 内核内嵌 cb5 标识 | `strings Image \| grep v1.0.9-cb5` = 1 命中 |
| `make -j4 package/kernel/bcm6856-gpon-rx/compile` | **RC=0**，1.76 s |
| GPON 模块 | `bcm6856_gpon_rx.ko` = 45,760 B，含 `v0.4.1-phase1.8-cb5` 与 `cb5_wan_power_on` |
| rootfs 内模块 | `unsquashfs` 解出确认同样是 cb5 版本 |
| `vmlinux-cb5.lz` | 3,614,931 B，LZMA `usize` 修正，roundtrip OK |
| `cfe-ubi-cb5.bin` | **SHA256 `5028d30eda7567fa74976dd56ebcbf52b93d88648883890b7c91e307a5b343ee`**，13,238,272 B（101 PEB） |
| 卷表 | 与 cb4 **逐字节一致**，123 条空记录 CRC 全 OK，`bad=0` |
| bootargs | `ubi.mtd=rootfs_update ubi.block=0,rootfs root=/dev/ubiblock0_0` 正确 |
| 本地/CT210 哈希 | 一致 |

> 注意：`target/install` 重建后 `arch/arm64/boot/Image` 会被换成 initramfs 变体
> （28,080,136 B）。打包脚本必须取 `linux-bcm4908_generic/Image`（11,696,136 B），
> 否则镜像会膨胀到 17.8 MB 且 CFE 冷启行为改变。本轮已修正并记录。

---

## 5. 未上机：串口桥接失效（本轮止损点）

**现象**：`COM3` 上只能读到 ESP32-C3 自身的启动横幅

```
[wifi] CONNECTED IP=10.0.0.169  JTAG TCP: remote_bitbang host 10.0.0.169 port 3333
```

共 83 B，无任何 ONT UART 内容。ONT 本体正常（原厂 `4.1.51`，`192.168.1.1:22`
可达，`/proc/mtd` 为原厂布局）。

**已做的恢复尝试**：

1. `mijia_plug.py cycle` 断电冷启 ×3 → 仍只有 ESP32 横幅。
2. `esptool read_mac` 成功（`34:cd:b0:e9:29:64`），说明 ESP32-C3 本身与
   `COM3` 链路健康。
3. **重新烧录 `esp32_dual.ino.merged.bin`（4,194,304 B，hash verified）** →
   仍然只有横幅。
4. ESP32 TCP `3333` 端口 OPEN，但 `recv()` 0 字节（无 JTAG 流量）。

**结论**：ESP32 固件层正常，但 ONT→ESP32 的 UART 物理链路（杜邦线/焊点/
电平）已断开或错位。这是**物理层故障，无法用软件绕过**。

**因此本轮不执行 `ubiformat /dev/mtd1`**：
- 原厂固件没有 `ubiformat`，刷 mtd1 必须经 RAM initramfs，而 RAM initramfs
  必须靠串口打 `ty` 进 CFE；
- 没有串口就没有回滚能力（切不回 `Boot image=1`）；
- 按红线"没有回滚手段不得写 Flash"，停在此处。

**设备状态**：`Boot image = 1`，原厂 4.1.51 运行中，`mtd1` 里仍是 cb4 镜像
（可再次切槽复现），**零变砖**。

---

## 6. 下一轮的前提与待验证项

**前提**：修复 ONT→ESP32 的 UART 物理连接（换线/重新压接/检查 TX-RX 交叉与
GND），使 `com3_peek.py` 能读到 ONT 的 CFE 输出。

**待验证（cb5 已实现但未实证）**：

1. `xrdp_pmb_read()` 改用原厂判据后，`dev=0x100a` 的 caps 是否真的能读到
   （cb4 的 `-5` 是否完全由比对 bug 造成）。
2. `PowerOnDevice(0x1013)` 之后 WAN zone0 的 `PWR_ON_STATE(21)` 是否变 1。
   历史 `pmc_probe` 在 TFTP 引导下读到 `2c001920`（`on=0 good=0 rst=1`），
   但那是在域已上电的状态下读的，语义需重新解读。
3. `pmc_wan_init()` 的 **`PowerOffDevice(0x1013)` 先关再开** 是否需要补进 cb5。
   当前只做了 `PowerOnDevice`，若 WAN 域处于"已上电但状态脏"的情况，
   缺这一步可能不够。
4. GPON `probe()` 上电成功后，五重熔断的回读是否真的落地
   （cb4 那次 panic 太快，没有回读日志）。

---

## 7. 本轮产物

| 产物 | 值 |
|---|---|
| `mainline_6.12_patches/0006-bcm6856-xrdp-eth-coldboot-v108.patch` | cb5，`@@ -0,0 +1,3050 @@`，131,372 B |
| `openwrt_packages/bcm6856-gpon-rx/src/bcm6856_gpon_rx.c` | `v0.4.1-phase1.8-cb5` |
| `cfe-ubi-cb5.bin`（CT210 `_stage/`，未入库） | SHA256 `5028d30e…a5b343ee`，13,238,272 B |
| 反汇编证据（CT210 `/tmp/pmc_all.dis`，4,103 行） | `ReadBPCMRegister` / `WriteBPCMRegister` / `power_on_zone` / `PowerOnDevice` / `pmc_xrdp_init` / `pmc_wan_init` |
| 本文件 | 反汇编结论 + 未上机原因 |
