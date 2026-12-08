# GPON M4 — 社区免串口一键双槽安装与 sysupgrade 双槽升级设计

- 版本：v1.0.0
- 日期：2026-12-09
- 角色：Agent-Dev-C（离线研发，零硬件零编译）
- 适用设备：天邑 TEWA-1000G（Broadcom BCM6856，ARM64 A53，256 MiB NAND / 512 MiB DDR）
- 交付物：`scripts/community_install/` 下 6 个脚本 + 本设计文档 + 升级版 `releases/openwrt-25.12-tewa1000g/FLASH_GUIDE.md`

> 本文件只写纯文本源码/文档，零二进制、纯 LF、末尾带换行。
> 全程未接触 COM3、未访问 192.168.1.1、未起 TFTP、未连 PVE CT210、未执行 make、未做任何 git 操作。

---

## 0. 一句话结论

**能给社区用户做到「零串口零焊」的只有两件事：写 B 槽 + 用 sysupgrade 双槽升级。
切槽这一步仍然必须串口** —— 这是本项目证据链的硬结论，不是设计保守。

| 环节 | 免串口可行性 | 证据等级 |
|---|---|---|
| 写入非活跃 B 槽（mtd1） | ✅ 可以 | 原厂 telnet `root`/`admin` + 分号提权到 uid=0 已实机确认；原厂自带 `ubiformat`/`ubiattach`/`ubidetach` 已在 `tools_out.txt` 实机 `ls /bin` 输出中列出 |
| 切槽（改 Boot image） | ❌ 不行，必须串口 | 见第 3 节；Linux 侧改 NVRAM 的变量名与语义**全部待实机确认** |
| 回切原厂 | ❌ 同上，必须串口 | 同上 |
| sysupgrade 双槽升级 | ✅ 可以（系统已在跑时） | OpenWrt 自带 sysupgrade；目标槽由 platform.sh 决定 |

**任何一步误操作都不能变砖** 的根据是：原厂 `mtd2`（rootfs @ `0x03e00000`）在整个流程里**只读**。
只要 mtd2 完好，最坏情况也只是设备停在 CFE 提示符，敲 `c` 把 Boot image 改回 1 即可回原厂。

---

## 1. 分区事实（本文档所有脚本的唯一依据）

来源：`docs/DSH_MASTER_PLAYBOOK.md` §3.1、`mainline_6.12_patches/0004-arm64-dts-bcmbca-add-tewa-1000g.patch`、`docs/CFE完整信息档案.md` §八。

| 分区 | 物理 offset | 大小 | 名称 | 本项目策略 |
|---|---|---|---|---|
| mtd0 | `0x00000000` | 1 MiB | `nvram` | **永久只读**（含 CFE 参数、MAC、无线校准） |
| mtd1 | `0x00100000` | 61 MiB (`0x03d00000`) | `rootfs_update` | **唯一允许写入**（B 槽） |
| mtd2 | `0x03e00000` | 61 MiB | `rootfs` | **永久只读**（原厂 A 槽 = 回退底座） |
| mtd3 | `0x07b00000` | 128 MiB | `saf` | 只读 |
| mtd4 | `0x0fb00000` | 4 MiB | `data` | 只读 |

UBI 几何：`PEB = 131072 (128 KiB)`、`vid_hdr_off = 2048`、`data_off = 4096`、`LEB = 126976`。
发布镜像 `*-cfe.ubi.bin` = 13,107,200 B = 100 PEB，远小于 61 MiB 槽位。

> 注意：原厂固件的 `/proc/mtd` 编号与 mainline 不同（原厂 mtd0=rootfs、mtd3=nvram）。
> **本脚本族只认 mainline 编号**（mtd1 = rootfs_update），并在运行前用
> `/proc/mtd` 的**分区名字**做二次确认 —— 名字不对就 exit 1，不猜。

### 1.1 为什么「按名字确认」比「按编号确认」重要

原厂固件（`stock_mtd4_pon_snapshot.txt`）的分区表是：

```
mtd0: 03d00000 "rootfs"        mtd1: 03d00000 "rootfs_update"
mtd2: 00400000 "data"          mtd3: 00100000 "nvram"
mtd4: 03d00000 "image"         mtd5: 03d00000 "image_update"
```

mainline 的分区表是：

```
mtd0: 00100000 "nvram"         mtd1: 03d00000 "rootfs_update"
mtd2: 03d00000 "rootfs"        mtd3: 08000000 "saf"    mtd4: 00400000 "data"
```

两套编号里 `mtd1` 恰好都是 `rootfs_update`，但 `mtd0`/`mtd2`/`mtd3`/`mtd4` 的含义完全不同。
如果脚本只按编号判断，一旦在原厂固件下运行，就会把 `mtd2`（原厂 4 MiB `data` 分区）
当成原厂槽去「检查完好性」，判断全错。
所以 `lib_gate.sh` 的 `gate_resolve_target()` 强制要求：
**索引 1 + 名字 == rootfs_update + offset 推算 == 0x00100000 + size == 0x03d00000** 四项同时成立。

