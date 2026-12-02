# PMC / Runner 恢复路径（默认惰性）实现说明

> 目标：从本地 CFE 与 PMC 源码恢复真实调用序列，实现为**可验证、默认不触发上电写入**的 U-Boot bring-up 路径。
> 状态：只读审计部分**已实现并编译链接通过**；破坏性恢复路径**有意未实现**，由前置门禁拦住。

---

## 一、纠正了哪些前提错误

### 1.1 不应重跑 `pmc_init` / 重刷 PMC 固件

CFE 已经完成 PMC 启动并进入 **DQM 服务模式**，然后才链式加载 U-Boot。
U-Boot 再执行 `pmc_init` 会破坏这个已运行的服务状态。

**正确做法**：复用已在运行的 PMC，只对 RC 电源域做受控 `off → on`。

### 1.2 单独写 core0 微码不足以恢复 TX

CFE 加载的是**每个核各自的镜像**。仓库里只有 `fw_binary_0`（8192 字），
`fw_binary_1..7` 在 Broadcom 树里只有声明、没有实体。

只写 core0 → 其它核无镜像 → TX 依然不通，却已经扰动了正常工作的 PMC/电源域状态，
**比什么都不做更糟**。所以恢复路径必须拒绝。

### 1.3 原 `pmc_probe.c` 的三处实质性错误（已修正）

| 问题 | 原实现 | 修正 |
|---|---|---|
| `num_zones` 位偏移 | `(caps >> 16) & 0xf` | `caps & 0xff`（`BPCM.h` 明确定义 `num_zones:8` 在 bit[7:0]）|
| PMB 事务地址 | `dev + reg` 简单相加 | `(dev & 0xff) * num_regs + word_offset`，总线位在 `control[21:20]` |
| 盲写 4 个 zone 寄存器 | 每个域无条件写 | 默认**只读**；写入路径不存在 |

---

## 二、从源码恢复的关键事实

全部来自 `reverse_src/pmc6856/{pmc.h,BPCM.h}`。

### 2.1 PMB 寻址（`pmc.h` PmbBus）

```
PCMBUS_PHYS_BASE 0x83058600
Procmon.pmb      +0x20100     -> PmbBus
PmbBus.config    +0x0000      num_regs 在 [29:20]（mask 0x3ff）
PmbBus.keyhole[] +0x0110      每项 16 字节：ctrl / wr_data / mutex / rd_data
```

事务控制字：
```
control = START(31) | bus(21:20) | W/R(24) | address
address = (dev & 0xff) * num_regs + word_offset
状态位：BUSY(28) / SLAVE_ERR(29) / TIMEOUT(30)
```

`PMB_ADDR(bus, dev) = dev | (bus << 12)`。XRDP 及其 RC 域都在 **PMB bus 1**：
```
xrdp     = PMB_ADDR(1,10) = 0x100a
xrdp_rc0 = PMB_ADDR(1,11) = 0x100b
...
xrdp_rc5 = PMB_ADDR(1,16) = 0x1010
```

### 2.2 BPCM 寄存器索引

```
0  ID              1  CAPABILITIES    3  STATUS
4  CONTROL        32  ZONE0_CONTROL  （zone N 就是 32+N）
```

`BPCM_CAPABILITES_REG`：
```
num_zones[7:0]   num_sr_bits[15:8]   devType[19:16]
```

### 2.3 `BPCM_PWR_ZONE_N_CONTROL` 位域（上电语义核心）

| 位 | 字段 | 方向 |
|---|---|---|
| 0 | manual_clk_en | W |
| 1 | manual_reset_ctl | W |
| 3 | dpg_capable | R/O |
| 5:4 | manual_mem_pwr | W |
| 6 | manual_iso_ctl | W |
| 7 | manual_ctl | W |
| **8** | **dpg_ctl_en** | W |
| 9 | pwr_dn_req | W |
| **10** | **pwr_up_req** | W |
| **11** | **mem_pwr_ctl_en** | W |
| **12** | **blk_reset_assert** | W |
| 13 | mem_stby | W |
| 18:14 | pwr_cntl_state | R/O |
| 20 | pwr_off_state | R/O |
| 21 | pwr_on_state | R/O |
| 22 | pwr_good | R/O |
| 26 | reset_state | R/O |

