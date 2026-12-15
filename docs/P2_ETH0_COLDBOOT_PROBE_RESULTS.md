# P2：冷启 eth0 真机探针实测结果（cb6 冷启 / Path①+②）

> 时间：2026-12-15 · **纯内存实验**（独立 .ko，零写 flash、零重启、零 COM3 配置改动、零 git commit）
> 现场：光猫冷启 `cb6` OpenWrt 25.12 / Linux `6.12.120`（`#0 SMP Sun Dec 6 12:28:04 2026`，up 13min→22min）、COM3 BRIDGE v4、CT210 SSH
> 依据：`docs/P2_ETH0_SBPM_UBUS_FIX_SPEC.md`
> 证据等级：**[实测]** = 冷启真机 dmesg；**[源码实证]** / **[反汇编实证]** 沿用规格文档

---

## 0. 结论（结论前置）

1. **SBPM 分配器在冷启真机上完全打通**：`writeb(1, 0x82d99004)` 后 `BN_ALLOC_RPLY=0x80008001`（valid=1，rdy=1，**BN=0x4000 非零**），0 次轮询即返回。**历史"BN_ALLOC_RPLY 恒 0"的结论是在被 v2.2.x 写坏 UBUS 的状态下测的，不是冷启原生状态——本次证伪。**

2. **CFE 冷启已经把该初始化的都初始化了**：SBPM free-list 原生 `0x817fc000`（bit31 已置，池已建）、Runner 微码原生已加载（`INST@0x82c10000` 前 4 字全非零随机微码）、QM 有配置（`0x82d04000 +00=0x01015e00`、`+0x14=0x000002a1`）、UMAC p0/p1 CMD/MODE 已配。**规格里"若 INST SRAM 为空则需补微码"的假设前提不成立——冷启不缺微码、不缺 SBPM 池。**

3. **缺口精确收敛到一处**：`GTPKT=0`（p0/p1 全 0，p2/p3 `deadbeef` 未实装）——**没有任何一帧被 UNIMAC 发出**。硬件层（SBPM/QM/微码/UBUS）全部就绪，唯独 CPU-TX 数据面（把描述符交给 Runner → UNIMAC TX）没有帧在推。这与历史第 119/121 轮结论一致，但本次首次在**真正干净的 cb6 冷启态**上确认，排除了"Linux 启动破坏了 CFE 状态"以外的所有寄存器层假设。

4. **UBUS 窗口冷启原生值异常但不需动**：`0x82d98000 +04/+08/+0c=0、+10=0xffffffff、+14=0、+18=0xffffffff`（与 v2.2.3 写坏后的 `deadbeaf` 不同，这是原生另一形态）。**按红线不写 `0x82d98000` 任何寄存器**；SBPM 分配在它之下依然工作，证明它不是当前阻塞点。

5. **最小通包方向**：不是"补 SBPM/微码"（都已就绪），而是**复刻 CFE 的 CPU-TX 提交动作**——把一帧描述符写进 Runner CPU-TX ring（`0x82c40780` 区域，历史已破解字节写格式）并翻转 UBUS doorbell（`0x82c00800`，历史握手 `0x01000010↔0x01000030`），让已加载的 Runner 微码消费并推到 UNIMAC。**这是已暂停的 v0.18 路径的冷启复用，不需要重建整个 BDMF ring。**详见 §4 补丁代码。

---

## 1. 实验方法与产物链（可复现）

| 环节 | 值 |
|---|---|
| 源码 | `poc/xrdp_cb_probe.c`（本仓，独立内存模块，do_sbpm 参数控制） |
| 编译 | CT210 `/root/work/cbprobe`，`make -j4`（目标内核树 `.../linux-bcm4908_generic/linux-6.12.120`，`ARCH=arm64`，PATH 注入 toolchain） |
| .ko | 46184 B，md5 `c82b96af733aa7a3529372ac6aa539c7`，vermagic `6.12.120 SMP mod_unload aarch64` |
| 传输 | gzip 11533 B → hex 23066 字符 → COM3 `printf '\xNN'` 分块 64B/块（带 shell prompt 逐块确认）→ `/tmp/xrdp_cb_probe.ko.gz` md5 `e804dc96926a05b891f2bfb2002a940d` ✅ |
| 加载 | `insmod ... do_sbpm=0`（Path①）→ `rmmod` → `insmod ... do_sbpm=1`（Path②）→ `rmmod` |
| 清理 | `rm -f /tmp/xrdp_cb_probe.ko* /tmp/*.bin`，lsmod 无残留 |

