# M4 静态审计报告：社区安装脚本族（离线）

- 审计人：Agent-Dev-C（offline M4 audit owner）
- 审计时间：2026-12-10
- 审计对象：`scripts/community_install/` 6 个脚本 + `releases/openwrt-25.12-tewa1000g/FLASH_GUIDE.md`
- 模式：**纯离线静态审计**。未触碰 COM3 / 192.168.1.1 / PVE / CT210 / 任何硬件；未修改任何脚本；未执行 git commit / git gc / wincu。

---

## 0. 检查工具与限制（事实）

任务书要求对每个脚本跑 `bash -n` 并记录所用 bash 及版本。本机实际结果：

| 尝试 | 结果 |
|---|---|
| `C:\WINDOWS\system32\bash.exe` | WSL 桩，返回 `E_ACCESSDENIED`（乱码 UTF-16 输出）。无法执行。 |
| `C:\Program Files\Git\bin\bash.exe` / `usr\bin\bash.exe` | Git for Windows bash（MSYS2/Cygwin runtime），版本探测与 `bash -n` 均失败：`*** fatal error - couldn't create signal pipe, Win32 error 5`（沙箱阻止命名管道，`CYGWIN=nosigpipe` 也无效）。 |
| `win_bash`（插件持久 shell） | 拒绝：`SANDBOX_UNSUPPORTED`，仅 danger-full-access 可用；本会话为 workspace-write。 |
| Python 3 词法检查（fallback） | 已执行：行尾/配额、引号平衡、here-doc 起止、`case/esac`/`if/fi`/`do/done`/`{}` 配对。结果见下表。 |

**结论：权威 `bash -n` 在本会话环境不可执行**；按任务书 fallback 要求，用 Python 做基础语法结构检查，工具已记录。Git bash 文件存在（`C:\Program Files\Git\usr\bin\bash.exe`, 2,455,580 bytes），但无法在本沙箱启动。要在有完整 bash 的环境复核一条命令即可：

```
cd scripts/community_install && for f in *.sh; do bash -n "$f" && echo "PASS $f"; done
```

---

## 1. 逐脚本结果表

| 脚本 | 行数 | 语法检查 | mtd 写入点 | 危险 CFE 命令 | 判定 |
|---|---:|---|---|---|---|
| `install_to_slot_b.sh` | 228 | STRUCT-OK（Python 词法；`bash -n` 环境阻断） | L201 `gate_run ubiformat "${GATE_TARGET_DEV}" -f "${IMAGE}" -y`，`GATE_TARGET_DEV=/dev/mtd1`（lib_gate.sh L23）。唯一实际写 Flash 命令。 | 无（仅注释/帮助文本描述） | PASS |
| `lib_gate.sh` | 361 | STRUCT-OK（L352 `awk` 程序花括号属正常语法，人工确认） | 无写操作。`gate_read_magic()` L260/L262 用 `dd if=... bs=1 count=4` 仅读 4 字节魔数。`GATE_CFE_DENY` L42 为拒绝清单，永不执行。 | L42 定义拒绝名单：`i e w wp ws kernp otpcfg saveenv`（防御用途，非执行）；L341 `for tok in ${GATE_CFE_DENY}` 仅做校验。 | PASS（防御性定义） |
| `preflight_check.sh` | 212 | STRUCT-OK | 无。纯只读体检。 | 无 | PASS |
| `rollback_to_stock.sh` | 250 | STRUCT-OK | 无。只读体检 + 打印 CFE 操作卡；L220 `gate_assert_cfe_line_safe "/bin/nvram set ${NVRAM_VAR} 1"` 仅校验输入行，不执行。 | 无实际危险命令执行。L149 CFE 操作卡 `Boot image : 1` 属目标槽提示，非危险 token。 | PASS |
| `switch_slot.sh` | 297 | STRUCT-OK | 无。只打印操作卡；L247 `gate_assert_cfe_line_safe "/bin/nvram get ..."` 仅校验。 | 无。L90/L91 `BOOT_IMAGE_WANT` 仅取 `0`/`1`；L144/L166 操作卡填 0 或 1，无危险 token。 | PASS |
| `sysupgrade_slot.sh` | 196 | STRUCT-OK | L193 `gate_run sysupgrade ${SU_ARGS} "${IMAGE}"`。sysupgrade 由 OpenWrt 自身选非活跃槽，本脚本不直接点名 mtd 设备；L140-143 默认拒绝覆盖原厂 mtd2（需 `--allow-stock-overwrite`）。 | 无 | PASS（带条件警示） |
| **合计** | **1544** | 6/6 结构检查通过；权威 `bash -n` 因环境阻断未跑 | 见上 | 见上 | — |

