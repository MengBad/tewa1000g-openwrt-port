# U-Boot 刷机方案（实测调研结果）

> 调研日期：2026-12-01
> 结论：**U-Boot 有 bcm96856 支持，但缺 DDR 初始化；刷 U-Boot 仍然不可行**

---

## 一、调研发现（全部来自 GitHub 实测）

### 1.1 U-Boot 主线确实支持 BCM96856 ✅

```
u-boot/u-boot/configs/bcm96856_defconfig                    ← 官方 defconfig 存在
u-boot/u-boot/include/configs/bcm96856.h                    ← 板级头文件
u-boot/u-boot/arch/arm/mach-bcmbca/bcm6856/Kconfig          ← SoC 支持
u-boot/u-boot/arch/arm/mach-bcmbca/bcm6856/mmu_table.c      ← MMU 表
u-boot/u-boot/arch/arm/mach-bcmbca/bcm6856/Makefile
u-boot/u-boot/dts/upstream/src/arm64/broadcom/bcmbca/bcm6856.dtsi  ← SoC 设备树
u-boot/u-boot/dts/upstream/src/arm64/broadcom/bcmbca/bcm96856.dts  ← 板级设备树
```

**defconfig 关键内容：**
```
CONFIG_ARCH_BCMBCA=y
CONFIG_BCM6856=y                    ← 你的 SoC
CONFIG_TARGET_BCM96856=y            ← 你的板子
CONFIG_TEXT_BASE=0x01000000
CONFIG_SYS_LOAD_ADDR=0x01000000
CONFIG_NR_DRAM_BANKS=2
CONFIG_NAND_BRCMNAND_BCMBCA=y       ← NAND 驱动有
CONFIG_OF_EMBED=y
CONFIG_COUNTER_FREQUENCY=50000000   ← 50MHz 计数时钟
```

### 1.2 但缺少 DDR 初始化代码 ❌

**实测：`arch/arm/mach-bcmbca/bcm6856/` 只有 3 个文件：**
```
Kconfig           ← 板级选择
Makefile          ← obj-y += mmu_table.o
mmu_table.c       ← 只有 MMU 页表
```

**没有 DDR 初始化！** 对比其他博通平台：
```
bcm4908/  → Kconfig Makefile mmu_table.c  （同样没有 DDR）
bcm4912/  → Kconfig Makefile mmu_table.c
bcm63158/ → Kconfig Makefile mmu_table.c
```

**所有 bcmbca 平台都没有 DDR 初始化——说明 DDR 初始化在更早的阶段完成。**

### 1.3 DDR 初始化在哪？——不在开源代码里

**搜遍三个可能的位置：**

| 位置 | 结果 |
|---|---|
| `u-boot/arch/arm/mach-bcmbca/*/` | ❌ 只有 mmu_table.c |
| `u-boot/drivers/ddr/` | ❌ 只有 altera/exynos/fsl/mvebu 等，无 bcmbca |
| `ARM-software/arm-trusted-firmware` | ❌ **完全没有 bcmbca/bcm6856 平台** |

**结论：BCM6856 的 DDR 初始化在博通私有的 bootloader 阶段（CFE 或 BL2）里，不进开源。**

### 1.4 原厂 CFE 里的 DDR 初始化实证

串口日志实测（我们抓到的）：
```
MemsysInit hpg0_generic_aarch64 3.5.1.1 20171009    ← 私有 DDR 初始化
DDR3
part_size_Mbits     = 4096 (512MB)
part_width_bits     = 16
part_row_bits       = 15
part_col_bits       = 10
part_ba_bits        = 3
Dram Timing 12-12-12
tCwl=9 tRP=12 tCL=12 tRCD=12 tFAW=33 tRFC=244 ...
DDR Config OVERRIDE: 0x142F
DDR CLK(MHz)=0x39F (927MHz)
DDR test done successfully
```

**`hpg0_generic_aarch64` 这个模块就是博通私有的 DDR 训练代码，不在任何开源仓库里。**

---

## 二、为什么这导致刷 U-Boot 不可行

### 2.1 U-Boot 的启动依赖

```
上电
  ↓
[BootROM] 固化在芯片里，读 flash 起始的 bootloader
  ↓
[CFE/BL2] ← 需要做 DDR 初始化
  ↓  DDR 初始化完成，内存可用
[U-Boot]  ← 这里才能运行
  ↓
Linux 内核
```

**U-Boot 假设 DDR 已经被初始化了。** 它是 second-stage bootloader。

### 2.2 如果刷 U-Boot 替换 CFE

```
上电
  ↓
[BootROM]
  ↓
[U-Boot]  ← 直接跳到这里
  ↓
❌ DDR 未初始化
  ↓
访问任何内存地址 → 数据异常 / 总线错误
  ↓
U-Boot 自己的栈、堆都在 DDR 里 → 立刻崩溃
  ↓
串口可能连输出都没有（UART 初始化也要用内存）
  ↓
💀 变砖
```

### 2.3 有没有绕过办法

| 方法 | 可行性 | 说明 |
|---|---|---|
| 自己写 DDR 初始化 | ❌ | 需要 BCM6856 芯片手册（NDA） |
| 从 CFE 二进制提取 DDR 代码 | ⚠️ | ARM64 机器码，逆向工作量巨大 |
| 用 TF-A 替代 | ❌ | TF-A 无 bcmbca 支持 |
| 保留 CFE 只换后续 | ✅ | **这就是正确路径** |

---

## 三、但是！有个更好的发现

### 3.1 有人做过 BCM6856 的 OpenWrt

