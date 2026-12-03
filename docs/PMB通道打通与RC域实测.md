# PMB 通道打通与 RC 电源域实测（2026-12-03）

> 结论：PMB keyhole 完全可用，7 个 XRDP BPCM 全部可读。**RC 域当前处于「复位保持 + 未上电」状态。**

---

## 一、串口桥接修复（本次前置工作）

### 问题

ESP32-C3 桥接（COM3, VID:PID 303A:1001）反复 `rst:0x15 (USB_UART_CHIP_RESET)`，
只输出自身 banner，设备端零数据。

### 根因

原来烧的 `esp32_uart_fixed.ino.merged.bin` 是 **2026-11-30** 编译的旧版
（banner 为 `=== FIXED 115200 BRIDGE ===`，带 WDT），而源码在 **12-02** 改成
v3 极简版后**从未重新编译**。

### 修复

1. 下载 `arduino-cli` 1.6.0（`tools/arduino-cli.exe`）
2. 重新编译 v3 源码：
   ```
   arduino-cli compile \
     --fqbn "esp32:esp32:esp32c3:CDCOnBoot=cdc,FlashMode=dio,FlashFreq=80,FlashSize=4M" \
     --output-dir esp32_uart_fixed/build_new esp32_uart_fixed
   ```
   → 304918 字节（23%），banner 确认为 `=== BRIDGE v3 (minimal) ===`
3. esptool 5.3.0 烧录 merged.bin 到 0x0：

   ```
   esptool --port COM3 --baud 921600 write_flash \
     --flash_mode dio --flash_freq 80m --flash_size 4MB \
     0x0 esp32_uart_fixed/build_new/esp32_uart_fixed.ino.merged.bin
   ```
   → 4194304 字节，20.8 秒，`Hash of data verified`

### 结果

```
=== BRIDGE v3 (minimal) ===
RX=4 TX=5 BAUD=115200
```

ESP-ROM 只出现 1 次（正常上电），不再反复复位。
**抓 CFE 一次 `ty` 即成功**（之前需 10+ 次重试）。

---

## 二、MMU 映射修复

### 问题

读 `0xffb20100` 触发 `Synchronous Abort`（`x26=0x00ffb20100`）。

### 根因

`arch/arm/mach-bcmbca/bcm6856/mmu_table.c` 里 `0xff800000` 只映射
`size = 0x100000`（到 `0xff900000`），不含 `0xffb00000`。

### 修复

```c
.virt = 0xff800000UL,
.phys = 0xff800000UL,
.size = 0x00400000,     /* 原 0x100000 → 覆盖 0xff800000..0xffbfffff */
```

覆盖 PMC（`0xffb00000`）与 PROC_MON（`0xffb20000`）。

### 验证

```
md.l 0xff800000 1  →  ff800000: 685602b1    OK
md.l 0xffb20100 1  →  ffb20100: 10003f14    OK   ← 不再 abort
```

---

## 三、PMB 寄存器实测值

```
0xffb20100  config        = 0x10003f14    num_regs = (>>20)&0x3ff = 256
0xffb20104  arbiter       = 0x00000000
0xffb20108  timeout       = 0x000000c8    (200)
0xffb20110  keyhole0.ctrl = 0x0100270c    (残留事务)
0xffb20114  keyhole0.wr   = 0x03010000
0xffb20118  keyhole0.mutex= 0x00000001
0xffb2011c  keyhole0.rd   = 0x00000000
```

**`num_regs = 256`** 是事务地址计算的关键：
```
address = (dev & 0xff) * 256 + word_offset
control = START(31) | bus(21:20) | W/R(24) | address
```

---

## 四、手动 PMB 事务验证成功

```
写 ctrl = 0x80100a00   (START | bus=1 | addr=0xa00，读 xrdp ID)
读回 ctrl = 0x00100a00   ← START 自动清零 = 事务完成
读回 rd   = 0x0410100a   ← 真实数据
mutex     = 0x00000000
```

---

## 五、7 个 XRDP BPCM 完整实测（决定性结果）

| 域 | dev | id | caps | zones | zone0 |
|---|---|---|---|---|---|
| xrdp | 0x10a | `0410100a` | `00001203` | **3** | `2c001920` |
| rc0 | 0x10b | `0410100b` | `00000201` | 1 | `2c001920` |
| rc1 | 0x10c | `0410100c` | `00000201` | 1 | `2c001920` |
| rc2 | 0x10d | `0410100d` | `00000201` | 1 | `2c001920` |
| rc3 | 0x10e | `0410100e` | `00000201` | 1 | `2c001920` |
| rc4 | 0x10f | `0410100f` | `00000201` | 1 | `2c001920` |
| rc5 | 0x1010 | `04101010` | `00000201` | 1 | `2c001920` |

