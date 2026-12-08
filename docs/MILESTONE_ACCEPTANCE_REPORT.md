# M1–M4 里程碑验收报告（Agent-Doc 独立核实版）

> 报告时间：2026-12-09（Asia/Hong_Kong）
> 核实者：Agent-Doc（零硬件、零编译、零 git 写操作）
> 核实手段：只读 `git log/status`、`ls`、`grep`、`wc`、`bash -n`、Node 字节级 CRLF 检查
> 仓库：`D:\UserData\666\tewa1000g-openwrt-port` · 核实完成时 HEAD：`e7fcea442c083af6bf70ae70613b18570006724c`（核实过程中由 `c1c6677` 前进到 `e7fcea4`，见 §5.1）
> 铁律遵守：未开 COM3、未跑 `vmwork/mijia_plug.py`、未访问 `192.168.1.1`、未起 TFTP、未在 CT210 跑 make、未做任何 git 写操作

---

## 一、一句话总状态

**M1 未闭环（三版实机连续 FAIL，根因已从「refill 字节序」修正为「环模型 / 读索引缺口」，尚未拿到通关证据）；M2 / M3 / M4 已离线交付（源码 + 设计文档 + 脚本齐备，可独立复核），但 M2 的编译与真机门禁、M3 的单测实跑、M4 的真机干跑均未执行。**

---

## 二、里程碑状态表

| 里程碑 | 状态 | 验收判据（playbook §4 原文口径） | 证据路径 | 是否满足 |
| :--- | :--- | :--- | :--- | :--- |
| **M1** 千兆 `eth0` 闭环 + 双槽冷启落盘 | ❌ **未闭环** | 标准 `MTU=1500` 单次 `scp -O` 完整传完 13,107,200 B（`SHA256` 一致、`retok > 9000`、`rx_bad_phys=0`、0 Oops）；冷启直进 OpenWrt + ping + SSH + `gpon-watch` + LuCI 200；`mtd2` 完好 | `docs/M1_Test_Record.md`、`docs/logs/m1_v109_scp13mb.log`、`docs/logs/m1_v110_scp13mb.log`、`docs/XRDP_v109_Refill_Audit.md` | **否**：三版全 FAIL，`retok` 冻在 514，13 MB 未传完 |
| **M2** Runner PON 微码 + GEM 数据面 | 🟡 **离线已交付 / 门禁未跑** | 1) 可选加载微码且桌边实机零 Oops、零回归 `eth0`；2) `pon0` 注册、收发统计与 debugfs 可观测 | `openwrt_packages/bcm6856-gpon-runner/`（4 文件 1473 行）、`docs/GPON_M2_Runner_GEM_Design.md`（268 行） | **部分**：静态交付与自证齐备；§4.1 编译门禁（CT210）与 §4.3 真机门禁均未执行 |
| **M3** PLOAM 状态机 + 轻量 OMCI + 配置工具 | 🟡 **离线已交付 / 单测未留痕** | 1) 本地全量单测 + 仿真 OLT 报文回放 100% 通过；2) 集成进 25.12 镜像桌边冷启零 Oops、TX 默认硬锁 | `openwrt_packages/bcm6856-gpon-ploam/`（13 文件 3575 行）、`docs/GPON_M3_PLOAM_OMCI_Design.md`（470 行） | **部分**：23 个测试函数 / 166 条断言静态可数；仓库内**无单测运行日志**，「全绿」未留证 |
| **M4** 社区免串口一键刷机与升级 | 🟡 **离线已交付 / 真机未验** | 1) 干跑与真机安全校验通过，含一键回切说明；2) 开源仓库零闭源 / 二进制污染 | `scripts/community_install/`（6 脚本 1544 行）、`docs/GPON_M4_Community_Install_Design.md`（312 行）、`releases/openwrt-25.12-tewa1000g/FLASH_GUIDE.md`（622 行） | **部分**：`bash -n` 6/6 通过、黑名单自证通过；离线回归矩阵为设计文档记录，**本次未复跑** |

> 说明：「🟡 离线已交付」表示交付物与静态自证在仓库中真实存在且本次逐项复核；**不等于门禁通过**。按 playbook §5.2 的 Gate 定义，M2 / M3 / M4 均停在 Gate 1 之后、Gate 2 / 3 之前。

---

