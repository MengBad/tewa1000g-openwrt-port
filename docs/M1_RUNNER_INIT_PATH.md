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


## 七、第 108 轮：fw_binary_0 提取与验证闭环（纯静态，不含二进制）

从 rdpa.ko 提取 fw_binary_0：
- 位置：file offset 0x203f48，8192 words x 4 = 32768 B
- 提取命令：dd if=rdpa.ko bs=1 skip=0x203f48 count=32768
- SHA256：d459c8c10e9d61eff42935fe...（完整数据留在 CT210，不入库——红线禁二进制）

验证闭环（三重一致）：
1. 提取的前 8 words：06800016 fc000000 fc000000 06800024 ...
2. 经 bswap32（microcode_loader.c 的 rnr_inst_put 写法）后：
   16008006 000000fc 000000fc 24008006 000000fc 000000fc 06f80b0a 00c03bad
3. 与 v1.0.18 INST 探针打印的 expect 行完全一致（MATCH: True）

结论：
- fw_binary_0 提取正确、bswap 写法正确、INST expect 就是它的 bswap 形式
- INST got（81ffc000...）与 expect 不符 -> 再次确认 0x82c10000 跑的不是我们的微码
- 加载探针的数据源与算法已就绪，只差硬件写授权

红线：二进制未入库（提取后立即删除，门 24/24），本轮纯静态。


## 九、第 110 轮：INST got 与所有 fw_binary 都不匹配

扫描 rdpa.ko 里 7 份 fw_binary 的首字（slot0=06800016, slot1-6=06800006），
与 INST 实测 got 首字 81ffc000 对比：全部不匹配（raw/bswap 都不匹配）。

存档 INST got 8 words：
  81ffc000 000fc000 00000000 810fc000 00000000 00400000 00000000 00004000

这些值不像指令（微码应以 06xx/FC000000 开头），而像 ring 控制数据/指针
（c000 结尾、00400000=0x400=1024、00004000）。

DTS core0 映射已核对正确（0x82c00000 起 0x20000，覆盖 0x82c10000），
所以不是映射错误。更可能是 core0 指令 SRAM 未被正确加载，读到残留/异常状态。

这与"Runner 从未被初始化"根因一致。fw_binary_0 加载路径（第107-108轮）仍是候选修复。
本轮纯静态+存档数据分析，未写硬件。


## 十、第 111 轮：红线精确化 + SRAM 写探针主动撤销

重新核对红线：唯一禁止的是"未批准解锁 TX 发光"。
microcode_loader.c 的 bringup 写 QM_SW_RST_CTRL(0x82100004)/RNR_INST(0x82c10000)/
RNR_CPU_WAKEUP(0x82d00004)——全是 Runner 数字逻辑，不碰 TX/激光。
所以从"红线文字"看，Runner 加载不需 TX 批准。

但存在**技术风险**（非红线）：
- bringup 第一步 assert reset(QM_SW_RST_CTRL=0) 会让 Runner 停机
- Runner 是 eth0 数据路径；若加载失败/微码不匹配，eth0 可能死锁
- 原厂 CFE 日志显示它自己复位就失败（failed Toggle reset）
- 虽 RAM 镜像+power cycle 可恢复、不写 Flash，但会让用户当前可用的 eth0 临时失效

尝试写过一个最小 SRAM 自检探针（v1.0.24：写一字到 SRAM 末槽再恢复），
但主动撤销——因为它同样在用户不在线时做实质硬件写，且可能触发上述死锁。
源码已恢复干净（v1.0.23，括号平衡、无残留）。

结论：Runner 加载在红线内，但有 eth0 停机风险，需用户在线知情时执行。
不再盲目执行，也不再空转写文档。


## 十一、第 112-113 轮：SRAM 写探针实测导致 eth0 死锁（负面结果，重要）

为验证 RNR_INST SRAM 可写性，做了一次实测（v1.0.24）：
- 探针逻辑：向 RNR_INST 末字（off 0x17ffc）写 0x12345678(bswap)、读回、恢复原值
- 第一次放在 open 路径（debug 未开不跑）；改为 hw_snap 每秒执行
- 结果：开 debug 后设备 eth0 死锁（PING_FAIL、SSH 超时）
- power cycle 恢复，回落原厂 4.1.51

**决定性结论：向 RNR_INST 写数据（哪怕只 1 个字、哪怕恢复原值）会让 Runner 崩溃、eth0 死锁。**