`xrdp` 另有 zone1 = `0x44444400`、zone2 = `0x44431112`。
`xrdp` 的 control(reg4) 与 status(reg3) 均为 `0x00000000`。

### `id` 字段解码

`0x0410100a` 低字节 = `0x0a` = 设备号，与 PMB 地址一致，说明读到了正确设备。

### `caps = 0x00001203`（xrdp）

```
num_zones[7:0]  = 0x03 = 3      ✅ 与实读 zone 数一致
num_sr_bits[15:8]= 0x12 = 18
devType[19:16]  = 0x0
```

`caps = 0x00000201`（rc0..rc5）：`num_zones = 1` ✅

---

## 六、zone0 = `0x2c001920` 逐位解码（核心结论）

| 位 | 字段 | 值 | 含义 |
|---|---|---|---|
| 0 | manual_clk_en | 0 | |
| 1 | manual_reset_ctl | 0 | |
| 2 | freq_scale_used | 0 | R/O |
| 3 | dpg_capable | 0 | R/O |
| 5:4 | manual_mem_pwr | 0b10 | |
| 8 | **dpg_ctl_en** | **1** | DPG 控制使能 |
| 9 | pwr_dn_req | 0 | |
| 10 | **pwr_up_req** | **0** | **未请求上电** |
| 11 | **mem_pwr_ctl_en** | **1** | 存储电源控制使能 |
| 12 | **blk_reset_assert** | **1** | **块复位保持** |
| 13 | mem_stby | 0 | |
| 18:14 | pwr_cntl_state | 0 | |
| 20 | **pwr_off_state** | **0** | |
| 21 | **pwr_on_state** | **0** | **未上电** |
| 22 | **pwr_good** | **0** | **电源未就绪** |
| 26 | **reset_state** | **1** | **复位有效** |

### 结论

**所有 RC 域（含 xrdp 主域）当前都是「复位保持 + 未上电」。**

这与 CFE 日志矛盾：CFE 明明已经
`access_log_restore: 10021 entries processed`、建好了 CPU ring。

**可能的解释**：
1. CFE 完成初始化后**主动把 RC 域放回复位/断电**（省电），
   Runner 微码已加载但核被挂起 —— 这正好解释 RNR_INST 为何写保护。
2. 或者这些 BPCM 的 zone0 控制的是**别的子模块**，Runner 电源在别的域。

无论哪种，都说明：**要写 RNR_INST，必须先让 RC 域真正上电并释放复位**。

---

## 七、当前 U-Boot 镜像

```
u-boot-pmb-fixed.bin  371264 B  md5=47d342e12c2611130ae7b604b860f846
```

已包含：
- `PMB_BASE = 0xffb20100`（修正后）
- MMU 映射 `0xff800000` size `0x400000`
- 只读探测 `bcmbca_xrdp_pmc_probe()` / `bcmbca_xrdp_rnr_audit()`
- 门禁 `bcmbca_xrdp_rnr_recovery_precheck()`（微码不全时拒绝）

已知问题：`pmc_probe.c` 里的 `pmb_xfer()` 读回全 0，但**手动 `mw.l`+`md.l`
方式能正确读取**。差异待查——很可能是 `pmb_wait_idle()` 在写 ctrl 前的
那次预读清掉了状态，或 `readl` 的编译器优化问题。

---

## 八、下一步

1. **修 `pmb_xfer()`**：对照手动 `mw.l`+`md.l` 的成功路径，
   排查为何内核态读回 0（优先加 `volatile` / 内存屏障 / 去掉预读）
2. **确认 RC 域与 Runner 的对应关系**：
   - 尝试对 rc0..rc5 做受控 `pwr_up_req`（置 bit10），观察 `pwr_on_state` 是否变 1
   - 若变化 → 说明就是这些域，可继续
   - 若无变化 → 说明 Runner 电源在别处，需查 `BPCM` 的其他 dev 号
3. 上电成功后 → 写全核微码（`fw` 目录已有 7 套）→ 释放复位 → 重放 data_path
4. 最终 `egress` 递增 + `ping`/`tftp` 验证
