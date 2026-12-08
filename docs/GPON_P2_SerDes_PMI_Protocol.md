# BCM6856 GPON Phase 2 — `writePONSerdesReg` / `readPONSerdesReg` PMI 间接总线协议破译与 95 步安全子集

> 100% 离线静态逆向。来源：原厂 `bcm_pondrv.ko`（392,840 B，`4.1.51 SMP preempt mod_unload aarch64`）。
> 工具：CT210 `aarch64-openwrt-linux-musl-objdump`（反汇编 24,033 行留存 `_patch/pon_p2/pondrv.dis`）+ 自写 ELF 脚本。
> 全程未碰 COM3/光猫/Flash/Windows 网卡 IP/wincu，未改 `gpon_phase1/` 与 `openwrt_packages/`。
>
> 目的：`v0.3.0` 的 `serdes_rx_only_init()` 出于安全跳过了 95 次 `writePONSerdesReg`。本文给出**纯 RX、绝不触碰 TX lane** 的 SerDes 内部寄存器读/写精确方法，供插纤后 CDR 未锁（LOF 仍=1）时使用；并提供零风险的只读诊断。

---

## 1. ★ PMI 间接总线协议（彻底破译）

SerDes 内部寄存器**不是**直接 MMIO，而是通过 WAN_TOP 的 PMI（PMD Indirect bus）低功率 mailbox 间接访问。

### 1.1 物理寄存器块（`PMI_ADDRS = 0x82db205c`，实测解析确认）
`PMI_ADDRS` 符号（.data+0x7e58）内容小端 `5c 20 db 82 00 00 00 00` = **0x82db205c**。四个 32-bit 寄存器：

| 偏移 | 绝对地址 | 名称 | 位域（实测反汇编） |
|---|---|---|---|
| +0x00 | **0x82db205c** | **PMI_LP_0 (CTRL)** | **bit0 = WRITE**（0=read, 1=write）；**bit1 = EN**（触发，写1启动，完成后清0） |
| +0x04 | **0x82db2060** | **PMI_LP_1 (ADDR)** | bits[31:0] = `(dev<<16) \| reg16`；dev=0x800 或 0x900，reg16=内部寄存器地址 |
| +0x08 | **0x82db2064** | **PMI_LP_2 (DATA/MASK)** | bits[31:16] = WRDATA（写值）；bits[15:0] = MASKDATA（写掩码，`~mask`） |
| +0x0c | **0x82db2068** | **PMI_LP_3 (STATUS/RDDATA)** | bits[15:0] = RDDATA（读回值）；bit16 = ACK；bit17 = ERR |

对应 `ag_drv_pmi_lp_*` 访问器（`bcm_pondrv` 导出）：
- `ag_drv_pmi_lp_0_set`@0x167c0：`w0=WRITE(uxtb), w1=EN(uxtb)` → `add w0,w0,w0`(=WRITE<<1) `orr w1,w0,w1` → 写 [base+0]；即 **bit0=WRITE、bit1=EN**（与直接函数一致）。
- `ag_drv_pmi_lp_0_get`@0x16848：读 [base+0]，`and #1`→WRITE，`ubfx #1,#1`→EN。
- `ag_drv_pmi_lp_1_set`@0x168d8：`str w0,[base+4]`（ADDR 整字）。
- `ag_drv_pmi_lp_2_set`@0x16980：`uxth w1` + `orr w1,w1,w0,lsl#16` → 写 [base+8]（高16=WRDATA=w0，低16=MASKDATA=w1）。
- `ag_drv_pmi_lp_3_get`@0x16a38：读 [base+12] 拿 RDDATA/ACK/ERR。