```
xuejian1354/openwrt_cc
  target/linux/bcm6856/          ← target 存在
  tianyi-bcm6856.config          ← 天邑配置！★
  beier-bcm6856.config
  tongwei-bcm6856.config
```

**但实测这个 target 是 32 位旧版：**
```
ARCH:=arm
CPU_TYPE:=cortex-a9        ← 32位 Cortex-A9
KERNEL_PATCHVER:=3.18      ← 内核 3.18
```

**你的设备是 aarch64（Cortex-A53 64位），内核 4.1.51。不匹配。**

### 3.2 这个仓库仍有价值

**可以作为参考**：
- 分区布局思路
- 博通 PON 设备的 OpenWrt 适配经验
- 配置文件结构

---

## 四、实测结论：三条路重新排序

| 方案 | DDR 初始化 | 风险 | 可行性 |
|---|---|---|---|
| **刷 U-Boot 替换 CFE** | ❌ 缺 | 🔴 必砖 | **不可行** |
| **改 DTB 分区表**（保留 CFE） | ✅ CFE 负责 | 🟢 低 | ✅ **可行** |
| **用 ubi1 空间**（保留一切） | ✅ CFE 负责 | 🟢 零 | ✅ **已实测可行** |

---

## 五、正确路径：保留 CFE，改 DTB

### 5.1 为什么这条路对

```
CFE（保留，负责 DDR + 基础初始化）✅
  ↓ 从 UBI 加载
自定义 DTB（改分区表）           ← 唯一改动
  ↓
OpenWrt 内核
  ↓
OpenWrt rootfs（用合并后的大分区）
```

**CFE 的 DDR 初始化是验证过能工作的（设备现在就在跑）。不动它，就没有变砖风险。**

### 5.2 能实现你要的全部目标

| 你的目标 | 本方案 |
|---|---|
| 去掉 A/B 分区 | ✅ 改 DTB 合并 122MB |
| 合成大分区装 OpenWrt | ✅ |
| 原生 OpenWrt | ✅ |
| GPON 光口 | ✅ CFE + 原厂模块不动 |

### 5.3 唯一区别

**不能换 bootloader。** CFE 保留。

但 CFE 已经能做所有事：
```
loadb   → 网络加载内核
go      → 执行任意代码
w/e     → 写/擦 flash
b/c/p   → 改启动参数
x       → 改分区大小
```

---

## 六、如果你还是想换 bootloader

**唯一可行路径：**

```
1. 用 CFE 的 loadb 加载 U-Boot 到内存
2. 用 go 跳转执行 U-Boot（不写 flash！）
3. 如果 U-Boot 能跑起来（说明它自己能初始化 DDR）
   → 才有资格考虑写入 flash
4. 如果 U-Boot 起不来（DDR 崩）
   → 断电重启，CFE 还在，毫发无伤
```

**这是零风险的试法！**

**但根据代码分析，U-Boot 没有 DDR 初始化，大概率起不来。**

不过值得一试——成本只是几分钟，而且完全安全（不写 flash）。

---

## 七、立即可以做的验证

### 验证 1：U-Boot 能否在内存里跑起来（30 分钟，零风险）

```bash
# 1. 下载 U-Boot 源码编译 bcm96856
git clone https://github.com/u-boot/u-boot
cd u-boot
make bcm96856_defconfig
make CROSS_COMPILE=aarch64-linux-gnu- -j$(nproc)

# 2. 产出 u-boot.bin
# 3. 串口进 CFE
CFE> loadb n 0x01000000 192.168.1.100:u-boot.bin    # 加载到 16MB 处
CFE> go 0x01000000                                   # 跳转执行
# 4. 看串口有没有 U-Boot 输出
```

**如果 U-Boot 打印了版本号 → DDR 初始化成功 → 后续可行**
**如果无输出或崩溃 → 确认缺 DDR → 放弃这条路**

**注意**：`0x01000000` 是 U-Boot 的 TEXT_BASE，但 CFE 的内存管理可能冲突。更安全的位置是 `0x80000000`（内存中部），需要重新编译 U-Boot 改 TEXT_BASE。

### 验证 2：改 DTB 分区表（推荐）

```bash
# 1. 导出 DTS
dtc -I fs -O dts /proc/device-tree > original.dts
# 2. 改 partition 节点（合并 mtd0+mtd1）
# 3. 编译回 dtb
dtc -I dts -O dtb -o new.dtb original.dts
# 4. 写入 UBI 替换 96856.dtb
```

---

## 八、最终建议

### 立刻做（零风险）：验证 U-Boot 能否跑

编译 U-Boot，用 CFE 的 `go` 在内存里测试。

- **成功** → 你的方案可行，继续
- **失败** → 确认放弃，走 DTB 路线

**成本：30 分钟 + 完全安全**（不写 flash）

### 主路径：改 DTB

不管 U-Boot 测试结果如何，**改 DTB 都是最稳的路**，能实现你要的"合并分区 + 原生 OpenWrt"。

---

## 九、我要纠正之前的错误

**我之前说"U-Boot 完全没有 BCM6856 支持"——这是错的。**

**实际是：**
- ✅ U-Boot 有 BCM96856 板级支持（defconfig、设备树、NAND驱动）
- ❌ 但缺 DDR 初始化（在博通私有 BL2/CFE 里）

**这个区别很重要**：不是"完全没支持"，是"支持了但依赖前置的 DDR 初始化"。

所以：**U-Boot 可以作为内存测试尝试，但不能替换 CFE。**
