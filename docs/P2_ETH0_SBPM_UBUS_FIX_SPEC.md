# P2：冷启 eth0 —— SBPM 缓冲池 / UBUS / Runner 最小冷启补丁规格

> 时间：2026-12-15 · **纯离线专项**（文件读取 + grep，零上机、零 COM3、零光猫、零 CT210 编译、零 git commit）
> 前置：`docs/P2_ETH0_COLDBOOT_DISASM.md`（反汇编取证报告，本文为其 SBPM/UBUS 细化）
> 证据等级：**[源码实证]** = GPL 源码/头文件明确定义；**[反汇编实证]** = rdpa.ko `objdump` 指令行支撑；**[实测]** = 真机日志/dmesg；**[推断]** = 依据惯例推理，未实证
> 红线：不改驱动源码、不编译、不 commit、不碰 COM3 / 光猫 / mtd / 槽位 / GPON TX 五重熔断

---

## 0. 结论（结论前置）

1. **SBPM 的物理基址、寄存器偏移、低层读写函数，在 GPL 源码里 100% 定位到**（`hardware/bcm6856_src/xrdp/rdp_drv_sbpm.c`、`rdd_data_structures.h`）。BCM6856：`SBPM_ADDRS=0x82d99000`、`PSRAM_MEM_ADDRS=0x82600000`、`SBPM_MAX_BUFFER_NUMBER=0x7FF`（2047 个 BN + 1）。**任务 1 的地址层已完成**。

2. **`drv_sbpm_init` / `regs_init_free_list` 的顶层函数体不在 GPL 源码里**——入口是闭源 BDMF 层的 `fi_bl_drv_sbpm_init()`（`data_path_init.c:1213`），GPL 树只留下低层 `_ag_drv_sbpm_regs_*`。**精确的空闲链表写入值靠 rdpa.ko 反汇编 recovered**：`init_free_list_set @0x10d5c0` → `[base+0x00]=(dir<<31)|(bn<<14)|(grp<<30)|core`，参数 `(0,0x7ff,0,0)` → `0x01FFC000`，硬件自置 bit31 → 读回 `0x81FFC000`。

3. **`BN_ALLOC_RPLY` 恒 0 的根因，历史已经从"PSRAM 控制窗未映射"推进到更精确的机制层**：不是 SBPM 空闲链表没写（写落地了，`0x01FFC000→0x81FFC000`），而是**回复所经的 UBUS/DQM 路由未使能与 QM UBUS 从端口参数位置搞错**。真正的 QM UBUS 参数在 `0x82d04000`（`drv_qm_init` 内部），不是 v2.1.8–v2.2.3 反复试的 `0x82d98000/+0x14/+0x18`（后者是 UBUS 路由根，写坏即全盘 `deadbeaf`，已证伪）。

4. **CFE/uboot 的最小 ETH 冷启数据面 = `data_path_init()` 一个函数**（`data_path_init.c:1747-1808`）+ `data_path_go()`（`:1810-1826`）。顺序固定：Runner 清零/微码 → IH → SBPM → BPM → BBH(EMAC0/1) → DMA/SDMA → basic runner params → runner enable + source-port enable。**FPM/SBPM 只占其中两步，且 BCM6856 的 FPM 池 CFE 已设好（`GLOBAL_CFG=00010000`, pool1_en=1），实际只需补 SBPM**。

5. **但要如实说清**：`P2_ETH0_COLDBOOT_DISASM.md` 第 119 轮已定论——原厂数据面走 `rdpa/BDMF` 闭源对象模型（`rdpa_cpu_send_sysb`/`bdmf_*`），自研 mainline 驱动直读 CFE 遗留 ring + hrtimer 轮询，**根本不是同一抽象层**。所以"抄一组裸寄存器让 eth0 冷启即通"对**整个数据面**已证伪；但对 **SBPM 这个子块**，寄存器序列是可编码、可单变量验证的。本文据此给出**分层补丁规格**：先只读坐实，再单变量补 SBPM，最后才谈架构级 ring。

6. **最小可行补丁方案（本轮不实施）**：路径 ① 只读快照 → 路径 ② 单变量补 SBPM free-list（字节写触发分配）→ 判据 `BN_ALLOC_RPLY!=0`；UBUS 只**恢复** CFE 现值、绝不写 `0x82d98000/+0x14/+0x18`。详见 §4。

