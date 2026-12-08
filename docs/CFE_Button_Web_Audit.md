# TEWA-1000G 原厂 CFE 按键 / Web 救砖 离线取证报告

- 报告日期：2026-12-08
- 分析对象：`D:\UserData\666\_patch\cfe_re\cferam.bin`（1,470,060 B，md5 `287cde7f5fb67e6896a45339c96001c6`）
- 剥离 8 字节头后：`cferam_code.bin`（1,470,052 B = 0x166e64，md5 `b868c0c60b1ff6f044a5c86991285c77`）
- 反汇编：`cferam.dis`（13,674,625 B / 329,232 行，`aarch64-linux-gnu-objdump -D -b binary -m aarch64`，基址 `0x01000000`）
- 分析方式：**100% 离线静态分析**。全程未接触 COM3 / 光猫 / Flash / Windows 网卡 / `wincu`，未做任何设备写入。
- 反汇编可信度校验：随机抽样 2008 条指令与镜像逐字节比对，`file_off = VA - 0x01000000` 命中 **2008/2008 = 100.00%**。

> **地址换算约定（全文统一）**
> `文件偏移 = VA - 0x01000000`。
> objdump 输出的 `adrp`/`add` 立即数合成出的地址比真实装载地址**低 4 字节**（`adrp+add` 链的 PC 基差异），
> 因此文中所有"字符串 VA"均已 **+4 校正**，并标注原始指令地址，便于复核。

---

## 0. 一句话结论

| 问题 | 结论 |
|---|---|
| **A. 按住机身 Reset/WPS 按键通电，能否免串口进 CFE Web 救砖页？** | **NO。物理上不可能。** 原厂 CFE-RAM 里**根本不存在任何 GPIO 按键采样代码**，`PB_BUTTON`/`BpGetPhyResetGpio`/`pinmux` 库虽被编译进来，但**零调用、零引用**。CFE 的"打断自动启动"只认**串口字符** `'ty'` 或 `'p'`。 |
| **B. `web info: Waiting for connection on socket 0` 何时启动？** | **只在落进交互式 `CFE>` shell 之后**才启动。它由 `CFE>` shell 主循环把 `0x103046c`（web 主循环）注册为回调后才被调度打印。上电自动启动阶段（autoboot）**没有 web 服务**。 |
| **C. CFE Web 上传校验什么？我们的 `cfe.ubi.bin` 能直传吗？** | 校验 **Board ID 字符串、Tag version（Chip Id）、Tag CRC、尾 CRC**。我们的镜像是 `UBI#` 容器（Board Id 字段解析为 0，常量期望 `7`），**Tag 校验必然失败**，随后尾 CRC 也不匹配（尾部全 `0xFF`），**会被判为 `invalid image format` 而拒绝**。 |

---

## 1. 问题 A：硬件按键触发 CFE Web —— 铁证级 NO

### 1.1 字符串层：按键相关字符串存在，但全部无引用

`cferam_code.bin` 中确实存在 `pb_*`（pinmux / button）库的字符串（说明该库被链接进来了）：

| 字符串 VA | 文件偏移 | 内容 |
|---|---|---|
| `0x01062718` | `0x62714` | `BpGetPhyResetGpio: port %d` |
| `0x0106273c` | `0x62738` | `ERROR:BpGrepPinmuxList called before pinmux table selected` |
| `0x01062778` | `0x62774` | `ERROR:BpGrepPinmuxListOnly called before pinmux table selected` |
| `0x010627c4` | `0x627c0` | `ERROR: exceeded max hooks for PB_BUTTON_%d (%d/%d)` |
| `0x010627f8` | `0x627f4` | `ERROR: parameter mismatch for PB_BUTTON_%d (%d)` |
| `0x0105e52c` | `0x5e528` | `Error no gpio number defined for external interrupt %d!` |

对全部 4292 条 `adrp+add` / `adrp+ldr` 引用（含 +4 校正）做交叉引用扫描，结果：

| 目标字符串 | 引用数 |
|---|---|
| `0x010627c4` `ERROR: exceeded max hooks for PB_BUTTON_%d` | **0** |
| `0x010627f8` `ERROR: parameter mismatch for PB_BUTTON_%d` | **0** |
| `0x01062718` `BpGetPhyResetGpio: port %d` | **0** |
| `0x0106273c` `ERROR:BpGrepPinmuxList ...` | **0** |
| `0x0105e52c` `Error no gpio number defined for external interrupt` | **0** |

