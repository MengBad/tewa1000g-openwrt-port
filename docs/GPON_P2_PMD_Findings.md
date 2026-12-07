# TEWA-1000G GPON Phase2 —— 光模块 / I2C / PMD 只读监控协议逆向发现

> 分支：pmd-re（并行子代理）。100% 离线静态分析：仅文件读取 + PVE CT210 aarch64 objdump。
> 样本：`D:\UserData\666\_patch\pon_p2\{pmd.ko,laser_dev.ko,pmd_fw_img.bin}`，CT210 `/root/pon_p2/` 同名。
> 工具：`/root/work/openwrt-25.12/staging_dir/toolchain-aarch64_cortex-a53_gcc-14.3.0_musl/bin/aarch64-openwrt-linux-musl-objdump`（`/usr/bin/objdump` 不支持 aarch64）。
> 反汇编留存：CT210 `/tmp/pmd.dis`、`/tmp/laser_dev.dis`。两份 `.ko` 均为 ELF64 LE AArch64，**ET_REL**：`st_value`/反汇编地址即**段内偏移**，非运行时虚址。
> 标记约定：**[实证]** = 有明确反汇编指令/字符串支撑；**[推测]** = 依据 Broadcom/SFF 惯例推断，未在样本内找到直接代码。

---

## 0. 结论速览（给 Phase 1.5）

| 项 | 结论 |
|---|---|
| 光模块类型 | **板载 Broadcom PMD（BCM68900/68910 类）**，走 `/etc/pmd_fw_img.bin` 固件加载 + I2C mailbox 消息机；**不是**独立可插拔 SFF-8472 模块。[实证] |
| 兼容层 | `laser_dev.ko` 注册字符设备 `laser_dev`，用 `bcmsfp_read_word()` 读 **A2h DOM 字**（Temp 0x60 / V 0x62 / Bias 0x64 / TxPwr 0x66 / RxPwr 0x68）；这是 Broadcom bcmsfp 层对 PMD 的 EEPROM 仿真视图。[实证 offsets / 推测“仿真视图”语义] |
| I2C 总线号 | **运行时从 `opticaldet_get_xpon_i2c_bus_num(&i2c_bus)` 取得**，模块无硬编码总线号；失败写 `i2c_bus = -1`。[实证] |
| 从机地址 | 两份 `.ko` 均**不硬编码** SFP 从机地址；`bcmsfp_read*`/`pmd_op_i2c()` 的从机地址在外部 `bcm_pondrv`/bcmsfp 模块内。[实证] 按 SFF-8472，A0h=0x50、A2h=0x51。[推测] |
| PMD 寄存器访问 | `pmd_op_i2c()`：**reg 4 字节对齐**，经 `bcmsfp_read/write` 发事务；mailbox 出口 **0x298**（读）、入口 **0x29c**（写）。[实证] |
| 只读监控最小集 | 优先用 `laser_dev` ioctl 读 A2 五个 raw word；换算见 §3。PMD 侧 msg `0x11`（温度）、`0x7`（周期温度）、msg `0x4`（数据采集表）见 §4。[实证 msg id / 推测字段语义] |
| 固件镜像 | 50968 B，全 256 字节值均匀出现（高熵），无 BCM/PMD/CRC/TEMP 明文头 → **加密/压缩固件**，静态不可提取寄存器表。[实证] |

---

## 1. 光模块类型判定

### 1.1 `pmd.ko` —— Broadcom PMD 固件加载 + mailbox