## 三、M1 专章

### 3.1 三版实测对照表

| 版本 | 关键改动 | scp 结果 | 断流时刻 | 判据 | 日志存证 |
| :--- | :--- | :--- | :--- | :--- | :--- |
| v1.0.8 | 修 SBPM BN 泄漏 | ❌ Broken pipe | 19.2 s | FAIL | **无独立日志文件**（`docs/logs/` 内不存在 v1.0.8 日志；数字来自 `docs/M1_Test_Record.md` §一） |
| v1.0.9 | 新增 feed-ring refill + probe | ❌ Broken pipe | 20.3 s | FAIL | `docs/logs/m1_v109_scp13mb.log`：`[SCP] rc=1 elapsed=20.3s`、`Broken pipe`、`[SUMMARY] remote_sha_ok=False` |
| v1.0.10 | 修 D1 大小端 / D2 读指针误用 / D3 REV32 | ❌ Broken pipe | **19.3 s** | FAIL | `docs/logs/m1_v110_scp13mb.log`：`[SCP] rc=1 elapsed=19.3s`、`Broken pipe`、`[SUMMARY] remote_sha_ok=False elapsed=19.3s scp_rc=1` |

三版断流时刻高度一致（19.2 / 20.3 / 19.3 s），说明改动路径没有触及真正瓶颈。

补充：`docs/logs/m1_v109_wedge_serial.log` 证明冻结后**串口仍活**（可进 BusyBox shell），即设备未 panic、未 Oops，是纯数据面停摆。

### 3.2 v1.0.10 上机存证

`docs/logs/m1_v110_scp13mb.log` 实测行（运行时版本自证）：

```
[VER] [   16.539600] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP eth0 opened (v1.0.10, BE descriptors, SBPM TX, xrdp_debug=0)
```

同日志的链路前置条件全部成立（排除「没启动」这类误判）：

```
[TFTP] DONE Image.v110 (27817992 B, 54333 blocks)
[CFE] loadb -> OK
[booti] launched
[SSH] STABLE x3
[PING] 3 packets transmitted, 3 packets received, 0% packet loss
[NETDEV] eth0: 17837 ... 18636 ...
```

### 3.3 v1.0.10 dmesg 铁证（HWSNAP）

冻结后经**串口**（非网络）读取的计数器，原文见 `docs/M1_Test_Record.md` §二：

```
XRDP HWSNAP POLL rx_idx=76 retok=514 retbad=0 recycled=514 have_rest=1
                    badphys=0 feed_ok=1 feed_refilled=514 feed_pushes=4 feed_wr=2
XRDP HWSNAP GRPKT=0000daac GRBYT=01e541ca GRPOK=0000daac GTPKT=0000d8d1
XRDP HWSNAP SBPM alloc=000fc000 arply=00000000 gnrply=00004000 frply=00000000
```

关键读法：

| 计数器 | 值 | 含义 |
| :--- | :--- | :--- |
| `feed_ok` | 1 | refill 探针成功解析出 feed ring，不是「没跑」 |
| `feed_refilled` | 514 | refill 路径确实执行了 514 次 |
| `feed_pushes` | 4 | 写索引推送 4 次（514/128≈4），与 refilled 自洽 |
| `feed_wr` | 2 | 514 & 511 = 2，与 refilled 自洽 |
| `retok` | 514 | CPU RX 交付包数，**冻结不动** |
| `rx_idx` | 76 | 驱动侧 RX 读索引，**冻结不动** |
| `GRPKT` | 持续增长（daa6→daad） | **UMAC 仍在收包**，问题在 Runner→CPU RX 投递环节 |
| `SBPM frply` | 00000000 | 空闲池为 0（v1.0.8 症状复现） |

**存证口径说明（不美化）**：该 HWSNAP 段落在仓库中**只以转录形式存在于 `docs/M1_Test_Record.md`**。`docs/logs/` 下三个日志文件均不含 `HWSNAP` 行（`grep -rn HWSNAP docs/logs/` 为空），且 `*.log` 被 `.gitignore:4` 排除、`git ls-files docs/logs` 返回 0 条 —— 即**日志本身未入库**，串口原始抓取件不在版本库内。其可信度依赖执行者（DSH Lead / Agent-HW）的现场记录；本次核实只能确认「文档中确有此段」，**不能独立复核串口原始字节**。

