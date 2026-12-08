# GPON M2 — Runner 14 核 PON 微码加载器 + GEM 数据面 设计说明

> 里程碑：**M2**（Runner PON 微码 + GEM 数据面）· 交付形态：**纯离线源码 + 设计文档**
> 交付者：Agent-Dev-A（零硬件、零编译）· 编译验证：Lead 在 PVE CT210 独占执行 · 实机：M2 不做
> 源码：`openwrt_packages/bcm6856-gpon-runner/`（Makefile + src/bcm6856_gpon_runner.c + files/gpon-runner-watch）
> 证据来源：`docs/DSH_MASTER_PLAYBOOK.md` §3.3、`docs/BCM6856_GPON_Phase2_Blueprint.md` §0/§3、`docs/GPON_P2_Runner_Findings.md` §2–§8、`docs/GPON_P2_PMD_Findings.md` §2
> 安全范式基线：`openwrt_packages/bcm6856-gpon-rx/src/bcm6856_gpon_rx.c` v0.4.0-phase1.7-rxonly（**未修改任何一行**）

---

## 0. 一句话结论

M2 交付一个**默认什么都不做**的内核模块：裸 `insmod` 只执行并回读校验五重 TX 熔断（激光物理不可发光），
只有显式 `runner_load=1` 才按 `rdp_core_to_image_map = {0,3,2,1,4,5,6,6}` 把 7 组指令镜像 + 7 组预测表
写入 Runner SRAM；GEM 侧只注册 `pon0` 与 debugfs 计数器，**全文件不存在任何 TX 突发路径**。

---

## 1. 寄存器 / 窗口表（全部来自已实证反汇编，不臆造）

### 1.1 五重 TX 熔断（probe() 的第一个硬件写）

| # | 寄存器 | 物理地址 | 安全值 | 位域语义 |
|---|---|---|---|---|
| 1 | WAN TOP `FORCE_LBE` | `0x82db209c` | `0x0000000d` | bit0 CFG / bit2 OE / bit3 OE_VALUE 置位；**bit1 VALUE = 0**（LBE 恒低） |
| 2 | GPON MAC `TEN` | `0x82db0004` | 清 bit0 + bit7 | bit0 TXEN=0，bit7 MISCTXEN=0（注意：**不是** `0x82db0001`，那是 TDLY 第二字节） |
| 3 | WAN TOP `GEARBOX_0` | `0x82db2004` | bit0,1 = 1 | TXPG_RESET / TXFIFO_RESET 常复位 |
| 4 | WAN TOP `EARLY_TXEN_CFG` | `0x82db2030` | bit26 = 1 | EARLY_TXEN_BYPASS，杜绝早期激光 assert |
| 5 | GPON `MISCAC2` | `0x82db00e0` | bit0 = 0 | PLOAMU（PLOAM 上载 = TX 路径）= 0 |
| 5' | WAN TOP `MISC_2` | `0x82db2048` | bit7=1, bit9=1, bit8=0 | TX_H_PWRDN（TX lane 断电）/ PMD_TX_DISABLE / RX_H_PWRDN=0（**RX lane 必须上电**） |
| 附加 | WAN TOP `MISC_3` | `0x82db204c` | bit7 = 0 | LASER_OE = 0 |

回读判据（`killswitch_verify()`）逐条与上表一一对应，**任一不满足即 `-EIO` 拒绝加载**。

> **写入口径说明（与任务书列出的数值完全一致）**：熔断采用「读-改-写掩码」而非硬写常量，因此收敛后的
> 寄存器实测值正是任务书与 Playbook §3.3 记录的那组数：
> `GEARBOX_0 = 0x00010303`（含 bit0|bit1 复位位）、`EARLY_TXEN = 0x07181803`（含 bit26 BYPASS）、
> `MISC_2 = 0x0286`（bit7|bit9 置位、bit8 保持 0）、`MISCAC2 = 0`、`TEN` 的 bit0/bit7 = 0、`MISC_3` 的 bit7 = 0。
> 用掩码而不是常量是为了**保留其余无关位**（例如 MISC_2 的 RX_MODE / RX_OSR_MODE），
> 硬写常量会把 RX 侧配置一起抹掉。判据只看安全位，不看整字相等。

### 1.2 Runner 窗口（`RNR_*_ADDRS`，每核步长 `0x20000`；REGS 步长 `0x1000`）