---

## 2. 脚本族设计

### 2.1 文件清单

| 文件 | 行数 | 职责 | 是否写 Flash |
|---|---|---|---|
| `lib_gate.sh` | 361 | 公共安全闸门：黑名单、槽位解析、sha256、干跑执行器 | 否 |
| `preflight_check.sh` | 212 | 写前只读体检（5 项硬检查） | 否 |
| `install_to_slot_b.sh` | 228 | 唯一的写路径：`ubiformat /dev/mtd1` | 是（唯一） |
| `switch_slot.sh` | 297 | 切槽操作卡（串口 / 免串口两条路） | 否 |
| `rollback_to_stock.sh` | 250 | 30 秒回切原厂 | 否 |
| `sysupgrade_slot.sh` | 196 | 双槽 sysupgrade 安全封装 | 是（经 sysupgrade） |

合计 1544 行。

### 2.2 统一安全模型

所有脚本：

1. 首行 `set -euo pipefail`。
2. **默认干跑**。`GATE_DRY_RUN=1`，只有 `--yes-i-understand` 才把 `GATE_DRY_RUN` 置 0。
3. `--dry-run` 与 `--yes-i-understand` 同时出现 -> `gate_assert_no_mode_conflict` 立即 exit 1。
4. 任何真实写操作都必须先过 `gate_assert_writable_target`：
   - 目标是 `/dev/mtd0|mtd2|mtd3|mtd4` -> exit 1（黑名单）
   - 目标不是 `/dev/mtd1` -> exit 1（连 `/dev/mtd5` 这种别名也拒绝）
5. 写入命令**只有一处**：`install_to_slot_b.sh` 里的
   `gate_run ubiformat "${GATE_TARGET_DEV}" -f "${IMAGE}" -y`。
   参数全部来自常量与已校验变量，不接受用户直接指定设备节点。

### 2.3 双校验的实现

```
本地 sha256（PC 侧 --local-image / --local-sha256）
   == 设备端 sha256（sha256sum <image>）
   == MANIFEST.txt / sha256sums 里的期望值（--expect-sha256）
```

三者任一不等立即 `gate_die`。
**真实写入时三者至少要有一个对照值**，否则 `install_to_slot_b.sh` 直接拒绝 ——
「自己跟自己比」不算双校验。

### 2.4 为什么用 ubiformat 而不是 dd

- `ubiformat -y` 会读取并保留坏块表（BBT），同时保留 PEB 擦写计数。
- 裸 `dd` 写整个 61 MiB 槽位会把 NAND 的 BBT 一起覆盖掉，坏块信息丢失，
  后续 UBI 挂载可能踩坏块导致挂载失败。
- 因此脚本里 `dd` **只用于 4 字节魔数读取**（`gate_read_magic`），从不用于写。

---

## 3. 切槽：两条路，以及为什么其中一条必须标「待实机确认」

### 3.1 路径 A：串口 CFE 敲 `c`（唯一有实机证据）

实机证据链：

| 证据 | 内容 |
|---|---|
| `docs/CFE完整信息档案.md` §八 | `p` 命令输出的完整板级参数表，含 `Boot image (0=latest, 1=previous)` |
| `docs/刷机成功记录.md` §4 | `c` -> (第2项) Run from = f -> (第6项) Boot image = 1 |
| 实测日志 `cfeparms.log` | `p` 输出全文，Boot image = 0 与 1 两种状态都出现过 |
| 实测日志 `bto2.log` | `c` 命令逐项应答实录，含 `Boot image ... : 1` 与 `command status` |
| 实测日志 `cfeset.log` / `cfefinal.log` | 同一流程多次复现 |

已知坑（必须写进用户文档）：

- **CFE 交互式 `c` 的行结束符是单个 `\r`，不是 `\r\n`。**
  自动化脚本发 `\r\n` 会让每次应答错位一格（`Host IP` 被填进 `Gateway`）。
  手工敲键盘不受影响，所以社区文档只要求手工操作。
- 只允许改 `Boot image` 一项，其余全部直接回车。
  这既是安全要求，也是实测出来的：`bto2.log` 里曾经因为错位把 `1` 填进了
  `Default host ramdisk file name`。

### 3.2 路径 B：原厂 Telnet 分号提权（只做只读探测，写操作待实机确认）

**已实机确认的部分：**

1. 原厂固件 `telnet 192.168.1.1`，`Login: root` / `Password: admin` 可登录，
   拿到 `$` shell（`docs/TX帧在core2SRAM_决定性发现.md` §32.1、`docs/硬件档案.md`）。