### 3.4 根因判定（分两层，取最新证据）

**第一层（`docs/XRDP_v109_Refill_Audit.md`，v1.0.9 静态复核，指令级）** —— 三个无条件缺陷：

| 编号 | 缺陷 | 指令级证据 |
| :--- | :--- | :--- |
| D1 | ENOSPC 保护读 `feed[+0x06]` 用 `le16_to_cpup`，而写入用 `cpu_to_be16`，大小端写反 | 驱动 `:1948-1952` vs `:1969-1973`；原厂 `773d0: rev16` + `773ec: strh` |
| D2 | 拿 `feed[+0x06]`（写索引）当读指针比较 | 原厂满环判定 `76c1c: cmp w1, w6`，比的是私有 `shadow_read_idx`（`76c10: ldrh w6,[x19,#2016]`） |
| D3 | REV32 被实现成完整 64 位 REV，高低 32 位字被互换 | 原厂 `76c60: rev32`；驱动 `bswap32(val>>32) \| bswap32(val)<<32` |

**第二层（`docs/XRDP_Ring_Model_RootCause.md` + `docs/XRDP_CPURX_Refill_Protocol.md`，v1.0.10 之后的进一步取证）** —— 环模型错配：

- 驱动读的是 **1024 × 16 B 的 CPU RX ring**（`RX_POOL_RING_OFF`），不是 CFE `GetPdFromRamFifo()` 用的 **PD FIFO（core0 + 0x800，64 × 16 B）**；
- 驱动却把 PD FIFO 的「清零 4 个字即归还」协议套用到 CPU RX ring 槽上 —— 两环槽位语义、归属方、回收责任全不同；
- v1.0.8~v1.0.10 改的是 **feed ring 的 `+0x06`（写索引）**，而 CPU RX ring 真正的缺口是 **`+0x0C`（硬件 READ INDEX）从未被推进**：原厂 `rdp_cpu_ring_read_packet_refill` 在 `79c44: strh w6,[x5,#96]`（shadow read_idx）、`79d10: strh w7,[x5,x2]`（推硬件 READ INDEX，`ring_base + 0x0C`）、`79d2c: strh wzr,[x0,#100]`（计数清零）三处推进，驱动一处都没做。

**判定**：M1 根因**已定位到指令级方向，但未闭环**。驱动消费描述符后从不告诉 Runner「我读到这里了」，Runner 认为环一直满，于是停止投递，`retok` 冻在 514 —— 与 `rx_idx=76` 停在中途、`GRPKT` 继续增长、`badphys=0` 的观测形状自洽。

**未确证项（不得当作已解决）**：`priv->rx_ring + 0x0C` 是否就是驱动当前映射的基址、`priv->rx_idx` 能否直接当 `shadow_read_idx` 用、是否还需写 `core0+0xdfc` 回执 —— 三项均标注「待 RE Agent 交叉确认」，故 v1.0.11 **尚未生成**。

### 3.5 M1 两条必须记录的账

1. **仓库里的驱动补丁仍是 v1.0.9**：`mainline_6.12_patches/0006-bcm6856-xrdp-eth-diagnostic-driver.patch` 第 360 行为 `#define DRV_VERSION "v1.0.9"`，且仍含 D1 的 `le16_to_cpup`（第 2089 行）。v1.0.10 的候选修复**没有进版本库**，只以设备端镜像 `Image.v110` 存在于仓库外。即：**D1 / D2 / D3 在版本库层面仍是未修状态**（截至 `e7fcea4`）。
2. **三版中只有两版有日志文件**：v1.0.8 的 19.2 s 无独立日志可查（见 3.1 表末列）。

---

## 四、M2 / M3 / M4 分述

### 4.1 M2 — Runner 14 核 PON 微码加载器 + GEM 数据面

**交付物清单**（`find openwrt_packages/bcm6856-gpon-runner -type f` → **4 文件 / 1473 行**）：

| 文件 | 行数 | 作用 |
| :--- | ---: | :--- |
| `Makefile` | 102 | KernelPackage 定义，`PKG_LICENSE:=GPL-2.0-only`，**无 AUTOLOAD** |
| `src/Makefile` | 1 | `obj-m += bcm6856_gpon_runner.o` |
| `src/bcm6856_gpon_runner.c` | 1189 | 五重熔断 + Runner 加载器 + `pon0` / GEM 骨架 + debugfs |
| `files/gpon-runner-watch` | 181 | 只读快照 / 轮询控制台视图 |
| `docs/GPON_M2_Runner_GEM_Design.md` | 268 | 设计说明（§1 寄存器表、§3 六道安全门禁、§4 验收标准） |

