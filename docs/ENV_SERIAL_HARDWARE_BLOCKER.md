# 硬件阻塞：光猫 USB 串口不在这台机器上，COM3 是 ESP32-S3 且已掉线

> 时间：2026-12-09
> 触发：v1.0.21 启动重试时 COM3 报 FileNotFoundError
> 结论：光猫串口线不在系统里，需人工插回

---

## 一、决定性证据

PowerShell 查询端口设备：

```
Status  FriendlyName              InstanceId
------  ------------              ----------
OK      通讯端口 (COM1)           ACPI\PNP0501\0
Unknown USB 串口设备 (COM3)       USB\VID_303A&PID_1001&MI_00\...
```

COM3 的 VID_303A = 乐鑫 Espressif，PID_1001 = ESP32-S3。它状态是 Unknown（已掉线）。

扫描所有在线 USB 设备，没有任何 USB 串口适配器（无 CP210x / CH340 / FTDI / PL2303）。

## 二、这解释了之前的所有现象

| 现象 | 解释 |
|---|---|
| COM3 输出 [wifi] ... JTAG TCP: remote_bitbang host 10.0.0.169 | ESP32-S3 自己的日志，它在做 WiFi JTAG 桥 |
| 启动脚本报 no CFE | 光猫串口根本没接，脚本在听 ESP32 的串口 |
| prompt seen #1 @10.1 但无 CFE> | 那是 ESP32 输出里偶然含 Press 字样，不是真 CFE |
| v1.0.18/19/20 能抓 CFE | 那时 COM3 插的是光猫串口，后来被换成 ESP32 |

上一轮说 COM3 变 JTAG 方向对了一半——确实是 JTAG，但归因错了：
不是设备进入 JTAG 模式，而是物理上换了 USB 设备。

## 三、当前设备状态

```
smart plug 10.0.0.223  : ON（供电正常，cycle 命令有效）
光猫 192.168.1.1       : 不在线（ping 失败）
PVE 10.0.0.99:8006     : OPEN（已恢复）
```

光猫不在线 + 无串口 = 可能卡在 CFE 等待，或启动失败。

## 四、需要人工做的事

1. 把光猫的 USB-TTL 串口线插回这台机器
   - 确认设备管理器出现新的 COM 口（CP210x/CH340 等）
   - 记下端口号（若不再是 COM3，需同步修改脚本）
2. 若 ESP32-S3 不需要，拔掉它避免混淆
3. 光猫当前可能卡在 CFE，接上串口后发 ty 或 boot 恢复

## 五、恢复后我能立即做的事

v1.0.21 镜像已就绪（Image.v121，含 RINGHDR 只读探针），
脚本已修好（threaded power cycle + 单次 ty），只需串口回来即可跑。

## 六、红线

未碰 mtd0/mtd2，未 ubiformat、切槽、冷启；未写 TX 寄存器。
已执行多次 power cycle（电源操作，非 Flash 操作）。
