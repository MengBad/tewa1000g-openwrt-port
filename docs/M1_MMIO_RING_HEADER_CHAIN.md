# M1 READ INDEX 完整证据链：MMIO ring 头来自 RDD_CPU_RING_DESCRIPTORS_TABLE_ADDRESS_ARR

> 时间：2026-12-09
> 方法：objdump 反汇编 + 重定位表 (rdpa.ko, 17d07cb5...)
> 证据等级：强（指令+重定位符号）

---

## 一、地址表来源（重定位表铁证）

重定位表：
- 7af00 -> rdp_runner_core_addr
- 7af08 -> RDD_CPU_RING_DESCRIPTORS_TABLE_ADDRESS_ARR
- 7af10 -> RDD_CPU_RECYCLE_RING_DESCRIPTOR_TABLE_ADDRESS_ARR

反汇编 rdp_cpu_ring_read_idx_ddr_sync @ 7acc8：
- 7acec: ldr w4, [x5, x1]           ; x5=rdp_runner_core_addr, x1=core
- 7adbc: ldr x6, [x10, w2, sxtw #3] ; x10=RDD_CPU_RING_DESCRIPTORS_TABLE
- 7addc: add x3, x6, w4, uxtw #4    ; x3 = table[core] + core*16
- 7adf4: ldrh w2, [x2, #12]         ; 读 ring+0x0C
- 7ae34: strh w6, [x3, x2]          ; 写 READ INDEX 到 MMIO ring 头

## 二、关键矛盾

文档记录 RDD_CPU_RING_DESCRIPTORS_TABLE_ADDRESS_ARR @ .data 0x32890：
8 项全是 0xffffff00ffffff00 (sentinel)，只有 core2/core3 被填真实地址。

即 CPU ring 描述符表只有 core2/core3 有效。而驱动读的 CPU RX ring
在 0x0127e4c0（cfe_pool DRAM），ring object 在 0x0116c0b8，
依赖的是另一套 CFE ring object 结构，与 rdpa 的
RDD_CPU_RING_DESCRIPTORS_TABLE 不是同一个东西。

## 三、这解释了什么

- v1.0.11 写 priv->rx_ring+0x0C 失败：写的是 DRAM 结构，
  而 rdpa 的 READ INDEX 目标是运行时填入的 MMIO ring 头（内核虚拟地址）
- v1.0.21 base[0]=0：CPU RX ring type=0，base[0] 是 type==1 分支字段
- 13+ 假设排除后仍不通：驱动与 Runner 可能根本不在同一个 ring 模型上

## 四、下一步（只读）

1. 实机 dump RDD_CPU_RING_DESCRIPTORS_TABLE_ADDRESS_ARR[2]/[3] 的运行时值
   （指向 MMIO ring 头；core2/core3 有效）
2. 确认那个 ring 头 +0x0C 是否就是 Runner 维护的 READ INDEX
3. 在拿到实测值前不写任何东西

kcore 在 v1.0.21 镜像不可用（CONFIG 未编），
可用只读探针（下一版驱动）从内核态读这个表的运行时值。

## 五、红线

纯静态分析，未碰硬件，未写任何寄存器。

## 六、第 93 轮追加：符号未导出（实现约束）

实机/交叉核对：
- nm -D rdpa.ko 查 RDD_CPU_RING_DESCRIPTORS_TABLE / cpu_ring_read_idx -> 无
- ONT /proc/kallsyms 查同名 -> 无

即该地址表符号**未导出**，v1.0.22 外部驱动无法用符号名访问。
可选路径：
1. 通过 rdpa 模块 .data 基址 + 固定偏移 0x32890 直接读（需先定位模块基址）
2. 反汇编确认 cfe_pool 那条 CFE ring-object 链是否另有等价 READ INDEX
3. 回到 M2 微码加载方案（需用户批准写 TX）

在解决跨模块访问前，不写任何硬件。