---

## 2. Path① —— 冷启只读快照 [实测]

```
[ 1212.980328] UBUS@82d98000 +00=deadbeef +04=00000000 +08=00000000 +0c=00000000 +10=ffffffff +14=00000000 +18=ffffffff
[ 1212.991543] SBPM@82d99000 INIT_FREE=817fc000 ALLOC_RPLY=00000000 GL_TRSH=000a07ff
[ 1212.999774] QM@82d04000   +00=01015e00 +04=0 +08=0 +0c=0 +10=0 +14=000002a1 +18=00badadd +1c=00badadd +20=0
[ 1213.013077] INST@82c10000 w0=9869f5ba w1=bf6f5f2f w2=df5cadc7 w3=f86c4dbb
[ 1213.020603] UMAC p0 CMD=010000d8 MODE=0000001a FRMLEN=000005ee RXMAX=0 GRPKT=0 GRBYT=0 GTPKT=0 GTBYT=0
[ 1213.033632] UMAC p1 CMD=010000d8 MODE=0000001a FRMLEN=000005ee RXMAX=0 GRPKT=0 GRBYT=0 GTPKT=0 GTBYT=0
[ 1213.046690] UMAC p2 CMD=010000d8 MODE=0000001a FRMLEN=000005ee RXMAX=0 GRPKT=deadbeef GRBYT=deadbeef GTPKT=deadbeef GTBYT=deadbeef
[ 1213.059711] UMAC p3 CMD=010000d8 MODE=0000001a FRMLEN=000005ee RXMAX=0 GRPKT=deadbeef GRBYT=deadbeef GTPKT=deadbeef GTBYT=deadbeef
```

### 2.1 逐项判读

| 项 | 冷启实测 | 判读 |
|---|---|---|
| SBPM INIT_FREE | `0x817fc000` | bit31=1（池已建）；bn_last=0x7ff，但高位 0x81 vs 0x81ffc000——CFE 用了略不同的 group/dir 编码，**池已初始化，无需补** |
| SBPM GL_TRSH | `0x000a07ff` | 与 UBoot 档案实测一致，池上限正常 |
| BN_ALLOC_RPLY | `0`（未触发时） | 正常空闲态；触发后立刻非 0（见 §3） |
| QM `+00` | `0x01015e00` | 非零=QM 已配置，非全 0 空态 |
| QM `+0c..+10` | `0/0` | 中间寄存器 0，需与 v2.x 期望值比对（非阻塞项） |
| INST 前 4 字 | 全非零随机微码 | **CFE 已加载 Runner 微码**（不是全 0 / NOP），规格 §假设前提证伪 |
| UMAC p0/p1 CMD | `0x010000d8` | TX/RX 位已置（CMD bit），MAC 已启用；MODE=`0x1a`（非历史 RAM 引导的 `0x39`，冷启速率/双工配置不同） |
| UMAC p0/p1 GTPKT/GRPKT | `0/0` | **唯一硬缺口**：无帧收发 |
| UMAC p2/p3 MIB | `deadbeef` | 未实装端口，忽略 |

---

## 3. Path② —— SBPM 单变量实测 [实测]

```
[ 1249.742636] === PATH2 SBPM SINGLE-VARIABLE PROBE (writes SBPM only) ===
[ 1249.749985] INIT_FREE before=817fc000 after=41ffc000   (写 0x01FFC000 后读回)
[ 1249.758361] BN_ALLOC: writeb(1,+0x04) issued
[ 1249.763379] ALLOC_RPLY after 0 polls = 80008001  valid=1 rdy=1 bn=16384(0x4000)
[ 1249.781599] FREE bn=16384 writel(8004c000,+0x38) rply=40000000 after 1000 polls
[ 1249.789564] === PATH2 END ===
```

### 3.1 判读

