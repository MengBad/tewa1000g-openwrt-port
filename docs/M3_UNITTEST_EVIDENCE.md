# M3 PLOAM/OMCI 本地单元测试实测证据

状态：**已实测通过（native host）**；声称的 **23 测试 / 166 断言已核实，无差异**。

实测时间：2026-12-10T16:03:23+08:00（Asia/Hong_Kong）。

## 1. 结论（先给结果）

| 项目 | 实测值 | 声称值 | 是否一致 |
|---|---|---|---|
| 测试函数数 | **23** | 23 | ✅ |
| 断言执行数（CHECK 宏实际执行次数） | **166** | 166 | ✅ |
| 通过断言 | **166** | 166 | ✅ |
| 失败断言 | **0** | 0 | ✅ |
| 程序退出码 | **0** | — | — |
| 最终状态 | `STATUS: PASS` | PASS | ✅ |

23 个测试逐个 PASS，无一个失败。运行输出原句：

```
RESULT: 166 passed, 0 failed, 166 total
STATUS: PASS
```

## 2. 测试是怎么构建与运行的（实测查证）

套件位于 `openwrt_packages/bcm6856-gpon-ploam/tests/`：

- `tests/Makefile`：`all: test_gpon`；`run: test_gpon` → `./test_gpon`；`clean`。
  - `CC ?= cc`，`CFLAGS = -O2 -g -std=c11 -Wall -Wextra -Wno-unused-parameter -D_DEFAULT_SOURCE`。
  - 链接源：`../src/gpon_util.c gpon_ploam.c gpon_cfg.c gpon_sm.c gpon_omci.c`（**不含** `gpon_ploamd.c`，它自有 `main()`）。
  - 头：`../src/gpon.h`。
- `tests/test_gpon.c`：921 行，定义了 `TEST(name)` 与 `CHECK(cond, ...)` 宏；`g_pass` / `g_fail` 全局计数；`main()` 按顺序直接调用 23 个 `TEST()` 函数并打印总数。
- 计数口径：`CHECK()` 每命中一次即 `g_pass++` 或 `g_fail++`。源码中 `CHECK` 静态出现 153 处；差额来自 3 处循环内断言按迭代次数展开（`for (seq<3)` 3 次、`for (i<3)` 夹具 2 次×CHECK×2、`for (mode/ack/file)` 2×2×2=8 次）——**实际执行 166 条**，与运行输出一致。
- 负向夹具 `illegal_ranging_in_o2` 中那行 `EXPECT_STATE O4` 是**故意写错**的断言，运行时的 `[expected-failure] fixture illegal_ranging_in_o2: ... expected O4-Ranging` 是预期输出，不计为测试失败（该夹具由 `test_replay_fixtures` 用 `CHECK(... == GPON_E_PARSE)` 等正向断言验证其"以正确理由失败"）。

## 3. 环境与工具链（实测）

| 项 | 值 |
|---|---|
| OS | Windows，`Microsoft Windows NT 10.0.26300.0`，主机 `废物台式机` |
| 编译器 | MSVC `cl.exe` 19.44.35230（VS 2022 BuildTools，MSVC 工具集 14.44.35207），x64 |
| gcc / cc / clang / mingw / MSYS2 gcc | **均不可用**：`gcc --version`、`cc --version` 报"无法识别"；`C:\MinGW`、`C:\msys64` 不存在；Git Bash 存在（`C:\Program Files\Git\bin\bash.exe`）但其 `usr/bin/gcc.exe` 不存在，且启动报 signal-pipe ACL 错误 |
| WSL | 不可用：`wsl.exe --status` 返回 `WSL_E_ACCESS_DENIED` |
| Python | `py` 3.14.5 / `python` 3.12.4（本任务未用 python harness） |
| Git | 2.54.0.windows.1 |

## 4. 实际执行的命令

### 4.1 编译（官方 Makefile 无法直接跑：无 gcc/make 语义）

因本机无 gcc/cc，且 Git Bash 启动失败，使用 MSVC 直接编译同一组源文件，未修改任何源码：

```
vcvarsall.bat x64
cl /nologo /W3 /D_CRT_SECURE_NO_WARNINGS /FI<msvc_shim.h> /I../src \
   test_gpon.c gpon_util.c gpon_ploam.c gpon_cfg.c gpon_sm.c gpon_omci.c
```

`msvc_shim.h` 是**仅构建期**的强制包含头，内容只有：

```c
#ifndef __attribute__
#define __attribute__(x)
#endif
```

用途：`src/gpon_sm.c:37` 与 `src/gpon_omci.c:101` 使用了 GNU 的 `__attribute__((format(printf,2,3)))`，MSVC 不识别；shim 把它变成空操作（仅去掉编译期 printf 格式检查，不影响运行时行为）。该文件放在系统临时目录，**不在仓库内**；仓库中 `src/` 与 `Makefile` 一字未改。

编译结果：`cl` 退出码 0，生成 `test_gpon.exe`（224,256 B），无警告/错误输出。

### 4.2 运行完整套件

在 `tests/` 目录执行：

```
.\test_gpon.exe
```

退出码 0，输出见证据日志第 9–18 行。

### 4.3 逐测试 pass/fail 取证（因为原 harness 只打印总数）