⇒ **`pb_button` / `pb_pinmux` / `pb_gpio` 这一整套 API 在 CFE-RAM 中没有任何调用者。**
（唯一的 `BpGrepPinmuxListOnly` 那条字符串被 `0x01025140` 引用一次，但那是 pinmux 表自身初始化时的错误提示，与按键无关，且其所在函数 `0x1024xxx` 亦无启动路径调用。）

### 1.2 全字符串搜索：无任何 "Reset button" / "factory reset" 文案

对 `cferam_code.bin` 全文做 ASCII 搜索：

| 关键字 | 命中 |
|---|---|
| `button` | 3 处，**全部在 HTML 页面模板**（`0x165ffd` `button to locate the image file.<br>`、`0x16605a` `button once to upload the new image`、`0x166932` `button' onClick='btnBack()' value='Back'>`）——是网页按钮文案，不是硬件按键 |
| `Button` | **无** |
| `BUTTON` | 2 处，即上文 `PB_BUTTON_%d` 两条错误串 |
| `gpio` | 1 处，即 `Error no gpio number defined for external interrupt %d!`（无引用） |
| `GPIO` | **无** |
| `reset button` / `Reset button` | **无** |
| `factory` / `Factory` | **无** |

⇒ CFE 里连"按住按键恢复出厂"这种提示文案都不存在，说明厂商在天邑定制版里**直接裁剪掉了按键救砖功能**，而不只是没接线。

### 1.3 代码层：唯一"打断启动"的判据是串口字符，不是 GPIO 电平

#### `0x10218d4(int secs)` —— `*** Press 'ty' to stop auto run` 倒计时函数

```
0x10218f8  adrp x0,0x1062000 ; add x0,x0,#0x260  -> 0x01062264  "*** Press 'ty' to stop auto run (%d seconds) ***"
0x1021908  adrp x0,0x1062000 ; add x0,x0,#0x298  -> 0x0106229c  "Auto run second count down: %d"
0x1021918  bl 0x104cc04(1)                       ; 延时 1 秒
0x1021920  adrp x0,0x1062000 ; add x0,x0,#0x2b8  -> 0x010622bc  "%d"
0x1021930  bl 0x104cc04(10)                      ; 循环内延时 10 个时间片
0x1021938  bl 0x104c448                          ; <== 唯一"是否有输入"的检查：查串口 FIFO
0x1021940  b.eq 0x10219c4                        ; 无输入 -> secs-- 继续倒计时
0x1021944  add x0,x29,#0x28 ; mov x2,#4 ; mov w1,#0 ; bl 0x104aa40   ; memset(buf,0,4)
0x1021954  mov w0,#0x74 ; strb w0,[x29,#32]      ; buf[0] = 't' (0x74)
0x102195c  mov w0,#0x79 ; strb w0,[x29,#33]      ; buf[1] = 'y' (0x79)
0x1021964  strb wzr,[x29,#34] / strb wzr,[x29,#35]
0x102196c  bl 0x104c34c(&buf,2)                  ; 读 2 字节
0x1021978  bl 0x104a7a8(&tmp,&buf,4)             ; memcmp 输入 vs "ty"
0x1021988  b.ne 0x10219b4                        ; 不相等 -> 返回 1 但仍继续
0x1021990  adrp x0,0x1062000 ; add x0,x0,#0x2c0  -> 0x010622c4  提示串
0x102199c  bl 0x104c398(0x10622c4,1)  x2         ; 清屏/提示
0x10219b4  mov w0,#1 ; str w0,[x29,#44]          ; 返回 1 = 打断成功
```

**判据是 `0x104c448()`（串口输入轮询）+ `memcmp(buf,"ty",2)`。**
**全程没有一次 GPIO / chipstrap / pinmux 寄存器读取，也没有"按住 X 秒"的计时逻辑。**

#### `0x102fb1c` —— autoboot 结束后检查是否有键按下

```
0x102fb1c  bl 0x104c448                          ; 查串口输入
0x102fb2c  bl 0x104c34c(&c,1)                    ; 读 1 字节
0x102fb44  cmp w0,#0x70                          ; 字符 'p' ?
0x102fb4c  b.ne ...                              ; 不是则正常自动启动
0x102fb50..0x102fb6c  打印 0x1063d10 / 0x1063d48 两条提示
0x102fb70  bl 0x1017b8c
0x102fb74  bl 0x1021a08(1,1)
0x102fb78  bl 0x102fcb0                          ; <== 进入 CFE shell
```