- `.modinfo`：`depends=bcm_pondrv`、`vermagic=4.1.51 SMP preempt mod_unload aarch64`、字符串 `description=Pmd Device driver`。[实证，strings]
- 固件路径字符串 `/etc/pmd_fw_img.bin`（`.rodata.str1.8` 文件偏移 0x7b08），以及 `/data/pmd_reg`、`/data/pmd_calibration`、`/data/pmd_temp2apd`、`/data/pmd_dump_data`。[实证]
- 初始化日志 `PMD F/W DOWNLOAD DONE`、`SW DOWNLOAD DONE`、`temperature convert table DOWNLOAD DONE`、`temp to APD table DOWNLOAD DONE`、`PMD is in pre calibration mode`、`PMD is calibrated`。[实证]
- 板型/业务字符串：`pmd_gpon_2_1_board`、`pmd_epon_1_1_board`、`pmd_xgpon1_10_2_board`、`pmd_auto_detect`、`GPON`/`XGPON1`/`EPON`/`AUTO`、`WanRate`、`RdpaWanType`。说明这是 **GPON PMD 专用驱动**，不是通用 SFP 驱动。[实证]
- 关键导入符号：`bcmsfp_read`、`bcmsfp_write`、`bcm_i2c_pon_optics_type_get`、`opticaldet_get_xpon_i2c_bus_num`、`BpGetPmdFunc`、`BpGetPmdAlarmExtIntr`、`BpGetGpioPmdReset`。[实证，nm -u]
- mailbox 消息机符号：`hm_mailbox_to_message`(0x5970)、`hm_message_to_mailbox`(0x5998)、`get_msg_type`(0x3690)、`get_msg_seq_num`(0x36a0)、`read_msg`(0x3070)、`set_ingress_mailbox`(0x2fa8)、`initiate_msg`(0x3420)、`send_msg`(0x3498)、`pmd_msg_handler`(0x36b8)、全局 `alarm_msg`(0x20)、`msg_seq_num`(0x130)。[实证，nm -an]

### 1.2 `laser_dev.ko` —— SFF-8472 风格 DOM 读数兼容层

- `.modinfo`：`description=Generic Laser Device driver`、`author=Tim Sharp tsharp@broadcom.com`（Broadcom 内部作者）、`depends=`（空）。[实证]
- `init_module`(0x6b0) 调用 `opticaldet_get_xpon_i2c_bus_num(i2c_bus)`、`bcm_i2c_pon_optics_type_get(&type)`；`type == 1` 时打印 `PMD exist on board ` 并 `__register_chrdev(0,0,0x100,"laser_dev",&laser_file_ops)`（major=0 即动态分配）。[实证；type==1 的语义推定见下]
- `i2c_sfp_cb`(0x8) 通过 `bcm_i2c_sfp_register_notifier` 注册；回调里重新取 I2C 总线，失败写 `i2c_bus = -1`，并返回 1。[实证]
- 五个 `Laser_Dev_Ioctl_Get_Nphtncs_*` 函数直接用 `bcmsfp_read_word()` 读 A2 页 DOM 字。**[实证 offsets]** 这表明“Nphtncs（非 PON PHY 的通用光模块）”路径把 PMD 当作带 SFF-8472 EEPROM 的器件访问。[推测语义]

**判定**：TEWA-1000G 板载光端机是 Broadcom PMD 芯片 + 固件方案；系统里同时存在两条只读监控路径：
1. `pmd.ko` 的 mailbox/msg 路径（PMD 原生）；
2. `laser_dev.ko` 的 A2 DOM 字读取路径（Broadcom bcmsfp 对上层暴露的 SFF-8472 兼容视图）。
二者共用 bcmsfp/I2C 底座；**不存在标准可插拔 SFP 的独立 0x50/0x51 裸 I2C 路径证据**。[实证+推测]

---

## 2. I2C / 寄存器访问底座（`pmd.ko`）

### 2.1 `pmd_op_i2c()` @ 0x3900 —— 所有 PMD I2C 事务入口

原型（由寄存器用法还原）：

```c
int pmd_op_i2c(u32 op,          // w0: 0=普通 reg/mailbox；1/2=其他页模式
               u16 reg,         // w1: PMD 寄存器偏移，必须 4 字节对齐
               void *buf,       // x2: 数据缓冲
               u16 len,         // w3: 字节数，<=24 用 kmalloc(0x80d0)，>24 走 kmem_cache
               u32 read_flag);  // w4: 0=写(bcmsfp_write)；非0=读(bcmsfp_read)
```

实证指令：

