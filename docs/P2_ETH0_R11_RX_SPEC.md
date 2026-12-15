# P2 ETH0 R11 双向硬件回环 RX 探针 — 离线取证与 CT210 编译规格

> 会话：`hy4flash-free`（100% 离线 + CT210 编译，严禁 COM3 / 重启光猫 / git commit）
> 生成时间：2026-12-15T20:03+08:00
> 状态：**离线备料完成，等待明晨 00:17 `GPT 6.3 Astra` 配额重置后上机验收**
> `approvals_allowed`：**仅离线取证 + CT210 编译；上机验证未获授权，禁止执行**

## 0. 背景与目标

R10 已拿下冷启 eth0 突破：铜口 `QEGPHY_CTRL @ 0x82db2208` 上电到 `0x00101000` 后，原有 22 项 LAN 配置 + Core0 活跳打通 `UNIMAC p0 TX (GTPKT 1→2→3, GTBYT 64→128→192)` 与本地环回 `RX (GRPKT 0→1, GRBYT 0→64)`，全恢复 `bad=0`，GPON `v0.4.7` 五项全绿（见 `docs/P2_ETH0_COLDBOOT_BREAKTHROUGH.md:335-411`、`poc/xrdp_r10.c`）。

R11 目标：在 R10 稳健框架上增量扩展，加入纯 ETH RX 链最小配置 + 魔数帧 `memcmp` 回环比对 + SA30 归还，验证双向硬件回环闭环。**本轮只做离线取证、源码编写、静态自检与 CT210 编译，产物留给明晨上机。**

## 1. RX 链精确解码表（全部离线、零猜测）

### 1.1 数据路径与证据

`UNIMAC p0 环回 RX → BBH_RX0 (0x82d94000) → SDMA/DMA → DSPTCHR (0x82d80000) → Runner Core0 → Core0+0x800 (0x82c00800) 64 项 SRAM PD FIFO → PSRAM (0x82600000 + BN*128 + headroom)`

| 环节 | 精确值 | 证据 |
|---|---|---|
| SRAM PD FIFO 深度 | `RDD_SRAM_PD_FIFO_SIZE=64` | `hardware/bcm6856_src/xrdp/rdd_data_structures.h:85-86` 与 `uboot/net_port/drivers/net/bcmbca/xrdp/rdd_data_structures.h:85-86`（两副本一致） |
| SRAM PD FIFO 指针 | `RDD_SRAM_PD_FIFO_PTR(core)=DEVICE_ADDRESS(rdp_runner_core_addr[core]+0x800)` | 同上 |
| core0 FIFO 地址 | `0x82c00000 + 0x800 = 0x82c00800` | core0 DATA 基址 `0x82c00000`，落在 `mem=ioremap(0x82c00000,0x4000)` 内 |
| PSRAM buf | `PSRAM_MEM_ADDRS + bn*128` | `uboot/net_port/drivers/net/bcmbca/xrdp/rdp_drv_sbpm.c:18-20,139-141` |
| SBPM_BUF_SIZE / HEADROOM | `128` / `18` | 同上；headroom=18 与 `BBH_RX0.SOPOFFSET=0x12` 吻合（`docs/logs/r7_ru.csv:630`） |
| SBPM alloc | `writel(sa<<14, sb+4)`，`sa=30` | `_ag_drv_sbpm_regs_bn_alloc_set(30)`，`rdp_drv_sbpm.c:34-37,152` |
| SBPM alloc reply | `sb+8`，判 `rdy(bit31)&&alloc_bn_valid(bit0)`，`bn=(reply>>1)&0x7fff` | `rdp_drv_sbpm.c:64-73,155-157` |
| SBPM SA30 free | `writel(bn \| sa(18)<<14 \| ack_req(1)<<31, sb+0x38)` | `rdp_drv_sbpm.c:46-61,114-126` |
| SBPM free ACK | `sb+0x3c`，判 `rdy(bit31)&&free_ack(bit0)` | 同上 |
| SBPM get_next reply | `sb+0x28` | `rdp_drv_sbpm.c:96-106` |

### 1.2 RX PD 位域解析策略

未找到独立的 SRAM RX PD 位域结构定义（grep `rdd_types` / `rdd_layer` 无果）。`rdp_cpu_ring.h:113-124` 的 CPU_RX descriptor 字段为 `data_offset/packet_size/flow_id/reason/src_bridge_port/free_index`，仅作参考，非精确 SRAM FIFO 布局。

因此 R11 采用 **零猜测魔数侦测**：转储 64 项 FIFO（每项 4 个大端 word），从每个 word 的 `w&0x3fff` / `(w>>16)&0x3fff` / `swab32(w)&0x3fff` 三种解释收集 BN 候选（最多 `64*4*3=768` 个），对每个候选在 payload offset `{0,18}` 处查 8 字节魔数；找不到则全扫 `bn 0..2047`。命中后按 `PSRAM + bn*128 + off` 读 60 字节，与发送载荷 `memcmp==0` 比对。