**判断的是串口字符 `'p'`（0x70），不是任何 GPIO 电平。**

#### `0x1021abc` —— 上电阶段唯一读的"板型字节"，也不是按键

```
0x1021abc  adrp x0,0x116d000 ; add x0,x0,#0x5b0
0x1021ac4  ldrb w0,[x0,#72]                      ; board_type = NVRAM[0x116d5b0+72]
0x1021adc  cmp w0,#0x63                          ; 'c' ?
0x1021ae4  ...  取 0x116d5f9 / 0x116d65d / 0x116d68f 三个字符串指针
0x1021b20  cmp w0,#0x68                          ; 'h' ?
0x1021b2c  ...  取 0x116d5f9
0x1021b3c  bl 0x101ce40
```

这是按 **NVRAM 里的板型字符**（`'c'` / `'h'`）选择 bootline 模板，与物理按键无关。

### 1.4 结论 A

> **NO —— 免拆机、不焊串口，按住机身任何按键（Reset / WPS / Wi-Fi）都无法触发 CFE Web 救砖页。**
>
> 代码证据：
> 1. `PB_BUTTON` / `BpGetPhyResetGpio` / `BpGrepPinmuxList` 全部 5 条错误串交叉引用数 = **0**（`cferam_code.bin` 全量 4292 条引用扫描）。
> 2. 唯一"打断自动启动"的函数 `0x10218d4` 判据为串口 `memcmp(buf,"ty",2)`（`0x1021938` `0x104c448` + `0x1021978` `0x104a7a8`）；autoboot 结束检查为串口字符 `'p'`（`0x102fb44 cmp w0,#0x70`）。
> 3. 全文无 `Reset button` / `factory` / `GPIO` 文案，`button` 仅出现在 HTML 模板。
> 4. 启动阶段唯一读取的板级字节是 NVRAM 板型字符（`0x1021ac4 ldrb w0,[x0,#72]`，比较 `'c'`/`'h'`），不是按键电平。
>
> 因此**要进 CFE 就必须有串口**（或厂商隐藏的其它调试口）。天邑在这版 CFE 里把按键救砖整条链路裁掉了。

---

## 2. 问题 B：`web info: Waiting for connection on socket 0` 的启动时机

### 2.1 实测启动日志顺序（铁证）

来源：`D:\UserData\666\01_router-openwrt_光猫与路由器\logs-and-dumps_日志与中间数据\cfe_boot.log`
（原始含 NUL，`tr -d '\000'` 转文本后 451 行，第 431–452 行）

```
*** Press 'ty' to stop auto run (1 seconds) ***
Auto run second count down: 1
Toggle reset of XRDP core...
Toggle reset of XRDP core...
Parse board Params Start
XRDP INIT start
XRDP INIT FPM Address 000000001e000000
*** FIXME: RDP virtual memory workaround ***
data_path_init_basic: Restore HW configuration
access_log_restore: 10021 entries processed
data_path_init_basic: Restore HW configuration done. rc=0
XRDP INIT Done
MAC and PHY Init Start
internal_open: Done
Creating CPU ring for queue number 16 with 512 packets descriptor=0x000000000116c9b8, size_of_entry 8
Done initializing Ring 16 Base=0x0000002001175b80 num of entries= 512 RDD Base=1175b80
Creating CPU ring for queue number 0 with 1024 packets descriptor=0x000000000116c0b8, size_of_entry 16
Done initializing Ring 0 Base=0x000000200127e4c0 num of entries= 1024 RDD Base=127e4c0
CPU ring init Done
No active ports
CFE> web info: Waiting for connection on socket 0.
CFE> tytyty
```

**`web info: Waiting for connection on socket 0.` 出现在 `CFE>` 提示符之后。**
autoboot（`Press 'ty'` → XRDP INIT → MAC/PHY → CPU ring）全程**没有任何 web 输出**。

### 2.2 调用链代码证据

**`0x102fcb0` = CFE 交互 shell 主循环**（栈帧 336 字节）