| 窗口 | Core i 基址 | 大小 | M2 用途 |
|---|---|---|---|
| `RNR_MEM` | `0x82c00000 + 0x20000*i` | 0x800 | 仅 `runner_mem_init=1` 时清零 |
| `RNR_INST` | **`0x82c10000 + 0x20000*i`** | 0x8000（32768 B） | 指令微码写入 + 首/末字回读 |
| `RNR_CNTXT` | `0x82c18000 + 0x20000*i` | 0x4000 | 仅 `runner_mem_init=1` 时清零 |
| `RNR_PRED` | **`0x82c1c000 + 0x20000*i`** | 0x800（2048 B） | 预测表写入 + 首/末字回读 |
| `RNR_REGS` | `0x82d00000 + 0x1000*i` | 0x1000 | **只读**（`+0x04` wakeup shadow 仅显示） |

> 关键避坑（Playbook §3.3 / Runner Findings §0）：`0x82d00000` 是 **RNR_REGS 寄存器块**，不是指令 SRAM；
> 指令 SRAM 在 `0x82c1xxxx`。

### 1.3 Core → 镜像槽映射（非恒等，最易踩坑处）

```
Core :  0  1  2  3  4  5  6  7
slot :  0  3  2  1  4  5  6  6      rdp_core_to_image_map @ rdpa.ko .data+0x355b0
```

7 份不同微码 + 8 个 Runner Core，**Core6 与 Core7 共用 slot 6**；predict 按同一 `map[core]` 配对。

### 1.4 GEM 可观测用计数器（GPON RX PM，基址 `0x82db1a00`，21×u32，步长 +4）

| 偏移 | 名称 | 说明 |
|---|---|---|
| `+0x14` | GEMFRAG | GEM 分片计数 |
| `+0x18` | ETHPACK | 以太网包计数 |
| `+0x30` | ETHFRAG | 以太网分片 |
| `+0x34` | ETHBYTECNT | 字节计数 |
| `+0x50` | BW_CNT | BWMAP 计数 |

> 全部 `readl()` 只读。**PM 计数器基址必须 `*4`**，否则 ARM64 非对齐异常 `FSC=0x21` Oops（Playbook §3.3）。

---

## 2. 加载顺序（严格复刻原厂 `_data_path_init` @rdpa.ko+0x7455c）

```
probe()
 ├─ devm_ioremap(GPON MAC 0x82db0000/0x1c00, WAN TOP 0x82db2000/0x1000)
 ├─ killswitch_assert()            ← 【第一个硬件写】五重熔断 + 回读校验，失败 -EIO
 ├─ gem_netdev_register()          ← 纯软件：注册 pon0，TX 队列 stop
 ├─ dbgfs_init()                   ← 纯软件：status/killswitch/runner/gem/tx_killswitch
 └─ if (runner_load) runner_bringup()
      ├─ killswitch_verify()       ← 再次确认熔断仍成立，否则拒绝写 SRAM
      ├─ (opt) memset_io(CNTXT 0x4000) + memset_io(MEM 0x800)   ← 原厂 drv_rnr_mem_init
      ├─ for slot in 0..6: request_firmware(bcm6856_pon_fw_N.bin / bcm6856_pon_predict_N.bin)
      ├─ for core in 0..7 (按 runner_core_mask):
      │    ├─ slot = rdp_core_to_image_map[core]
      │    ├─ INST: 4096 次 × 8 B，每 32-bit lane 内 swab32（等价 aarch64 rev32），两次 writel
      │    ├─ dma_wmb()
      │    ├─ 回读 INST 首/末字 == swab32(源) 否则 -EIO
      │    ├─ PRED: 512 次（源 1024 B = 512×u16），u16 → u32 = h<<16，writel(PRED + i*4) 共 2048 B
      │    ├─ dma_wmb()
      │    └─ 回读 PRED 首/末字 == (h<<16) 否则 -EIO
      └─ killswitch_assert()       ← 全部 SRAM 流量结束后再熔断一次
remove()
 ├─ gem_netdev_unregister()
 ├─ debugfs_remove_recursive()
 └─ killswitch_assert()            ← 卸载也绝不留下已武装的激光
```

### 2.1 字节序（照抄 `drv_rnr_load_microcode` @0x8bc68）

源镜像 8 B 读入后做 `rev32`：**64-bit 的两个 32-bit lane 各自内部字节反转，两个 lane 位置不变**。
实现上用两次 32-bit `writel(swab32(...))`，而非一次 64-bit store——这样访问宽度不依赖 SRAM 窗口的
内存属性（Runner Findings §7 明确「用两次 32-bit store 最稳」）。

预测表 `ldrh` + `rev32` + `str w0` 的净效果即 `u32 = h << 16`，与源文件小端 `memcpy` 组合后等价。