---

## 1. 取证材料盘点

| 材料 | 路径 | 用途 | 等级 |
|---|---|---|---|
| SBPM 低层驱动（GPL，两份同构） | `hardware/bcm6856_src/xrdp/rdp_drv_sbpm.c`；`uboot/net_port/drivers/net/bcmbca/xrdp/rdp_drv_sbpm.c` | 寄存器偏移 + alloc/free/connect 序列 | [源码实证] |
| BCM6856 地址宏 | `hardware/bcm6856_src/xrdp/rdd_data_structures.h:23-55` | SBPM/PSRAM/RNR 物理基址 | [源码实证] |
| SBPM 顶层初始化参数 | `uboot/net_port/rdd_layer/data_path_init.c:166-172,1197-1215` | threshold/hysteresis/list_size/reply | [源码实证] |
| CFE/uboot 数据面主流程 | `uboot/net_port/rdd_layer/data_path_init.c:1747-1826` | 最小冷启初始化顺序 | [源码实证] |
| SBPM 反汇编取证 | `docs/M1_V222_RDPA_STATIC_RE.md:70-112`；`docs/M1_V219_BLOCKER.md:24-48` | init_free_list 位域、RPLY 恒 0 分析 | [反汇编实证] |
| 字节写触发分配 | `docs/UBoot网卡问题完整档案.md:93-118` | writeb(1)→rply=800080cf | [实测] |
| UBUS 证伪链 | `docs/M1_V220_V221_RESULT.md:74-112`；`docs/M1_V222_RESULT.md:67-87`；`docs/M1_V223_RESULT.md:42-71` | DQM 路由根因与写坏后果 | [实测] |

---

## 2. 任务 1：SBPM 缓冲池初始化精确定位

### 2.1 物理基址与容量 [源码实证：`rdd_data_structures.h:31-55`]

```c
/* CONFIG_BCM6856 分支，:44-47 */
#define SBPM_ADDRS                0x82d99000     /* SBPM 寄存器块 */
#define PSRAM_MEM_ADDRS           0x82600000     /* buffer 数据本体（pool） */
#define SBPM_MAX_BUFFER_NUMBER    0x7FF          /* BN 上限 = 2047，+1 = 2048 buffer */
```
- `RNR_REGS_ADDR_CORE0 = 0x82d00000`（`:24`）—— Runner 寄存器，UBUS VPB 窗口指向它。
- `xrdp_data_path_init()`（`:177-186`）= `access_log_restore(init_data)`，即 CFE 用一张 1132 条寄存器元组表初始化整个 XRDP；SBPM 的 `init_free_list` 由后续的 `fi_bl_drv_sbpm_init` 补上，**不在 init_data 表里**。

### 2.2 SBPM 寄存器全映射（带源码行号）[源码实证：`rdp_drv_sbpm.c`]

基址 `SB = 0x82d99000`：

| 偏移 | 寄存器 | 写入值/位域 | 源码行号 |
|---|---|---|---|
| `+0x00` | `REGS_INIT_FREE_LIST` | `(dir<<31)\|(bn_last<<14)\|(grp<<30)\|core` | 反汇编 `0x10d5c0`（见 §2.3），GPL 无顶层函数 |
| `+0x04` | `BN_ALLOC` | `sa<<14`（sa≤0x3f，实际 sa=30）；**字节写 1 触发单次分配** | `:33-36`、`M1_V222_RE:79-80`、`UBoot档案:95-107` |
| `+0x08` | `BN_ALLOC_RPLY` | 读：`[0]valid [16:1]bn [31]rdy` | `:63-72` |
| `+0x1c` | `BN_CONNECT` | `bn\|(ack<<14)\|(wr<<15)\|(pointed_bn<<16)` | `:38-43` |
| `+0x20` | `BN_CONNECT_RPLY` | 读：`[0]ack [30]busy [31]rdy` | `:74-83` |
| `+0x24` | `GET_NEXT` | `writeb/writel(bn)` | `:28-31` |
| `+0x28` | `GET_NEXT_RPLY` | 读：`[0]valid [15]null [14:1]bn [23:16]mcnt [30]busy` | `:95-105` |
| `+0x38` | `BN_FREE_WITHOUT_CONTXT` | `head_bn\|(sa<<14)\|(ack<<31)`，sa=`HEADROOM_SIZE=18` | `:45-50` |
| `+0x3c` | `BN_FREE_RPLY` | 读：`[0]free_ack [31]rdy` | `:52-61` |
| `+0x4c` | `GL_TRSH`（池上限/全局阈值） | 实测 `0x000a07ff` | `UBoot档案:103` |
| `+0x1a4` | `RADDR_DECODER`（BN→地址解码） | 实测 `0x00000000`（关闭） | `UBoot档案:104` |

