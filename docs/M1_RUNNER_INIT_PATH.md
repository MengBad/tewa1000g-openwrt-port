# M1 突破性发现：Runner 从未初始化，且存在红线内的补齐路径

> 时间：2026-12-10
> 方法：静态分析 uboot/net_port/microcode_loader.c + rdpa.ko 微码表 + INST 实测
> 证据等级：强（源码 + 反汇编 + 实机 INST 探针）

---

## 一、终极根因：Runner 微码从未被我们初始化

三条铁证（M1_RUNNER_NEVER_INITIALIZED.md）：
1. bcmbca_xrdp_rnr_bringup() 全仓库零调用点（只有定义）
2. microcode_loader.c 不在任何 Makefile（从未编译）
3. INST@82c10000 实测 swap_match=0/8 → 微码不是我们的（CFE 遗留）

原厂 CFE 复位 Runner 也失败（failed Toggle reset to zero/0xffffffff），
所以 Runner 靠 CFE 残缺状态跑了 512+2 包就冻结。

这解释了 13+ 驱动侧修复为何全无效：问题不在驱动格式，在 Runner 根本没跑我们的微码。

## 二、红线内补齐路径（关键）

microcode_loader.c 的 bcmbca_xrdp_rnr_bringup() 只写：
- QM_SW_RST_CTRL = 0x82100004（Runner 复位）
- RNR_INST_CORE0 = 0x82c10000（指令 SRAM，8192 words，BE 写）
- RNR_CPU_WAKEUP = 0x82d00004（唤醒 Runner CPU-TX 线程）

**全部是 Runner 数字逻辑寄存器，没有任何 PON TX/激光寄存器写**
（对比 M2 加载器额外写了 6 个激光熔断）。

注释"wake the CPU-TX thread"是唤醒 Runner 内部线程，不是写发光寄存器。

## 三、为什么这条路之前没走通

microcode_loader.c 依赖 extern rnr_fw_core0[8192]（32KB 微码数据），
**该数组在全仓库无定义** —— 这就是它从未进 Makefile 的原因（链接会失败）。

但 rdpa.ko 里有 7 份 fw_binary_N（各 32KB，见 GPON_P2_Runner_Findings.md）：
- slot 0 = fw_binary_0 @ file 0x203f48 → core0 目标 0x82c10000
- rdp_core_to_image_map = [0,3,2,1,4,5,6,6]

即微码数据在 rdpa.ko 里，可提取。

## 四、候选方案（红线内，但需谨慎）

1. 从 rdpa.ko 提取 fw_binary_0（32KB）
2. 在 mainline Linux 驱动里 ioremap RNR_INST_CORE0，按 microcode_loader.c 逻辑：
   assert reset → 写 8192 words → release reset → wake
3. 全程不碰 PON TX/激光寄存器
4. 观察 13MB scp 是否通关

**风险**：Runner 是 eth0 数据路径，错误的复位/微码可能让 eth0 临时失效。
但这是 RAM 镜像测试、power cycle 可恢复、不写 Flash。
属"不可逆或高权限写入先备份校验"范畴——需评估是否交人工确认。

## 五、与路线 B 的区别

- 路线 B（M2 加载器）：加载自研微码 + 写 6 个激光熔断 → 需用户批准
- 本路线：加载原厂 fw_binary_0 + 只写 Runner 复位/指令/唤醒 → 不碰 TX/激光

本路线更保守（用原厂已验证的微码、不碰发光），可能无需路线 B 的批准，
但仍是实质硬件写（Runner 复位），需谨慎。

## 六、红线状态

本轮纯静态分析，未写任何硬件。候选方案尚未执行。