**独立验证方式**（任何人可复跑，零硬件）：

```
# 1) 门禁一：默认不自动加载
grep -n AUTOLOAD openwrt_packages/bcm6856-gpon-runner/Makefile   # 只应命中注释行
# 2) 门禁二 / 五：模块参数默认值
grep -n 'module_param' -A2 openwrt_packages/bcm6856-gpon-runner/src/bcm6856_gpon_runner.c
# 3) 门禁六：TX 队列终生停摆（只应命中注释，真实调用须为 0）
grep -nE '^[[:space:]]*netif_start_queue' openwrt_packages/bcm6856-gpon-runner/src/bcm6856_gpon_runner.c
# 4) 门禁四：LASER_OE 只有清零方向
grep -n 'MISC3_LASER_OE' openwrt_packages/bcm6856-gpon-runner/src/bcm6856_gpon_runner.c
```

**本次实测的关键证据**：

- `module_param` 四个参数实测默认值：`runner_load`=0、`dry_run`=0、`runner_core_mask`=0x01、`runner_mem_init`=0；
- `probe()` 顺序实测：`devm_ioremap` → **`killswitch_assert()`（第 1050 行，第一条硬件写）** → `gem_netdev_register()`（1055） → `dbgfs_init()`（1059）；
- `netif_start_queue` 真实调用 **0 次**（唯一命中在第 753 行注释）；
- `MISC3_LASER_OE` 两次写入均为 `writel(v & ~MISC3_LASER_OE, ...)`（清零方向），`killswitch_verify()` 断言 `(m3 & MISC3_LASER_OE) == 0`；
- `pon0` 的 `ndo_start_xmit` 是纯丢弃桩（`dev_kfree_skb_any` + `NETDEV_TX_OK`，无 MMIO）；
- `Makefile` 有 `AUTOLOAD` 字样 2 处，**全部是注释**（第 22、68 行），无 `AUTOLOAD:=` 赋值。

**未满足的门禁**：§4.1 编译门禁（需 CT210，本次红线禁跑）、§4.3 真机门禁（需桌边实机）。

### 4.2 M3 — PLOAM 状态机 + 轻量 OMCI + UCI / CLI

**交付物清单**（`find openwrt_packages/bcm6856-gpon-ploam -type f` → **13 文件 / 3575 行**）：

| 文件 | 行数 | 作用 |
| :--- | ---: | :--- |
| `Makefile` | 89 | 包定义，`DEPENDS:=@TARGET_bcm4908 +kmod-bcm6856-gpon-rx` |
| `src/gpon.h` | 379 | 公共头；`GPON_TX_COMPILED_IN` 由 `#ifdef GPON_ALLOW_TX` 决定，构建从不定义 |
| `src/gpon_sm.c` | 433 | O1→O5 状态机 + 迁移合法性 |
| `src/gpon_omci.c` | 475 | 轻量 OMCI（T-CONT / GEM CTP / VLAN / MAC 桥 / MIB Upload / Alarms） |
| `src/gpon_ploam.c` | 116 | PLOAM 报文解析 / 构造 + CRC-8 |
| `src/gpon_ploamd.c` | 293 | 守护进程本体 |
| `src/gpon_cfg.c` | 251 | UCI 文本配置解析 |
| `src/gpon_util.c` | 361 | 工具函数 + 错误码 / 状态字符串 |
| `tests/test_gpon.c` | 921 | 主机侧单测 + 4 个内联 C 字符串报文夹具 |
| `tests/Makefile` | 30 | `make -C tests run` |
| `files/gpon-ctl` | 163 | CLI（set sn / txcheck / status 等） |
| `files/gpon-ploam.init` | 50 | procd 启动脚本 |
| `files/gpon.config` | 14 | 默认 UCI 配置（`mode=rx_only`） |
| `docs/GPON_M3_PLOAM_OMCI_Design.md` | 470 | 设计说明 |

**独立验证方式**：

