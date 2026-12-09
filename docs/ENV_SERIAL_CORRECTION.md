# 更正：COM3 没有变成 JTAG，是设备自动跳过 CFE 等待直接启动了

> 时间：2026-12-09
> 触发：发现旧的 m1_v109_wedge_serial.md:39 也有同样的 JTAG 输出，且出现在 root 提示符后
> 结论：撤回 ENV_SERIAL_JTAG_BLOCKER.md 的判断

---

## 一、我错在哪

上一轮读到 COM3 输出：
```
[wifi] COMNECTED IP=10.0.0.169  JTAG TCP: remote_bitbang host 10.0.0.169 port 3333
```
就断言 COM3 变成了 JTAG 通道。

**错。** docs/logs/m1_v109_wedge_serial.md:39 有完全相同的输出，而且上下文是：
```
root@OpenWrt:~# [wifi] COMNECTED IP=10.0.0.169  JTAG TCP: ...
```

它在 **root 提示符之后** —— 是设备进入 OpenWrt 后某个进程（WiFi 桥接/JTAG 服务）打印的日志，
不是 COM3 换线。COM3 一直是光猫串口。

## 二、真实情况

power cycle 后设备**没有停在 CFE 等 ty**，而是直接自动启动进了 OpenWrt。
所以串口输出是 OpenWrt 启动日志 + 那行 JTAG 进程日志，
启动脚本等 `Press 'ty'` / `CFE>` 等不到，报 no CFE。

证据：
- power cycle 后 SSH 先超时（断电），60s 后恢复，uptime=147s（重启过）
- 恢复后 ping/SSH 正常，说明设备自动启动成功
- 串口稳定输出那一行后无更多数据 = 设备已在 OpenWrt 空闲态

## 三、为什么以前能抓到 CFE

以前 power cycle 后设备停在 CFE 等 ty 中断，脚本发 ty 进入交互。
现在似乎跳过了等待窗口直接 boot。可能：
1. CFE 的 autoboot 延时被改短/设为 0
2. power cycle 的时序让脚本错过了 CFE 窗口（ty 发晚了）
3. 设备 Config 里改了 Boot image 自动启动行为

## 四、正确方向（不是换线）

要让设备停在 CFE，需要在**上电瞬间**持续发 ty，而不是等看到 Press 'ty' 再发。
启动脚本的 wait 逻辑可能太保守。

或者：既然设备能自动启动到可用状态，考虑用**不依赖 CFE 交互**的方式加载新镜像——
但这需要 CFE 侧配置自动 TFTP，属于另一条路。

## 五、处置

1. 撤回 ENV_SERIAL_JTAG_BLOCKER.md 的换线结论
2. 修改启动脚本：上电后高频持续发 ty（比如每 0.1s 一次，持续几秒），
   而不是等 Press 'ty' 出现
3. 或在 CFE 阶段用更短的轮询间隔

## 六、状态

M1 未闭环。v1.0.21 镜像就绪，问题收敛到启动脚本的 CFE 中断时序。
红线未碰。
