# M1 重大对照实验：原厂固件 13MB scp 稳定通关（第 105 轮）

> 时间：2026-12-10
> 方法：实机 13MB scp -O + SHA256 校验
> 证据等级：强（实机，两次可重复）

---

## 一、实测结果（决定性对照）

设备当前运行 **内核 4.1.51 = 原厂固件**（不是我们的 mainline 6.12 镜像）：
```
uname -r = 4.1.51
无 XRDP 驱动日志；xrdp_debug 参数不存在
```

在此状态下 13MB scp -O 测试两次：
```
第1次：rc=0，/tmp/z13c.bin 13,107,200 B，SHA256 一致
第2次：rc=0，/tmp/z13d.bin 13,107,200 B，SHA256 一致
local/device SHA256 = 1576abdfaadf58c03ea830ba16ac5256bf59453fceef9a5ea255fd1f047945f5
```

**两次可重复通关。**

## 二、结论（极有价值）

1. **硬件、网线、smart plug、光猫网络栈、SMB/TFTP 环境全部正常** —— 原厂固件下 13MB 满 MTU 传输稳定成功。
2. **问题 100% 在我们的 mainline 6.12 镜像的 eth0 驱动** —— 不是硬件、不是环境、不是网线。
3. 这排除了过去几轮所有"是否硬件坏了/串口/网线"的怀疑。

## 三、为什么运行在原厂槽

当前 Boot image 指向原厂槽（mtd2, 4.1.51）。我们的 mainline 镜像：
- 从未写入 mtd1（未做 ubiformat）
- 从未 CFE 'c' 切槽到 Boot image=0
- 之前所有测试是 TFTP 加载 RAM 镜像（booti），power cycle 后回落原厂槽

这符合预期：M1 的"写入 mtd1 + 切槽 + 冷启"步骤还没做（红线要求先 13MB 通关）。

## 四、对照意义

- 原厂 4.1.51：13MB scp 通关 ✓
- 我们的 mainline 6.12 + XRDP 驱动：13MB scp Broken pipe ✗（14 版本均失败）

同一硬件、同一网线、同一文件 —— 唯一变量是 eth0 驱动/内核。
**根因锁定在 mainline 侧 XRDP 驱动与 CFE 微码的交互**（见 M1_CFE_RDPA_DISCOVERY.md）。

## 五、红线

全程只读观测 + scp 测试，未写 mtd0/mtd2、未 ubiformat、未切槽、未写 TX。

## 六、第 106 轮补充：原厂固件只读调试面探查

试图在原厂固件（唯一 eth0 正常的状态）下读 ring 状态作参照：
- /dev/mem：Operation not permitted（原厂 4.1.51 也开 STRICT_DEVMEM）
- /proc/bcmlog：空（0 字节）
- debugfs：无 bcm/xrdp/rdpa 专用接口（只有 bdi/clk/memblock/ubi 等通用项）
- ethtool / devmem 工具：不存在

结论：两个固件（原厂 4.1.51 与 mainline 6.12）都没有可用的软件只读硬件调试面。
无法在"驱动正常工作"状态下读 ring 索引作参照。

这进一步说明：要定位 mainline 驱动与 CFE 微码的交互差异，
只能靠反汇编推理 + 写探针（需编译+上机），或加载自研微码（路线 B，需批准）。
纯 shell 层只读探查已穷尽。

红线：本轮全程只读，未写任何硬件。