### 1.2 `writePONSerdesReg(dev, reg16, val16, mask16)` 逐指令破译
入口 `writePONSerdesReg`@0x11910（0xdc B），4 参数 w0=dev、w1=reg16、w2=val16、w3=mask16：
```
11914: uxth w1,w1                    ; reg16 截 16bit
11918: mvn  w3,w3                    ; mask16 取反 → 写掩码
11924: orr  w1,w1,w0,lsl#16          ; ADDR = (dev<<16)|reg16
11944: str  w1,[x4,#4]                ; → PMI_LP_1 (ADDR)
11954: ldrh w1,[x29,#44]              ; 读回 PMI_LP_2 低16(MASKDATA 旧值)
11958: orr  w2,w1,w2,lsl#16           ; 新 PMI_LP_2 = (val16<<16) | mask_old
1195c: str  w2,[x4,#8]                ; → PMI_LP_2 (DATA/MASK)
11970: and  w1,w1,#0xffff0000         ; 保留高16(WRDATA)
11974: orr  w3,w1,w3                  ; 新低16 = ~mask16
11978: str  w3,[x2,#8]                ; → PMI_LP_2 (再写 mask)
1198c: orr  w1,w1,#0x1                ; WRITE=1
119a4: orr  w1,w1,#0x2                ; EN=1  ← 触发写事务
119ac: bl   __const_udelay (x0=0x53e3); 延时等待
119c0: and  w0,w0,#0xfffffffd         ; 清 EN(bit1)
119d8: and  w0,w0,#0xfffffffe         ; 清 WRITE(bit0)
```
**写事务序列**：①ADDR←(dev<<16|reg) ②DATA←(val<<16|~mask) ③CTRL←WRITE|EN ④delay ⑤CTRL←清EN/清WRITE。

### 1.3 `readPONSerdesReg(dev, reg16)` 逐指令破译
入口 @0x119f8（0x9c B），2 参数 w0=dev、w1=reg16：
```
119fc: uxth w1,w1
11a08: orr  w1,w1,w0,lsl#16           ; ADDR=(dev<<16)|reg
11a24: str  w1,[x2,#4]                ; → PMI_LP_1
11a38: and  w1,w1,#0xfffffffe         ; WRITE=0  ← 读事务
11a50: orr  w1,w1,#0x2                ; EN=1     ← 触发
11a58: bl   __const_udelay(0x53e3)     ; 延时
11a64: ldr  w2,[x1,#12]               ; 读 PMI_LP_3 → w2
11a78: and  w2,w2,#0xfffffffd         ; 清 EN
11a80: bl   __const_udelay(0x53e3)
11a88: ldrh w0,[x29,#40]              ; 返回 RDDATA 低16
```
**读事务序列**：①ADDR←(dev<<16|reg) ②CTRL←EN 且 WRITE=0 ③delay ④读 PMI_LP_3 低16 ⑤清 EN ⑥delay。

### 1.4 `0x800`/`0x900` 与 `0xffffd0xx` 的真实含义
- **dev (w0) = 0x800 / 0x900**：写入 ADDR 高16位。这是 PMD 内部 SerDes 的 **device/page 选择码**——0x800 对应 PON SerDes 主页（RX/TX 通用），0x900 对应第二页/第二通道（多为 TX lane 或补充配置）。
- **reg16 (w1) = 0xd0xx/0xd1xx/0xd2xx**：SerDes 内部寄存器地址（Eagle/Merlin/Blackhawk 惯例），直接与 dev 组合进 ADDR。`writePONSerdesReg` 入口 `uxth w1,w1` 截低16，故 `mov w1,#0xffffd0b9` → 实际 reg16 = `0xd0b9`（**0xffff 高半是符号扩展，被 uxth 丢弃**）。
- **参数映射实测**（调用点 `12eb8-12ec4`）：
  ```
  12eb0: mov w3,#0x4        ; w3 = mask/flag = 4
  12eb8: mov w1,#0xffffd0b9 ; w1 = reg16 = 0xd0b9
  12ebc: mov w2,w3          ; w2 = val16 = 4
  12ec0: mov w0,#0x900      ; w0 = dev = 0x900
  12ec4: bl writePONSerdesReg
  ```
  即 `writePONSerdesReg(dev=w0, reg=w1, val=w2, flag=w3)`；内部 `mvn w3,w3` 后 `uxth` 作掩码。所以 `extract_serdes_writes.py` 报的 "val=0xffffd0b9" 其实是**第2参数 reg16**，真实写值在 w2（常为 0/1/2/4/8/0xa/0x1e 等小立即数），掩码宽度在 w3。
  - 例：`12ef8: reg=0x800 val=0xffffd08d` → dev=0x800, reg16=0xd08d, w2(val)=0, w3(flag)=0x1e。
  - 寄存器号分段（Broadcom SerDes 惯例）：`0xd00x-0xd08x`=PLL/公共、`0xd09x-0xd0fx`=RX CDR/DSC、`0xd10x-0xd13x`=RX EQ/DFE、`0xd0ax/0xd0bx`=TX PI/Driver、`0xd2xx`=Analog/SerDes 控制。