```
3900: str  wzr,[x5,#-4]!                ; 清零栈
3924: mov  w25,w0        (op)
3928: ubfm w20,w1,#0,#15 (reg)
392c: ubfm w19,w3,#0,#15 (len)
3934: mov  w21,w4        (read_flag)
393c: bl   opticaldet_get_xpon_i2c_bus_num   ; 总线号来自平台函数
3940: str  w0,[x29,#112]              ; i2c_bus 存入栈
3948: cbnz w21,3b54                   ; read_flag!=0 走页对齐分支
394c: and  w0,w20,#3
3950: cbnz w0,3b98                    ; reg 非 4 对齐 → 报错 "Invalid offset. Should be 4 byte aligned"
3954: subs wzr,w19,#0x18
3958: b.hi 3c48                       ; len>24 用 kmem_cache_alloc
3978: mov  w1,#7
3980: strb w1,[x26]                   ; bcmsfp buf[0] = 0x07 (事务类型)
3984: subs wzr,w25,#1
3988: strb w0,[x26,#4]                ; buf[4] = reg >> 8
398c: strb w20,[x26,#5]               ; buf[5] = reg & 0xff
3990: b.eq 3c60                       ; op==1 → buf[3]=2
3994: subs wzr,w25,#2
3998: b.eq 3cb0                       ; op==2 → buf[3]=3
399c: strb wzr,[x26,#3]               ; else buf[3]=0
39a0: cbz  w21,3be4                   ; read_flag==0 → 写路径
3a1c: ldrb w0,[x29,#140]              ; i2c_bus
3a20: mov  x3,#0x20
3a34: bl   bcmsfp_read                ; (x0=i2c_bus, w1=op, x2=buf, w3=0x20)
3a38: subs wzr,w28,w0                 ; 要求返回 == 0x20
3a44: ...                             ; 每 5 字节跳 1 字节拷贝（sdiv #5 逻辑）
3be4: strb wzr,[x26,#1]               ; 写路径 buf[1]=0
3bfc: bl   memcpy                     ; buf[6..] = 用户数据
3c10: bl   bcmsfp_write               ; (i2c_bus, op, buf, len+6)
```

要点：
- **bcmsfp 事务帧格式** `[0]=0x07, [1]=页/读标志, [3]=op, [4]=reg_hi, [5]=reg_lo, [6..]=payload`；读固定请求长度 `0x20` 字节。[实证]
- `read_flag=0` 时 `buf[1]=0` 并 `bcmsfp_write`；`read_flag!=0` 时 `buf[1]=1` 并 `bcmsfp_read`。[实证]
- 寄存器偏移 4 字节对齐要求直接对应字符串 `Invalid offset. Should be 4 byte aligned`（`.rodata.str1.8+0x70`）。[实证]

### 2.2 原语封装

| 函数 | 地址 | 实现 | 实证 |
|---|---|---|---|
| `ru_reg_read(u16 reg, u32 *out)` | 0x3d28 | `pmd_op_i2c(0, reg, out, 4, 1)`，随后 `rev w1` 做 BE→LE 转换 | `3d2c mov w4,#1; 3d30 mov w3,#4; 3d4c bl pmd_op_i2c; 3d54 rev w1,[x19]` |
| `ru_reg_write(u16 reg, u32 val)` | 0x3cf8 | `rev w5` 后 `pmd_op_i2c(0, reg, &val, 4, 0)` | `3cfc rev w5,w1; 3d04 mov w4,#0; 3d18 str w5,[x2,#-4]!` |
| `fld_read(reg, mask, shift)` | 0x2f08 | `ru_reg_read` 后 `(word & mask) >> shift` | `2f28 and w0,w20,w0; 2f2c lsrv w0,w0,w19` |
| `fld_set/get/write` | 0x2e88/0x2ea0/0x2eb0 | 标准位域 helper | `fld_write` 调 `ru_reg_read`→`bic/orr`→`ru_reg_write` |

### 2.3 Mailbox 读写

- **出口邮箱读**：`read_msg` @ 0x3070：
  ```
  3074: mov w4,#1        ; read_flag=1 → 读
  3078: mov w3,#4        ; len=4
  3084: add x2,x29,#0x2c ; 4B 缓冲
  308c: mov w1,#0x298    ; reg = 0x298  ← Egress mailbox
  3090: mov w0,#0
  3094: bl pmd_op_i2c
  309c: ldr w0,[x29,#44]
  30a4: rev w0,w0        ; BE→LE
  30ac: bl hm_mailbox_to_message
  ```
