# PMB keyhole 打通与 RC 域上电实测（2026-12-03 续）

> 结论：**PMB 通道完全打通，7 个 XRDP BPCM 与全部 zone 可读写**。
> **Runner 核一直在运行**（PC_STS 持续变化），但 `RNR_INST` 仍写保护——
> 说明写保护不是电源/复位状态造成的，另有独立机制。

---

## 一、决定性 Bug 修正：keyhole 偏移重复加 0x0100

这是今天最关键的一次修正，由人工复核代码发现。

### 错误

```c
#define PROC_MON_PHYS_BASE  0xffb20000UL
#define PMB_OFFSET          0x0100UL
#define PMB_BASE            (PROC_MON_PHYS_BASE + PMB_OFFSET)   /* 0xffb20100 */
#define PMB_KEYHOLE_CTRL    (PMB_BASE + 0x0110UL)               /* 错！*/
```

`PMB_BASE` **已经包含** `PMB_OFFSET(0x0100)`，再加 `0x0110` 就变成 `0xffb20210`
——一个未实装地址，读回 `0x02020202`，写入被静默吞掉。

### 修正

```c
/*
 * PmbBus.keyhole[] 在 PMB 结构里是 +0x0110，但 PMB_BASE 已含 0x0100，
 * 所以从 PMB_BASE 起只偏移 +0x0010。
 */
#define PMB_KEYHOLE_CTRL    (PMB_BASE + 0x0010UL)   /* 0xffb20110 */
#define PMB_KEYHOLE_WR      (PMB_BASE + 0x0014UL)   /* 0xffb20114 */
#define PMB_KEYHOLE_MUTEX   (PMB_BASE + 0x0018UL)   /* 0xffb20118 */
#define PMB_KEYHOLE_RD      (PMB_BASE + 0x001cUL)   /* 0xffb2011c */
```

### 验证

修复前：
```
wrote=80100a21  readback=02020202   <- 完全错地址
```

修复后：
```
wrote=80100a00  readback=10100a00   <- START(31) 已被硬件清零，事务完成
```

---

## 二、第二个修正：START 位自清零导致误判

初始校验逻辑把 `readback` 与 `wrote` 全等比较，但 **START(31) 是自清零位**，
硬件接受请求后立即清零，所以永远不等。

修正为：忽略 `START` 与 `BUSY`，只把 `TIMEOUT(30)` / `SLAVE_ERR(29)` 当失败。

```c
if ((check & ~(PMC_PMBM_START | PMC_PMBM_BUSY)) !=
    (ctrl  & ~(PMC_PMBM_START | PMC_PMBM_BUSY)))
        return -EIO;
if (check & (PMC_PMBM_TIMEOUT | PMC_PMBM_SLAVE_ERR))
        return -EIO;
```

---

## 三、7 个 XRDP BPCM 完整实测（C 代码读出，与手动一致）

```
PMC: PMB base=ffb20100 config=10003f14 num_regs=256

PMC: xrdp      dev=100a id=0410100a caps=00001203 zones=3 ctrl=00000000
PMC:   zone0 ctl=2c001920 on=0 good=0 reset=1 st=0
PMC:   zone1 ctl=44444400 on=0 good=1 reset=0 st=17
PMC:   zone2 ctl=44431112 on=0 good=1 reset=1 st=12

PMC: xrdp_rc0  dev=100b id=0410100b caps=00000201 zones=1 ctrl=00000000
PMC:   zone0 ctl=2c001920 on=0 good=0 reset=1 st=0
PMC: xrdp_rc1  dev=100c ... zone0 ctl=2c001920
PMC: xrdp_rc2  dev=100d ... zone0 ctl=2c001920
PMC: xrdp_rc3  dev=100e ... zone0 ctl=2c001920
PMC: xrdp_rc4  dev=100f ... zone0 ctl=2c001920
PMC: xrdp_rc5  dev=1010 ... zone0 ctl=2c001920
```

`id` 低字节 = PMB 设备号，全部匹配；`caps[7:0]` 的 zone 数与实读一致。

### zone0 = 0x2c001920 语义

| 位 | 字段 | 值 |
|---|---|---|
| 8 | dpg_ctl_en | 1 |
| 10 | pwr_up_req | 0 |
| 11 | mem_pwr_ctl_en | 1 |
| 12 | blk_reset_assert | 1 |
| 21 | pwr_on_state | 0 |
| 22 | pwr_good | 0 |
| 26 | reset_state | 1 |

### zone1 / zone2（仅 xrdp 有）

```
zone1 = 0x44444400  good=1 reset=0 st=17
zone2 = 0x44431112  good=1 reset=1 st=12
```

