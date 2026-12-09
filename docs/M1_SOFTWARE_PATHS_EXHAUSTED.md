# M1 所有软件绕过串口的路径已耗尽（第 76 轮）

> 时间：2026-12-09
> 结论：v1.0.21 实验**必须**有光猫 USB-TTL 串口，软件无法绕过

---

## 一、逐一排除

| 路径 | 实测 | 结论 |
|---|---|---|
| USB 串口 (COM3) | 只有 COM1；COM3 是 ESP32-S3 (VID_303A) Unknown | 光猫串口线未插 |
| ESP32 JTAG 桥 | 10.0.0.169:3333 超时 | 不可用 |
| SSH 到光猫 | 系统 ssh 可执行命令 | 但驱动内建、无模块参数、无 /dev/mem 权限 |
| /dev/mem 直读物理地址 | `dd: Operation not permitted` | CONFIG_STRICT_DEVMEM 拒绝 |
| 原厂 telnet | 端口 23 拒绝 | 当前镜像未开 |
| HTTP/HTTPS | 80/443 OPEN | 但无加载镜像/操作 CFE 的接口 |

## 二、SSH 能做什么、不能做什么

能：
- 读 /proc/net/dev、dmesg、uptime
- 确认当前镜像（RINGHDR=0 = 旧镜像）

不能：
- 读物理内存（/dev/mem 被 STRICT_DEVMEM 拒绝）
- 开 xrdp_debug（驱动内建，无 /sys/module 参数目录）
- 加载 v1.0.21（需要 CFE loadb，无串口/telnet 通道）
- 操作 CFE（无中断通道）

## 三、结论

**没有软件路径可以把 v1.0.21 加载到光猫上，也没有软件路径可以读 ring header。**

唯一出路：人工把光猫 USB-TTL 串口线插回这台机器。

## 四、恢复后一步到位

串口回来后（若仍是 COM3）：
```bash
cd /d/UserData/666/tewa1000g-openwrt-port
python scripts/boot_capture_all_probes.py   # Image.v121 已就位
ssh root@192.168.1.1 'echo 1 > /sys/module/bcm6856_xrdp_eth/parameters/xrdp_debug'
scp 13mb.bin root@192.168.1.1:/tmp/ ; dmesg | grep RINGHDR
```

若 COM 号变了，改脚本第 85 行的 `COM3`。

判据：base[0] 的 BE16 值是否随 retok 变化。

## 五、红线

全程未碰 mtd0/mtd2、未 ubiformat/切槽/冷启、未写 TX 寄存器。
本轮只读尝试，未修改设备状态。

## 六、第 77 轮新增尝试（均失败）

- insmod 路径：modules_disabled=0 看似可行，但光猫内核 4.1.51、本地无 gcc/头文件，
  CT210 只有 gcc-14（对 6.12），模块 ABI/vermagic 无法匹配。
- /proc/kcore：可解析 ELF（7 个 PT_LOAD，PH5 映射 256MB DRAM），但 0x0127e368
  与 0x0116c0b8（都在 xrdp-cfe-pool no-map 保留区内）读出全 ff。
  no-map 区对内核不可见，kcore 也读不到。

结论不变：v1.0.21 必须有物理串口。

## 七、第 79 轮：COM3 重新出现但仍是 ESP32，不可用

本轮 COM3 从消失变为重新枚举（状态 OK），但核对 VID/PID 仍是
USB\VID_303A&PID_1001 (ESP32-S3)，读取 8 秒输出仍是
[wifi] CONNECTED ... JTAG TCP: remote_bitbang ...
不是光猫串口。

按工作准则（跑脚本前核设备身份），不把它当光猫串口用——否则会重演
前几轮在 ESP32 串口上抓 CFE 的白跑。

历史成功启动（v1.0.18/19/20）也用 COM3，说明那时 COM3 插的是光猫
USB-TTL，后来被 ESP32 替换。需要用户明确插回光猫串口并告知端口。