- **入口邮箱写**：`set_ingress_mailbox` @ 0x2fa8：
  ```
  2fbc: bl hm_message_to_mailbox(msg, &word)
  2fd4: rev w5,w5
  2fd8: mov w1,#0x29c    ; reg = 0x29c  ← Ingress mailbox
  2fe0: bl pmd_op_i2c(0,0x29c,&word,4,0)   ; read_flag=0 → 写
  ```
- **`hm_mailbox_to_message` @ 0x5970**（u32 mailbox word → 结构）：
  ```
  w5 = bit31        → strb [msg+0]     ; error/valid flag
  x4 = bit30        → str  [msg+4]     ; 32-bit word
  x3 = bits29..24   → strb [msg+8]     ; seq num (6 bit)
  x2 = bits23..16   → str  [msg+12]    ; payload len (16 bit)
  halfword w0       → strh [msg+16]    ; data[0]
  ```
- **`hm_message_to_mailbox` @ 0x5998** 为逆操作：分别 `and #0x7fffffff/#0xbfffffff/#0xc0ffffff/#0xff00ffff/#0xffff0000` 清位后 `orr` 拼回 u32（bit31←msg[0]、bit30←msg[4]&1、bits29..24←msg[8]、bits23..16←msg[12]、低16←msg[16] halfword）。[实证]
- `get_msg_type(w0)` @ 0x3690：`subs wzr,w0,#0x7f; csinc w0,wzr,wzr,ls` → **msg id ≤ 0x7f 返回 0（get 类），> 0x7f 返回 1（set/download 类）**。[实证]
- `get_msg_seq_num(w0)` @ 0x36a0：`ldr x1,[global]; add x1,#0x10; ldrb w0,[x1,w0,uxtw]` → 从 `msg_seq_num` 表按 client idx 取序号。[实证]
- `pmd_msg_handler(msg_id, data, data_len_words)` @ 0x36b8：`subs wzr,w22,#0xec` 校验 msg_id ≤ 0xec；`ldrb w5,[x0(w22),uxtw]` 从 dev+0x10 的每消息长度表取 len，要求 `w21 == 2*len`（data_len 以 16-bit 字计）；状态机最多 3 步（init→send→finish 或 read）。[实证]

---

## 3. 只读监控量：`laser_dev.ko` 的 A2 DOM 字

### 3.1 偏移实证（全部 `bcmsfp_read_word(i2c_bus, 1, offset, &u16)`）

函数签名由调用约定还原：`bcmsfp_read_word(w0=i2c_bus_byte, w1=1, w2=offset, x3=&ret_u16)`；返回 `ldrh w0,[x29,#30]` 即 raw 16-bit 值。每个函数先把 `0xffff`（`movn w4,#0`）存到返回位（`strh w4,[x3,#-2]!`）作为失败初值。

| 量 | 符号（段内偏移） | A2 偏移 | 汇编证据 |
|---|---|---|---|
| 温度 | `Laser_Dev_Ioctl_Get_Nphtncs_Laser_Temp` (0xc8) | **0x60 (96)** | `0xd0: movz w2,#0x60; 0xec: bl bcmsfp_read_word` |
| 电压 | `Laser_Dev_Ioctl_Get_Nphtncs_Laser_Votage` (0x88) | **0x62 (98)** | `0x90: movz w2,#0x62; 0xac: bl bcmsfp_read_word` |
| TX 偏置电流 | `Laser_Dev_Ioctl_Get_Nphtncs_Laser_Bias_Current` (0x48) | **0x64 (100)** | `0x50: movz w2,#0x64; 0x6c: bl bcmsfp_read_word` |
| TX 光功率 | `Laser_Dev_Ioctl_Get_Nphtncs_Tx_Optical_Pwr` (0x148) | **0x66 (102)** | `0x150: movz w2,#0x66; 0x16c: bl bcmsfp_read_word` |
| RX 光功率 | `Laser_Dev_Ioctl_Get_Nphtncs_Rx_Optical_Pwr` (0x108) | **0x68 (104)** | `0x110: movz w2,#0x68; 0x12c: bl bcmsfp_read_word` |