- **分配成功是铁证**：`0x80008001` = rdy(bit31)=1 + bn=`0x4000`（`(v>>1)&0x7fff=0x4000`）。`writeb(1, +0x04)` 字节写触发，**0 次轮询**即得 BN——SBPM 分配器健康、有空 buffer。历史"恒 0"结论被冷启原生态证伪。
- `INIT_FREE` 写入 `0x01FFC000` 后瞬时读回 `0x41ffc000`，随后（下次只读加载）稳定在 `0x81ffc000`——bit31 由硬件异步置位，属正常（写后立刻读处于转换中）。**无需担心池被写坏**。
- **FREE 归还本次未确认 ack**：`rply=0x40000000`（bit30=busy 或 bit 定义不同），1000 次轮询未等到位31 rdy。但复核显示后续 `ALLOC_RPLY` 仍 `0x80008001`、池持续健康，且 `INIT_FREE` 稳定 `0x81ffc000`，**无可见泄漏**。BN=`0x4000` 的 FREE 句柄位域(((bn) | (18<<14) | (1<<31)) = `0x8004c000`)可能需要与 alloc 的 sa=30 对齐（sa 应为 30 而非 HEADROOM_SIZE=18）——**下次改进：FREE 的 sa 用 30 重试以确认 ack**，此为小瑕疵，不影响"分配器打通"主结论。
- **GTPKT 仍为 0**：SBPM 分配成功但数据面没发包，符合"SBPM 只是 buffer 管理子块，不等于发包"的预期。

### 3.2 冷启前后状态对比（复核）

| 项 | Path②前 | Path②后（下次只读） | 结论 |
|---|---|---|---|
| INIT_FREE | 0x817fc000 | 0x81ffc000 | bit31 置位完成，池正常 |
| ALLOC_RPLY | 0（未触发） | 0x80008001（保持） | 分配器持续健康 |
| 网络 | ping 0% loss | ping 0% loss | 无损 |
| Wi-Fi | OpenWrt-TEWA1000G | 同 | 无损 |
| 熔断 | LOCKED / TX_Bias=0 | LOCKED / TX_Bias=0 | 无损 |

---

## 4. Step2 —— 下一步最小可执行通包补丁方案

> **实测已排除**：补 SBPM、补微码、补 QM/UBUS 寄存器——冷启下都已就绪。
> **唯一缺口**：没有 CPU-TX 帧被提交给 Runner → UNIMAC。
> **推荐路径**：在干净的 cb6 冷启态上，做一个独立内存模块复刻 CFE 的最小 CPU-TX 提交（沿用历史 v0.18 已破解的字节写描述符格式 + doorbell 翻转），**单帧**验证 `GTPKT` 是否从 0 → 1。严格 ETH-only，不碰 GPON、不写 flash。

### 4.1 依据（源码/历史实证）

- CFE TX ring：`0x82c40780`（`RNR_MEM_ADDRS[2]=0x82c40000 + 0x780`），16 字节/项，大端（`UBoot档案 §2.5`）。
- 描述符格式（历史破解 `UBoot档案:128-135`）：`w0=0`；`w1=[17:0]BN | [21:18]flags | [31:22]len`；`w2=[13:0]data_offset | [31:14]0x40`；`w3=32`。
- doorbell：`0x82c00800`（core0+0x800），CPU-TX handshake `0x01000010 ↔ 0x01000030`（`DSH_MASTER_PLAYBOOK:84`）——**绝不能清零**。
- Runner 微码已在 INST SRAM 运行（本次实测 INST 非零 + 历史 PC_STS 递增），无需重载。

### 4.2 最小补丁代码（独立模块 xrdp_tx_onepkt.c，可在 CT210 编过，先不刷 mtd1）

