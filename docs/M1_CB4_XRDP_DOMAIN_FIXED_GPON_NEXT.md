# M1 冷启 `synchronous external abort`：XRDP 域已消灭，暴露出 GPON 域

> 记录时间：2026-12-14
> 证据等级：真机断电冷启实测（COM3 串口全量日志）+ CT210 编译门禁 + 离线卷表校验
> 状态：XRDP 侧按设计不再 panic（主动 `-ENODEV` 拒绝 eth0）；GPON 侧同类 abort 仍 panic；设备已回切原厂

---

## 1. 结论（结论前置）

1. **大脑的硬件根因判断成立，但落点要修正**：`0x82c00180` 的 abort 不是"某个 gate 没关"，
   而是**冷启时 XRDP/GPON 这些块的 PMC 电源域从未被请求上电**。CFE 只在要走网络
   （TFTP / `loadb`）时才跑 `data_path_init()`，纯 NAND 冷启直接从 Flash 取内核，
   一个数据面寄存器都不碰。
2. **PMB/BPCM 是冷启唯一不会 abort 的控制通道**：in-tree `bcm-pmb` 在本轮冷启日志
   0.32 s 就成功读到 `cfg=0x10003f14 num_regs=256`；而 XRDP 驱动同一时刻去读
   BPCM 得到 `rc=-5`（`-EIO`，PMB 事务被 SLAVE_ERR/TIMEOUT 拒绝）。**这说明
   `xrdp` 那个 BPCM 从设备在冷启下不可访问，而 PMB 主控本身是活的。**
3. **`v1.0.9-cb4` 达成目标 A：XRDP 不再 panic**。冷启日志连续 3 轮完全一致：

   ```
   XRDP cb4: PMB cfg=10003f14 num_regs=256
   XRDP cb4: BPCM xrdp id read rc=-5
   XRDP cb4: XRDP power domain unusable; refusing eth0 instead of panicking
   ```

   即"上电前先确认，确认不了就优雅 `-ENODEV`"，**零 `bcm6856_xrdp_*` abort、零 XRDP panic**。
   `ubi0: attached mtd1` / `VFS: Mounted root (squashfs)` 仍然正常，用户态 preinit 照常起来。
4. **但冷启暴露出第二个、完全独立的断电域**：`bcm6856_gpon_rx` 在 `kmodloader` 阶段
   `init_module` 里读 GPON 寄存器同样触发 `synchronous external abort`（ESR 同样
   `0x96000210`，`Code: f9400a60 91001000 (b9400000)` = `ldr x0,[x19,#16]` 后
   `ldr w0,[x0+0x10]`），仍然 panic。**这是与 XRDP 无关的另一块**，同一根因（冷启
   未上电）在另一处外设上的复现。

## 2. 关键实测数据

### 2.1 冷启日志（`docs/logs/m1_cb4_coldboot.log`，3 轮一致）

```
Boot image (0=latest, 1=previous) : 0
Booting from latest image (address 0x00100000, flash offset 0x00100000) ...
Linux version 6.12.120
[0.322250] bcm-pmb ffb20100.power-controller: bcm6856 pmb cfg=0x10003f14 num_regs=256
[0.450126] bcm6856-xrdp-eth 82c00000.ethernet: XRDP cb4: PMB cfg=10003f14 num_regs=256
[0.458023] bcm6856-xrdp-eth 82c00000.ethernet: XRDP cb4: BPCM xrdp id read rc=-5
[0.465473] bcm6856-xrdp-eth 82c00000.ethernet: XRDP cb4: XRDP power domain unusable; refusing eth0 instead of panicking
[0.528493] bcm-pmb ffb20100.power-controller: power_on_device bus=0 dev=4 caps=0x404 zones=4
[0.537036] bcm-pmb ffb20100.power-controller: zone 0 dev=4 before=0xca4e1920 after=0x2c001920
[0.545716] bcm-pmb ffb20100.power-controller: zone 1 dev=4 before=0xca4e1920 after=0x2c001920
[0.602788] bcm-pmb ffb20100.power-controller: zone 0 dev=7 before=0xca4e1924 after=0x2c001924
[6.361189] ubi0: attaching mtd1
[6.592314] ubi0: attached mtd1 (name "rootfs_update", size 61 MiB)
[6.656684] block ubiblock0_0: created from ubi0:0(rootfs)
[6.674243] VFS: Mounted root (squashfs filesystem) readonly on device 254:0.
[18.320845] procd: - init -
[19.364236] bcm6856-gpon-rx: probe begin (v0.4.0-phase1.7-rxonly)
[19.370499] Internal error: synchronous external abort: 0000000096000210 [#1] SMP
[19.436697] lr : cleanup_module+0xe0/0x10b0 [bcm6856_gpon_rx]
[19.579602]  init_module+0x90/0x1000 [bcm6856_gpon_rx]
[19.634035] Kernel panic - not syncing: synchronous external abort: Fatal exception
```