```
0x102fcb8  adrp x0,0x1164000 ; add x0,x0,#0x888 ; ldr w0,[x0]   ; 读 0x1164888
0x102fccc  ...  ldr w0,[x0] ; cmp w0,#0 ; b.ne skip            ; 若 0x11690ab0 != 0 跳过注册
0x102fcdc  adrp x0,0x1030000 ; add x0,x0,#0x468                ; x0 = 0x1030468
0x102fce4  mov x1,#0
0x102fce8  bl 0x104cd0c                                        ; <== 把 web 主循环注册为回调
...
0x102fcf0  bl 0x104c84c(&buf, ..., 300)                        ; 带 300 超时读一行
0x102fd04  bl 0x1030250                                        ; 查 0x116aaf4 是否有待处理命令
0x102fd10  bl 0x103026c                                        ; <== 命令分发（内部会调 web 回调）
0x102fd18  bl 0x104f16c(&buf)
0x102fd28  cmn w0,#3 ; b.eq 0x102fcf0                          ; -3 = 超时，回读行
0x102fd34  ... 打印 0x1063da0 "*** command status = %d"
```

> 注：`add x0,x0,#0x468` 合成 `0x1030468`，因前述 **-4 字节**基址差，真实函数入口为 **`0x103046c`**（web 主循环），与下文一致。

**`0x104cd0c(void* fn, void* arg)` = 回调注册**

```
遍历 i = 0..0xf：找 0x116d408[i] == NULL 的空槽
  0x116d408[i] = fn
  0x116d488[i] = arg
```

**`0x103046c` = web 主循环（4 槽遍历）**

```
0x1030478  ldr w0,[0x116b140] ; cmp w0,#0 ; b.ne 退出        ; 忙标志防重入
0x103049c  ldr w0,[0x1164930] ; cmp w0,#1 ; b.ne 跳过初始化
0x10304d0  循环 i=0..3：slot->fd = -100, state = 1, +8 = 0, +0xc = 0
0x1030530  循环 i=0..3：
0x1030538    bl 0x1030600(&0x116aae4)                        ; 游标推进 / accept
0x1030544    ldr w0,[slot] ; cmp w0,#0 ; b.lt 下一个槽
0x1030560    bl 0x10540a8(fd, &st, 0, 0)                     ; poll
0x1030568    cmp w0,#2 ; b.ne 检查 st==0
0x1030574      bl 0x1030768(slot)                           ; <== HTTP 状态机
0x1030578      bl 0x104ce78
0x1030584    cmp st,#0 ; b.ne 下一个槽
0x1030594      bl 0x104c194(0x1063e3c)                      ; "web warning: Unexpected TCP disconnect."
0x10305a0      bl 0x1053c64(fd) ; slot->fd = -100 ; state = 1
```

**`0x1030600` = 单槽 accept，此处才打印那句提示**

```
0x1030618  slot = 0x116ab00 + idx*0x190
0x1030638  ldr w0,[slot] ; cmp w0,#0 ; b.lt 返回
0x1030658  bl 0x10540a8(fd,&st,0,0)                          ; poll
0x1030660  cmp st,#2 ; b.ne 返回                             ; 可读才继续
0x10306ac  cmn w0,#0x64                                      ; <== fd == -100 (0xffffff9c) ?
0x10306b0  b.ne 返回
0x10306b4  bl 0x104ce78
0x10306b8  bl 0x1053c24                                      ; 取新 socket
0x10306c4  str w1,[slot]                                     ; 写回 slot->fd
0x10306e4  bl 0x104c194(0x1063e64, fd)                       ; <== "web info: Waiting for connection on socket %d."
0x103070c  bl 0x1054058(fd, port)                            ; listen/bind
0x1030724  失败 -> bl 0x104c194(0x1063e94)                    ; "web error: listen error on %d."
0x103073c  fd<0 -> bl 0x104c194(0x1063eb4)                    ; "web error %d: Could not create TCP socket."
```

### 2.3 结论 B