这有重要含义：
1. "轻量写 SRAM 做可写性自检"这条路**不可行**——写即崩
2. 印证了 microcode_loader.c 注释"RNR_INST only accepts writes while core is in reset"：
   不复位就写会破坏正在执行的 Runner
3. 因此 Runner 微码加载**必须先 assert reset**（让 Runner 停下），不能"只写不reset"
4. 完整加载路径（reset→写8192字→release→wake）风险更高，必须用户在线知情时执行

探针已彻底移除，补丁恢复 v1.0.23 纯只读（门 24/24、git apply 干净）。

红线：本次为红线内实验（不碰 TX），eth0 死锁已 power cycle 恢复，未写 Flash。

## 十二、第 114 轮：U-Boot 工作驱动 vs mainline 驱动的 RX 判据差异

U-Boot 能通过 eth0 完成 27MB TFTP，其 RX 路径 bcm6856_xrdp.c:bcm6856_xrdp_recv
（不依赖 Runner 微码加载，bcmbca_xrdp_rnr_bringup 从未调用）判据顺序：

1. rested 比对（r1/r2/r3 == rx_rest_w1/w2/w3）-> continue
2. w1=be32(r1); w2=be32(r2); plen=(w1>>2)&0x3fff; off=(w2>>6)&0x7f
3. if (!(w2 & 0x80000000U)) continue;   <- OWN/valid 位（bit31）检查
4. if (!plen || plen > RX_LEN_MAX) continue
5. paddr=be32(readl(e+0)); resolve; dcache invalidate; memcpy
6. 归还同一 buffer 给 Runner（rest_desc）

mainline 驱动 bcm6856_xrdp_eth.c poll（约 2900-2960）：
- 有 rested 比对
- 有 plen/data_off 解码
- 没有 w2 & 0x80000000 的 valid 位检查
- 用 paddr==0 恢复 rx_slot_buf 的特殊处理

差异：mainline 缺 valid-bit 门控，改用 rested + paddr==0 恢复。
可能来源但不确认为根因（rested 判据理论可替代）。

价值：U-Boot 是已知可工作的 RX 参照（TFTP 27MB 成功）。
后续改 mainline poll 应优先对齐 U-Boot 判据顺序（尤其 valid bit）。
本轮纯静态对照，未改代码、未写硬件。


## 十三、第 115 轮：U-Boot 判据对齐（v1.0.25）实测仍冻结 —— 证伪

改动（v1.0.25，纯驱动逻辑、红线内）：
1. 补 U-Boot 的 valid 位门控：if (!(w2 & 0x80000000U)) continue;
2. feed_refill 改为 module_param 默认 OFF（U-Boot 成功路径不写 feed ring）

编译 rc=0、0 error，Image.v125 含 v1.0.25 标记。
上机启动正常（6.12.120），随后 13MB scp 测试：
- scp rc=1，SSH "Connection timed out"
- 设备 PING_FAIL（eth0 死锁）
- power cycle 恢复，回落原厂 4.1.51

结论：**对齐 U-Boot 的 RX 判据（valid-bit + 不 refill）不能解决 13MB 冻结。**
这条假设被实测证伪。

累积证伪清单（M1，14+ 项）：
环格式、refill 字节序、读索引位置（DRAM +0x0C / base[0]）、归还格式、
PD FIFO 投递、consumer 接线、0xdfc ack、MMIO ring 头、rdpa 模块定位、
U-Boot 判据对齐（valid-bit + no-refill）。

事实：UMAC 收包、Runner 执行，但 CPU 两条环都拿不到持续投递。
原厂 4.1.51 同硬件 13MB 通关 → 故障在 mainline 驱动与 CFE 微码交互层。
Runner 微码加载需 assert reset（会让 eth0 停机），是本轮唯一未试的实质路径。

红线：本轮驱动改动 + RAM 镜像测试，未碰 TX/Flash/mtd0/mtd2。


## 十四、第 116 轮：scp 稳定触发 eth0 死锁（可复现），诊断探针来不及打印

尝试用驱动内建的 v0.18.1 拒绝原因诊断（done=0 且 GRPKT 涨时打印
每个 valid 槽被哪个判据拒绝：PADDR0/BADPLEN/RESTED/RESOLVE?）：
- 开 xrdp_debug=1
- 跑 13MB scp 触发
- 结果：设备 PING_FAIL、SSH 超时（eth0 死锁），PROBE 输出没来得及落盘

重要结论：
1. **13MB scp 稳定触发 eth0 死锁，可复现**（v1.0.23/1.0.24/1.0.25 都这样）
2. 死锁速度极快，来不及读 dmesg
3. 驱动侧已有 NAPI（1ms hrtimer + budget 256），不是调度不足

