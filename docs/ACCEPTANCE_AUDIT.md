# M1–M4 独立验收记录（Lead 亲自复核）

> 时间：2026-12-09
> 复核者：DSH Lead
> 原则：不采信子 Agent 自述，每个结论都由可复跑的命令产出

---

## 一、M4 安装脚本 —— 独立行为测试通过

此前只有 Agent 自述，本轮做了**独立的黑名单函数行为测试**（stub 环境，不接触真机）：

```
$ bash _patch/blt.sh
FAIL blocklist hit: /dev/mtd0    /dev/mtd0 -> rejected
FAIL blocklist hit: /dev/mtd2    /dev/mtd2 -> rejected
FAIL blocklist hit: /dev/mtd3    /dev/mtd3 -> rejected
FAIL blocklist hit: /dev/mtd4    /dev/mtd4 -> rejected
FAIL target must be /dev/mtd1, got /dev/mtd5   /dev/mtd5 -> rejected
OK   target passed blocklist: /dev/mtd1        /dev/mtd1 -> ALLOWED (correct)
```

**六个用例全对**：五个非 mtd1 目标全部被拒，只有 `/dev/mtd1` 放行。

### 其他 M4 静态复核

| 检查 | 结果 |
|---|---|
| 危险 CFE 命令作为可执行语句 | **0 命中**（`grep -nE '^[[:space:]]*(i|e|w|wp|ws|kernp|otpcfg|saveenv)' *.sh` 无输出） |
| `ubiformat` 调用点 | 仅 `install_to_slot_b.sh:201` 一处，参数是常量 `GATE_TARGET_DEV` |
| `GATE_TARGET_DEV` | `lib_gate.sh:23` = `/dev/mtd1`（readonly） |
| `GATE_BLACKLIST_DEV` | `lib_gate.sh:34` = `/dev/mtd0 /dev/mtd2 /dev/mtd3 /dev/mtd4`（readonly） |
| 6 个脚本 `bash -n` | 全部通过 |

---

## 二、M2/M3 构建 —— 已在 CT210 验证（见 M2_M3_BUILD_VERIFICATION.md）

```
bcm6856_gpon_runner.ko  144920 B  ELF64 ARM aarch64 relocatable
gpon-ploamd              39776 B  ELF64 ARM aarch64 executable (musl)
```

安全审计：`AUTOLOAD` 仅注释、TX 发光符号 0、`netif_start_queue` 真实调用 0、killswitch 串 13 处。

---

## 三、M3 单测 —— 已在 CT210 独立复跑

```
$ cd openwrt_packages/bcm6856-gpon-ploam/tests && make run
RESULT: 166 passed, 0 failed, 166 total
STATUS: PASS
```

注：`grep -c 'CHECK('` 静态计数为 154（含 1 处 `#define`），
把 3 处 `for` 循环按实际迭代展开后为 166 —— 与运行输出一致。

---

## 四、M1 —— 四版全败，未闭环

| 版本 | 断流时刻 | 结论 |
|---|---|---|
| v1.0.8 | 19.2 s | SBPM 泄漏是真 bug，非主因 |
| v1.0.9 | 20.3 s | feed ring refill 跑了但无效 |
| v1.0.10 | 19.3 s | `feed_refilled=514` 证明 refill 在跑，`retok` 仍冻 |
| v1.0.11 | 19.5 s | `ridx_push=2` 但 `ridx_head=0x012f` ≠ `rx_idx=58`，地址空间错 |

详细证据：`docs/M1_Test_Record.md`、`docs/M1_v111_Falsified.md`

**M1 未通关，因此未执行 `ubiformat`、未切槽、未冷启；mtd0/mtd2 全程未碰。**

---

## 五、当前阻塞

CT210（10.0.0.221）与 PVE（10.0.0.99）**同时失联**，
本机 `10.0.0.x` 网段地址已消失（仅剩 Radmin VPN 的 26.181.170.123）。

```
$ ping 10.0.0.221
来自 10.0.0.150 的回复: 无法访问目标主机。
```

这不是操作造成的：承载该网段的以太网适配器已不在 `ipconfig` 列表中。

**影响**：v1.0.12（只读 MMIO 探测版）的编译与上机验证被阻塞。
代码已就绪（`_patch/v112src/`、`_patch/906-v112.patch`），网络恢复即可继续。

---

## 六、离线期间新增

`tools/rnr-ringhdr.c` —— 纯只读 MMIO 环形头探测工具，
不依赖内核驱动、不需要重新编译内核，上机即可 dump：

```
0x82c00000 + { 0x000, 0x800, 0x900, 0xC00, 0x1000 }  每个 8 个 16 位大端字
以及 DRAM 0x0127e4c0 的描述符表前 4 项做对照
```

用途：在重新编译驱动之前，先用一个独立工具把「读索引到底在哪」问出来。
编译需 OpenWrt aarch64 工具链（仅在 CT210 上，当前不可达）。