> 尺寸口径（易错点，已在源码用 `BUILD_BUG_ON(RNR_PRED_SRCS != RNR_PRED_WORDS)` 钉死）：
> 预测表**固件文件是 1024 B（512 个 u16）**，写进 SRAM 后**展开成 2048 B（512 个 u32）**。
> 指令微码固件是 **32768 B**，1:1 写入（4096 × 8 B）。

### 2.2 固件来源（**绝不入库**）

| 镜像 | 文件名 | 期望大小 |
|---|---|---|
| 指令微码 slot N | `bcm6856_pon_fw_N.bin` | **32768 B** |
| 预测表 slot N | `bcm6856_pon_predict_N.bin` | **1024 B** |

解析顺序：`request_firmware("bcm6856_pon_fw_N.bin")` → 失败再试 `"brcm/bcm6856_pon_fw_N.bin"`
（两者都落在 `/lib/firmware` 下）。尺寸不符时打印实际/期望字节数并 `-EINVAL` 拒绝编程。
**缺失 = 打印原因 + 跳过该核 + 模块继续存活，绝不 Oops**（`-ENOENT` 上抛为 `RUNNER_FW_MISSING` 状态）。

---

## 3. 安全门禁（原文摘录，即本模块的核心契约）

以下为本设计文档的安全门禁章节原文，与源码头部注释、Makefile 描述三处保持一致：

> ### 3.1 门禁一：默认不加载、默认不写硬件
> - `KernelPackage/bcm6856-gpon-runner` **没有 `AUTOLOAD`**（与 `bcm6856-gpon-rx` 的 `AUTOLOAD@90` 刻意相反）。
> - `module_param(runner_load, int, 0444)` **默认 0**：裸 `insmod` 只执行熔断，Runner SRAM 一个字节都不写。
> - `module_param(dry_run, int, 0444)` **默认 0**；`dry_run=1` **只抑制 Runner SRAM 写**（用于不破坏在线核地走通加载路径），
>   **五重熔断永远照写并回读校验**——不存在任何参数组合能让激光留在武装态。
> - `module_param(runner_core_mask, int, 0444)` **默认 `0x01`（仅 core 0）**，而非 `0xff`。
> - `module_param(runner_mem_init, int, 0444)` **默认 0**：原厂 `drv_rnr_mem_init` 的 CONTEXT/MEM 清零对**在线核是破坏性操作**，必须显式开启。
>
> ### 3.2 门禁二：probe() 第一个硬件动作必须是熔断
> `killswitch_assert()` 是 `gpon_runner_probe()` 中**第一条**写硬件的调用；它之前只有 `devm_ioremap`（只映射不写）。
> `killswitch_verify()` 逐条回读七个寄存器；任一不符 → 打印全部寄存器快照 → `return -EIO` → 模块拒绝加载。
> 单次 `udelay(10)` 后校验，失败再 `udelay(100)` 重试一次，覆盖 posted-write 延迟。
>
> ### 3.3 门禁三：每次写 SRAM 前后都有熔断护栏
> `runner_bringup()` 进入前先 `killswitch_verify()`（不成立直接 `-EIO`，一个字节都不写）；
> 全部 SRAM 流量结束后再调用一次 `killswitch_assert()`；`remove()` 也再熔断一次。
> 因此**不存在「加载完把激光留在武装态」的时序窗口**。
>
> ### 3.4 门禁四：全文件零 TX 发光路径
> 本模块**不存在**以下任何一行：
> - `TEN` 置 bit0（TXEN）或 bit7（MISCTXEN）——只有 `v & ~TEN_TX_DISABLE_MASK` 的清零方向；
> - `MISC_2` 清 bit7（TX_H_PWRDN）或 bit9（PMD_TX_DISABLE）——只有 `v |= MISC2_FUSE_SET` 的置位方向；
> - `MISC_2` 置 bit8（RX_H_PWRDN）——只有 `v &= ~MISC2_FUSE_CLR`；
> - `MISC_3` 置 bit7（LASER_OE）——只有 `v & ~MISC3_LASER_OE`；
> - `MISCAC2` 置 bit0（PLOAMU）——只有 `v & ~MISCAC2_PLOAMU`；
> - 任何 `FORCE_LBE` 非 `0x0d` 的写入；
> - 任何对 `ngpon_wan_top_enable_transmitter` / `set_lbe_invert` / 测距 / 序列号上发路径的调用。
>
> ### 3.4b 门禁四补：dry_run 不能绕过熔断
> `killswitch_assert()` 内部**没有** `if (dry_run) return 0;` 提前返回分支；`runner_bringup()` 结束后的
> 二次 `killswitch_assert()` 与 `remove()` 的熔断同样不带 `dry_run` 条件。
> 也就是说 `dry_run` 的作用域严格限于 `runner_program_inst()` / `runner_program_pred()` / `memset_io()` 三处 SRAM 写。
>
> ### 3.5 门禁五：Runner 线程唤醒寄存器只读
> `RNR_REGS[core] + 0x04`（`ag_drv_rnr_regs_cfg_cpu_wakeup_set` 写入的 thread mask）在本模块中**只读**，
> 仅用于 debugfs 展示。原厂 §8.3 的安全守则指出：唤醒 Runner 后其 TX 队列可能就绪——
> 这是 **M6 在用户明确书面批准后才做的决定**，M2 绝不写该寄存器。
> 同理，原厂 `gen_cfg(+0x30)` / `sch_cfg(+0x4c)` 也不写。
>
> ### 3.6 门禁六：GEM 侧零发射
> `pon0` 的 TX 队列从注册起就 `netif_stop_queue()` 且 `gem_ndo_open()` 刻意**不调用** `netif_start_queue()`，
> 队列终生停摆；`gem_ndo_start_xmit()` 是**纯丢弃桩**（计数 + `dev_kfree_skb_any` + `NETDEV_TX_OK`），
> 不含描述符环、不含 GEM 头构造、不含 T-CONT/DBA 授权处理、不含任何 MMIO。
> 这是纵深防御：即便队列被误唤醒，也到不了硬件。