**CFE 的 PowerOnDevice 不是写 `0xffffffff`**：它先读 `capabilities.num_zones`，
然后逐个 zone 读-改-写，只置位 `dpg_ctl_en` / `pwr_up_req` / `mem_pwr_ctl_en` /
`blk_reset_assert` 这四个控制位，保留其余位与所有 R/O 状态。

---

## 三、已实现的代码

### 3.1 `pmc_probe.c` — 只读 PMC/BPCM 探测

```
int  bcmbca_xrdp_pmc_probe(void);       /* 读 7 个域，全部 zone，无写入 */
int  bcmbca_pmc_domains_verified(void); /* 探测成功后才置位 */
int  bcmbca_rnr_microcode_complete(void);/* 当前恒返回 0（缺 1..7）*/
```

每个域输出：`id / caps / zones / devType / control`，以及每个 zone 的
`ctl / on / good / reset / st`。帧传输带 10000 次 BUSY 轮询与错误位检查。

### 3.2 `bcmbca_xrdp_rnr_recover.c` — 审计 + 门禁

```
void bcmbca_xrdp_rnr_audit(void);         /* 只读 */
int  bcmbca_xrdp_rnr_recovery_precheck(void);
int  bcmbca_xrdp_rnr_recover(void);       /* 门禁未过则拒绝 */
```

**审计内容**（`rnr_audit`）：对 8 个核的 `RNR_INST` 基址做「写-读回」探测，
报告 `mapped` / `nop_filled` / 首字，并汇总可写核数。这个探测会恢复原值。

实测预期（与既有档案一致）：
```
core0/1/2: mapped=0  nop_filled=1   ← 真实 SRAM，已锁
core3..7 : mapped=1，读回随机       ← 未映射总线回显（假象）
```

**门禁逻辑**（`recovery_precheck`）：
1. 微码完整性 → 不全则 `-EINVAL`
2. PMC 域已验证 → 未验证则 `-EAGAIN`
3. 两者都过才放行

**破坏性路径**：即使门禁通过，也只打印
`precheck passed but recovery sequence is not implemented` 并返回 `-ENOSYS`。
这是刻意留白——序列未经验证前不接硬件。

### 3.3 `bcmbca_xrdp_api.c` — 改为纯只读

原实现调用 `bcmbca_xrdp_rnr_bringup()` + `bcmbca_xrdp_tx_probe()`，
这两个符号的提供者已被移出构建。现改为：

```
bcmbca_xrdp_init()
  -> bcmbca_xrdp_pmc_probe()         只读
  -> bcmbca_xrdp_rnr_audit()         只读
  -> 打印 microcode_complete / domain_verified
bcmbca_xrdp_send() -> -ENOSYS        /* 不伪造成功，避免静默丢包 */
bcmbca_xrdp_recv() -> -ENOSYS
```

> `-ENOSYS` 而非假成功：让网络栈看到真实状态，而不是悄悄丢帧。

---

## 四、构建验证

```
u-boot.bin  371264 B
md5        58452270a83fe31a9c4d1638c491f407
```

导出符号：
```
T bcmbca_xrdp_pmc_probe          10028874
T bcmbca_pmc_domains_verified    10028a1c
T bcmbca_rnr_microcode_complete  10028a28
T bcmbca_xrdp_rnr_audit          10028a30
```

编译零警告（`-Werror` 生效）。镜像已拉到本地：
`uboot/net_port/u-boot-pmc-readonly.bin`

---

## 五、下一步（未做，需要前置条件）

破坏性恢复必须按以下顺序，任一步未经验证不得进硬件：

1. **补全微码集**：拿到 `fw_binary_1..7` 与 `fw_predict_0..7`
2. **验证 PMC 域状态**：只读探测确认 RC0..RC5 当前 `pwr_on=1 / pwr_good=1`
3. **受控 off→on**：对每个 RC 域读-改-写，先 `pwr_dn_req` 再 `pwr_up_req`，
   保留 R/O 位，每步轮询 `pwr_on_state`
4. **复位保持窗口内写全核微码**
5. **释放复位** → 重放完整 data_path 配置 → 验证 `egress` 计数器递增

在第 1、2 步完成前，第 3 步及之后不会实现。