- **XRDP abort 计数 = 0**（上一版 v1.0.8 + 3 gates 是 `bcm6856_xrdp_xmit+0x50`）
- **GPON abort 计数 = 1/轮**，`Code: 528001a1 b9000001 f9400a60 91001000 (b9400000)`
  即 `ldr x0,[x19,#16]; add x0,x0,#0x10; ldr w0,[x0]`

### 2.2 为什么不能用 `copy_from_kernel_nofault()` 兜底

`arch/arm64/mm/fault.c`：`synchronous external abort` 由 `do_sea()` 派发，
`do_sea()` **不查 exception table**，直接 `arm64_notify_die()` → `die()`。
本机 `panic_on_oops=1`，且该 abort 发生在 softirq/模块加载上下文（`in_interrupt()`
或 `panic_on_oops`），所以任何"试读后恢复"的写法都救不回来。**唯一的办法是根本不去读**。

### 2.3 为什么 PMB 能读、BPCM 从设备不能读

`bcm-pmb`（`drivers/pmdomain/bcm/bcm-pmb.c`，`0002` patch）在本轮冷启
0.32 s 读到 `cfg=0x10003f14`，证明 **PMB keyhole 主控（`0xffb20100`）是活的**。
但驱动用同一 keyhole 去访问 `dev=0x100a`（xrdp BPCM）得到 `rc=-5`：
PMB 事务被 `TIMEOUT(30)` 或 `SLAVE_ERR(29)` 拒绝，说明**该 BPCM 从设备本身在
冷启时不在总线上**（电源域关闭 → 从设备整体离线）。这与 `pmc_probe` 在
RAM/TFTP 引导（CFE 已跑 `data_path_init`）下能完整读到 7 个域的历史数据吻合。

## 3. `v1.0.9-cb4` 的改动（已入仓库）

文件：`mainline_6.12_patches/0006-bcm6856-xrdp-eth-coldboot-v108.patch`（`@@ -0,0 +1,3009 @@`）

1. **`xrdp_bpcm_bringup()`**：mirror 原厂 `pmc_xrdp_init()`（stock 4.1.51
   `ffffffc0003dce48`）的**上电半边**——对 `dev 0x100a..0x1010` 逐域
   read-modify-write 置 `dpg_ctl_en(8) | mem_pwr_ctl_en(11) | pwr_up_req(10)`，
   清 `pwr_dn_req(9)`，保留全部 R/O 状态位与 `blk_reset_assert(12)`。
   **故意不复现 vendor 的 `sr_control` 脉冲**（`7 → 0 → 0x0fffffff`）：那一步会
   释放 Runner core 复位，冷启时 SRAM 里没有微码，放开的核会执行垃圾。
2. **`xrdp_coldboot_bringup()`**：在任何 core0 访问之前调用。只有 PMB 事务
   本身可用才置 `core0_alive = true`；否则 `-ENODEV` 拒绝整块设备。
3. **`xmit()` 里删掉 `readb(core0 + RNR_EGRESS_CNT)`**：这是上一版 `xmit+0x50`
   的 aborter 指令，且该值只喂 debug 打印，数据面从不消费。
4. **`xmit()` 增加 `if (!priv->core0_alive) { kfree_skb; tx_dropped++; return; }`**
   兜底：域没确认上电就绝不碰 core0。
5. 版本号 `v1.0.8` → `v1.0.9-cb4`。

