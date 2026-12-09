# 项目交接索引

## 置顶：当前状态见 docs/ACCEPTANCE_REPORT_R69.md

M1 卡在硬件串口：光猫 USB-TTL 不在本机（COM3 是 ESP32-S3，状态 Unknown）。
插回串口后跑 scripts/boot_capture_all_probes.py 即可继续。

---

## M1 微码加载决策（待批准，暂缓）

M1 经 12 个版本排除了所有驱动侧机制，根因定位到 Runner 微码（CFE 的）
不把包投给 CPU。唯一有希望的方向是加载 M2 自己的微码，但那会写 TX 寄存器
（关激光方向，属硬件写操作）。**未经用户批准不执行。**

补充：一度以为应改读 core3+0x2680，已证伪并撤回；该表 CFE 下全为 0 且会 Synchronous Abort，驱动读 core0+0x800 是对的。见 docs/M1_CORE3_RETRACTED.md。

详见 `docs/M1_DECISION_TX_MICROCODE.md`，两个选项：
1. 批准加载 M2 微码（先 dry_run 验熔断，再 runner_load=1，全程 RAM）
2. 不批准，M1 停在纯静态逆向，不写任何硬件

---


> 更新时间：2026-12-09
> 当前 HEAD：`1f19836`
> 一句话状态：**M2/M3/M4 已交付并编译验证；M1 未闭环，环境阻塞在 PVE 本地盘 I/O 挂死。**

---

## 一、如果只有 5 分钟

```
1. 读 docs/MILESTONE_ACCEPTANCE_REPORT_V2.md   -- 完整验收状态
2. 跑 python scripts/acceptance_gate.py        -- 17 项离线检查，当前 17/17
3. 读 docs/PVE_RECOVERY_RUNBOOK.md             -- 环境恢复步骤（需人工）
4. 环境好了之后跑 scripts/boot_capture_all_probes.py -- 一次抓四个探针
```

---

## 二、里程碑状态

| 里程碑 | 状态 | 关键证据 |
|---|---|---|
| M1 eth0 满 MTU 13 MB | **未闭环** | 8 个版本失败，见 §3 |
| M2 Runner 微码 + GEM | 已编译验证 | `bcm6856_gpon_runner.ko` 144,920 B aarch64 |
| M3 PLOAM/OMCI | 已交付 | 166 断言全绿，rx_only 三重锁 |
| M4 社区安装脚本 | 已交付 | bash -n 6/6，黑名单自证 |

---

## 三、M1 调查：走过的路与被否的假设

### 3.1 八个版本

| 版本 | 改动 | 13MB | 断流 |
|---|---|---|---|
| v1.0.8 | 修 SBPM BN 泄漏 | FAIL | 19.2s |
| v1.0.9 | feed ring refill | FAIL | 20.3s |
| v1.0.10 | refill 字节序 D1/D2/D3 | FAIL | 19.3s |
| v1.0.11 | 写 rx_ring+0x0C | FAIL | 19.5s |
| v1.0.12 | 只读探测 | 数据有效 | — |
| v1.0.13 | 读 ri 观测 | FAIL | — |
| v1.0.14 | 清零归还 | FAIL | — |
| v1.0.15-18 | 四个探针 | **未编译** | — |

### 3.2 已排除的假设（不要重走）

| 假设 | 证伪依据 |
|---|---|
| SBPM BN 泄漏是主因 | v1.0.8 修了仍卡 514 |
| feed refill 有效 | `feed_refilled=514` 但 `retok` 不动 |
| 字节序是关键 | v1.0.10 修了仍卡 |
| 读索引在 `rx_ring+0x0C` | `ridx_head=0x012f` 不等于 `rx_idx=58` |
| `base+0x158` 是环头 | 两环 `mem-base` 差 360 vs 344，非固定 |
| 归还格式是瓶颈 | v1.0.13/14 单变量对照，结果相同 |

### 3.3 三个关键静态发现（未实机确认）

**发现 1：DTS 映射只有 4 KiB**

```
原: reg = <0x0 0x82c00000 0x0 0x1000>   结束于 0x82c01000
RNR_INST 在 0x82c10000               超出 60 KiB
```

驱动从 1.0.8 到 1.0.17 **根本读不到微码区**。已在 v1.0.18 修为 0x20000。

**发现 2：U-Boot 从不加载微码**

- `microcode_loader.c` 有 `bcmbca_xrdp_rnr_bringup()`，但**零调用点、未进 Makefile**
- `data_path_6856.c` 只在 MMU 表列 `0x82c10000`，不写内容
- 结论：`0x82c10000` 的指令来自 CFE

**发现 3：`retok=514` 的含义被误读过**

`priv->rx_retired_ok++` 在 skb 交付**之后**，数的是交付数不是到达数。
交付前有两道静默 `continue` 闸门（`w2 bit31`、`plen`），v1.0.17 已加计数器。
---

