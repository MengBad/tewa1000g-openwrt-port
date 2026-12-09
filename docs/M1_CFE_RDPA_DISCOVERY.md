# M1 最深层根因：rdpa 是 CFE 固件，不在 mainline 内核，find_module 必然失败

> 时间：2026-12-09
> 方法：v1.0.23 CALIB 探针实机 + /proc/modules + kallsyms 核对
> 证据等级：强（实机）

---

## 一、实测

v1.0.23 CALIB 探针（kallsyms find_module("rdpa")）实机输出：
```
XRDP v1.0.23 CALIB rdpa module NOT FOUND   (x3)
```

交叉核对：
- /proc/modules：无 rdpa（只有 bcm6856_gpon_rx 和通用模块）
- /proc/kallsyms：rdpa 符号 0 个
- 内核 6.12.120；xrdp 驱动内建（非模块）

## 二、根本结论

我们反汇编的 rdpa.ko（hash 17d07cb5）来自**原厂 CFE / 4.1.51 固件世界**，
在 mainline 6.12 运行时**根本不存在**。

- Runner 微码由 CFE 在 Linux 启动前加载运行
- CFE 的 rdpa 维护 CPU RX ring 的 READ INDEX、feed shadow idx 等
- mainline 驱动只看得到 CFE 留在 cfe_pool 保留内存里的 ring object
- 驱动无法访问 rdpa 的内核数据结构（.bss+0xb0ac0）——那个对象不在当前内核

**所以 v1.0.23 的 find_module 探针方向被证伪：没有 rdpa 模块可定位。**
路线 A 中"跨模块读 rdpa .bss"的思路整体作废。

## 三、这解释了整个 M1 困境

13+ 驱动侧修复全无效的最深原因：驱动与 Runner 微码分属两个世界，
通过 cfe_pool 保留内存 + 硬件 MMIO 寄存器交互，不共享内核数据结构。
改驱动的 DRAM ring object 字段（base[0]、+0x0C、feed[+6]）无效，
因为 Runner 看的是 CFE 世界的 MMIO ring 头，不是这些 DRAM 副本。

## 四、唯一剩下的交互面

1. cfe_pool 保留内存（驱动已能在读，但写无效——因为是 CFE 副本）
2. 硬件 MMIO 寄存器（反汇编里的物理地址，如 0x82c00000 系列）
   - 这是 CFE 微码和 mainline 驱动真正共享的唯一界面
   - 但具体 ring 头寄存器地址需从 CFE 反汇编确认，且属硬件写

## 五、剩余两条路（需用户决策）

- 路线 A'：反汇编 CFE 微码（cferam.000），找它维护 READ INDEX 的**MMIO 寄存器物理地址**，
  用 ioremap 直接读写（纯只读定位先行，红线内）。比找不存在的 rdpa 对象更靠谱。
- 路线 B：加载我们自己的 Runner 微码（M2，需批准写 TX）。

## 六、红线

CALIB 探针纯只读，未写任何硬件。镜像 RAM 运行，未碰 Flash。