常量 [源码实证：`rdp_drv_sbpm.c:12-26`]：`SBPM_BUF_SIZE=128`、`SBPM_MAX_NUM_OF_ITERS=1000`、`HEADROOM_SIZE=18`、`SBPM_INVALID_BUFFER_NUMBER=16383`。

> ⚠️ 命名空间冲突：`SBPM_BUF_SIZE=128`（GPL 驱动 copy 用）与实测数据面 FPM buffer `2048 B`（`UBoot档案:113-118`，`payload=FPM_BASE(0x1e000000)+idx*2048`）是两套操作：前者是 fixture 拷贝粒度，后者是硬件 BN→物理地址解码。**数据面寻址按后者**。

### 2.3 `regs_init_free_list` 精确写入序列 [反汇编实证]

顶层入口（闭源，函数体不在 GPL 树）：
```c
/* data_path_init.c:1197-1215 */
static void sbpm_drv_init(void) {
    sbpm_global_configuration.hysteresis = SBPM_DEFAULT_HYSTERESIS;  /* 0 */
    sbpm_global_configuration.threshold  = SBPM_DEFAULT_THRESHOLD;   /* 800 = 0x320 */
    for (i=0; i<ARRAY_LENGTH(ug_arr); i++) {
        ug_arr[i].hysteresis          = 0;
        ug_arr[i].threshold           = 800;
        ug_arr[i].exclusive_hysteresis= 0;
        ug_arr[i].exclusive_threshold = 800;
    }
    fi_bl_drv_sbpm_init(SBPM_BASE_ADDRESS /*0*/, SBPM_LIST_SIZE /*0x3FF*/,
                        SBPM_REPLY_ADDRESS /*闭源常量*/,
                        &sbpm_global_configuration, &sbpm_ug_configuration);
}
```
`SBPM_REPLY_ADDRESS` 定义在闭源 BDMF 头，GPL 树内**未定义**（grep 全树仅此一处引用）——标 **[待确认：闭源常量]**。

`fi_bl_drv_sbpm_init` 内部对空闲链表的写（rdpa.ko `.text+0x10d5c0`）：
```asm
10d5f8: lsl   w3, w3, #31            ; dir << 31
10d5fc: orr   w1, w3, w1, lsl #14    ; | (bn_last << 14)
10d600: orr   w2, w0, w2, lsl #30    ; | (grp << 30) | core
10d604: orr   w2, w1, w2
10d614: str   w2, [x1]               ; SBPM+0x00
```
- 参数 `(core=0, bn_last=0x7ff, group=0, dir=0)` → 写值 `0x01FFC000`（即归全部 2047 个 BN 入空闲表）。
- 调用点 `_data_path_init @0x74c5c`，紧跟 `bbh_tx_init @0x727c0`（调用点 `0x74c38`）之后。
- 原厂调用 **×2**（`ag_drv_sbpm_regs_init_free_list_set ×2`，`M1_V218_BREAKTHROUGH.md:132`）——推测分别对应两个 SBPM core / 两个 direction，**第二组参数待反汇编逐个 dump 确认**（标 [推断]）。

分配触发（两种口径，实测优先）：
- 软件 API [源码实证 `rdp_drv_sbpm.c:33-36`]：`writel(sa<<14, SB+0x04)`，`sa=30 → 0x000FC000`。
- 硬件实测 [实测 `UBoot档案:95-107`]：`writeb(1, SB+0x04)`（字节写）→ `rply=0x800080cf` → `BN=0x080cf` ✅ **这是唯一实测拿到非零回复的操作**。分配后轮询 `+0x08` 直到 `[31]rdy=1`。

BN→物理地址 [实测 `UBoot档案:112-118`]：`BN[18:11]=pool 号(16)`, `BN[10:0]=idx`, `payload=0x1e000000+idx*2048`。CFE 环与 SBPM 分配都用 pool 16。

### 2.4 `BN_ALLOC_RPLY` 恒 0 —— 根因链与证伪史