2. 在 `$` 下输入单个分号 `;`，shell 打印 `sh: syntax error: unexpected ";"`，
   但**权限上下文不回退**，之后 `echo $USER` = `root`，
   `Uid: 100 100 100 100` -> `Uid: 0 0 0 0`，`CapEff: 0` -> `0000003fffffffff`
   （`docs/TX帧在core2SRAM_决定性发现.md` §33.1，同文附实测前后对照）。
3. 原厂 rootfs 自带 UBI 工具与 Broadcom 工具，实机 `ls /bin` 输出可见
   `ubiformat`、`ubiattach`、`ubidetach`、`ubinfo`、`ubimkvol`、`ubirmvol`、
   `ubirsvol`、`ubiupdatevol`、`ubirename`、`ubiblock`、`mtdinfo`、`flash_erase`、
   `bcm_flasher`、`bcm_bootstate`、`bcm_boot_launcher`、`nvram`
   （`01_router-openwrt_光猫与路由器/logs-and-dumps_日志与中间数据/tools_out.txt`）。
4. 原厂 `/bin/nvram` 的用法已实机抓全（`nvram_sn.txt`）：
   `set / setflag / unset / get / getflag / show|dump|getall / loadfile / savefile / commit / restart`。
5. 原厂 `/bin/bcm_bootstate` 与 `/bin/bcm_boot_launcher` 存在，大小 9668 B / 5632 B，
   另有 `/data/boot_state_0`（18 B）（`stock_mtd4_pon_snapshot.txt` `boot_state` 段）。

**待实机确认的部分（本文档不编造）：**

| 未知项 | 状态 | 影响 |
|---|---|---|
| `Boot image` 对应的 nvram 变量名 | **未知** | 没有它就无法用 `nvram set` 改槽 |
| `nvram set` 后 CFE 下次启动是否真的换槽 | **未知** | 可能写进去了但 CFE 读的是另一份 |
| `bcm_bootstate` 的参数与语义 | **未知**（只有二进制存在这一条证据） | 可能是切槽正解，也可能只是只读查询 |
| `/data/boot_state_0` 的 18 字节内容与作用 | **未知** | 可能是槽位状态机的一部分 |

**因此 `switch_slot.sh --method vendor-telnet` 的行为是：**

- 只输出**只读探测命令卡**（`nvram show | grep -iE 'boot|image|slot|partition'`、
  `bcm_bootstate --help` 等），不自动执行任何写操作。
- 用户必须显式给 `--nvram-var NAME` 才会打印待执行的写命令，且打印前先过
  `gate_assert_cfe_line_safe`。
- 文档中该路径统一标注 **【待实机确认】**，并明写：
  「真正的切槽仍必须走路径 A（串口）。除非你愿意当第一个验证者，
   并接受『切了但没换槽』的结果。」

### 3.3 为什么脚本不自己开串口

`docs/DSH_MASTER_PLAYBOOK.md` §5.1 规定 `COM3` 由 **Agent-HW 独占**。
本角色（Agent-Dev-C）是离线研发，任何打开串口的代码都属于越界。
因此 `switch_slot.sh` / `rollback_to_stock.sh` 只**打印可照抄的操作卡**，
把「人需要动脑的部分」压缩到「照抄一个数字 + 敲回车」。

---

## 4. sysupgrade 双槽升级

### 4.1 目标槽由谁决定

OpenWrt 的 `sysupgrade` 走 `target/linux/bcm4908/base-files/lib/upgrade/platform.sh`，
本机型（`tianyi,tewa-1000g`）已在 `platform_expected_image()` /
`platform_identify()` 中登记（`FLASH_GUIDE.md` 附录 B 有说明）。
实际语义是：**写当前未运行的那一个槽**。

| 当前运行槽 | sysupgrade 写入 | 后果 |
|---|---|---|
| mtd2（原厂） | mtd1（rootfs_update） | 正常，回退底座完好 |
| mtd1（OpenWrt） | mtd2（rootfs 原厂） | **覆盖回退底座** |

`sysupgrade_slot.sh` 因此在第二种情况下默认拒绝，
必须显式 `--allow-stock-overwrite` 才放行。

### 4.2 封装额外挡住的三类错误

1. **镜像类型错**：`*initramfs*` 文件名直接拒绝；
   头 4 字节不是 `UBI#`（`55424923`）也拒绝。
2. **sha256 错**：真实升级必须给 `--expect-sha256`。
3. **不知道自己在哪个槽**：`gate_active_slot` 返回 `unknown` 时，
   干跑只告警，真实升级直接拒绝。

---

## 5. 验收自证

### 5.1 语法检查

```
$ for f in *.sh; do bash -n "$f" && echo "BASH_N_OK $f"; done
BASH_N_OK lib_gate.sh
BASH_N_OK preflight_check.sh
BASH_N_OK install_to_slot_b.sh
BASH_N_OK switch_slot.sh
BASH_N_OK rollback_to_stock.sh
BASH_N_OK sysupgrade_slot.sh
```