这些偏移**恰好是 SFF-8472 A2h DOM 标准字节地址**（Temp 96/97、V 98/99、Bias 100/101、TxPwr 102/103、RxPwr 104/105）。[实证偏移 + 推测“SFF-8472 语义”]

`init_module` 把五个函数填入状态结构（0x720-0x744）：
```
738: stp x3,x2,[x19,#56]   ; +0x38=Temp(0xc8), +0x30=Tx(0x148)
73c: str x1,[x19,#72]     ; +0x48=Bias(0x48)
740: stp x4,x5,[x19,#40]  ; +0x28=Rx(0x108), +0x40=Votage(0x88)
```
`.rela.text` 明确给出：0x7f8→`.text+0x148`、0x800→`.text+0x108`、0x808→`.text+0xc8`、0x810→`.text+0x88`、0x818→`.text+0x48`。[实证]

### 3.2 ioctl 常量（从 `Laser_Dev_File_Ioctl` 0x188 的 movz/movk 立即数还原）

| 常量 | 分支 | 作用 |
|---|---|---|
| `0x80024f05` | 0x4b8 | 回调 `[state+0x40]`（Voltage getter）→ 读电压 raw |
| `0x80024f08` | 0x588 | 回调 `[state+0x56]`（Temp getter）→ 读温度 raw |
| `0x80024f0a` | 0x310 | 回调 `[state+0x72]`（Bias getter）→ 读偏置 raw |
| `0x81084f0c/0x0e/0x10/0x12` | — | `xpon_phy_generic_read/write`（BYTE/WORD/PAGE 原始访问） |
| `0x80104f0b/0x0d/0x0f` | — | 带 0x108 字节结构体的批量 read/write（含 page 参数） |

注意：`0x80024f0?` 系列即 `LASER_IOCTL_READ_*` 的 magic=_IO(0x02,...)。**具体宏名未在样本字符串中出现**，按分支语义命名；使用前应在原厂头文件核对。[实证常量/推测命名]

### 3.3 换算公式 **[推测 —— SFF-8472 标准，样本内无换算代码]**

`laser_dev.ko` **只返回 raw u16**，不做任何 dBm/°C/V/mA 换算（反汇编中五个 getter 函数体仅 0x38~0x40 字节，无乘法/浮点/log 调用）。换算应在上层库完成。按 SFF-8472 标准：

```c
/* raw 为 bcmsfp_read_word() 返回的 16-bit 值 */
float temp_c   = (float)(int16_t)raw / 256.0f;      /* A2 96..97, 有符号, 1/256 °C */
float volt_v   = (float)raw * 100e-6f;              /* A2 98..99, 100 µV/LSB */
float bias_ma  = (float)raw * 0.002f;               /* A2 100..101, 2 µA/LSB */
float tx_uw    = (float)raw * 0.1f;                 /* A2 102..103, 0.1 µW/LSB */
float rx_uw    = (float)raw * 0.1f;                 /* A2 104..105, 0.1 µW/LSB */
float tx_dbm   = 10.0f * log10f(tx_uw / 1000.0f);   /* = 10*log10(raw) - 40 */
float rx_dbm   = 10.0f * log10f(rx_uw / 1000.0f);   /* = 10*log10(raw) - 40 */
```

### 3.4 RX-only 时 TX 偏置电流 = 0 mA 的读法

- **若 PMD 固件在上游无激光器时把 A2[100..101] 报 0**，则 `bias_ma = 0 * 0.002 = 0.0 mA`，直接按 §3.3 公式即可拿 0。[实证读法 / 推测固件行为]
- `pmd.ko` 里 TX 光功率/Bias 的读取失败各有独立错误串：`Error reading PMD TX optical power`（`.rodata.str1.8+0x108`）、`Error reading PMD current bias`（`+0x180`）。**读取失败（ioctl/msg 返回非零）与“读到 0”是两件事**：失败时 `laser_dev` 的 raw word 保持初值 `0xffff`，换算会得到非 0 的虚假值。实现必须检查返回值，`0xffff` 且失败 → 记为“无 TX / RX-only”，**不要**当成 65535 换算。[实证初值 + 实证错误串]
- 建议 Phase 1.5 判定：TX bias raw==0 且 TX power raw==0 且无错误 → 显示 `TX bias = 0 mA (RX-only)`；任一读取返回错误 → 显示 `N/A`。