| 阶段 | 假设 | 证据 | 结论 |
|---|---|---|---|
| A | 空闲链表没初始化 | `arply=0`，`gnrply=0x4000`（CFE 静态值） | 部分对：补写 free-list `0x01FFC000→0x81FFC000` 落地，但 arply 仍 0（`M1_V220_V221:101-103`） |
| B | PSRAM 控制窗 `0x82d9a800` 未映射 | `.data 0x44500` 指向它 | 实测该窗 `+04..+1c` 全 `deadbeef`，非连续寄存器组，**放弃**（`M1_V222_RESULT:81-87`） |
| C | UBUS DQM 窗口禁用（`DQM=00000000/ffffffff`） | 厂商期望 `base=0x82180000/mask=0x0c000000`（`.rodata 0x10a68`） | 机制解释成立：回复经 DQM 路由返回，未使能则丢弃（`M1_V222_RESULT:67-79`） |
| D | 写 `0x82d98014/+0x18` 补 DQM | v2.2.3 尝试 | **证伪且严重回归**：整个 UBUS 失联，VPB/APB/MSTR/SBPM 全 `deadbeaf`，`swap_match 8/8→0/8`（`M1_V223:42-49`） |
| E | QM UBUS 参数写错位置 | `drv_qm_init` 反汇编 | **真因落点**：正确位置 `0x82d04000`（RNR+0x4000），不是 `0x82d98000`（`M1_V219:69,107`） |

**当前裁定**：`BN_ALLOC_RPLY=0` = 回复路径被 UBUS/QM 路由层拦截，非 SBPM 本体故障。SBPM 本体（free-list、alloc 写入）已验证可落地、字节写可拿到回复。

---

## 3. 任务 2：CFE / uboot 最小冷启数据面

### 3.1 权威初始化顺序 [源码实证：`data_path_init.c:1747-1826`]

```
data_path_init(pCfg):                        /* :1747 */
  :1760  f_initialize_bbh_dma_sdma_related_arrays()
  :1762  rdp_bpm_cfg_params_get()             /* 内存不足则直接 return ERROR */
  :1768  f_configure_runner()                 /* :1665-1714
                                                 rdd_init() 清零 Runner data/prog/context
                                                 rdd_load_microcode(B/C/D) + rdd_load_prediction
                                                 rdd_data_structures_init(ddr_pool/tables...) */
  :1780  rdd_runner_frequency_set(800)           /* DEFAULT_RUNNER_FREQ=800, :62 */
  :1783  f_ih_init()                          /* Ingress Handler */
  :1786  sbpm_drv_init()                      /* ★ SBPM 初始化（含 free-list） */
  :1789  bpm_drv_init()                       /* BPM（BCM6856 池已由 CFE 设好） */
  :1792  f_initialize_bbh_of_emac_port(EMAC_0/1)  /* ★ BBH RX/TX，:682-... */
  :1797  f_initialize_dma_sdma()
  :1800  f_initialize_basic_runner_parameters()   /* :1641-1663 cpu reason → queue */
  → initDone=1

data_path_go():                              /* :1810-1826 */
  :1819  rdd_runner_enable()                  /* ★ 放核 */
  :1822  f_basic_bpm_sp_enable()               /* :1716-... BPM source port */
  :1823  f_basic_sbpm_sp_enable()              /* :1734-1745 SBPM source port，eth0-4 全 0 */
```

`f_configure_runner`（`:1673-1679`）加载 4 段微码 `firmware_binary_B/C/D` + `firmware_predict_*`，写 `RNR_INST[0]=0x82c10000`（8 核，`RNR_INST_WORDS=8192`）。

`f_initialize_bbh_of_emac_port`（`:682-729`）配 BBH TX/RX 的 dma/bpm/sdma/sbpm/runner route address、ddr_buffer_size、message format、multicast header、task 号，EMAC_0 用 runner_1、EMAC_1 用 runner_0。

### 3.2 CFE 实际冷启序列 [实测+源码：`UBoot档案:166-180`]

