# 已撤回：COM3 没有变成 JTAG

> 那行 JTAG 输出是设备进入 OpenWrt 后进程打印的日志（见 m1_v109_wedge_serial.md:39），
> 不是 COM3 换线。真实原因是设备上电后跳过 CFE 等待直接自动启动了。
> 见 docs/ENV_SERIAL_CORRECTION.md。**不要按本文检查接线。**

---
# 环境变化：COM3 现在是 JTAG 通道，不是光猫 CFE 串口

> 时间：2026-12-09
> 触发：v1.0.21 启动两次失败（no CFE），诊断串口输出
> 状态：**硬件访问层阻塞，需人工检查**

---

## 一、现象

v1.0.21 编译成功（rc=0，镜像含 RINGHDR 探针），但两次启动脚本都报
`RuntimeError('no CFE')`，串口捕获全是 NUL/无 CFE 提示。

## 二、诊断结果

直接读 COM3 15 秒，输出：

```
[wifi] CONNECTED IP=10.0.0.169  JTAG TCP: remote_bitbang host 10.0.0.169 port 3333
```

**COM3 现在输出 JTAG remote_bitbang 信息，不是光猫的 CFE 串口。**

COM 端口列表：
```
COM1 | 通讯端口 (COM1)
COM3 | USB 串口设备 (COM3)
```

只有两个串口，COM3 是 USB 设备但当前是 JTAG 通道。

## 三、设备网络状态

```
192.168.1.1:22  OPEN（设备在线，uptime 234s）
192.168.1.2:22  ConnectionRefused
10.0.0.99:80   ConnectionRefused（PVE 也变了）
```

设备在线但运行的是旧镜像（`dmesg | grep -c RINGHDR` = 0），
说明 v1.0.21 没启动成功，自动回退或根本没加载。

## 四、结论

v1.0.21 的 RINGHDR 只读探针**无法验证**——不是代码问题，
是串口通道从光猫 CFE 变成了 JTAG。

这是物理层/环境层问题，软件无法修复。
按照工作准则「不可达即止损，人工步骤写 runbook」，
我停止重试启动脚本。

## 五、需要人工确认

1. COM3 是否从光猫串口切换到了 JTAG 适配器？
   - 若是接线变了：把串口切回光猫 CFE
   - 若是设备进入 JTAG 模式：退出 JTAG，恢复串口
2. 光猫当前实际状态：是否还在旧镜像、CFE 是否正常
3. 恢复后重跑 v1.0.21 启动实验

## 六、已完成的准备（环境一恢复即可用）

- v1.0.21 镜像已编译，Image.v121 已拉取到本地 TFTP 目录
- 启动脚本 scripts/boot_capture_all_probes.py 已指向 Image.v121
- RINGHDR 只读探针在镜像里（grep 验证：RINGHDR x1, 格式串 x1）
- 判据已定义：base[0] 是否随 retok 变化

## 七、红线

未碰 mtd0/mtd2，未 ubiformat、切槽、冷启；未写 TX 寄存器/PD FIFO/0xdfc。
两次 power cycle 已执行但未能加载新镜像。