## 四、环境恢复后按顺序做的事

| 步 | 操作 | 判据 |
|---|---|---|
| 1 | CT210 编译 v1.0.18 | 日志无 ERROR、产物时间戳本轮、含 `v1.0.18` |
| 2 | 拉取 Image.v118 + squashfs.ubi.bin.v118 | 本地 sha256 与 CT210 一致 |
| 3 | 跑 `scripts/boot_capture_all_probes.py` | 四个探针都有输出 |
| 4 | 读探针结果定方向 | 见 §5 |

### 1 的具体命令

```bash
cd /root/work/openwrt-25.12
rm -f build_dir/target-aarch64_cortex-a53_musl/linux-bcm4908_generic/linux-6.12.120/.prepared_*
make -j4 > /tmp/f118.log 2>&1
grep -c 'ERROR:' /tmp/f118.log          # 必须为 0
grep -c 'v1.0.18' bin/targets/bcm4908/generic/*tianyi*initramfs.bin  # 必须 > 0
```

---

## 五、探针结果怎么读

### 5.1 v1.0.18 INST 校验（最高优先级）

```
INST@82c10000 verdict: swap_match=N/8 raw_match=M/8
```

| 结果 | 含义 | 下一步 |
|---|---|---|
| `N>=6` 或 `M>=6` | 微码是我们的 | 环方向继续 |
| 都不达标 | **CFE 加载了别的微码** | 先解决微码加载 |

### 5.2 v1.0.16 PDFIFO

```
PDFIFO done: slots_with_data=X/64 -> ...
```

| 结果 | 含义 |
|---|---|
| `X > 0` | Runner 往 PD FIFO 投递 → 驱动应改走 PD FIFO |
| `X == 0` | 交付路径仍是 CPU RX ring |

### 5.3 v1.0.17 drop 计数

| 结果 | 含义 |
|---|---|
| `drop_inval + drop_badlen` 很大 | 环里有描述符但内容坏 |
| 全为 0 | 环里确实只有 514 个 |

### 5.4 v1.0.15 SCAN

在 `mem-0x200..mem` 范围找 `entries` 特征值（1024 或其编码）。

---

## 六、安全红线状态

| 红线 | 状态 |
|---|---|
| wincu | 未调用 |
| git gc | 未执行 |
| 提交二进制 | **历史遗留 127 个**，见 `docs/BINARY_CONTAMINATION_AUDIT.md`，方案 B 待批准 |
| 未批准解锁 TX | 遵守（M2 零发光路径，M3 三重锁）|
| push 用 openssl | 每次都用了 |
| 不碰 mtd0/mtd2 | 全程未碰 |
| 未执行 ubiformat/切槽/冷启 | 遵守 |

---

## 七、当前阻塞

```
PVE 10.0.0.99   loadavg 40.63  cpu 33.6%
/mnt/data       I/O 挂死（type=dir, shared=0, 本地盘）
CT210           TCP 22 可连，无 SSH banner
```

**已试尽且无效的软件手段：**

- `POST /status/reboot` → UPID issued，loadavg 不变
- `POST /status/stop` → UPID issued，TCP 22 仍开
- `POST /status/shutdown` → UPID issued，无变化
- PVE SSH 2222 → 认证通过但 `open_channel` 超时

**唯一出路：宿主重启。** 见 `docs/PVE_RECOVERY_RUNBOOK.md`。

---

## 八、document 索引（按用途）

### 状态与验收

- `MILESTONE_ACCEPTANCE_REPORT_V2.md` —— 完整验收报告
- `M1_Current_Status.md` —— M1 六版对照
- `ACCEPTANCE_AUDIT.md` —— Lead 独立复核记录

### 环境

- `PVE_RECOVERY_RUNBOOK.md` —— **恢复步骤，照着做**
- `ENV_ROOTCAUSE_STORAGE.md` —— 根因取证
- `ENV_BLOCKER.md` —— 早期诊断

### M1 静态发现

- `M1_DTS_MAPPING_TOO_SMALL.md` —— 4 KiB 缺陷
- `M1_UBOOT_NO_MICROCODE_PROOF.md` —— U-Boot 不加载微码
- `M1_RUNNER_NEVER_INITIALIZED.md` —— 调用点为零
- `M1_RETOK_SEMANTICS.md` —— retok 含义纠正
- `M1_PD_FIFO_ALIVE.md` —— FIFO 活 / 环死
- `M1_INST_VERIFY_CRITERIA.md` —— 微码校验判据
- `M1_Gap344_Analysis.md` —— 344 字节假设的证伪
- `M1_RNRHDR_Invalidated.md` —— RNRHDR 数据作废

### 其他

- `BINARY_CONTAMINATION_AUDIT.md` —— 二进制污染审计
- `EVIDENCE_CHAIN_FIX.md` —— logs 入库修复
- `XRDP_514_Freeze_Disasm_Findings.md` —— 反汇编铁证