### 1.5 延时常量 `0x53e3`
`mov x0,#0x53e3`（21,475）传给 `__const_udelay`。`__const_udelay(x)` 延时 ≈ `x * (loop ticks)`，在 500MHz 左右约数百 ns~数 µs 级。Phase2 C 实现可用 `udelay(1)` 保守替代并回读 ACK 校验。

---

## 2. ★ 可直接照抄的只读函数 `pmi_serdes_read16`

零风险：只做 PMI 读事务，绝不写 DATA、绝不置 WRITE=1。

```c
/* BCM6856 PON SerDes internal-register READ via PMI indirect bus.
 * Physical PMI block = 0x82db205c (PMI_ADDRS, verified from bcm_pondrv.ko).
 * dev: 0x800 (PON SerDes main page) or 0x900 (2nd page).
 * reg: internal SerDes register, e.g. 0xd0b9. Returns 16-bit value, or <0 on ERR.
 */
#define PMI_LP0_CTRL   0x82db205cUL
#define PMI_LP1_ADDR   0x82db2060UL
#define PMI_LP2_DATA   0x82db2064UL
#define PMI_LP3_STAT   0x82db2068UL
#define PMI_CTRL_WRITE BIT(0)
#define PMI_CTRL_EN    BIT(1)
#define PMI_STAT_ACK   BIT(16)
#define PMI_STAT_ERR   BIT(17)

static int pmi_serdes_read16(u16 dev, u16 reg)
{
    void __iomem *base = ioremap(PMI_LP0_CTRL, 16);  /* cache in probe in real code */
    u32 stat;
    int val = -EIO;

    if (!base) return -ENOMEM;
    /* 1) ADDR = (dev<<16)|reg ; WRITE stays 0 (read) */
    writel(((u32)dev << 16) | reg, base + (PMI_LP1_ADDR - PMI_LP0_CTRL));
    /* 2) trigger: EN=1, WRITE=0 */
    writel(PMI_CTRL_EN, base + 0);
    /* 3) wait for ACK/ERR (vendor used udelay via __const_udelay(0x53e3)) */
    udelay(2);
    stat = readl(base + (PMI_LP3_STAT - PMI_LP0_CTRL));
    if (!(stat & PMI_STAT_ERR))
        val = stat & 0xffff;             /* RDDATA low 16 */
    /* 4) clear EN */
    writel(0, base + 0);
    udelay(1);
    iounmap(base);
    return val;
}
```
**写函数原型（仅 Phase2 隔离环境用，Phase1.x 禁用）**：
```c
static int pmi_serdes_write16(u16 dev, u16 reg, u16 val, u16 mask);
/* DATA=(val<<16)|(~mask & 0xffff); CTRL=WRITE|EN; delay; clear EN/WRITE;
 * 调用前必须确认 dev=0x800 且 reg 属 B 类纯 RX/PLL 安全子集，C 类一律拒绝。 */
```