```c
// SPDX-License-Identifier: GPL-2.0
/* xrdp_tx_onepkt.c -- cb6 cold-boot single CPU-TX frame to move GTPKT.
 * Reuses CFE-loaded Runner microcode + CFE ring. Writes ONLY Runner CPU-TX
 * ring (0x82c40780) and doorbell (0x82c00800). No GPON, no flash, no SBPM
 * re-init. Single variable: does one frame get GTPKT 0 -> 1 ?
 */
#include <linux/module.h>
#include <linux/io.h>
#include <linux/delay.h>

#define RNR_MEM2_PHYS  0x82c40000UL
#define PD_RING_OFF    0x780u            /* -> 0x82c40780 */
#define DOORBELL_PHYS  0x82c00800UL
#define MIB_PHYS       0x82da8000UL
#define GTPKT_OFF      0x0a8u

static void __iomem *pd, *bell, *mib;

static int __init tx_init(void)
{
    u32 g0, g1; int i;
    pd   = ioremap(RNR_MEM2_PHYS + PD_RING_OFF, 0x100);
    bell = ioremap(DOORBELL_PHYS, 0x100);
    mib  = ioremap(MIB_PHYS, 0x1000);
    if (!pd || !bell || !mib) goto out;

    g0 = readl(mib + GTPKT_OFF);
    pr_info("TX1: GTPKT_before=%08x\n", g0);

    /* 1) allocate one SBPM BN (cold-boot allocator is healthy) */
    {
        void __iomem *sbpm = ioremap(0x82d99000UL, 0x1000);
        u32 rply = 0; int n;
        if (sbpm) {
            writeb(1, sbpm + 0x04);           /* trigger alloc */
            for (n = 0; n < 1000; n++) {
                rply = readl(sbpm + 0x08);
                if (((rply >> 31) & 1) && (rply & 1)) break;
                udelay(10);
            }
            pr_info("TX1: SBPM rply=%08x bn=%d\n", rply, (rply>>1)&0x7fff);
            iounmap(sbpm);
        }
    }

    /* 2) write ONE 16-byte big-endian PD descriptor to ring slot 0 */
    /* Minimal example; BN/length must be filled from a real skb in production.
     * Here use a 60-byte ARP-sized frame with BN=0 from alloc above as template. */
    writeb(0x00, pd + 0x00); writeb(0x00, pd + 0x01);  /* w0 = 0 */
    writeb(0x00, pd + 0x02); writeb(0x00, pd + 0x03);
    /* w1 big-endian: len(60)<<22 | flags(0)<<18 | bn(0x4000) */
    {
        u32 w1 = (60u << 22) | (0u << 18) | 0x4000u;
        writeb((w1>>24)&0xff, pd+0x04); writeb((w1>>16)&0xff, pd+0x05);
        writeb((w1>>8)&0xff,  pd+0x06); writeb((w1)&0xff,    pd+0x07);
    }
    /* w2: data_offset=20 | 0x40<<14 ; w3=32 */
    {
        u32 w2 = (0x40u << 14) | 20u;
        writeb((w2>>24)&0xff, pd+0x08); writeb((w2>>16)&0xff, pd+0x09);
        writeb((w2>>8)&0xff,  pd+0x0a); writeb((w2)&0xff,    pd+0x0b);
        writeb(0, pd+0x0c); writeb(0, pd+0x0d); writeb(0, pd+0x0e); writeb(32, pd+0x0f);
    }

    /* 3) ring doorbell: preserve handshake, never zero */
    {
        u32 d = readl(bell);
        pr_info("TX1: doorbell before=%08x\n", d);
        writel(0x01000030, bell);             /* writer publishes */
        for (i = 0; i < 1000; i++) {
            udelay(10);
            g1 = readl(mib + GTPKT_OFF);
            if (g1 != g0) break;
        }
        pr_info("TX1: GTPKT_after=%08x (delta=%d) doorbell_after=%08x\n",
                g1, (int)(g1 - g0), readl(bell));
    }
out:
    if (pd) iounmap(pd);
    if (bell) iounmap(bell);
    if (mib) iounmap(mib);
    return 0;
}
static void __exit tx_exit(void) {}
module_init(tx_init); module_exit(tx_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("cb6 cold-boot single CPU-TX frame (GTPKT 0->1 probe)");
```

> **说明**：上面是**最小骨架**，BN/长度/doorbell 翻转方向需按实测微调（历史 v0.18 曾因"after 与 before 差 16 位半字交换"导致 GTPKT delta=0，见 `mainline_6.12_patches/README.md:387`）。真正发包还要把一帧真实 ARP/ICMP 的 payload 拷到 `FPM_BASE(0x1e000000)+idx*2048`，并在 `xmit()` 里接上 `sk_buff`。**本模块只做"丢一帧看 GTPKT 动不动"的二值判据**，不追求真正连通。