```
CFE: pmc_init → 加载 PMC 固件 → 释放 reset → 等 PMC running
   → PMC 用 DQM 模式 → PowerOnDevice XRDP_RC0..RC5
   → Toggle XRDP core reset（先 0 再 0xffffffff）→ 加载微码 → 初始化 ring
   → EGPHY 上电/PHY link=1 → UBI 加载 → Booting from latest image
U-Boot: bcm6856_xrdp_start() = "reusing the CFE CPU-TX ring (no re-init)"
        （`M1_RUNNER_INIT_PATH.md:281-288`），TFTP 27MB 成功 = CFE 状态是好的
Linux:  启动时 PCIe/DMA 枚举扰动 CFE 遗留状态 → 数据面断；mainline 驱动又不在 BDMF 层 → 彻底断
```

### 3.3 最小必需步骤判定

| 步骤 | ETH-only 是否必需 | 依据 |
|---|---|---|
| PMC 双域上电 0x100a..0x1013 | CFE 已做，Linux 无需补 | cb5 已通过，`P2_DISASM §3.4` |
| EGPHY 上电 / UNIMAC link | CFE 已做（`PHY Status=1`） | 补写无增量，且 `0x82db2000/2200` 紧邻 GPON TX 熔断红线 |
| Runner 微码 8/8 写 | 已做（v2.1.8 成功、PC_STS 递增） | 单独不够，`P2_DISASM §5` |
| UBUS VPB/APB 窗口 + mstr 使能 | CFE 已配置，读回正确；**只读确认，不重写** | `M1_V222_RESULT:59` |
| QM UBUS 从端口参数 | 真位置 `0x82d04000`，v2.1.8–v2.2.3 全部写错地方 | `M1_V219:69,107` |
| **SBPM free-list（`SB+0x00`）** | **需补，单变量可验** | 本文 §2.3 |
| FPM 池 | **BCM6856 无需**（CFE 已 `pool1_en=1`） | `P2_DISASM:182` |
| BBH_RX/TX(EMAC0/1) | 架构级整套初始化的一部分 | `data_path_init.c:1791-1797` |
| Linux 自有 `dma_alloc_coherent` RX/TX ring | 架构级，**当前缺失且必须** | `M1_V218:135` |

**一句话**：能让 `eth0` 冷启由 CFE 最小代码收发的最小集合 = `FPM(已就绪) + SBPM(free-list) + Runner 微码(已写) + QM/UBUS(真位置 0x82d04000) + BBH + Linux 自有 ring`；其中**前四项里只有 SBPM 和 QM 位置是可在寄存器层单变量补的**，BBH + ring 属架构级工程。

---

## 4. 任务 3：最小冷启补丁规格（可直接编码）

> 三条路径按风险从低到高；**本轮全部不实施**，仅为下一轮授权上机准备。

### 路径 ①（推荐，只读诊断，单变量）
在 coldboot 驱动 `probe()`/`open()` 加**只读**快照，不改任何寄存器：
```
readl(0x82db2200)                 QEGPHY_CTRL         → 确认 RESET=0/IDDQ=0
readl(0x82da0000+0x44)            UNIMAC_MODE         → 期望 0x39
readl(0x82da8028)                 GRPKT；readl(+0x2c) GRBYT  → GTPKT 基线
readl(0x82d00000)                 RNR GCTRL           → 期望 ~0x0102bb01
readl(0x82c10000)                 INST 前 8 字         → 确认微码在
readl(0x82d98000..+0x10)          UBUS SLV VPB/APB    → 期望 VPB=82d00000/ffe00000 APB=82e00000/ffe00000
readl(0x82d99000)                 SBPM INIT_FREE_LIST → 期望 0x81ffc000
readl(0x82d99008)                 BN_ALLOC_RPLY       → 期望非 0（若为 0 坐实回复路径断）
```
**判据**：若 UBUS 窗口读回仍是 CFE 正确值、SBPM free-list 已 `0x81ffc000`、而 `BN_ALLOC_RPLY=0`，则**彻底坐实"问题在 QM/UBUS 回复路由 + 缺 Linux ring，而非冷启 PHY/MAC/SBPM 本体"**。