## 八、第 83 轮：JTAG remote_bitbang 确认不可读

10.0.0.169:3333（ESP32 的 OpenOCD remote_bitbang 服务）本轮 OPEN。
实测发 20 个 TCK 脉冲后，socket 回读 0 字节——该协议只接收
TMS/TDI/TCK 命令，TDO 由 ESP32 固件本地采样，不通过此 socket 回传。
因此**无法通过它读 IDCODE 或内存**。

至此所有 M1 访问路径彻底穷尽，唯一出路是物理串口。
启动脚本已改为自动发现光猫串口（跳过 ESP32 VID 303A 与板载口），
插回后直接跑 scripts/boot_capture_all_probes.py 即可。

## 九、JTAG 已物理损坏（用户 2026-12-09 告知）

用户明确告知：JTAG 焊点已弄坏，**不要再尝试 JTAG 路径**。
上一轮用正确 remote_bitbang 协议（数字 0-7 设引脚、R 读 TDO）读 IDCODE
得到前 14 位全 1 后无响应，与焊点损坏一致。

**JTAG 路径永久关闭。** M1 唯一剩余通道是光猫 USB-TTL 串口，
需用户插回后跑 v1.0.21 实验。

## 十、重大更正：ESP32 (VID_303A) 就是光猫串口桥，不能跳过（用户纠正）

此前把 COM3 的 ESP32-S3 (VID_303A&PID_1001) 判成错误设备、在启动脚本里跳过——**这是错的**。
用户明确纠正：ESP32 是连接光猫串口的桥。

源码证据：01_router-openwrt_光猫与路由器/esp32_串口与JTAG调试/esp32_dual/esp32_dual.ino
```
Channel 1 (highest priority, non-blocking): USB-CDC (COM3) <-> Serial1
  UART bridge to the ONT console.
  GPIO4=RX(from ONT TX pin2), GPIO5=TX(to ONT RX pin1), 115200bps.
  the UART bridge is serviced at the TOP of loop() so COM3 stays transparent.
Channel 2: WiFi TCP 3333 = JTAG remote_bitbang (GPIO0/1/6/3).
```
那行 `[wifi] CONNECTED ... JTAG TCP remote_bitbang` 只是 Channel 2 的 WiFi 自述，
不代表 COM3 不是 UART 桥。启动脚本已改回直接用 COM3（不再跳过 ESP32）。

## 十一、当前真实状态（第 86 轮）

- 用 bridge_monitor.py 在 power cycle 期间听 COM3：收到 34KB 数据，但全是 NUL/噪声，
  CFE>/HELO/Booting/OpenWrt 计数全为 0 —— **光猫 UART 没有有效输出**。
- 但光猫在线（ping/SSH 通），说明它实际已启动，只是串口没收到它的日志。
- 用户告知 JTAG 焊点弄坏。怀疑动 JTAG 时可能碰到 GPIO4/5 UART 接线，待用户确认。

下一步：确认 GPIO4(RX)/GPIO5(TX) 是否还接在光猫 UART 上；若松了重新接。
接好后 power cycle 抓 CFE，再跑 v1.0.21 实验。

## 十二、第 87 轮：确认是 ESP32 GPIO4 硬件层问题，不是软件

字节级分析 bridge_capture.txt（power cycle 期间 COM3 的 34,497 字节）：
- 34,320 字节是 NUL(0x00)，占 99.5%
- 其余 177 字节全是 monitor 脚本自己打印的 UTF-8 中文标题/分隔线
- 光猫 UART 有效字节数 = 0

交叉核对 esp32_dual.ino：
- setup(): Serial1.begin(115200, SERIAL_8N1, GPIO4=RX, GPIO5=TX)，串口桥在 loop 顶部每轮服务
- 第 735 行打印的 [wifi] CONNECTED IP=... 正是我们在 COM3 看到的那行
  → **当前烧录的就是带 UART 桥的 esp32_dual 固件，固件对、桥在跑**