原 `test_gpon.c` 的 `main()` 只打印总计数，**不打印逐个测试的结果**。为满足"pass/fail per test"的取证要求，另建临时驱动 `per_test_driver.c`：它以 `#define main gpon_shipped_main_unused` 后 `#include "test_gpon.c"` 的方式把原始测试翻译单元原样纳入，随后按 `main()` 中的顺序调用全部 23 个 `TEST()` 函数，在每次调用前后读取同一组 `static g_pass/g_fail` 计数器，输出每个测试的断言数与 PASS/FAIL。用同样的 MSVC 命令编译运行，退出码 0。

结果：**23 个测试逐个 PASS**，断言数分布如下（与总计 166 完全吻合）：

| # | 测试 | 断言 | # | 测试 | 断言 |
|---|---|---|---|---|---|
| 1 | test_ploam_crc_and_parse | 9 | 13 | test_omci_mac_bridge_port_config | 4 |
| 2 | test_o1_to_o2_requires_edge_and_psync | 8 | 14 | test_omci_mib_upload | 7 |
| 3 | test_o1_to_o2_requires_psync_lock | 2 | 15 | test_omci_get_all_alarms | 3 |
| 4 | test_full_ladder_o1_to_o5 | 17 | 16 | test_omci_not_implemented_is_loud | 9 |
| 5 | test_eqd_computation | 4 | 17 | test_omci_only_accepted_in_o5 | 2 |
| 6 | test_illegal_transitions_rejected | 10 | 18 | test_cfg_defaults_are_rx_only | 3 |
| 7 | test_assign_onu_id_serial_mismatch | 4 | 19 | test_cfg_parse_uci | 8 |
| 8 | test_lof_drop_and_deactivate | 4 | 20 | test_cfg_unknown_mode_falls_back_to_rx_only | 5 |
| 9 | test_omci_parse_build_roundtrip | 9 | 21 | test_rx_only_lock_is_airtight | 20 |
| 10 | test_omci_tcont | 8 | 22 | test_debugfs_text_parsers | 9 |
| 11 | test_omci_gem_port | 7 | 23 | test_replay_fixtures | 9 |
| 12 | test_omci_vlan_tagging_filter | 5 | | **合计** | **166** |

逐测试完整原文见证据日志第 27–50 行。

临时驱动、两个 `.exe` 以及 MSVC 产生的 `.obj` 全部在取证后删除；`src/` 与 `tests/Makefile`、`tests/test_gpon.c` 保持原样。

## 5. 证据文件

| 路径 | 说明 |
|---|---|
| `openwrt_packages/bcm6856-gpon-ploam/tests/unittest_native.log` | 完整运行转录：环境头、编译命令、原 harness 输出、逐测试明细、退出码（51 行） |
| `openwrt_packages/bcm6856-gpon-ploam/tests/unittest_native.md` | 同一转录的 `.md` 副本，内容在 ```text 代码块内 |

> **取证陷阱（已规避）**：`.gitignore:4` 的 `*.log` 会静默忽略 `unittest_native.log`（`git check-ignore -v` 确认命中；`git status` 显示 `!!`）。因此同时落了 `.md` 副本，它可被 git 正常跟踪（`git status` 显示 `??`），确保证据不会像 `EVIDENCE_CHAIN_FIX.md` 记录的那样"生成了却没入库"。本任务**未做 git add / commit**，由 coordinator 决定入库。

## 6. 仓库 / 工作树状态（实测）

| 项 | 值 |
|---|---|
| 仓库 | `D:\UserData\666\tewa1000g-openwrt-port` |
| 分支 | `main` |
| HEAD | `7030a194b047b0b1e8b6f6aee2c1c3bfcfba2401` |
| `git status --short -- openwrt_packages/bcm6856-gpon-ploam` | 编译残留清理后：`?? tests/unittest_native.md`（`.log` 被忽略不显示） |
| `git status --short -- docs/M3_UNITTEST_EVIDENCE.md` | 本报告生成前为空；生成后为新增未跟踪文件 |
| 源码改动 | **无**：`src/`、`tests/Makefile`、`tests/test_gpon.c` 均未修改 |
| 提交 | **未执行任何 git commit**；未执行 git gc |
| 硬件 | **未接触** COM3、ONT 192.168.1.1、PVE/CT210；全程 native host 离线运行 |

## 7. 与 playbook 声称的差异

**无差异。** `DSH_MASTER_PLAYBOOK.md` 第 25 行、`GPON_M3_PLOAM_OMCI_Design.md` 第 286 行声称的"23 测试 / 166 断言"经本机实跑确认精确成立：23 个测试函数全部执行且全部 PASS，166 条断言全部执行且全部 PASS。

需要说明的一处口径（非差异）：本机为 Windows，无 gcc/make，故用 MSVC + 构建期 `__attribute__` 空宏完成等价编译；这是**工具链替换**，不是测试内容替换——编译的源文件集合与 `tests/Makefile` 的 `SRCS` 完全一致，运行的是 `test_gpon.c` 原样的 `main()`。测试逻辑、断言数量与判据均未改动。

---

证据级别：**实测运行日志**（native host）；可信度：高（有完整转录、逐测试明细、退出码、编译命令与环境版本）。