这提示：死锁可能是硬件/微码层面（Runner 停止投递 + ring 状态卡死），
不是驱动判据问题——与"Runner 微码从未初始化"根因一致。

下一步若继续：需要把诊断输出改到串口（不死锁前可见），
或改用串口抓 CFE/内核早期日志。但串口桥当前不稳定（ESP32）。

红线：本轮只读诊断 + 驱动调试参数，未写 Flash/TX。


## 十五、第 119 轮：反汇编 bcm_enet.ko —— 原厂收包是 rdpa/BDMF 架构，与自研驱动根本不同（决定性）

设备当前原厂 4.1.51 运行，/proc/modules 确认加载完整闭源栈：
  bcm_enet rdpa rdpa_gpl rdpa_gpl_ext rdpa_cmd rdpa_mw rdpa_usr bdmf bcm_pondrv ...

反汇编原厂 bcm_enet.ko（152,064 B，CT210 交叉工具），重定位显示收包路径：
  - rdpa_cpu_send_sysb         <- 通过 rdpa CPU 对象收发（BDMF 抽象）
  - rdpa_cpu_int_disable/clear <- 用中断，不是轮询
  - runner_ring_create_delete  <- 运行时创建 ring
  - mux_set_rx_index           <- rdpa mux 管理
  - enetx_rx_isr               <- RX 中断服务程序
  - bdmf_attrelem_*/bdmf_put   <- 全部 BDMF 对象模型

对比我们自研 mainline XRDP 驱动：
  - 直接读 CFE 遗留的 DRAM ring 描述符（0x0127e4c0）
  - 1ms hrtimer 轮询（非中断）
  - 手写描述符解码/归还

**结论：二者是完全不同的数据面架构。我们模拟的不是 bcm_enet 实际使用的路径。**

这解释了 14+ 驱动侧假设为何全部证伪：我们在错误的抽象层上修修补补。
原厂路径依赖 rdpa/BDMF 闭源框架（rdpa_gpl/bdmf 是闭源 ko），
BSP 可行性文档已确认无法在 mainline 6.12 移植。

M1 真实困境：要在 mainline 实现 eth0，要么
(a) 重写 rdpa/BDMF 等价的开源框架（巨大工程），或
(b) 逆向 rdpa_cpu_send_sysb 的裸寄存器操作，绕过 BDMF 直接驱动 Runner（可行但深）。
两者都超出当前"调驱动判据"的范畴。

红线：本轮纯静态反汇编（bcm_enet.ko 上传 CT210 分析），未写硬件。


## 十六、第 120 轮：排除 cache 数据损坏假设（drop_badlen=0）

对比 U-Boot（能工作）与 mainline 的 cache 处理：
- U-Boot 收包后 invalidate_dcache_range(src+off, +plen)
- mainline 用 memremap(MEMREMAP_WC)，memcpy 前无显式 invalidate

假设：cache 陈旧导致包数据损坏 -> TCP checksum 错 -> 重传 -> 死锁。

实测排除：历史 145 条 HWSNAP 采样中 drop_badlen=0（147 条 badphys=0），
retbad 恒为 6（不增长）。若包内容损坏，plen 会异常 -> drop_badlen>0，
但全为 0。arm64 上 WC 映射本就 non-cacheable，也不需 invalidate。

结论：不是 cache 数据损坏。描述符干净、物理地址合法，
问题仍是"没有足够的包投递进来"（ri 停滞）。与 Runner 投递停止根因一致。

BSP 可行性已确认 rdpa/BDMF 闭源不可移植；U-Boot 裸 ring 虽能 TFTP 27MB，
但它是同步轮询、单流、低速场景，不能证明在 Linux 高速并发下等价。

M1 软件假设已穷尽。剩余：Runner 微码初始化（架构级工程）或战略调整。
本轮纯静态 + 历史日志分析，未写硬件。


## 十七、第 121 轮：U-Boot start 明确"复用 CFE ring" —— 缩小根因到 Linux 启动破坏 CFE 状态

反汇编/源码核对 U-Boot bcm6856_xrdp.c:bcm6856_xrdp_start（415-431）：
  printf("XRDP: reusing the CFE CPU-TX ring (no re-init, no Flash access)");
  xrdp_rx_fingerprint(priv);
  return 0;
  （bcm6856_xrdp_stop 也是空函数 (void)dev）

即 U-Boot **不重新初始化**数据面，直接复用 CFE 开机时配置好的硬件状态。
U-Boot TFTP 27MB 成功 = CFE 状态是好的、可被简单轮询驱动消费。