---

## 4. `pmd.ko` 侧监控消息 / 报警（补充路径）

### 4.1 监控相关 msg id（实证立即数）

| msg id | 出现位置 | 语义（部分为推测） |
|---|---|---|
| `0x7` | `pmd_dev_periodic_thread` @ 0x1fe4: `mov w0,#7; bl pmd_msg_handler(7,x29+0x46,2)` | 周期性读温度；随后 `ldrh w0,[x29,#70]; add w0,w0,#0x27; subs w0,w0,#0x94; b.hi 20b0` → 温度过高（>0x6d=109，加 0x27 后 >0x94=148）触发 `set_rstn(1)` 打印 “Reset normal”。[实证 id/阈值；温度偏移 0x27 换算待固件表] |
| `0x11` | `pmd_dev_file_ioctl` @ 0x904；`pmd_dev_first_burst_temp_dep` @ 0x1d40；`pmd_dev_alarm` @ 0x1ab8；`pmd_dev_periodic_thread` @ 0x20f0 | 通用状态/温度查询：first_burst 中 `ldrsh w0,[x29,#78]` 与 `dev+0x9b8 (2488)` 的 last temp 比较，差值 abs>2 走 msg 0x82/0x83 补偿。[实证] |
| `0x4` | `pmd_data_collect` @ 0x5c1c: `mov w0,#4; w2,#0x14; bl pmd_msg_handler` | 采集 0x14=20 words=40 bytes 数据表，表头：`time bias_min bias_max mod_min mod_max bias_avg mod_avg offset0 offset1 ext_temp die_temp`。[实证] |
| `0x2` | `pmd_dev_isr_callback` @ 0x23e8 | 中断时读 PMD 状态。[实证] |
| `0x12` | `pmd_dev_alarm` @ 0x1920 | 读 cal error。[实证] |
| `0x16` | `pmd_dev_alarm` @ 0x1928 | 读 task stuck。[实证] |
| `0x1b` | `pmd_dev_alarm` @ 0x18c8 | 读 ESC alarm。[实证] |
| `0x88` | `pmd_dev_update_pmd_fw_tracking` @ 0xd98 | FW tracking 更新（dev+0xda，2 words）。[实证] |
| `0xbb` | `pmd_dev_update_pmd_fw_force` @ 0xe78 | FW force 更新。[实证] |
| `0x13/0x19/0x18/0x14/0x11/0x84/0x82/0x83/0x95/0xbc` | file_ioctl / init / first_burst | 固件下载、temp2apd、校准/首发相关。[实证 id] |

### 4.2 报警位映射（实证字符串 + 分支）

`pmd_dev_alarm(w0 mask, w1 ptr)` @ 0x1808 按 `w19 = w0 & 0xffff` 逐位：
- bit0 → `ru_reg_read(0x6ec, &val)`，与 dev+228 比较；相等则打印 `PMD: Signal loss`（+0x1a78 分支），不等打印 `PMD: OTP failure`。[实证]
- bit1 → msg `0x2` 重读状态；打印 `ESC: burst enable alarm`。[实证]
- bit2 → `ESC: rogue alarm`；bit3 → `ESC: modulation over current alarm`；bit4 → `ESC: bias over current alarm`；bit5 → `ESC: eye safety alarm`。[实证]
- bit7 → 打印 `ESC: mpd fault alarm` 并发 msg `0x11` 到 `dev+0x9b8`。[实证]
- bit12 → `ESC: esc_alarm_int = %x`；bit13 → msg `0x16`，`ldrh w0,[x29,#58]` 按 bit0..3 分别打印 `PMD: Idle task stuck` / `PMD: laser task stuck` / `PMD: rssi task stuck` / `PMD: timer task stuck`。[实证]
- bit14 → msg `0x1b`，结果字 bit0..3 → `burst enable` / `rogue` / `modulation over current` / `bias over current` alarm；并用 `(idx*0x66 + 0x2a)` 索引字符串表。[实证]
- bit3 (w19) → msg `0x12`（cal error），`PMD: Calibration failure [%d]: %s`（表 0x18 项，每项 0x66 字节）。[实证]