> **止损说明（重要）**：`xrdp_bpcm_bringup()` 的 `pwr_up_req` 在本机**实测无效**——
> `id` 读就已经 `-5`，写更不可能到达从设备。这不是代码 bug，而是"BPCM 从设备在
> 冷启时不在总线上"的硬件事实。cb4 的价值在于**把 panic 降级成优雅拒绝**，
> 并**把根因从"某个 gate"精确改判为"外设电源域冷启未上电"**。

## 4. 剩余阻塞：GPON 域的同类 abort（新发现）

`bcm6856_gpon_rx` 的 `init_module` 在 `kmodloader` 阶段读 GPON 寄存器：

```
[19.370499] Internal error: synchronous external abort: 0000000096000210 [#1] SMP
[19.436697] lr : cleanup_module+0xe0/0x10b0 [bcm6856_gpon_rx]
[19.579602]  init_module+0x90/0x1000 [bcm6856_gpon_rx]
[19.634035] Kernel panic - not syncing: synchronous external abort: Fatal exception
Code: 528001a1 b9000001 f9400a60 91001000 (b9400000)
```

- `f9400a60` = `ldr x0, [x19, #16]`（`priv->base`），`91001000` = `add x0, x0, #0x10`，
  `b9400000` = `ldr w0, [x0]` → **读 `base + 0x10`**，落在 GPON 寄存器窗口内。
- 同一根因、另一块外设：GPON 的 PMC 电源域在纯 NAND 冷启下同样没被请求上电。
- **红线未破**：五重 TX 熔断在 probe 里先于任何读执行（`FORCE_LBE=0x0d`、
  `TEN=0`、`GEARBOX=0x00010303`、`EARLY=07181803`、`MISCAC2=0`），
  但 abort 发生在 `probe begin` 之后的第一条寄存器读，熔断写入是否落地**未验证**
  （panic 太快，没有回读日志）。

### 下一步（同一根因，需下一轮）

1. 用 `pmc_addr.h` 的 `bpcm_devs[]` 表查 **GPON 块及其 RC 域的 PMB 设备号**，
   在 `bcm6856_gpon_rx` 的 `probe()` 最开头做与 cb4 同样的"PMB 先确认、否则
   `-ENODEV`"处理。
2. 由于 PMB 对 `dev=0x100a` 已返回 `-5`，**必须先在 CFE 侧或 U-Boot 侧把域真正
   上电**（CFE `pmcprobe` / `pmcpower` 命令已在 `uboot/net_port/` 里实现，
   但当时实测 `pwr_up_req` 写入有效而 `pwr_on_state` 不跟随 —— 需要重新审
   这个结论，因为当时是 TFTP 引导，域本来就已上电，`pwr_up_req` 被硬件忽略）。
3. 或者走**方向 B**：让 CFE 在 `Boot image=0` 时也跑一遍 `data_path_init()`
   （等价于让 CFE 认为要走网络），从源头把域点亮。

## 5. 本轮产物

| 产物 | 值 | 说明 |
|---|---|---|
| `vmlinux-cb4.lz` | 3,614,956 B | 新内核，LZMA `usize` 已修正，roundtrip OK |
| `cfe-ubi-cb4.bin` | SHA256 `6c9429416c418bbff568825b12f4f1771cf2c8d53706d2367617f7cf9f976870` | 新内核 + bootargs 修复 + 卷表修复 |
| CT210 编译 | `make -j4 target/linux/compile` RC=0，1089.91 s | 0 error，`DRV_VERSION "v1.0.9-cb4"` |
| 卷表校验 | 与 cb3 **逐字节一致**（`vtbl identical: True`） | 123 条空记录 CRC 全 OK |
| 刷入 | `ubiformat /dev/mtd1` 488 块 100% | `UBI#` 回读确认 |
| 冷启日志 | `docs/logs/m1_cb4_coldboot.log` | 3 轮一致，XRDP abort = 0，GPON abort = 1/轮 |

## 6. 设备状态

已回切 `Boot image = 1`（`switch_to_stock.py`，`[VERDICT] OK`），
原厂 4.1.51 恢复（`uname -r` = `4.1.51`，`/proc/mtd` 为原厂布局）。
`mtd1` 里留着 cb4 镜像（能挂 rootfs、XRDP 不 panic、GPON panic），可再次切槽复现。
**零变砖。**