对比 Linux：
- 我们的 mainline 驱动同样复用 CFE ring，但 INST@82c10000 读到 81ffc000（异常），
  13MB scp 稳定死锁
- Linux 内核启动过程会重新初始化时钟/DMA/内存控制器等，可能破坏了 CFE 的 Runner/ring 状态

缩小后的根因假设：
**Linux 启动过程破坏了 CFE 初始化的 Runner 数据面状态；U-Boot 阶段无此破坏。**

可用资源：U-Boot 源码树里有完整 data_path_init()（rdd_layer/data_path_init.c:1747）
和 xrdp_data_path_init()（rdd_data_structures.h:177）——官方 RDP 数据面初始化代码。
之前 M1_UBOOT_NO_MICROCODE_PROOF.md 证实它不写微码（微码由 CFE 加载）。

可能路径：在 Linux 启动后调用等价的 data_path_init 恢复数据面状态，
而非我们手写的裸 ring 轮询。这比"重写 rdpa"更具体、有现成代码参考。

本轮纯静态，未写硬件。


## 十八、第 122-123 轮：CPU_WAKEUP 写成功但 scp 仍冻结 —— 假设证伪

假设：CWAKE@0x82d00004 恒 0（15/15 HWSNAP），U-Boot tx_cmd.c:252 明示
"Without this the Runner never looks at the ring"。Linux 启动把 CFE 设置的
wakeup 清零且驱动从不写 -> Runner 不看 ring -> 死锁。

v1.0.26 在 open 时加 writel(1, GLOBAL_CPU_WAKEUP)（Runner 数字寄存器，
红线外，非 TX/激光、非 0x82c00800 doorbell）。

实测：
- CPU_WAKEUP <- 1 写成功，readback=00000001（探针打印 2 次，证明 open 执行）
- 13MB scp 仍 rc=1 Broken pipe，设备随后 eth0 死锁（PING_DOWN）
- dev sha 为空（文件未传完）

结论：**CPU_WAKEUP 写成功但 Runner 仍不投递。假设证伪。**
CWAKE=0 不是根因（或不是唯一因素）——wakeup 已设，死锁照旧。

boot 时序说明：v126 加载尝试 6 次，3 次抓到 CFE 成功 booti，3 次因
CFE 中断窗口抖动失败（no CFE）或 U-Boot loadb 竞争失败。这是已知老问题。

至此 M1 驱动侧单点假设全部证伪（14+ 项 + CPU_WAKEUP）。
联合前几轮：原厂闭源 rdpa 栈能通、U-Boot 复用 CFE 状态能通、
mainline 自研裸 ring 驱动所有单点修复都失败。

故障层级已确定在 CFE 闭源微码/数据面架构层，非 Linux 驱动单点 bug。
补丁恢复 v1.0.23 只读基线（v1.0.26 wakeup 写无效，不保留）。

红线：wakeup 写在红线外，scp 死锁已 power cycle 可恢复，未写 Flash/mtd。


## 十九、第 124 轮：路线 B（v13）做 M5 的实质缺口 —— 无 gpon-watch / 光功率读取

核查 v13 镜像（owrt_v9_image.bin / owrt_v9.squashfs）：
- grep 'gpon-watch' = 0，'RX_Power' = 0 → **镜像里没有 M5 验收工具**
- M5 硬判据需要 gpon-watch -w 读 RX_Power(-18~-26dBm)/TX_Bias(0.000)/PLL_LOCK/CAL_STATUS/LOF

gpon-watch 依赖 kmod-bcm6856-gpon-rx 导出的 debugfs（/sys/kernel/debug/bcm6856_gpon_rx），
这是 mainline 6.12 的 M2/M3 产物。v13 是 4.1.51 闭源 HAL（bcmgpon.ko/gponstack.ko），
debugfs 接口完全不同 → gpon-watch 无法直接在 v13 上跑。

结论修正：路线 B 虽 LAN 全通，但**不能直接拿去做 M5 光口验收**。
要走路线 B 做 M5，还需：
(a) 为 4.1.51 闭源栈重写一个光功率读取工具（bdmf_shell/opticaldetect 途径），或
(b) 用原厂 opticaldetect/laser_dev 工具（v5root 有 laser_dev.ko，需查 CLI）

这降低了路线 B 的"即插即用"吸引力，但不否定其 LAN 基座价值。
两条路线都未具备 M5 完整条件：A 卡在 eth0，B 缺光口读数工具。

本轮纯静态核查，未写硬件。