### 路径 ②（条件性，单变量补 SBPM）
仅当路径 ① 确认 free-list 非 0 但 rply=0 时，按序执行（**每步单独验证 `BN_ALLOC_RPLY`**）：
```
1) SBPM free-list（确认/重写，地址 0x82d99000）：
   writel(0x01FFC000, SB+0x00)     /* (dir0<<31)|(bn=0x7ff<<14)|(grp0<<30)|core0 */
   msleep(1); readl(SB+0x00)       /* 期望 0x81FFC000（bit31 硬件自置） */
2) 分配触发（字节写，实测口径优先）：
   writeb(1, SB+0x04)              /* 触发单次分配；勿用 writel(0xfc000) */
3) 轮询回复（最多 1000 次，rdp_drv_sbpm.c:19）：
   do { v=readl(SB+0x08); } while (!(v & 0x80000000) && --n);
   bn = (v>>1) & 0x7fff;           /* 期望非零，如 0x080cf */
4) 解码物理：payload = 0x1e000000 + (bn & 0x7ff)*2048
```
**禁止**：不要写 `0x82d98014/+0x18`（DQM，已证伪全盘失效）；不要往 `0x82d98000` 写 QM 参数（UBUS 路由根）；QM 若确需写，正确位置是 `0x82d04000`（`drv_qm_init` 内部，`M1_V219:69`），须先只读确认现值再定。**判据**：`BN_ALLOC_RPLY` 由 0 变非零 = SBPM 子块打通；`GTPKT` 是否递增 = 数据面唯一可信信号（`P2_DISASM §7`）。

### 路径 ③（架构级，需单独立项批准）
移植 `rdpa_cpu` ring 语义：Linux `dma_alloc_coherent` 自建 RX/TX ring → BBH(EMAC0/1) 完整初始化 → 按反汇编写回 READ INDEX（`M1_READ_INDEX_BASE0.md`）。**多轮工程，非最小补丁**。

### 明确不做
- 不补 EGPHY/UNIMAC 寄存器写入（CFE 已初始化；`0x82db2000/2200` 紧邻 GPON TX 熔断红线）。
- 不碰 `0x82140000` / `0x82d98000` / `0x82d98014/+0x18`（全部实测证伪）。
- 不写任何 TX / Flash / 槽位 / GPON TX 寄存器。

---

## 5. 已证伪路径（禁止重试）

| # | 假设 | 结论 | 证据 |
|---|---|---|---|
| 1 | `SBPM free-list` 未初始化是 rply=0 唯一原因 | 部分：写落地但 rply 仍 0 | `M1_V220_V221:101-103` |
| 2 | PSRAM 控制窗 `0x82d9a800` 未映射 | 证伪：该窗非连续寄存器组，`deadbeef` | `M1_V222_RESULT:81-87` |
| 3 | 写 `0x82d98014/+0x18` 补 DQM base/mask | 严重回归：全 UBUS 失联 | `M1_V223:42-49` |
| 4 | 往 `0x82d98000` 写 QM 参数 | 证伪：破坏 UBUS 路由根 | `M1_V220_V221:74-81` |
| 5 | `0x82140000` 是 QM/DQM | 证伪：六字全 `deadbeaf` | `M1_V220_V221:39-41` |
| 6 | 补 EGPHY+UNIMAC+微码即冷启通 | 证伪：全做仍 p0 stuck | `P2_DISASM §5` |
| 7 | 在 CFE 残留环 `0x0127e4c0` 上打补丁 | 证伪：Linux 已扰动 CFE 状态 | `DSH_MASTER_PLAYBOOK:86` |

---

## 6. 红线遵守确认

- 未碰 COM3 / 光猫 / 任何串口 / 任何硬件写入
- 未运行 CT210 编译、未打包、未刷机
- 未 `git commit` / `git push` / 改任何驱动源码
- 未碰 mtd/槽位、未解锁 GPON TX（五重熔断不动）
- 全程离线：文件读取 + grep，唯一写入是本规格文档

---

## 7. 一句话总结

**SBPM 本体在寄存器层已完全定位且可打通（`0x82d99000`：free-list `0x01FFC000` 落地、`writeb(1,+0x04)` 实测拿到 `BN=0x080cf`）；`BN_ALLOC_RPLY` 恒 0 的真因是回复所经 QM/UBUS 路由参数写错位置（真位置 `0x82d04000`，v2.1.8–v2.2.3 一直写 `0x82d98000`）而非 SBPM 本体；CFE 最小冷启数据面就是 `data_path_init()` 的固定十步，其中只有 SBPM 与 QM 位置属可单变量补的寄存器层，BBH + Linux 自有 ring 属必须单独立项的架构级工程——最小补丁 = 只读坐实 → 单变量补 SBPM → `BN_ALLOC_RPLY` 判据，绝不碰 `0x82d98000/+0x14/+0x18` 与 GPON TX。**