```
# 1) 测试函数与断言的静态计数
grep -c 'TEST(' openwrt_packages/bcm6856-gpon-ploam/tests/test_gpon.c    # 24 处（含 1 处 #define TEST）
grep -c 'CHECK(' openwrt_packages/bcm6856-gpon-ploam/tests/test_gpon.c   # 154 处（含 1 处 #define CHECK）
# 2) 实跑单测（需主机 gcc，不碰 CT210、不碰硬件）
make -C openwrt_packages/bcm6856-gpon-ploam/tests run
# 3) 编译期锁：构建从不定义 GPON_ALLOW_TX
grep -rn 'GPON_ALLOW_TX' openwrt_packages/bcm6856-gpon-ploam/
```

**本次实测的关键证据**：

- `TEST(` 命中 24 处，其中第 30 行是 `#define TEST(name) static void name(void)`，故**实际测试函数 23 个**（第 63…841 行，`main()` 中逐一调用 23 次）—— 与设计文档 §6「23 个测试函数」一致；
- `CHECK(` 命中 **154 处**，其中第 18 行是宏定义，故**静态断言点 153 个**；把 3 处循环（`for (seq<3)`、`for (i<3)` 夹具、`for (mode/ack/file 2×2×2=8)`）按实际迭代展开后，**断言行执行总数 = 166** —— 与文档「166 条断言」**精确吻合**（这是本次独立核出「166」的唯一来源）；
- `GPON_ALLOW_TX` 在整个包内**只出现在 `gpon.h` 的 `#ifdef` 与 `Makefile` 说明注释里**，构建系统无任何 `-DGPON_ALLOW_TX`，故 `GPON_TX_COMPILED_IN` 恒为 0；
- 包内 `open("/dev`、`mmap`、`/dev/mem` 命中 **0 处真实调用**（仅 `gpon_ploamd.c:13` 注释声明「never opens /dev/mem」）。

**未满足的门禁（如实记录）**：仓库内**不存在任何单测运行日志**（`find . -name '*test*.log'` 无结果），因此「166 条断言全绿」目前是**设计文档的声称**，不是可复核的运行结果。断言**数量**已被本次核实确认；**通过状态**须实跑 `make -C tests run` 才能定论。

### 4.3 M4 — 社区免串口一键双槽安装与 sysupgrade

**交付物清单**（`ls -1 scripts/community_install/` → **6 脚本 / 1544 行**）：

| 脚本 | 行数 |
| :--- | ---: |
| `lib_gate.sh` | 361 |
| `switch_slot.sh` | 297 |
| `rollback_to_stock.sh` | 250 |
| `install_to_slot_b.sh` | 228 |
| `preflight_check.sh` | 212 |
| `sysupgrade_slot.sh` | 196 |
| **合计** | **1544** |

配套文档：`docs/GPON_M4_Community_Install_Design.md`（312 行）、`releases/openwrt-25.12-tewa1000g/FLASH_GUIDE.md`（622 行，已在 c1c6677 中更新 +402/−174）。

**独立验证方式**：

```
# 1) 语法
for f in scripts/community_install/*.sh; do bash -n "$f" && echo "BASH_N_OK $f"; done
# 2) 唯一写入点
grep -n 'ubiformat' scripts/community_install/*.sh
grep -n 'GATE_TARGET_DEV=' scripts/community_install/*.sh
# 3) 危险 CFE 命令不得出现在执行位置
grep -nE '(^|[;&|] *)(i|e|w|wp|ws|kernp|otpcfg|saveenv)( +[^ ]+)? *$' scripts/community_install/*.sh
```

**本次实测的关键证据**：

- `bash -n` **6/6 全部通过**（`BASH_N_OK` × 6）；
- `ubiformat` 真实调用只有 1 行，位于 `install_to_slot_b.sh:201`（形如 `gate_run ubiformat "$GATE_TARGET_DEV" -f "$IMAGE" -y`）；
- `lib_gate.sh:23`：`readonly GATE_TARGET_DEV="/dev/mtd1"` —— 目标被常量钉死；
- `lib_gate.sh:34`：`readonly GATE_BLACKLIST_DEV="/dev/mtd0 /dev/mtd2 /dev/mtd3 /dev/mtd4"`，`lib_gate.sh:193` 命中即 `gate_die`；
- 危险 CFE 命令扫描 **命中 0 行**；`GATE_CFE_DENY="i e w wp ws kernp otpcfg saveenv"` 只作为**拒绝名单**存在（`lib_gate.sh:42`），用于 `lib_gate.sh:341` 的校验循环；
- 脚本内 `telnet 192.168.1.1`、`/bin/nvram set` 等**全部位于 heredoc 的打印文本**（`rollback_to_stock.sh:186-215`、`switch_slot.sh:195-215`），标注「待实机确认」「本脚本不会自动执行」；脚本本身**零网络调用**（`grep` 检索 `socket|curl|wget|nc|ssh` 为空）。