### 1.3 最小 RX 配置 `rcfg[28]`（逐项写+读回验证，结束 100% 恢复）

| 区块 | 寄存器（地址=值） |
|---|---|
| BBH_RX0（10 项） | `0x82d94020=0x505`, `0x82d94000=0x301215`, `0x82d94024=0x40404040`, `0x82d94028=0x5ee05ee`, `0x82d9402c=0x5ee05ee`, `0x82d94030=0x12`, `0x82d94044=0xff`, `0x82d94034=0`, `0x82d94064=0xf`, `0x82d9403c=0x3` |
| DSPTCHR0（12 项） | `0x82d80180=0xff3ff3ff`, `0x82d80184=0xa0c80a8`, `0x82d80080=0xff3ff3ff`, `0x82d80100=0xff3ff3ff`, `0x82d80400=0x2001f`, `0x82d80620=0x3fff`, `0x82d80300=0x43a1`, `0x82d80380=0x400`, `0x82d80480=0x28`, `0x82d804d0=0x36d`, `0x82d804d8=0x93`, `0x82d80000=0x101` |
| DMA0 / DMA2（各 3 项） | `0x82d99824=0x1e`, `0x82d99844=0x203`, `0x82d99884=0x201f`; `0x82d9a024=0x1e`, `0x82d9a044=0x203`, `0x82d9a084=0x201f` |

以上 BBH_RX0-5 / DSPTCHR0 / DMA0-3 全套配置已由 R10 的 `tbl[]`（`poc/xrdp_r10.c:345-706`）写入并逐项备份恢复；`r7_ru.csv` 为其 RU 解码表。R11 的 `rcfg[]` 复用其中 RX 相关子集，**不引入任何新写**。

### 1.4 红线过滤（严格）

仅保留纯 ETH 非禁区寄存器 + 已获批纯铜口 `QEGPHY_CTRL @ 0x82db2208`。逐项确认：

- 绝不写 `0x82db0000..0x82db20ff`（GPON/WAN_TOP）——仅写 `0x82db2208`。
- 绝不写 `0x82d98000..0x82d98fff`（UBUS 禁区）——DMA 配置实际落在 `0x82d99824/0x82d9a024`，`ioremap(0x82d99000,0x1600)` 覆盖 `0x82d99000..0x82d9a5ff`，均在 `0x82d99800` 之后的 DMA 区，不碰 `0x82d98000..0x82d98fff`。
- 绝不写 `0x82140000`。
- 绝不写 `INIT_FREE`（`sb+0`）——alloc 写 `sb+4`，free 写 `sb+0x38`。
- 绝不做跨域复位。

静态自检确认：禁写地址字面量命中 **0**。

## 2. 源码实现要点（`poc/xrdp_r11.c`）

- **基座**：从 `poc/xrdp_r10.c` 派生，`image[212]` / `ctx[512]` / `data0[4096]` 三表 + `tbl[]` 逐字复制（静态自检已核），仅做 `XRDP_R10→XRDP_R11` 字符串替换。
- **保留 R10 全部实证**：QEGPHY 上电 6 步序列 `0x10115f→0x30115f→0x30111e→0x301100→0x101100→0x101000`（每步 1ms，倒数第二步释放复位 + `msleep(3000)`），Core0 加载校验（DATA 4096 / INST 8192 / CTX 384），22 项 LAN TX，`p0 CMD=0x010080db` 本地环回，全部寄存器备份与 `bad=0` 恢复。
- **新增 RX 链**：`r11_cfg_apply()` 逐项写 `rcfg[]` + 读回验证 + 存 `rcfg_old[]`；`r11_cfg_restore()` 逆序恢复并打印 `XRDP_R11 RX restore bad=%u`。
- **魔数帧**：60B 广播 ARP，`magic[8]={0xde,0xad,0xbe,0xef,0x68,0x56,0x00,0x11}` 写在 `arp[42..49]`（padding 区）。
- **RX 探针**：`r11_rx_probe()` 转储 64 项 FIFO（`mem+0x800+e*16`，`ioread32be`），魔数侦测 BN，读 60B 打印前 32 字节 hex（`%*ph`），按 SA30 `afree=bn|(18<<14)|(1<<31)` 写 `sb+0x38` 归还并等 `sb+0x3c` 的 `rdy&&ack`。
- **统计**：打印 `BBH_RX0` / `DSPTCHR` 入口计数与丢包计数——`GRPKT/GRBYT/RFCS/FLR/OVR/UND/SRAMPD/DDRPD/PDDROP/LENERR`，末尾 `stats()` 另打 `SRAMPKT/SRAMBYTE/unified/GTBYT` 与 DMA0-3 `tx_acc/pending/nempty`。
- **判据**：`verdict rc=0` 当且仅当 `after_p0>before_p0`（TX 前进）&& `readl(mib+0xe8)>=gt0+60`（GTBYT 增长）&& `rxrc==0`（魔数 `memcmp` 命中且 SA30 ACK 成功）。
- **回滚**：`rollback_only` 标签逆序恢复 LAN cfg / QCTRL / CMD / RX cfg / core，打印 `LAN restore bad` 与 `RXbad`，任一非 0 则 `rc=-EIO`。
- **栈帧**：`frm[128]` / `cand[768]` / `ctx_mask[N_CTX]` / 三张固件表均为 `static`，无 >2KB 栈数组。