---

## 4. 验收标准（M2 离线门禁；Lead 在 CT210 与真机执行）

### 4.1 编译门禁（Lead · CT210）
1. `make package/kernel/bcm6856-gpon-runner/compile -j4` → 0 Error 0 Warning（至少无 `-Werror` 级问题）。
2. `make package/install -j4` + `make target/linux/install -j4`（Playbook §2.3 三步法）。
3. 产物 `bcm6856_gpon_runner.ko` 存在，且 `modinfo` 里 **无 `autoload`** 条目、`license: GPL`。
4. `nm` 审计：无 `ngpon_` / `gpon_tx` / `transmitter` 类外部符号引用。

### 4.2 静态门禁（本任务已自证，见 §6）
1. `killswitch_assert()` 是 probe 内第一个硬件写。
2. `runner_load` 默认 0、`dry_run` 默认 0、`runner_core_mask` 默认 0x01、`runner_mem_init` 默认 0。
3. 零 TX 发光路径（正向/反向 grep 双向自证）。
4. 纯 LF、末尾换行、无二进制。

### 4.3 真机门禁（M2 桌面自测，Lead/Agent-HW 执行；本任务不做）
1. 裸 `insmod bcm6856_gpon_runner.ko` → `dmesg` 出现 `TX laser HARD-DISABLED (...)`，`/sys/kernel/debug/bcm6856_gpon_runner/killswitch` 判定 `LOCKED`。
2. `ip link` 出现 `pon0`，`carrier` down，`tx queue: stopped`。
3. **`eth0` 零回归**：13 MB `scp -O` 仍通过（M1 判据不变）。
4. `runner_load=1`（默认 core 0）在固件存在时 → `runner` 节点 core 0 `loaded=yes`，首/末字回读一致。
5. 固件缺失时 → `dmesg` 打印 `not present (-2)`，状态 `firmware missing`，**模块仍在、零 Oops**。
6. 全程 `gpon-watch` 报 `TX_Bias = 0.000 mA`（激光零偏置）。

---

## 5. 与 M3 / M5 / M6 的接口

### 5.1 与 M5（光纤房纯 RX 物理层验收）的接口
M2 **不改变** M5 的判据，只补可观测面：
- M5 仍用 `gpon-watch` 读 `RX_Power` / `TX_Bias` / `SerDes PLL_LOCK` / `RCVR_STATUS LOF`；
- M2 新增的 `bcm6856_gpon_runner/gem` 节点提供 `GEMFRAG / ETHPACK / ETHFRAG / ETHBYTECNT / BW_CNT`，
  M5 用它证明「OLT 真的在下发 BWMAP、GEM 帧真的到了 MAC」——即 `BW_CNT > 0` 与 `ETHPACK > 0`；
- **M5 只要求 `runner_load=0`**：微码加载不是 M5 的前置条件，M5 允许完全不开 Runner。

### 5.2 与 M3（PLOAM 状态机 + 轻量 OMCI）的接口
M3 需要的两个稳定契约由 M2 提供：