> **`web info: Waiting for connection on socket 0` 只在 `CFE>` shell 已经跑起来之后才出现。**
>
> - 上电 → autoboot 倒计时 → XRDP/MAC/PHY/CPU-ring 初始化 → 落进 `CFE>`（`0x102fcb0`）→ **首次进入时** `0x102fce8 bl 0x104cd0c` 把 `0x103046c` 注册成回调 → 之后每次 shell 读行/命令分发时该回调被调度 → 才走到 `0x1030600` 打印这句。
> - **按键不能"直接启动 web"**：因为 `0x103046c` 的唯一注册点在 `0x102fcb0` 内，而 `0x102fcb0` 只有两条入口 —— `0x102fb78`（串口读到 `'p'`）与 autoboot 超时/失败后落入 shell。
> - 因此 `0x103046c` 也无任何 `bl` 直接调用者（全量 5742 条 bl 扫描为 0），进一步坐实它只经回调表间接执行。

---

## 3. 问题 C：CFE Web 上传校验了什么

### 3.1 上传路径总览

```
浏览器 POST /upload.cgi (multipart/form-data)
  └─ 0x1030768  HTTP 状态机（state 3，方法匹配 0x1030eec -> "post"）
       └─ 0x1030fd4(fd, body, len, &mode, &img, &size)      multipart 解析 + 校验
            ├─ 0x103152c  读 0x11690aae（raw 标志）== 1  -> mode=3  "Raw image format"（旁路）
            ├─ 0x1031570  bl 0x1027fd4(img, 0)              <== 主校验（verbose=0，静默）
            │    返回 0  -> 0x103161c  mode=1  "Broadcom image format"
            │    返回 -1 -> 0x103157c  尾 CRC 回退校验
            │                0x10315b0 0x104b0cc(img, size-0x14, -1)
            │                0x10315cc memcmp 与 *(u32*)(img+size-0x14)
            │                相等 -> mode=2  "flash image format"
            │                不等 -> "invalid image format"（拒绝）
            └─ 0x1031640  若镜像序号 <= 2 则 mode = idx+3
  └─ 上传完成后由 CFE 命令层按 mode 分派写入
```

### 3.2 `0x1027fd4(u8* hdr, int verbose)` —— 主校验，逐条拆解

```
0x1027fd4  stp x29,x30,[sp,#-128]!
0x1027fdc  str x0,[x29,#24]                       ; hdr
0x1027fe0  str w1,[x29,#20]                       ; verbose
0x1027fe4  bl 0x10165e0(&x29+0x20)                ; 拷 80 字节，源 0x1169a38（CFE 全局 board 参数块）
0x1027ff0  bl 0x104add8(hdr)                      ; ASCII->int：解析镜像头里的 Board Id 字符串
0x1027ff4  str w0,[x29,#124]                      ; img_board_id
0x1027ffc  bl 0x104add8(0x0106308c)               ; ASCII->int：常量字符串 "7"
0x1028004  str w0,[x29,#120]                      ; expect = 7
0x1028008  ldr w1,[x29,#124] ; ldr w0,[x29,#120]
0x1028010  cmp w1,w0 ; b.eq 0x1028040             ; <== 校验① Board ID 必须等于 7
0x1028018  ldr w0,[x29,#20] ; cmp w0,#0 ; b.eq 0x1028038   ; verbose==0 则不打印
0x1028028  bl 0x1049ec4(0x01063094, img_id, expect)        ; "Firmware tag version [%d] is not compatible with the current Tag version [%d]."
0x1028038  mov w0,#-1 ; b 0x10280cc               ; <== 返回 -1 拒绝
```

```
0x1028040  add x0,hdr,#0x26 ; bl 0x104afb0        ; 校验② 解析 hdr+0x26 处 hex 字符串 = size
0x1028060  bl 0x1027f00(size, hdr+0x18)           ; 校验③ Chip Id / Tag version
0x1028068  b.eq 0x1028074 ; mov w0,#-1 ; b 0x10280cc      ; 非 0 -> 返回 -1
```

```
0x1028074  mov w0,#-1 ; str w0,[x29,#116]         ; crc = 0xFFFFFFFF
0x102807c  ldr w2,[x29,#116] ; mov w1,#0xec ; ldr x0,[x29,#24]
0x1028088  bl 0x104b0cc(hdr, 0xec, 0xFFFFFFFF)    ; 校验④ 计算 hdr[0..0xec) 的 CRC
0x1028090  add x0,hdr,#0xec ; ldr w1,[x0]         ; 读 hdr+0xec 处存的 CRC
0x10280a0  cmp w1,w0 ; b.eq 0x10280c8             ; 相等 -> 通过
0x10280b8  bl 0x1049ec4(0x010630e4)               ; "Illegal image ! Tag crc failed."
0x10280c0  mov w0,#-1 ; b 0x10280cc               ; 返回 -1
0x10280c8  mov w0,#0                              ; <== 返回 0 通过
```