**未满足的门禁**：`GATE_ROOT_PREFIX` 离线回归矩阵（设计文档 §6 记录 12 个用例「通过」）本次**未复跑**；真机干跑与「切了但没换槽」风险仍未实机验证。

---

## 五、红线合规自检

| # | 红线 | 状态 | 证据 |
| :--- | :--- | :--- | :--- |
| 1 | 不碰硬件：不开 COM3 / 不跑 `mijia_plug.py` / 不访问 `192.168.1.1` / 不起 TFTP | ✅ 本次全程未执行任何硬件或网络命令 | 本次只跑 `git` / `ls` / `grep` / `wc` / `bash -n` / Node 读文件；`192.168.1.1` 仅作为字符串出现在脚本的 heredoc 打印文本中，脚本零网络调用 |
| 2 | 不在 CT210 跑 make | ✅ 未访问 CT210 | 本次未发起任何 SSH / 远程命令；`bash -n` 是语法检查，不编译 |
| 3 | 不做 git 写操作（不 commit / push / gc） | ✅ 只读 | 只执行 `git log` / `status` / `show` / `ls-files` / `rev-parse` / `branch` / `check-ignore`；`grep -rn 'git gc'` 在 `*.sh` / `*.py` 中 **0 命中** |
| 4 | 不写解锁 TX 发光代码 | ✅ 三个 GPON 包均为**关闭方向**写入 | M2：`writel(v & ~MISC3_LASER_OE, ...)` × 2、`v \|= MISC2_FUSE_SET`、`v &= ~MISC2_FUSE_CLR`、`writel(v & ~TEN_TX_DISABLE_MASK, ...)`；M3：编译期 `GPON_ALLOW_TX` 构建从不定义；M4：只碰刷机脚本，PON 相关一行未动 |
| 5 | 不生成 / 提交二进制 | ✅ 本次未生成任何二进制文件 | 本报告只新建 1 个 `.md`、改动 playbook 内 1 张表；仓库已跟踪二进制 **105** 个（`firmware_backup/`、`modules/` 历史存量），**c1c6677 未新增**（`git show --name-only c1c6677` 中 `.bin/.ko/.apk/.dtb/.img` 命中 0，33 个变更文件全为文本） |
| 6 | 文本纯 LF、末尾换行 | ✅ 全部文件字节级验证 | Node 逐字节检查 18 个相关文件：**CR=0、EOF_NL=true** 全部成立（含 `bcm6856_gpon_runner.c` 1189 行、6 个 M4 脚本、3 份设计文档、本报告与 playbook） |
| 7 | 只在 Boundary 内写文件 | ✅ 只写 2 个文件 | 本次新建 `docs/MILESTONE_ACCEPTANCE_REPORT.md`、只改 `docs/DSH_MASTER_PLAYBOOK.md` §1.2 一张表；未修改任何其他文件 |
| 8 | 不得声称 GitHub 已推送 | ✅ 如实写「本地已提交、未推送」 | `git branch -vv` → `main c1c6677 [origin/main: ahead 1]`；`git for-each-ref refs/remotes` → `origin/main = 76baecf`；`git log origin/main..HEAD` → 仅 `c1c6677`。**推送待网络恢复** |

### 5.1 工作区洁净度（如实记录，非美化项）

`git status --short` 在本次核实**开始时**输出：

```
?? docs/XRDP_CPURX_Refill_Protocol.md
?? docs/XRDP_Ring_Model_RootCause.md
```

核实过程中 Lead 已把这两个文件提交为 `e7fcea4`（`docs(xrdp): M1 root cause = ring model mismatch; CPU RX read-index protocol decoded`，2 文件 +305 行、**零二进制**），故 HEAD 从 `c1c6677` 前进到 `e7fcea4`。