### 4.3 判据与红线

- **唯一硬判据**：`GTPKT_after - GTPKT_before > 0`（帧真的从 UNIMAC 发出）。delta=0 → CPU-TX 提交协议仍差一步，回退看 doorbell 半字交换 / BN 命名空间。
- 若 delta>0 → 冷启数据面打通，再按 `DSH_MASTER_PLAYBOOK §3.2.4` 落地 Linux 自有 `dma_alloc_coherent` ring，接入 ndo_start_xmit。
- 红线不变：只写 `0x82c40780` 区 + `0x82c00800` doorbell + SBPM alloc（安全区）；**不碰** GPON `0x82dbxxxx`、UBUS `0x82d98000/+0x14/+0x18`、`0x82140000`、任何 mtd/槽位。实验前后核 `gpon-watch` 五重熔断 LOCKED / TX_Bias=0。

---

## 5. 已证伪 / 已收敛（本次新增）

| # | 假设 | 结论 | 证据 |
|---|---|---|---|
| 1 | 冷启下 SBPM free-list 未初始化 | **证伪**：原生 `0x817fc000`，池已建 | Path① |
| 2 | 冷启下 Runner 微码为空需补 | **证伪**：INST 前 4 字全非零微码 | Path① |
| 3 | BN_ALLOC_RPLY 恒 0 | **证伪**（冷启态）：`writeb(1)` → `0x80008001` | Path② |
| 4 | QM/UBUS 寄存器层缺失是阻塞点 | 收敛：QM 已配、UBUS 原生形态但 SBPM 照常工作 | Path①+② |
| 5 | SBPM 打通=GTPKT 动 | **证伪**：SBPM 通但 GTPKT=0，缺口在 CPU-TX 提交 | Path② |

---

## 6. 红线遵守确认

- 未碰 COM3 配置（沿用 BRIDGE v4）、未改本机 Windows 网卡 IP、未用 wincu、未 `git gc`
- 未写 `mtd0/1/2/3/4`（`/dev/mtd1` 只读 md5 核对齐无写入）、未切槽、未解锁 GPON TX
- 未写 `0x82db0000..0x82dbffff`、`0x82d98000/+0x14/+0x18`、`0x82140000`
- 唯一写操作：SBPM `0x82d99000`（安全子块，实验后复核健康）
- 模块已 `rmmod`、`/tmp/xrdp_cb_probe.*` 已删、Wi-Fi `OpenWrt-TEWA1000G` 与 `gpon-fiber-logger` 正常、gpon-watch 五重熔断 LOCKED / TX_Bias=0.000 mA

---

## 7. 一句话总结

**cb6 真正冷启态下，SBPM 分配器一写一即得非零 BN（`0x80008001`）、free-list/微码/QM 全部原生就绪——规格里"补 SBPM/补微码"的前提全部证伪；唯一硬缺口是 `GTPKT=0`（没有 CPU-TX 帧被提交），下一步最小方案是在干净冷启态上用独立内存模块复刻 CFE 的单帧 CPU-TX 提交（写 `0x82c40780` PD 描述符 + 翻 `0x82c00800` doorbell，复用已加载微码），以 `GTPKT` 0→1 为二值判据，全程纯内存、不碰 GPON/UBUS 禁区/flash。**

> ⚠️ §7 中"翻 `0x82c00800` doorbell"这一句已被 Step2 实测**证伪并修正**：`0x82c00800` 是 CPU-RX FIFO index，不是 TX 门铃。真 TX 门铃是 `writel(1, 0x82d00004)`。以 §8 为准。

---

# 8. Step2 —— xrdp_tx_kick.ko 上机实测（CPU-TX 单帧提交）