结论：软件层全对（固件/桥/波特率/COM3），GPIO4 读到恒定 0x00 是硬件层——
光猫 TX 引脚未接到 ESP32 GPIO4，或动 JTAG 焊点时碰松/弄断了 UART 线。

**停止一切软件尝试。需要用户重新连接 GPIO4(RX←光猫TX)/GPIO5(TX→光猫RX)/GND。**
接好后 power cycle 抓 COM3，应能看到 CFE 启动日志。

## 十三、第 88 轮：ESP32 打开 COM3 会重启（已修脚本），但 UART 仍全 NUL

新发现：ESP32-C3 (CDCOnBoot=cdc) 在每次打开 COM3 时会重启并打印
`=== ESP32-C3 DUAL CHANNEL ===` 启动串，随后 WiFi 连上打印 `[wifi] CONNECTED IP=...`。
启动脚本原来打开 COM3 只等 2 秒就 power cycle，此时 ESP32 可能还在重启，
UART 桥未就绪 → 错过光猫 CFE 1 秒窗口。

已修：脚本现在等 `CONNECTED IP` 出现（实测 `ESP32 bridge ready @2.0s`）
再 power cycle。但结果仍是 `no CFE`，串口日志 45,960 字节**全是 NUL**（非零字节 0）。

对照证据：
- ESP32 固件正确（esp32_dual.ino，CONNECTED 行就是它第 735 行）
- COM3/115200 正确，等待后桥就绪
- 插座 power cycle 正常（7.6s，状态 ON）
- 光猫在线（SSH/ping）
- power cycle 后 COM3 全 NUL（0x00）

结论：软件与供电全对，问题在 GPIO4(RX←光猫TX)/GPIO5(TX→光猫RX)/GND 的物理连接。
需在用户动 JTAG 焊点后重新焊接/连接这三根 UART 线。

## 十四、第 89 轮：重焊串口后仍恒定 NUL，需确认光猫 TX 引脚

用户重焊串口后，多方式验证 COM3：
- 启动脚本（含等 ESP32 ready @2.2s）：power cycle 期间 45,840 字节全 NUL
- 纯 raw 监听（不 reset、不发 ty）：34,320 字节全 NUL
- 空闲态：只有 ESP32 的 CONNECTED 行，无光猫 UART 数据

对照历史：boot_v112b.py 打开 COM3 只等 2 秒就抓到了 63KB 完整 CFE 日志，
证明当时 COM3/ESP32/光猫 UART 链路是通的。当前固件/COM3/电源均证明正确，
唯独 GPIO4 读到恒定 0x00。

结论：问题在 GPIO4(RX←光猫TX) 的物理连接——重焊后可能接错引脚
（first-row pin2）或焊到 GND/其它脚。**需用户确认接线**。

已停止一切软件尝试，等待用户确认 UART 引脚。

## 十五、第 90 轮：kcore 正确段可读取 DRAM（修正之前全 ff 的误判）

之前 kcore 读到全 ff 是用错段：应该用 PH3
(offset=0x1000, vaddr=0xffffffc000000000, filesz=0xd800000)，
物理地址 P 对应 kcore offset = 0x1000 + P。

用正确段读到了真实内容：
- 0x0127e368 读到 00000000 00000000 00400000 ...（非零，说明段映射对了）
- 0x0116c0b8 读到内核指针痕迹（0x0104xxxx 等）

但当前是旧镜像，ring object 布局与 v1.0.18 不同：
按 entries=1024/esz=16 与 512/8 扫 0x0116c000..0x0116d000 无命中，
故**未能用 kcore 定位当前镜像的 ring header**。

价值：证明 kcore 可读 DRAM，若将来需要在旧镜像上取证，
用 PH3 + offset=0x1000+P 是正确方法（之前 PH5 是错的）。
状态：线索记录，未闭环，不作为 M1 结论。