**`0x1027fd4` 校验四项（全部必须通过）：**

| # | 校验项 | 位置 | 失败信息 |
|---|---|---|---|
| ① | **Board ID 字符串**必须解析为 **`7`** | `hdr+0`（ASCII，`0x104add8` 解析）vs 常量 `0x0106308c` = `"7"` | `Firmware tag version [%d] is not compatible with the current Tag version [%d].` (`0x01063094`) |
| ② | **镜像 size** 字段（hex 字符串） | `hdr+0x26`（`0x104afb0` 解析） | 传给 ③ |
| ③ | **Tag version == Chip Id** 或 **== `0x6856`** | `0x1027f00(size, hdr+0x18)` | `Chip Id error.  Image Chip Id = %04x, Board Chip Id = %04x.` (`0x0106304c`) |
| ④ | **Tag CRC**：`crc32(hdr[0..0xec), init=0xFFFFFFFF) == *(u32*)(hdr+0xec)` | `0x104b0cc` | `Illegal image ! Tag crc failed.` (`0x010630e4`) |

### 3.3 `0x1027f00(int tag_version, void* hdr)` —— Chip Id 检查

```
0x1027f14  mov x0,#0xff800000 ; ldr w0,[x0]       ; 读 chipstrap 寄存器
0x1027f1c  lsr w0,w0,#12                          ; chip_id = chipstrap >> 12
0x1027f28  and w1,w0,#0xffffe
0x1027f2c  mov w0,#0x3168 ; movk w0,#0x6,lsl #16  ; w0 = 0x00063168
0x1027f34  cmp w1,w0 ; b.eq 0x1027f54
0x1027f40  and w1,w0,#0xffffe
0x1027f44  mov w0,#0x3268 ; movk w0,#0x6,lsl #16  ; w0 = 0x00063268
0x1027f4c  cmp w1,w0 ; b.ne 0x1027f60
0x1027f54  mov w0,#0x3268 ; movk w0,#0x6,lsl #16 ; str w0,[x29,#40]   ; 归一为 0x63268
0x1027f60  ldr w1,[x29,#28] ; ldr w0,[x29,#40]
0x1027f68  cmp w1,w0 ; b.ne 0x1027f78
0x1027f70  str wzr,[x29,#44] ; b 0x1027fc8        ; <== tag_version == chip_id -> 返回 0
0x1027f78  ldr w1,[x29,#28] ; mov w0,#0x6856
0x1027f80  cmp w1,w0 ; b.ne 0x1027f90
0x1027f88  str wzr,[x29,#44] ; b 0x1027fc8        ; <== tag_version == 0x6856 -> 返回 0
0x1027f94  bl 0x1049ec4(0x0106304c, tag_ver, chip_id)   ; 打印 Chip Id error
0x1027fa4  ldrh w0,[0x11690aac]                   ; force 标志（u16）
0x1027fb0  cmp w0,#0 ; b.eq 0x1027fc0
0x1027fb8  str wzr,[x29,#44] ; b 0x1027fc8        ; force!=0 -> 返回 0（强制放行）
0x1027fc0  mov w0,#-1 ; str w0,[x29,#44]          ; <== 否则返回 -1
```

**放行条件：`tag_version == chip_id` 或 `tag_version == 0x6856`；两者都不满足时，只有 NVRAM 里的 `force` 标志（`0x11690aae`/`0x11690aac`，u16）非 0 才能强过。**

### 3.4 我们的 `openwrt-bcm4908-generic-tianyi_tewa-1000g-cfe.ubi.bin` 实测

文件：`D:\UserData\666\tewa1000g-openwrt-port\releases\openwrt-25.12-tewa1000g\openwrt-bcm4908-generic-tianyi_tewa-1000g-cfe.ubi.bin`
大小：**13,107,200 B = 0xc80000**