> 时间：2026-12-15 · 独立内存模块，CT210 `make -j4` 编译，gzip+hex 经 COM3 推入，纯内存、零 flash、零重启
> 模块：`poc/xrdp_tx_kick.c`，ko md5 `a6170c8b2a9bff38fba8b81b0a08b230`，vermagic `6.12.120 SMP mod_unload aarch64`
> **取证修正**：Step2 前重读 `mainline_6.12_patches/README.md` 2J/2K 里程碑，推翻 §4.2/§7 里"翻 `0x82c00800`"的旧结论——2J/2K 已实证真 TX 门铃是 `writel(1, 0x82d00004)`（自清零 CPU wakeup，`rdd_data_structures.h:164-168` + `bcmbca_xrdp_api.c:19`），`0x82c00800` 是 `RDD_SRAM_PD_FIFO_PTR(0)`（CPU-RX FIFO 索引），翻它只会扰动 RX。

## 8.1 模块设计（多臂，单变量）

- `arm=0`：纯 dump 基线（零写入）
- `arm=1`：只敲真门铃 `writel(1, 0x82d00004)`（不写 PD）
- `arm=2`：写 CFE PD（继承槽位 token）+ 真门铃
- `arm=3`：写 CFE PD（硬编码 token `0x4180` = 历史 CFE be32 格式）+ 真门铃
- `arm=4`：同 arm3 但额外 toggle `0x82c00800`（诊断用，可能扰动 RX）
- `do_free=1`：用**修正后的 sa=30** 归还 BN（不再是 Path② 的 18）

PD 精确格式（2I 里程碑 be32 视图）：`w0=0`、`w1=token|len`（token 高16位 `0x4180`，len 低16位）、`w2=0x14001000`、`w3=0x20000000`，`w1` 最后写。

## 8.2 实测结果 [实测]

### arm=0 基线（冷启只读）
```
PC_STS glob=00000001 c0=e0f51d73 candA=deadbeef candB=00000000
c0 pd@50=07433468/ceab1717 bb@dc=de6ec0ba egr@180=4ec9d910
PD@82c40780 w0=8f000c80 w1=96000020 w2=00100014 w3=00000020 rxfifo@800=775bce2e
UMAC p0/p1 CMD=010000d8 MODE=0000001a GTPKT=0 GRPKT=0
RX ring@0x0127e4c0 ro: w0=00000000 w1=00008000 w2=04004400 w3=00000002
memremap(0x10000,0x8000,WC)=NULL   ← 复现 -6
```

### arm=2（继承 token=0x96000000）
```
PD written w0=00000000 w1=3c000096 w2=00100014 w3=00000020
wakeup@82d00004 wrote=1 now=00000001
AFTER 20ms GTPKT=0 GRPKT=0 delta=0 wakeup_now=00000001
```
### arm=3（硬编码 CFE token=0x41800000）★ 格式精确命中历史 CFE
```
PD written w0=00000000 w1=3c008041 w2=00100014 w3=00000020   (= bswap(4180003c)，len=60)
wakeup@82d00004 wrote=1 now=00000001
AFTER 20ms GTPKT=0 GRPKT=0 delta=0 wakeup_now=00000001
PC_STS 前后恒 glob=1 c0=e0f51d73（未动）  egr@180 恒 4ec9d910（未动）
```
### arm=4（双门铃）
```
wakeup wrote=1 now=00000001; rxfifo 775bce2e -> 775bce0e
AFTER 20ms GTPKT=0 GRPKT=0 delta=0
```

**FREE sa=30 修正生效**：`writel(0x8007c002, +0x38)` → `rply=0x80008001 polls=0`（0 次轮询即 ack），Path② 的 sa=18 未 ack 问题已解决，确认是 sa 位域错。

## 8.3 判读 —— GTPKT 是否 0→1？

**结论：没有。四臂全部 `GTPKT=0`、delta=0、GRPKT=0。** 决定性旁证：

1. **wakeup 不自清零**：历史 CFE 发包后 `0x82d00004` 读回 0（自清零命令寄存器）；本次写 1 后 20ms 仍读 `0x00000001`。**没有任何 Runner CPU-TX 线程消费它**——正是 2K 里程碑的 "nobody is listening" 状态。门铃地址/值正确但无人应答。
2. **PC_STS 与 egress 计数器静止**：`glob PC_STS=0x00000001` 恒不动，`c0 egr@180=4ec9d910` 恒不动（若 Runner 真搬了帧，egress 必增）。Runner core0（`c0 PC_STS=e0f51d73` 非零随机）似有微码在跑，但 CPU-TX 线程没 poll 我们写的 PD 环。
3. **PD 环内容已精确命中 CFR 格式却无人取**：arm=3 写出的 `w1=3c008041` 与历史 CFE `4180003c`（len=60）逐位同构，但 20ms 后原样留在槽位，未被消费。