| 契约 | 形态 | 说明 |
|---|---|---|
| `pon0` netdev | `register_netdev` / `unregister_netdev` | M3 的 PLOAM/OMCI 守护进程按名字找 `pon0`；M2 保证它存在、carrier 语义明确（down = 未 O5） |
| GEM 计数器 | `debugfs/bcm6856_gpon_runner/gem` | M3 的 OMCI 配置（T-CONT / GEM Port / VLAN）落地后，用它验证下行 GEM 是否真的被 MAC 收到 |
| 熔断状态 | `debugfs/.../killswitch` + `tx_killswitch`（只接受 `'1'`） | M3 的 `mode=rx_only` 默认值必须与 M2 的熔断判定一致；M3 任何时刻可写 `'1'` 重新熔断 |

**边界声明**：M2 的 `gem_ndo_start_xmit()` 是丢弃桩。M3 若需要 TX，必须**新开一条显式门禁路径**，
不得复用 M2 的桩去悄悄打开队列——M2 的 TX 队列停摆是契约，不是待办。

### 5.3 与 M6（受控 TX 标定 → O5）的接口
M6 需要但 M2 **刻意未实现**的三件事，全部集中在一处，便于 M6 单点接入：

1. `RNR_REGS[core] + 0x04` 的 thread mask 写入（`runner_p2_wakeup()` 等价物）；
2. `RNR_REGS[core] + 0x30` 的 `gen_cfg`、`+0x4c` 的 `sch_cfg`；
3. `pon0` 的真实 GEM 突发路径（描述符环 + GEM 头 + T-CONT/DBA 授权）。

M2 已在源码注释中把这三处标为「M6 decision under explicit authorisation」，
M6 实现时必须同时提供：`mode=rx_only` 默认、五重熔断回读、授权窗口计时、退出即熔断。

---

## 6. 自证证据（静态 grep，本任务产出）

见交付报告；要点：
- `killswitch_assert` 出现在 probe 的第一条硬件写位置；
- `runner_load` / `dry_run` / `runner_core_mask` / `runner_mem_init` 四个 `module_param` 的默认值；
- 反向 grep：`LASER_OE` 只出现在清零方向、`TEN` 只出现在清 `TX_DISABLE_MASK` 方向、`MISC_2` 只出现在 `|= FUSE_SET` / `&= ~FUSE_CLR`；
- `netif_start_queue` 全文件 0 次；`ndo_start_xmit` 内 0 次 `writel`/`readl`；
- CRLF 检查：`CR = 0`，每个文件末尾 `\n`。

---

## 7. 未确证项（不编造，标注清楚）

| 项 | 状态 | 影响 |
|---|---|---|
| `0x82c00000` 段在 BCM6856 上的 cache/内存属性（device vs strongly-ordered） | 静态二进制不可判（Runner Findings §10） | M2 用 `devm_ioremap` + 两次 32-bit store 规避；若 CT210 实测回读失败，改用 `devm_ioremap_wc` 或 64-bit store |
| `gen_cfg(+0x30)` / `sch_cfg(+0x4c)` 是否为最小闭环必需 | 原厂会写，`drv_rnr_load_*` 本身不依赖（§10） | M2 不写；M6 视实测决定 |
| `RNR_REGS_CFG_CPU_WAKEUP_REG @ .rodata+0xe338` 与 `[base+4]` 的元数据关系 | 推测为 CLI 枚举用（§10） | 裸 MMIO 以反汇编 `str w1,[x2,#4]` 为准，M2 只读 `+0x4` |
| 7 份微码的实际功能分工（哪份是 GPON 下行、哪份是上行调度） | 静态不可判 | 直接照 `rdp_core_to_image_map` 逐槽写入，不做语义假设 |

---

## 8. 文件清单

| 文件 | 作用 |
|---|---|
| `openwrt_packages/bcm6856-gpon-runner/Makefile` | KernelPackage 定义，**无 AUTOLOAD**，PKG_LICENSE=GPL-2.0-only |
| `openwrt_packages/bcm6856-gpon-runner/src/Makefile` | `obj-m += bcm6856_gpon_runner.o` |
| `openwrt_packages/bcm6856-gpon-runner/src/bcm6856_gpon_runner.c` | 驱动本体：五重熔断 + Runner 14 核加载器 + pon0/GEM 骨架 + debugfs |
| `openwrt_packages/bcm6856-gpon-runner/files/gpon-runner-watch` | 只读快照/轮询控制台视图 |
| `docs/GPON_M2_Runner_GEM_Design.md` | 本文档 |