| 检查 | 实测值 | CFE 期望 | 判定 |
|---|---|---|---|
| 头 4 字节 | `55 42 49 23` = **`UBI#`** | 无固定魔数要求，但 `hdr[0..]` 会被当 **ASCII Board Id 字符串**交给 `0x104add8` | `"UBI#"` 以 `'U'` 开头，非数字 → 解析得 **0** |
| ① Board ID | **0** | **7**（常量 `0x0106308c` = `"7"`） | **FAIL** → 立即 `返回 -1` |
| ② size @hdr+0x26 | — | — | 未到达（①已失败） |
| ③ Tag version | — | == chip_id 或 `0x6856` | 未到达 |
| ④ Tag CRC @hdr+0xec | — | `crc32(hdr[0..0xec))` | 未到达 |
| 尾 CRC 回退（`0x103157c` 路径） | `stored = 0xFFFFFFFF`（`0xc7ffec` 处）；`crc32(img[0..0xc7ffec))` raw = `0x7a5dd5c4`、final-xor = `0x85a22a3b` | 相等才判 `flash image format` | **FAIL** |
| 尾部字节 | `0xc7ffe0` 起全 `0xFF`（无 CRC 尾字段） | — | 与上一致 |

> 注：`0x104b0cc` 是标准 CRC-32（反射多项式 `0xEDB88320`，查表基址 `0x1166a28`，表首项 `0x00000000`、次项 `0x77073096`，与 IEEE 802.3 表完全一致），入参 `init = -1` 即 `0xFFFFFFFF`，函数内**不做最终异或**。上表已同时给出 raw 与 final-xor 两种结果，均不匹配。

### 3.5 结论 C

> **我们的 `cfe.ubi.bin` 不能直接通过 CFE Web 刷入。**
>
> 1. **Board ID 校验必然失败**：CFE 把镜像头当 ASCII 字符串解析，要求等于常量 `"7"`（`0x0106308c`，即整数 7）。我们的镜像头是 `UBI#`（UBI 容器标识），解析得 `0`，`0x1028008 cmp w1,w0` 立即不相等 → `0x1028038 返回 -1`。
> 2. **尾 CRC 回退也失败**：`0x103157c` 路径要求 `*(u32*)(img+size-0x14) == crc32(img[0..size-0x14))`。实测尾部 4 字节为 `0xFFFFFFFF`，与算出的 `0x7a5dd5c4` 不等 → 判 `invalid image format` 并置错误码 `0x33`。
> 3. 因此 web 上传只会打印 `web info: Upload %lu bytes, invalid image format.`（`0x01064188`），不会写 Flash。
>
> **能通过 web 刷的镜像格式**是 Broadcom CFE 私有格式：头部含 ASCII Board ID（须为 `"7"`）、`hdr+0x26` 处 hex size 字符串、`hdr+0x18` 处 tag version（须 == chip_id 或 `0x6856`）、`hdr+0xec` 处 tag CRC。**OpenWrt 的 `UBI#` 容器不符合该格式。**
>
> 可行的免串口刷机路径只有：① 先在 OpenWrt 里用 `mtd write` / `sysupgrade` 写（需已有系统）；② 或把镜像包成 CFE 私有头格式（需构造 Board ID `"7"` + tag version + tag CRC + 尾 CRC 四件套）。

---

## 4. 附带发现（供后续参考）