核实**结束时**的 `git status --short` 只剩本任务自己产生的两行（均属授权的 Boundary 内改动）：

```
 M docs/DSH_MASTER_PLAYBOOK.md
?? docs/MILESTONE_ACCEPTANCE_REPORT.md
```

即：**除本任务授权的「1 改 1 新」外，工作区干净**。原验收要求的「`git status --short` 干净」在本任务完成时对**他人改动**成立、对**本任务产出**不成立 —— 本任务产出尚未 commit，按红线不做 git 写操作。

---

## 六、距离 M5 还缺什么

1. **M1 必须先闭环，否则 M5 无从谈起**：`retok > 9000` 的 13 MB 单次 `scp` 从未出现过。路径 B（CPU RX ring `+0x0C` 读索引推进）的三个待确认点（`rx_ring+0x0C` 基址、`rx_idx` 可否充当 shadow、是否需要 `core0+0xdfc` 回执）需 RE Agent 用交叉反汇编坐实后，才允许生成 v1.0.11 —— 当前已触发 playbook §5.3 停止规则（连续 3 轮失败）。
2. **M2 / M3 的 Gate 1 之后全空**：M2 的 CT210 编译门禁（`make package/kernel/bcm6856-gpon-runner/compile -j4` + 三步法）与真机门禁、M3 的 `make -C tests run` 实跑记录与镜像集成冷启，**一项都没有执行**。M5 现场要跑的 `gpon-ploamd status` / `gpon-ctl txcheck` 依赖这两个包真正编进镜像。
3. **M4 的写槽能力尚无真机证据**：路径 B（原厂 Telnet 免串口切槽）仍标「待实机确认」，`Boot image` 对应的 nvram 变量名未知；而 M5 要求设备能以 OpenWrt 冷启进 `0x00100000` —— 这一步现在只能靠串口，社区免串口方案未验证。

> 另需注意：M5 的硬判据之一是 **`TX_Bias = 0.000 mA`**。M2 / M3 的 TX 硬锁设计（编译期 + 运行期文件 + 双参数三重门禁，M2 五重熔断）已静态自证，但**从未在真机上与 `gpon-watch` 的读数对账**。M5 出行前应先在桌边补一次「`insmod` 后 `gpon-watch` 读到 0.000 mA」的实机自证。

---

## 七、附录

### 7.1 Commit hash（实测输出）

```
$ git log --oneline -n 4
e7fcea4 docs(xrdp): M1 root cause = ring model mismatch; CPU RX read-index protocol decoded
c1c6677 feat(gpon): M2 Runner microcode + M3 PLOAM/OMCI + M4 community install; M1 v1.0.10 audit
76baecf eth0 v1.0.8: fix SBPM BN leak in xmit (514-packet freeze still open)
95affc6 eth0 v1.0.6: align RX path with U-Boot v3 (514-packet freeze still open)

$ git rev-parse HEAD
e7fcea442c083af6bf70ae70613b18570006724c

$ git branch -vv
* main e7fcea4 [origin/main: ahead 2] docs(xrdp): M1 root cause = ring model mismatch; ...

$ git for-each-ref refs/remotes
76baecf3a7a5c936a945cbc53461cb34a44afed6 commit  refs/remotes/origin/main

$ git show --stat --oneline e7fcea4
 docs/XRDP_CPURX_Refill_Protocol.md | 150 ++++++++++++++++++++++
 docs/XRDP_Ring_Model_RootCause.md  | 155 ++++++++++++++++++++++++++++++
 2 files changed, 305 insertions(+)
```

→ **本地已提交 `e7fcea4`（M2/M3/M4 的交付提交为 `c1c6677`），领先 `origin/main`（76baecf）2 个提交；尚未推送，推送待网络恢复。**
> 复核基准：M2/M3/M4 的验收判据对应 `c1c6677`；`e7fcea4` 只新增 2 份 M1 取证文档，未改动任何代码或脚本，故上述 M2/M3/M4 结论不受影响。

### 7.2 日志路径清单