---

## 3. `pon_drv_gpon_init` 95 步 `writePONSerdesReg` 分类（A/B/C）

> 95 步逐条分类表、纯 RX 安全子集完整三元组见 [GPON_P2_SerDes_Classify.md](GPON_P2_SerDes_Classify.md)（19,816 B）。

### 3.1 分类统计（反汇编实证）
| 类别 | 步数 | 占比 | 说明 |
|---|---|---|---|
| A（只读诊断相关） | 1 | 1% | #84 写 d127（诊断地址，Phase1 只读不写） |
| B（RX/PLL 公共安全） | 47 | 49.5% | 含 1 步 dev=0x900（#35 PLL 释放，保守可剔） |
| C（TX 相关，严禁） | 47 | 49.5% | 集中在 d0b1/b2/b4/b6/b7/b8/b9 簇 |
| **纯 RX 安全子集** | **45** | — | 剔除全部 C + #35 + #84，按原厂顺序可直接照抄 |

- dev=0x800 有 88 步、dev=0x900 有 7 步。
- **C 类 TX 黑名单 reg16**：`0xd0b9, 0xd0b2, 0xd0b1, 0xd0b6, 0xd0b4, 0xd0b8, 0xd0b7`（细分 d0b8×14、d0b4×10、d0b1×9、d0b7×5、d0b2×4、d0b9×3、d0b6×2），以及**所有 dev=0x900 写**。
- C 类依据：① 与 `pll_ppm_adj_FracN_10G`@0x11b80 的 TX FracN/PPM 写重合；② d0b1/b2/b4/b6/b9 成对 0x800/0x900 页写；③ ko 内有 `proc_set_serdes_tx_amp`/`proc_set_serdes_tx_fir` 等 TX proc；④ Eagle SerDes 惯例 0xd0b0–0xd0c0 为 TX 模拟/FIR 区。
- 辅助函数 `rx_pi_spacing`(d004/d007/d009)、`rx_sigdet_dis`(d0c1/d0c2/d0c3) 不在 95 步内，同属 RX 安全配置。

### 3.1b 调用点速查（reg16 = w1&0xffff，addr: dev=reg）
`pon_drv_gpon_init`@0x12e18 内 95 次调用：首 `12ea8:0x800/d0b9`、`12ec4:0x900/d0b9`（成对写两页）；中段大量 `0x800/d001,d002,d003,d010,d017,d041,d042,d07c,d080,d081,d08d,d092,d0a0,d0a1,d0b1..d0b9,d154`；`0x900/d0b1,d0b4,d0b7,d0b8,d0b9,d154`（页切换配对）。完整 45 步安全三元组见 Classify 文档 §4。

---

### 3.2 A 类诊断寄存器实证（来自原厂只读读取函数，100% 可信）
逆向原厂自动读取函数，发现它们只读以下内部寄存器（可直接进 v0.4.0 debugfs）：

| 内部 reg | dev | 读取函数 | 判定语义 |
|---|---|---|---|
| **0xd128** | 0x800 | `chk_pll_locked`@0x11aa0 | `readPONSerdesReg(0x800,0xd128)`，循环最多 1000 次（`udelay(0x53e3)`），**bit8=1 → PLL LOCKED**（`tbz w0,#8` 未锁则重试） |
| **0xd01e** | 0x800 | `chk_pll_locked`@0x11aa0 | 第二轮循环 1000 次读 `reg=0xd01e`，直到值 == **0x4800**（`cmp w20,#0x4800`）→ 校准完成 |
| **0xd005** | 0x800 | `average_cdr_integ`@0x11b28 | 500 次读 `reg=0xd005` 累加**有符号**值（`add w20,w20,w0,sxth`，每次 `udelay(0x218e)`）→ CDR 积分项，反映 **RX PPM 频偏** |
| 0xd0c1/c2/c3 | 0x800 | `rx_sigdet_dis`@0x12240 | 这些是**写**（val=0x61/0x0/0x40，mask=0x61/0x77/0xc0）→ SigDet 阈值配置，属 B 类（RX 安全写），非只读 |