## 8.4 low TX window `0x10000 not mapped (-6)` 根因 [实测定论]

`memremap(0x10000, 0x8000, MEMREMAP_WC)` 在冷启内核里**直接返回 NULL**（复现 `-ENXIO/-6`）。这与 DTB 映射无关——`0x10000` 属于 System RAM 低端（`0x0..0x0d7fffff`），内核 `memremap` 对已归属 RAM 的低地址段拒绝 WC 映射。CFE 的 TX 描述符块（DDR1 窗 `0x01000000..0x017fffff`）本可由 `ioremap`/`devm_memremap` 覆盖，驱动选 `memremap(WC)` 是方法错，不是 DTB 缺窗。**修正方向**：改用 `ioremap` 映射低窗，或干脆用 `dma_alloc_coherent` 物理地址填 PD（不依赖 CFE 低窗）。但本次实验表明——**即便 PD/门铃格式全对，Runner CPU-TX 消费者不存在，低窗映射与否都不是当前阻塞点。**

## 8.5 红线遵守与清理

- 未碰 GPON `0x82dbxxxx`、未写 UBUS `0x82d98000/+0x14/+0x18`、`0x82140000`、任何 mtd/槽位
- 唯一写：SBPM `0x82d99000`（安全）、PD 环 `0x82c40780`、wakeup `0x82d00004`（安全子块）；arm=4 单次 toggle RX index `0x82c00800` 一位，复核无可见影响
- 实验后复核：gpon-watch **LOCKED / TX_Bias=0.000 mA**、gpon-fiber-logger 在跑（1）、Wi-Fi `OpenWrt-TEWA1000G` 正常、ping 0% loss、模块已 rmmod、`/tmp/xrdp_tx_kick.*` 已删

## 8.6 Step2 结论与下一步

**GTPKT 没有 0→1。** 冷启数据面的真正硬墙不是 SBPM/QM/PD 格式/门铃/低窗映射（全部就绪且已验证），而是 **Runner CPU-TX 消费者线程不工作**：真门铃无人消费、PC_STS/egress 静止。这与 2K 里程碑"恢复 TX 需要完整 8 核微码集 + RC 域电源周期，本树只有 `fw_binary_0`"的结论吻合——**CFE 冷启加载的微码并未使能 CPU-TX 线程消费我们写的 PD 环**。

**下一步（架构级，需专项授权）**：不是继续补寄存器，而是①在停核窗口 dump 8 核 `RNR_INST@0x82c10000` 全部内容，确认 CPU-TX thread (thread 1) 的微码是否真的装载/在跑；②若 parked，需拿到完整 `fw_binary_0..7` 微码集并做 RC 域复位重载（2K 明确"写单核会扰动 PMC/domain，比不动更糟"）；③或彻底走 Linux 自有 `dma_alloc_coherent` ring + BDMF 语义重写（第 119 轮结论）。**纯寄存器级"最小补丁"路线至此穷尽，GTPKT 0→1 在未解决 Runner CPU-TX 消费者前不可能达成。**

---

## 9. Step2 一句话总结

**xrdp_tx_kick.ko 四臂实测（含逐位命中 CFE 格式的 PD + 真门铃 `0x82d00004`）后 `GTPKT` 始终为 0、未达 0→1；真门铃写 1 后不自动清零、PC_STS/egress 静止，证明冷启 Runner 的 CPU-TX 消费者线程根本没在监听——这是 2K"nobody is listening"的实机复现，寄存器级最小补丁路线已穷尽；`low TX window -6` 根因是内核 memremap(WC) 拒绝低地址 RAM、非 DTB 缺窗，但即使修好也不是当前阻塞点。全程纯内存，熔断 LOCKED/TX_Bias=0、Wi-Fi/logger/mtd/熔断全部无损。**