| 发现 | 位置 | 说明 |
|---|---|---|
| `web info` 服务是 micro_httpd 派生 | `0x01064258` `micro_httpd` / `0x01064268` `http://www.acme.com/software/micro_httpd/` | 4 槽轮询，每槽 0x190 字节，slot 数组基址 `0x116ab00` |
| 上传并发保护 | `0x116aaf8`（upload busy） | 重复 POST 返回 `501 Upload Busy`（`0x01063f1c`） |
| 已实现方法 | `get`（`0x01063ee8`）/ `post`（`0x01063ef0`） | 其它方法返回 `501 That method is not implemented.`（`0x01063f2c`） |
| 上传页面 | `/upload.html`（`0x01063e0c`）、`/uploadinfo.html`（`0x01063e10`） | `<form method='post' ENCTYPE='multipart/form-data' action='upload.cgi'>`（`0x165dc4`） |
| raw 直写旁路 | `0x11690aae`（u16 raw 标志） | 置 1 时 `0x103152c` 直接判 `Raw image format`，**完全跳过 Board ID / Tag / CRC 校验**，mode=3 → `0x102b3ac` 裸写 offset 0。该标志由 `0x101f180` 设置，但 `0x101f180` 全量 bl 扫描**无调用者**（应是隐藏的调试命令，需命令表才能触发） |
| 分区写入 | `0x102b408(ptr,len,name)` | 校验分区号 0..3（`0x102b460 cmp w0,#3; b.gt` 拒绝），分区表在 `0x1032cbc()+0x170`（u16 数组），按 erase-block 对齐（`0x102d404`），总容量 `param+604 << 10` |
| 整片写入 | `0x102bb18(ptr,len)` | 额外要求 `(hdr[0x14] & 0xff00) == 0x5700` 才做 Chip Id 检查（`0x102bb80`~`0x102bba4`）；size 上限 `0x1017174()+0x14`；尾 CRC 不符打印 `Illegal whole flash image`（`0x010635b8`） |
| 板型字符串表 | `0x01062824`–`0x01062890` | `968560SV` / `968360BG` / `968560REF` / `968360BSFF` / `968360BSFP` / `TY968560CT` / `TY968560D9CT` / `TY968560CTW5`（这些是**板型名**，不是 web 校验用的 `"7"`） |
| NVRAM force 标志 | `0x11690aac`（u16） | 非 0 时 `0x1027fa4` 会强过 Chip Id 检查。属危险开关，本报告不提供置位方法 |
| `CFERAM ABORT` 兜底 | `0x01063d20` / `0x01063d50` | `*** CFERAM ABORT DETECTED ***` → `dropping to cfe prompt without board initiliazation`，这是 CFE-RAM 自身崩溃后落 shell 的路径，也是**唯一不经 autoboot 就进 shell 的非串口途径**（但不可控，不能当救砖手段） |

---

## 5. 复核用工具与命令

全部脚本位于 `D:\UserData\666\_audit\`，纯 perl，只读：

| 脚本 | 用途 |
|---|---|
| `at.pl <dis> <va> [n]` | 从指定 VA 起 dump n 条指令 |
| `callers.pl callers <dis> <va>...` | 列出所有 `bl` 调用点（解析 5742 条 bl） |
| `callers.pl callees <dis> <lo> <hi>` | 区间内被调目标直方图 |
| `page.pl <dis> <bin> <page> [delta]` | 按页枚举 `adrp+add/ldr` 并回读目标字符串 |
| `delta.pl <dis> <bin>` | 用"字符串起始命中率"反推 delta（结论：+4，91.5%） |
| `verify_map.pl <dis> <bin> <base>` | 校验反汇编↔镜像映射（结论：shift 0，100%） |
| `dump.pl <file> <off> <len>` | hex + ASCII 转储 |
| `multi.pl <file> <needle>...` | 多关键字全量搜索 + 上下文 |
| `findva.pl <file> <va>` | 搜 4 字节 VA / 文件偏移字面量 |
| `crctest.pl <image>` | 测尾 CRC 规则（`[0,size-0x14)` vs `*(u32*)(img+size-0x14)`） |

复核示例：

```bash
cd /mnt/d/UserData/666/_patch/cfe_re
# 1. 按键零引用
perl ../_audit/x3.pl cferam.dis 0x10627c4 0x10627c4 4      # -> hits=0
perl ../_audit/x3.pl cferam.dis 0x1062718 0x1062718 4      # -> hits=0
# 2. 倒计时只认 'ty'
perl ../_audit/at.pl cferam.dis 0x1021938 40
# 3. web 主循环注册点
perl ../_audit/at.pl cferam.dis 0x102fccc 12
# 4. 镜像校验四项
perl ../_audit/at.pl cferam.dis 0x1027fd4 40
perl ../_audit/at.pl cferam.dis 0x1027f00 34
# 5. web 上传调用校验
perl ../_audit/at.pl cferam.dis 0x1031520 40
# 6. 我们的镜像尾 CRC
perl ../_audit/crctest.pl "../../tewa1000g-openwrt-port/releases/openwrt-25.12-tewa1000g/openwrt-bcm4908-generic-tianyi_tewa-1000g-cfe.ubi.bin"
```

---

## 6. 红线遵守声明

- 全程 **100% 离线静态分析**：只读取本地已备份的 `cferam.bin` / `cferam_code.bin` / `cferam.dis` 与已有启动日志 `cfe_boot.log`。
- **未触碰 COM3**、未连接光猫、未做任何 Flash 读写、未修改 Windows 网卡 IP、未调用 `wincu` 系列工具。
- 未使用 `-j8`（本次分析为单线程 perl 脚本）。
- 未执行任何 `git` 操作。