行数核对：`228+361+212+250+297+196 = 1544`，与「6 scripts 1544 lines」声称**一致**。`bash -n 6/6` 声称**未能在本地证实**（环境阻断，见 §0），但 6/6 通过 Python 词法结构检查。

---

## 2. 硬规则逐条审计

### 2.1 Flash 写入只许 `/dev/mtd1`

对 6 个脚本所有含 `mtd` 的代码行做了全量扫描（忽略注释），结果：

- **实际写 Flash 的唯一命令**：`install_to_slot_b.sh:201` → `gate_run ubiformat "${GATE_TARGET_DEV}" ...`，其中 `GATE_TARGET_DEV="/dev/mtd1"`（`lib_gate.sh:23`）。`gate_run()`（L103-110）在 dry-run 下只打印不执行；真实写入需 `--yes-i-understand`。
- **写入前闸门**：`gate_resolve_target()`（lib_gate.sh L204-227）从 `/proc/mtd` 解析 mtd1，校验名字=`rootfs_update`、size=`03d00000`、offset=`0x00100000`；`gate_assert_writable_target()`（L190-199）双重校验设备==`/dev/mtd1` 且不在黑名单 `mtd0/mtd2/mtd3/mtd4`。
- **mtd0/mtd2/mtd3/mtd4**：全量扫描中，除注释、帮助文本、黑名单常量与只读解析函数外，**无任何写/ubiformat/dd 指向 mtd0/mtd2/mtd3/mtd4**。mtd2 仅被只读检查（`gate_stock_slot_intact()`, lib_gate.sh L232-251`）。
- `lib_gate.sh:260/262` 的 `dd` 是 `if=<path> bs=1 count=4` 读 4 字节魔数，只读，非擦写。
- `sysupgrade_slot.sh` 的 sysupgrade 由固件自行选槽，脚本层不直接写 mtd 设备；默认拒绝在 B 槽运行时覆盖原厂 mtd2。

**判定：硬规则满足**——唯一写点为 `/dev/mtd1`，无黑名单分区写入。

### 2.2 危险 CFE 命令 `i / e / w / wp / ws / kernp / otpcfg / saveenv`

- 全部 6 个脚本中，这些 token **仅出现在 `lib_gate.sh:42` 的拒绝名单字符串** `readonly GATE_CFE_DENY="i e w wp ws kernp otpcfg saveenv"`，以及 L341 的遍历校验。**无任何一处作为命令被执行**。
- `gate_assert_cfe_line_safe()`（L339-347）用该名单拒绝含危险 token 的输入行，属防御性设计。

**判定：满足**——无危险 CFE 命令执行。

### 2.3 CFE `Boot image` 只切 1↔0

- `switch_slot.sh`：L90 `--to-update` → `BOOT_IMAGE_WANT="0"`；L91 `--to-stock` → `BOOT_IMAGE_WANT="1"`。无第三个取值分支。
- L144 操作卡：`Boot image (0=latest, 1=previous) : ${BOOT_IMAGE_WANT}`（仅 0 或 1）；L166 只读核对同值。
- `rollback_to_stock.sh:149` 操作卡固定 `Boot image : 1`。
- 无脚本通过 nvram/cfe 命令写入超出 0/1 的值；vendor-telnet 路径 L240 `nvram set ${NVRAM_VAR} ${BOOT_IMAGE_WANT}` 仍为 0/1 且仅打印、需人工执行。

**判定：满足**——切槽逻辑只在 0/1 之间切换。

### 2.4 脚本不修改 Windows 主机网卡 IP

- 全量扫描 `ifconfig` / `ip addr` / `ipconfig` / `netsh` / `nmcli` / `route add` / `192.168.1.2`：6 个脚本中**无任何配置主机网卡的命令**。
- 唯一 IP 相关文本是 CFE 操作卡里的 `Gateway IP address : [回车]`（rollback L144 / switch L139），属提示文本，非执行。
- `FLASH_GUIDE.md` L47 提到"电脑网卡设静态 IP 192.168.1.2"，但那是**手册给用户的手工步骤**，不是脚本行为，且任务书仅约束脚本。

**判定：满足**——脚本不触碰主机网卡配置。

---

## 3. 声称核验

| 声称 | 实测 | 结论 |
|---|---|---|
| 6 scripts, 1544 lines | `228+361+212+250+297+196=1544` | ✅ 一致 |
| bash -n 6/6 | 权威 bash -n 因沙箱阻断未跑；Python 词法结构检查 6/6 STRUCT-OK | ⚠️ 本地未能证实，结构检查通过 |
| single mtd1 write point | 唯一写 Flash 命令 `install_to_slot_b.sh:201`，目标 `/dev/mtd1` | ✅ 一致 |

---

## 4. 具体缺陷清单（file:line）

**无阻断性缺陷。** 以下为并非缺陷、但需如实记录的观察项：

1. **环境限制（非脚本缺陷）**：权威 `bash -n` 未能在本会话执行（§0）。脚本本身经 Python 词法检查 6/6 结构完好，但"bash -n 6/6"这一具体声称的本地证据缺失，需在完整 bash 环境补跑一条命令。
2. **`sysupgrade_slot.sh:193`**（设计性条件风险，非缺陷）：sysupgrade 在 B 槽运行时默认写原厂 mtd2，脚本通过 L140-143 `--allow-stock-overwrite` 门禁拦截。属预期保护，需在真机验证时确认门禁生效。
3. **`rollback_to_stock.sh:214-219` / `switch_slot.sh:239-246`**（未实机确认路径）：vendor-telnet 写 nvram 命令仅打印、需人工执行，且 Boot image nvram 变量名尚未实机确认。脚本已明确标注"待实机确认"，属诚实降级，非静态缺陷。

---

## 5. 最终判定

**READY（针对 M4 静态/离线验收标准）**

依据：

- ✅ Flash 写入唯一指向 `/dev/mtd1`，mtd0/mtd2/mtd3/mtd4 无任何写入路径（源码级可证）。
- ✅ 危险 CFE 命令仅作防御性拒绝名单，零执行。
- ✅ CFE `Boot image` 切换仅在 0↔1。
- ✅ 脚本不修改主机网卡 IP。
- ✅ 行数 1544 与声称一致。
- ✅ 6/6 脚本通过 Python 词法结构检查（权威 bash -n 因环境阻断未能执行，须在完整 bash 环境补证）。

**保留项（不影响 READY 判定，但真机验收前必须补）**：

1. 在完整 bash 环境补跑 `bash -n` 6/6，补齐该声称的本地证据。
2. 真机层面验证 `install_to_slot_b.sh` 的 sha256 门禁与写后魔数回验、`sysupgrade_slot.sh` 的 `--allow-stock-overwrite` 门禁——这些属动态行为，静态审计无法覆盖。

本 READY 仅针对可离线验证的静态项；M4 的真机闭环仍需按 playbook 在上机环境完成。