`pmd_dev_file_ioctl` 的四个监控错误分支（reloc 实证）：
- `.rodata.str1.8+0xc8` → `Error reading PMD RX optical power`（`ldr x0,d10` @ 0xaa4）
- `+0x108` → `Error reading PMD TX optical power`（`ldr x0,d18` @ 0xad4）
- `+0x148` → `Error reading PMD temperature`（`ldr x0,d20` @ 0xb04）
- `+0x180` → `Error reading PMD current bias`（`ldr x0,d28` @ 0xa18）
这些错误串挂在 `get_msg_type(...) != 1` 或 `pmd_msg_handler(...) != 0` 的失败路径上。[实证]

**注意**：`pmd_dev_get_esc_alarm` / `pmd_dev_get_task_stuck_alarm` / `pmd_dev_get_cal_error_alarm` 三个名字**只出现在 `.rodata` 符号名表**（0x5e08/0x5e20/0x5e40），symtab 与反汇编中**没有对应函数定义**——它们可能是被静态内联进 `pmd_dev_alarm`，或是导出给 pondrv 的符号名残留。不要按独立符号去 hook。[实证]

---

## 5. `pmd_fw_img.bin` 分析

- 大小 **50968 B**；`/etc/pmd_fw_img.bin` 是驱动加载路径。[实证]
- 首 64 字节：`d0 ff 77 91 ef a3 79 21 5c f1 5a 9b 8c fc 71 6d b2 2a ef 74 ...`（高熵，无 ELF/MZ/常见固件魔数）。[实证]
- 字节值分布：256 种值全部出现，最高频 235 次、最低也接近均匀（0x16=235、0xf6=234、0xf3=234、0xdc=232…），符合加密/压缩数据。[实证]
- `strings -a -n 4` 无 `BCM`、`PMD`、`CRC`、`TEMP`、`IRAM`、`DRAM`、`TEMP2APD` ASCII；仅偶然 4 字节 "FW" at 0x26b9/0x51e4（非结构标记）。[实证]
- 结论：**固件本体静态不可解析**；`pmd.ko` 中 `pmd_op_sw_download`(0x4440 附近)、`pmd_op_temp_conv_table_download`(0x4228)、`pmd_op_get_file_len`(0x40f8) 负责把它送进 PMD。温度换算表在固件内，驱动只校验 checksum（`Temperature table checksum error. fwcksum=%x, cksum=%x`）。[实证字符串]
- 由 `pmd.ko` 行为可判定是 Broadcom PMD 固件，但**具体芯片型号（BCM68900 vs 68910）无法从镜像静态确证**——镜像无型号明文。[实证缺证据]

---

## 6. Phase 1.5 只读监控最小 read 序列（可照抄）

### 6.1 方案 A（推荐，改动最小）：`laser_dev` 字符设备 A2 DOM 字

```c
/* 1. open("/dev/laser_dev", O_RDONLY) —— 设备名来自 __register_chrdev(...,"laser_dev",...)
   ioctl 常量（_IO(0x02,nr)），从 Laser_Dev_File_Ioctl movz/movk 还原：*/
#define LASER_IOCTL_READ_TEMP    0x80024f08
#define LASER_IOCTL_READ_VOLT    0x80024f05
#define LASER_IOCTL_READ_BIAS    0x80024f0a

uint16_t raw;
if (ioctl(fd, LASER_IOCTL_READ_TEMP, &raw) < 0) { /* N/A */ }
else temp_c = (float)(int16_t)raw / 256.0f;

/* 电压/偏置同理；RX/TX 光功率走 0x80104f0b/0x0d 批量结构或 Nphtncs getter */
```

