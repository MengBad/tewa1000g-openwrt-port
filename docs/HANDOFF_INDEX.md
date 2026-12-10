# 项目交接索引

## 置顶：战略岔路决策点（第 124 轮）

**门 24/24 · 自测 14/14 · 两条技术路线，需用户拍板**

### 路线 A：playbook 主线（全开源）—— M1 卡死
OpenWrt 25.12 / Linux 6.12.120 自研 XRDP 驱动，槽位 mtd1 / Boot image=0。
- M1 eth0 13MB：❌ 120+ 轮、15+ 单点假设全证伪，根因=闭源 rdpa 数据面架构层
- 强证据：原厂 4.1.51 同硬件 13MB 通关（SHA256 一致）→ 硬件正常，故障在 mainline 驱动
- M2/M3/M4：✅ 离线交付+编译/单测/门检通过
- 详见 docs/M1_RUNNER_INIT_PATH.md、docs/UNIFIED_ACCEPTANCE_REPORT.md

### 路线 B：v13 发布基线（闭源 HAL）—— 已实证打通
OpenWrt 21.02.7 + Broadcom 4.1.51 全套闭源驱动，槽位 mtd5 / Boot image=1。
- 有线 ping 10/10 0% 丢包、动态 ARP、SSH/HTTP/HTTPS/DNS/DHCP 全通
- 双频 WiFi + USB + NAT 全通，中文 LuCI，零 panic
- 刷写读回 MD5 100% 一致，从未碰 mtd4/mtd0
- 详见 docs/FINAL_REPORT_owrt_v13.md、FINAL_REPORT_owrt_v9.md（工作区根）

### 关键矛盾
- playbook 判据：M1 = mainline eth0 13MB + mtd1 切槽（全开源）
- M4 脚本：明确拒绝 mtd5，只允许 mtd1（ACCEPTANCE_AUDIT.md 独立验证）
- 路线 B 是"替代路径"，按工作准则**不能冒充 M1 闭环**

### 需用户决策
1. 继续死磕路线 A（全开源，需开源重写 rdpa 数据面，数周级工程）
2. 转向路线 B（闭源 HAL 基座，承认非全开源，用它做 M5 光纤房验收）
3. 混合：v13 做日常功能基座 + mainline 继续攻坚作为长期目标

### 红线（不变）
未解锁 TX、未碰 mtd0/mtd2/mtd4、未 ubiformat/切槽/冷启落盘、push 用 openssl。
当前设备运行原厂 4.1.51，状态健康。

---
---|---|---|
| M1 eth0 13MB | 未闭环（14+ 假设证伪）| docs/M1_RUNNER_INIT_PATH.md、logs/m1_v123_calib.md |
| M2 Runner 微码 | 交付+编译验证 | .ko 148,840B aarch64，commit c1c6677/8a75ee1/71325f6/c754bbe |
| M3 PLOAM/OMCI | 交付+166 断言 | commit c1c6677、复核 0f5a33f |
| M4 社区安装 | 交付+门检 6/6 | commit c1c6677/46a5397/a678d5f/6857450 |
| M5 光纤房 | 预案就绪 | docs/M5_FiberRoom_Acceptance_Runbook.md |

### M1 关键事实（强证据）

1. **原厂 4.1.51 同硬件 13MB scp 两次通关（SHA256 一致）** → 硬件/网线/环境全正常
2. **mainline 6.12 + XRDP 驱动：13MB scp 稳定触发 eth0 死锁（可复现）** → 故障在 mainline 驱动与 CFE 微码交互层
3. **rdpa 是 CFE 固件，不在 mainline 内核**（/proc/modules、kallsyms 皆无）
4. **Runner 微码从未被初始化**：bcmbca_xrdp_rnr_bringup() 零调用、microcode_loader.c 不在 Makefile、INST 实测微码非我们的
5. 驱动 open 路径无破坏性写（tx_sweep 只读）；NAPI 正常（1ms hrtimer + budget 256）

### M1 已证伪清单（14+）

环格式、refill 字节序、读索引位置（DRAM +0x0C / base[0]）、归还格式、PD FIFO 投递、
consumer 接线、0xdfc ack、MMIO ring 头、rdpa 模块定位、U-Boot 判据对齐（valid-bit + no-refill）、
SRAM 写自检（写即死锁）。

### M1 唯一剩余路径

**Runner 微码加载**（从 rdpa.ko 提取 fw_binary_0 已验证，加载算法已确认，
必须 assert reset → 写 8192 words → release → wake）。
写的是 Runner 数字逻辑寄存器，不碰 TX/激光红线；但 reset 会让 eth0 临时停机，
需用户在线知情时执行。M2 加载器另含 6 个激光熔断写，需 TX 批准。

### 软件绕过串口：全部失败

/dev/mem(STRICT_DEVMEM)、/proc/kcore(no-image)、insmod(无头文件)、telnet(拒绝)、
JTAG(焊点损坏)、UART 桥(ESP32，重焊后仍无有效数据)。

---
---|---|---|
| M1 eth0 13MB | ❌ 未闭环 | 唯一阻塞：光猫 USB-TTL 串口未插回 |
| M2 Runner | ✅ 真编译通过 | .ko 148,840 B aarch64，含 r2 符号 |
| M3 PLOAM/OMCI | ✅ 实测通过 | 166 passed / 0 failed |
| M4 安装脚本 | ✅ 交付 | 6/6 bash -n + mtd1 守门 |

### 恢复 M1（串口插回后一步到位）

1. 核对新串口 VID/PID（当前 COM3 是 ESP32-S3 `303A:1001`，**不是**光猫串口）
2. 若端口变了，改 `scripts/boot_capture_all_probes.py` 第 85 行的 COM 号
3. 跑 `python scripts/boot_capture_all_probes.py` 加载 Image.v121
4. 开 debug 跑 13MB scp，判据：`base[0]` 的 BE16 是否随 `retok` 变化

v1.0.21 探针已静态审计通过（地址/解码/字节序与实测和反汇编一致），
一切就绪只差串口。详见 docs/ACCEPTANCE_REPORT_R69.md、M1_V121_PROBE_AUDIT.md。

### 软件绕过串口：全部试尽并失败

/dev/mem(STRICT_DEVMEM)、/proc/kcore(no-map 区读全 ff)、insmod(无 4.1.51 头文件)、
telnet(拒绝)、JTAG 桥(不通)、HTTP(无加载接口)。**串口是唯一出路。**
详见 docs/M1_SOFTWARE_PATHS_EXHAUSTED.md。

---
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