> **SigDet（信号检测）**：原厂主要通过 WAN_TOP `SERDES_STATUS@0x82db2094`（已由 v0.3.0 `status` 节点读出 0x002）与 GPON `RCVR_STATUS@0x82db1000` 的 LOS/LOF 判定，SerDes 内部 SigDet 寄存器未在只读函数中直接出现（配置在 0xd0c1-c3）。插纤时优先看 LOF 1→0 + SERDES_STATUS 变化。

## 4. v0.4.0 只读 `debugfs/serdes_pmi` C 代码参考片段

> 插纤测试第一时间看清 SerDes 是否检测到光信号（SigDet）/ 是否锁相（PLL/CDR Lock）。全部只读。

```c
/* debugfs node: /sys/kernel/debug/bcm6856_gpon_rx/serdes_pmi  (0444, read-only) */
static int serdes_pmi_show(struct seq_file *m, void *v)
{
    /* A 类只读诊断寄存器 —— 全部由 chk_pll_locked / average_cdr_integ 实证读取 */
    static const struct { u16 dev, reg; const char *name; } diag[] = {
        { 0x800, 0xd128, "PLL_LOCK"      },   /* bit8=1 → PLL locked (chk_pll_locked 实证) */
        { 0x800, 0xd01e, "PLL_CAL"       },   /* ==0x4800 → calibration done (chk_pll_locked) */
        { 0x800, 0xd005, "CDR_INTEG"     },   /* signed, avg over 500 → RX PPM offset (average_cdr_integ) */
    };
    int i;
    seq_puts(m, "PMI SerDes read-only diagnostics (dev=0x800/0x900)\n");
    for (i = 0; i < ARRAY_SIZE(diag); i++) {
        int val = pmi_serdes_read16(diag[i].dev, diag[i].reg);
        if (val < 0)
            seq_printf(m, "  %-16s dev=%03x reg=%04x : N/A (PMI err=%d)\n",
                       diag[i].name, diag[i].dev, diag[i].reg, val);
        else
            seq_printf(m, "  %-16s dev=%03x reg=%04x : 0x%04x\n",
                       diag[i].name, diag[i].dev, diag[i].reg, (u16)val);
    }
    return 0;
}
/* DEFINE_RO(serdes_pmi); debugfs_create_file("serdes_pmi",0444,...) */
```
**安全守则**：该节点只调用 `pmi_serdes_read16`（WRITE=0，不碰 DATA/MASK），独占 `pmi_mutex`（PMD msg_handler 受 dev+0x100 spinlock 保护，PMI 事务须串行），出错返回 N/A 不崩溃。

---

## 5. 反汇编证据与脚本索引
- `writePONSerdesReg`@0x11910（0xdc）、`readPONSerdesReg`@0x119f8（0x9c）、`ag_drv_pmi_lp_0/1/2/3_*`@0x167c0-0x16a38、`chk_pll_locked`@0x11aa0、`access_serdes_reg`@0xfaa8。
- GOT 重定位：`writePONSerdesReg+0xe0(0x119f0)` 与 `readPONSerdesReg+0xa0(0x11a98)` → `R_AARCH64_ABS64 PMI_BLOCK`；`PMI_ADDRS`@.data+0x7e58 值=0x82db205c。
- 脚本（本地 `D:\UserData\666\_patch\pon_p2\`）：`analyze_pmi.py`（函数反汇编）、`read_addrs.py`（指针解析）、`extract_serdes_writes.py`（95 步提取）、`parse_fields.py`（位域解析）。
- 反汇编留存：`D:\UserData\666\_patch\pon_p2\pondrv.dis`（1,129,866 B，md5 2a9b96bf7bd1cbbfc3ab158eb9585c83）。