### 5.2 黑名单自证

```
$ grep -n 'ubiformat' *.sh
install_to_slot_b.sh:201:gate_run ubiformat "${GATE_TARGET_DEV}" -f "${IMAGE}" -y
```

全仓库只有这一行真正调用 `ubiformat`，且第一个参数是常量 `GATE_TARGET_DEV = /dev/mtd1`。
`mtd0/mtd2/mtd3/mtd4` 的全部出现位置见第 5.3 节，**没有一处出现在写路径上**。

### 5.3 危险 CFE 命令自证

```
$ grep -n 'GATE_CFE_DENY' *.sh
lib_gate.sh:42:readonly GATE_CFE_DENY="i e w wp ws kernp otpcfg saveenv"
lib_gate.sh:341:  for tok in ${GATE_CFE_DENY}; do
```

这 8 个 token 只作为**拒绝名单**存在，用于校验用户/脚本拼出的 CFE 输入行。
`grep -nE '(^|[;&|] *)(i|e|w|wp|ws|kernp|otpcfg|saveenv)( +[^ ]+)? *$' *.sh` 命中 **0 行**。

### 5.4 干跑实测

见 `FLASH_GUIDE.md` 第 2 节「一键安装」里的完整 `--dry-run` 输出，
以及本文件第 6 节的离线回归矩阵。

---

## 6. 离线回归矩阵（`GATE_ROOT_PREFIX` 自测钩子）

脚本族带一个只用于**离线自测**的钩子：`GATE_ROOT_PREFIX`。
真机上它为空，所有路径就是真实绝对路径；PC 上把它指向一个假根目录，
就能用假 `/proc/mtd` + 假 `/dev/mtd*` + stub `ubiformat` 跑完整流程。

| 用例 | 期望 | 实测 |
|---|---|---|
| 正常干跑 `install_to_slot_b.sh` | 打印计划，不写 | 通过 |
| 目标 `/dev/mtd0` | 黑名单 exit 1 | 通过 |
| 目标 `/dev/mtd2` | 黑名单 exit 1 | 通过 |
| 目标 `/dev/mtd3` | 黑名单 exit 1 | 通过 |
| 目标 `/dev/mtd4` | 黑名单 exit 1 | 通过 |
| 目标 `/dev/mtd5` | 非 mtd1 exit 1 | 通过 |
| `--dry-run` + `--yes-i-understand` | 冲突 exit 1 | 通过 |
| 真实写入但无 sha256 对照 | exit 1 | 通过 |
| 当前运行槽 = mtd1 | 自我擦除 exit 1 | 通过 |
| 镜像头非 `UBI#` | exit 1 | 通过 |
| sysupgrade 吃 initramfs | exit 1 | 通过 |
| 正常真实写入（stub ubiformat） | 只调一次 `ubiformat /dev/mtd1` | 通过 |

---

## 7. 红线遵守声明

| 红线 | 遵守情况 |
|---|---|
| 不触碰硬件（COM3 / mijia_plug / 192.168.1.1 / TFTP） | ✅ 全程零硬件，脚本不 open 串口、不连网 |
| 不访问 PVE CT210 / 不运行 make | ✅ 未访问、未编译 |
| 不做 git 操作 | ✅ 未 commit / push / gc |
| 不写任何解锁 TX 发光的代码或配置 | ✅ 本次交付只涉及刷机脚本与文档，PON 相关一行未动 |
| 不生成/提交二进制 | ✅ 只写 `.sh` 与 `.md` 纯文本 |
| 纯 LF + 末尾换行 | ✅ 全部文件 `perl -i -pe 's/\r\n/\n/g'` 归一后校验 |
| 只在 Boundary 内改文件 | ✅ 只动 `scripts/community_install/`、本文件、`FLASH_GUIDE.md` |

---

## 8. 后续待办（交给硬件官 / 协调者）

1. **实机确认 `Boot image` 的 nvram 变量名**：原厂 telnet 提权后
   `/bin/nvram show | grep -iE 'boot|image|slot|partition'`。
   拿到结果就能把路径 B 从「只读探测」升级为「免串口切槽」。
2. **实机确认 `bcm_bootstate` 语义**：`/bin/bcm_bootstate --help`。
3. **实机验证 `ubiformat /dev/mtd1` 在原厂固件下的可用性**：
   原厂 `/bin/ubiformat` 存在，但需要确认它对 `/dev/mtd1` 的写权限与
   mainline 的 `read-only;` 属性差异。
4. **真机跑一次完整链路**：preflight -> install --dry-run -> install --yes-i-understand
   -> 串口切槽 -> 冷启验证 -> rollback。