| 路径 | 行数 | 内容 | 是否入库 |
| :--- | ---: | :--- | :--- |
| `docs/logs/m1_v109_scp13mb.log` | 13 | v1.0.9 单次 13 MB `scp`，20.3 s，Broken pipe | ❌ 被 `.gitignore:4 (*.log)` 排除 |
| `docs/logs/m1_v109_wedge_serial.log` | 39 | v1.0.9 冻结后串口仍活，进 BusyBox shell | ❌ 同上 |
| `docs/logs/m1_v110_scp13mb.log` | 34 | v1.0.10 单次 13 MB `scp`，19.3 s，Broken pipe，含 `[VER] v1.0.10` | ❌ 同上 |
| v1.0.8 日志 | — | **不存在** | — |

> `git ls-files docs/logs` 返回 0 条 —— 三个日志文件均在磁盘上但**未入库**。本报告引用的所有日志内容均来自工作区实际文件读取。

### 7.3 关键文档清单

| 路径 | 行数 | 用途 |
| :--- | ---: | :--- |
| `docs/DSH_MASTER_PLAYBOOK.md` | 169 | 项目总纲（本次仅更新 §1.2 资产基线表） |
| `docs/M1_Test_Record.md` | 110 | M1 三版实测记录 + v1.0.10 HWSNAP 转录 |
| `docs/XRDP_v109_Refill_Audit.md` | 161 | v1.0.9 静态复核，D1 / D2 / D3 指令级结论 |
| `docs/XRDP_Ring_Model_RootCause.md` | 155 | v1.0.10 后根因取证：环模型混用（已在 `e7fcea4` 入库） |
| `docs/XRDP_CPURX_Refill_Protocol.md` | 150 | CPU RX ring 读索引协议破译（已在 `e7fcea4` 入库） |
| `docs/GPON_M2_Runner_GEM_Design.md` | 268 | M2 设计说明 |
| `docs/GPON_M3_PLOAM_OMCI_Design.md` | 470 | M3 设计说明 |
| `docs/GPON_M4_Community_Install_Design.md` | 312 | M4 设计说明 |
| `releases/openwrt-25.12-tewa1000g/FLASH_GUIDE.md` | 622 | 社区刷机指南（已入库） |
| `mainline_6.12_patches/0006-bcm6856-xrdp-eth-diagnostic-driver.patch` | — | 驱动补丁，**当前 `DRV_VERSION "v1.0.9"`** |

### 7.4 本次核实的数字总表（全部可追溯）

| 项 | 实测值 | 命令 |
| :--- | :--- | :--- |
| HEAD | `e7fcea4`（核实中由 `c1c6677` 前进） | `git rev-parse HEAD` |
| `origin/main` | `76baecf` | `git for-each-ref refs/remotes` |
| 工作区状态 | 仅本任务 1 改 1 新；他人改动已随 `e7fcea4` 入库 | `git status --short` |
| M3 `CHECK(` 计数 | **154**（含 1 处宏定义） | `grep -c 'CHECK(' .../test_gpon.c` |
| M3 断言执行数 | **166**（循环展开后） | 按 `for` 迭代数展开 |
| M3 测试函数 | **23**（`TEST(` 命中 24，含 1 处 `#define`） | `grep -c 'TEST(' ...` |
| M4 脚本数 / 行数 | **6 / 1544** | `ls -1` 计数、`wc -l` |
| M2 文件数 | **4**（1473 行） | `find ... -type f` 计数 |
| M3 文件数 | **13**（3575 行） | 同上 |
| M4 文件数 | **6**（1544 行） | 同上 |
| c1c6677 变更文件数 | **33**（+9862 / −286） | `git show --stat c1c6677` |
| e7fcea4 变更文件数 | **2**（+305 / −0，零二进制） | `git show --stat e7fcea4` |
| c1c6677 / e7fcea4 中的二进制 | **0 / 0** | `git show --name-only <hash>` 过滤 |
| 仓库已跟踪二进制存量 | 105 | `git ls-files` 过滤 |
| CRLF 违规文件 | **0**（抽查 18 个） | Node 逐字节 |
| `bash -n` 通过率 | **6/6** | `for f in *.sh; do bash -n "$f"` |
| 危险 CFE 命令命中 | **0** | `grep -nE` 拒绝名单正则 |

---

*本报告所有数字均来自实际文件读取或命令输出，未引用任何未经核实的设计声称。凡属设计文档声称而未复跑的项目，均已在对应小节显式标注「未满足 / 未留证」。*