## 3. 静态自检（`poc/check_r11.py`，文本检查、零硬件访问）

```
== R11 static self-check ==
bytes: 32636
braces: 469 469 parens: 537 537
forbidden address literals (dedup): 0
verbatim tables: image/ctx/data0/tbl checked
ALL CHECKS PASS (0 forbidden writes, brackets balanced, no large stack array, tables verbatim)
```

> 注：脚本读到的是 UTF-8 解码后 32636 字符；文件实际字节数 33729（含中文注释），两者不矛盾。曾有一次 FAIL 是检查脚本 `grab()` 对单行数组 `ctx[512]`/`data0[4096]` 用 `'\n};'` 截取的 bug，已改为 `';'`，源码无问题。

检查项：禁写地址字面量（`0x82db0000..0x82db20ff` / `0x82d98000..0x82d98fff` / `0x82140000`）、`INIT_FREE(sb+0)` 写入、非 static 大栈数组 `>256B`、magic/headroom18/`sb+0x38`/`sb+0x3c`/`mem+0x800` token、4 张表与 r10 逐字一致、括号配平。

## 4. CT210 编译产物校验

编译环境：`root@10.0.0.221`（经 PVE 中转 `pct exec 210`），密钥 `C:\Users\15622\.ssh\id_ed25519_openwrt_migrate`，`make -j4`（严禁 -j8）。源码 MD5 `7f7865d3dacdbda5113fc55f61223463`（容器内 `/root/work/cbr11/xrdp_r11.c`，33729B），`xrdp_fw.h` MD5 `53a3146e6dce8ee1eef3ccb8603d4383`（与 cbr5 一致）。

编译结果：**0 error / 0 warning**，`vermagic=6.12.120 SMP mod_unload aarch64`。

| 文件 | 大小(B) | MD5 | SHA256 |
|---|---|---|---|
| `xrdp_r11.c`（本地源码） | 33729 | `f60b11b97ed8672506708e843d08ada8` | `4320fe676008de62e51152804e16fef2d80e86e9c51a1babad352672ded964a7` |
| `xrdp_r11.ko`（未 strip） | 119504 | `baa264c6190b2c4d033c3cd42f4d9054` | `a51a78cc9a2fd1175702acac6d7ba56cf70cd22d3d3512e32874b1a05ea55ffd` |
| `xrdp_r11_stripped.ko` | 51840 | `a92217dabb6c8eff25e088656abe445f` | `dafc29d8e791371fb75509f303049114df4728b3855d1424fc64029f8d7428c4` |
| `xrdp_r11.ko.gz`（strip + gzip -9） | 12303 | `0ce06c0f8c0146c52e1a88d97edddc27` | `c94e6677e5b8099f62563f893982c6b815a84f455dcd9164b6672bd32e637bf9` |

本地交付路径（**未加入 git**）：
- `D:\UserData\666\vmwork\xrdp_r11.ko`
- `D:\UserData\666\vmwork\xrdp_r11.ko.gz`

编译期修复一处真 bug：`qold` 原误声明为 `bool` 却与 `0x10105f` 比较（`-Werror=bool-compare` 恒真），已改为 `u32 qold`（源码第 885 行）。

## 5. 明晨上机验收清单（留给 GPT 6.3 Astra，本轮不执行）

1. `insmod xrdp_r11.ko mode=0`（纯回环 RX 探针，不启核发射）——观察 `RXPD` 转储、`MAGIC HIT/FIND`、`RX probe rc=0`、`RX restore bad=0`。
2. `insmod xrdp_r11.ko mode=1`（启核发射 + 回环 RX）——观察 `GTBYT>=gt0+60`、`GTPKT p0` 前进、`verdict rc=0`、SA30 `ack_rply` 且 `free ACK`。
3. 全程核对：无 Oops、`LAN restore bad=0`、`RXbad=0`、`Qrestore bad=0`、`bad=0` 全绿。
4. 失败止损：`RXPD MAGIC NOT FOUND` 说明 BN 位域解释或 headroom 偏移需按实际 dump 修正；`free ACK` 失败说明 SA30 编码需按 `rdp_drv_sbpm.c` 复核。

## 6. 授权与红线声明

- `approvals_allowed` = `offline_forensics + ct210_compile`；`approvals_denied` = `com3_access + gpon_reboot + git_commit`。
- 本轮未碰 COM3、未重启光猫、未执行任何 `git add/commit/push`。
- 产物仅落盘本地与 CT210 编译目录，未加入 git、未上机。