或**绕过 ioctl 魔数不确定性**，直接复用 `bcmsfp_read_word()`（若 OpenWrt 侧能链接到 bcm_pondrv）：
```c
extern int bcmsfp_read_word(u8 bus, u8 flag, u8 a2_off, u16 *out);
u16 t,v,b,tx,rx;
bcmsfp_read_word(bus, 1, 0x60, &t);   /* Temp */
bcmsfp_read_word(bus, 1, 0x62, &v);   /* V */
bcmsfp_read_word(bus, 1, 0x64, &b);   /* TX bias */
bcmsfp_read_word(bus, 1, 0x66, &tx);  /* TX power */
bcmsfp_read_word(bus, 1, 0x68, &rx);  /* RX power */
```
`bus = opticaldet_get_xpon_i2c_bus_num(&bus)` 运行时取得；**不要硬编码总线号或 slave 地址**。[实证]

**失败判定**：任一 raw == 0xffff（函数失败初值）或调用返回非 0 → 该项标 `N/A`。RX-only：bias raw==0 → `0.000 mA`。

### 6.2 方案 B（PMD 原生，需 pondrv 导出）：mailbox msg

```
读温度（周期路径）:
  pmd_msg_handler(0x7, data, 2);        // data[0] = 16-bit raw temp
  raw = data[0];
  换算：temp_c = ??? —— 注意 msg 0x7 的 raw 与 A2 0x60 的 1/256°C 未必同标定；
        pmd_dev_periodic_thread 用 raw+0x27 与 0x94 比较作为过温门限，
        说明是 PMD 内部 ADC code，需固件 temp2apd 表换算。[实证门限 / 推测换算]

读完整统计表:
  pmd_msg_handler(0x4, buf, 0x14);      // 20 words: time,bias_min/max,
                                       // mod_min/max,bias_avg,mod_avg,
                                       // offset0,offset1,ext_temp,die_temp
```
注意 mailbox 是**全局 spinlock 状态机**（dev+0x100 `_raw_spin_lock_bh`），读序列必须串行、不可并发重入。[实证]

### 6.3 底层寄存器直读（调试/校验用）

```c
u32 word;
ru_reg_read(0x6ec, &word);   /* PMD 状态寄存器，pmd_dev_alarm 用；4 字节对齐 */
```
经 `pmd_op_i2c(0, 0x6ec, &word, 4, 1)` → `bcmsfp_read(bus,0,{0x07,1,0,0,0x06,0xec},0x20)`。[实证]

---

## 7. 未确证项（明确标注，避免编造）

1. **PMD 具体型号**（BCM68900/68910/其他）：镜像无明文，`.ko` 无型号字符串。仅有 `depends=bcm_pondrv` + PMD 固件加载事实。[推测为 Broadcom PMD 类，型号不可定]
2. **SFP slave 地址 0x50/0x51**：两份 `.ko` 未硬编码；`bcmsfp_*` 在外部模块。按 SFF-8472 惯例推断。[推测]
3. **I2C 总线号**：运行时由 `opticaldet_get_xpon_i2c_bus_num()` 返回，静态不可定。[实证来源]
4. **换算公式**：样本内只有 raw word 读取，无换算代码；§3.3 是 SFF-8472 标准公式。[推测]
5. **msg 0x7/0x11 raw 的标定**：PMD 内部 ADC code，需固件 temp 表，静态不可得。[推测]
6. **ioctl 宏名**：§3.2 的宏名按分支语义命名，原厂头文件未随样本提供。[推测]

---

## 8. 证据索引（便于复核）

| 主题 | 命令 / 位置 |
|---|---|
| 全部字符串 | `strings -a -n 4 -t x {laser_dev,pmd}.ko` |
| 全部符号 | `nm -an {laser_dev,pmd}.ko` |
| 反汇编 | CT210 `OBJ -d -M no-aliases {laser_dev,pmd}.ko > /tmp/{laser_dev,pmd}.dis` |
| 重定位（确认 str/函数指针） | `readelf -r laser_dev.ko` / `readelf -r pmd.ko` |
| 字段描述符解析 | `/root/pon_p2/parse_fields.py <ko>`（Broadcom FIELD 0x30 / REG 0x48 布局，主 agent 已破解） |
| 固件熵/魔数 | `xxd -g1 -l 0x200 pmd_fw_img.bin` + python Counter |