这两个 zone 的 `pwr_good=1`，说明 xrdp 主域的部分子电源是起来的。

---

## 四、pwr_up_req 试探结果（rc0）

### 4.1 只置 pwr_up_req（保持 reset）

```
original = 2c001920
writing  = 2c001d20      (bit10 set)
after    = 2c001d20      写入保持住了
on=0 good=0 rst=1 state=0
RESULT=no-change
```

**写入了，但 `pwr_on_state` 不变。**

### 4.2 置 pwr_up_req 并释放 blk_reset_assert

```
写入 2c000d20 (bit12 清, bit10 置)
读回 2c000d20            写入成功
pwr_on_state 仍为 0
RNR_INST core0 mapped=0  写保护依然存在
```

**释放复位也没解锁 RNR_INST。**

---

## 五、最重要的新发现：Runner 核一直在运行

`PC_STS`（`0x82d0005c`，Runner 程序计数器）连续采样：

```
000013cd
00001936
000001f2
00000884
00001f6c
00000ec
00000dc2
00001e3c
000009d9
```

**每次都不一样 → Runner core0 正在执行微码。**

这直接推翻之前的假设「RNR_INST 是 NOP 所以 Runner 没在跑」。

### 修正后的完整图景

```
CFE 已经：
  - 加载全部核的微码
  - 启动 Runner（PC 在跑）
  - 建好 ring、跑通 access_log

RNR_INST 不可写的真正原因：
  - 不是"没加载微码"
  - 不是"电源没上"（PC 在跑就说明上电了）
  - 不是"复位没释放"
  => 是 CPU 侧对该 SRAM 的写访问被硬件屏蔽（只允许 Runner 自身取指）
```

结合 8 核探测：
```
core0/1/2: 读得出 NOP(000000fc)，写不进   <- 真实 SRAM，写保护
core3..7 : "可写"但读回随机               <- 未映射总线回显
```

`core0` 读回 `000000fc` 但 PC 在执行 —— 说明 **CPU 读到的 NOP 是掩码后的视图**，
不是 Runner 实际执行的指令内容。

---

## 六、结论与方向修正

### 已确认

1. PMB keyhole 完全可用（读+写），7 个域全部可访问
2. `pwr_up_req` 写入有效，但 `pwr_on_state` 不跟随
3. 释放 `blk_reset_assert` 不影响 `RNR_INST` 可写性
4. **Runner 一直在运行**，`RNR_INST` 的 CPU 侧写保护是独立机制

### 方向修正

原计划「上电 → 灌微码 → 释放复位 → 收发」这条路径**不成立**，因为：
- Runner 本来就在跑，不需要重新上电
- 微码本来就在里面，不需要重新灌
- `RNR_INST` 的写保护不是这三步能解除的

### 新的追问方向

TX 不通的真实原因需要重新审视。既然 Runner 在跑、微码在、ring 建好了，
问题可能在：

1. **BBH_TX 的配置**（`0x82d90028 SBPMCFG` 是硬件自治的，之前测过写不进）
2. **TX 描述符格式**（我们用的 CFE feed ring 大端格式，可能字段含义仍不对）
3. **egress 计数器位置**（之前认为在 `core0+0x2a78`，可能看错）
4. **端口未激活**（CFE 日志 `No active ports`，之后才 `Port 0: Link Up`）

特别是第 4 点：CFE 建 ring 时是 `No active ports`，之后才 link up。
如果 runner 的端口表没更新，TX 会一直无反应。

---

## 七、代码与镜像

```
u-boot.bin (ub-v5)  md5=f069e8debb11bb4995622517e973bc79
```

包含：
- keyhole 偏移修正（+0x0010/+0x0014/+0x0018/+0x001c）
- START 自清零校验
- `pmcprobe` / `pmcreg` / `pmczone` / `pmcpower [dev] [cycles] [release]` / `pmcrestore` / `pmctrace` / `rnraudit`
- `pwr_up_req` 试探（含 release_reset 选项，默认不释放）
- 原值 journal + restore

---

## 八、下一步建议

1. **先查 `No active ports` 与端口表**：
   CFE 在 `No active ports` 之后才 link up。检查 Runner 的端口配置寄存器
   （`BBH` / `UNIMAC` 相关），确认 port 0 是否已加入 runner 的转发表。
2. **重新审视 TX 描述符格式**：用 `PC_STS` 追 Runner 正在执行的微码段，
   反推它期望的描述符布局。
3. **检查 egress 计数器真实位置**：扫描 `0x82c00000-0x82d00000` 内
   随 ping 尝试而变化的计数器。
4. 暂不再尝试「重新上电/灌微码」路径。
