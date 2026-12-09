# M1-M4 验收报告（当前状态）

> 生成时间：2026-12-09
> 仓库：D:\UserData\666\tewa1000g-openwrt-port
> HEAD：8d35747
> 跟踪文件：659 | 文档：86 篇

---

## 一、一句话总状态

**M2 / M3 / M4 已交付并通过编译验证；M1 未闭环，但调查方向已从「调环格式」转向「Runner 是否加载正确微码」，并发现并修复了一个真实的 DTS 映射缺陷。**

---

## 二、里程碑状态表

| 里程碑 | 状态 | 验收判据 |
|---|---|---|
| M1 eth0 满 MTU 13 MB | 未闭环 | 单次 scp 传完 13,107,200 B |
| M2 Runner 微码 + GEM | 已编译验证 | aarch64 ELF + 零 TX 发光 |
| M3 PLOAM/OMCI + 单测 | 已交付 | 166 断言全绿 + rx_only 三重锁 |
| M4 社区安装脚本 | 已交付 | bash -n 6/6 + 黑名单自证 |

---

## 三、M1 专章

### 3.1 八个版本的实测结果

| 版本 | 关键改动 | 13MB | 断流 | 日志 |
|---|---|---|---|---|
| v1.0.8 | 修 SBPM BN 泄漏 | FAIL | 19.2s | m1_v109_scp13mb.md |
| v1.0.9 | feed ring refill | FAIL | 20.3s | 同上 |
| v1.0.10 | refill 字节序 D1/D2/D3 | FAIL | 19.3s | m1_v110_scp13mb.md |
| v1.0.11 | 写 rx_ring+0x0C | FAIL | 19.5s | m1_v111_scp13mb.md |
| v1.0.13 | 读 ri 并观测 | FAIL | - | m1_v113_v114_transcript.md |
| v1.0.14 | 清零归还 | FAIL | - | 同上 |
| v1.0.12 | 只读探测 | 成功 | - | m1_v112_serial_full.md（63KB）|
| v1.0.15-18 | 扫描/计数/微码验证 | 未编译 | - | 环境阻塞 |

### 3.2 关键实测（v1.0.13/1.0.14）

```
v1.0.13  写回地址   ri_adv=1  ri_stall=514  retok=515  retbad=0
v1.0.14  清零归还   ri_adv=1  ri_stall=513  retok=514  retbad=6
```

单变量对照：归还格式改变，Runner 接受率没变 → 格式不是瓶颈。
### 3.3 已排除的假设

| 假设 | 证伪版本 | 证据 |
|---|---|---|
| SBPM BN 泄漏是主因 | v1.0.8 | 修了仍卡 514 |
| feed ring refill 有效 | v1.0.9 | feed_refilled=514 但 retok 不动 |
| 字节序 D1/D2/D3 是关键 | v1.0.10 | 修了仍卡 |
| 读索引在 rx_ring+0x0C | v1.0.11 | ridx_head=0x012f 不等于 rx_idx=58 |
| base+0x158 是环头 | 静态推翻 | 两环 mem-base 差 360 vs 344 |
| 归还格式是瓶颈 | v1.0.13/14 | 两格式结果相同 |

### 3.4 最新发现（未上机验证）

**DTS 映射缺陷（已修复）**：

```
原: reg = <0x0 0x82c00000 0x0 0x1000>   4 KiB, 结束于 0x82c01000
RNR_INST 在 0x82c10000 -> 超出 60 KiB
```

驱动所有 priv->core0 + offset 访问都够不到微码区。**这是 v1.0.8~17 都没能验证微码的根本原因。**

**U-Boot 不加载微码（静态证实）**：

- microcode_loader.c 有 bcmbca_xrdp_rnr_bringup()，但零调用点、未进 Makefile
- data_path_6856.c 只在 MMU 表里列 0x82c10000，不写内容
- 所以 0x82c10000 的指令来自 CFE

### 3.5 待跑实验（按成本排序）

| # | 实验 | 判据 | 成本 |
|---|---|---|---|
| 1 | v1.0.18 微码验证 | swap_match>=6 或 raw_match>=6 -> 微码是我们的 | 读 8 字 |
| 2 | v1.0.16 PD FIFO dump | 有有效描述符 -> 走 PD FIFO | 读 64 槽 |
| 3 | v1.0.17 drop 计数 | drop 大 -> 描述符内容坏 | 已有计数器 |
| 4 | v1.0.15 环头扫描 | 找 entries 特征值 | 扫 512B |

---

## 四、M2 验收

### 4.1 编译产物（CT210 实测）

```
bcm6856_gpon_runner.ko   144,920 B
  ELF 64-bit LSB relocatable, ARM aarch64
  BuildID 5885bbdb8969040e2f6de0304350b9eaba01d54b
```

### 4.2 安全审计

| 检查 | 期望 | 实测 |
|---|---|---|
| AUTOLOAD | 不应生效 | 仅注释（第 22、68 行）|
| TX 发光符号 | 0 | 0 |
| netif_start_queue | 0 | 0 |
| killswitch | 应存在 | 13 处 |

### 4.3 文件

openwrt_packages/bcm6856-gpon-runner/ 4 个文件 1,473 行。

---

## 五、M3 验收

### 5.1 单测（CT210 实测）

```
RESULT: 166 passed, 0 failed, 166 total
STATUS: PASS
```

### 5.2 数字口径

grep -c 'CHECK(' = 154（含 1 处 #define）；静态断言点 = 153；
3 处 for 循环展开后 = **166**（与运行输出一致）。

### 5.3 rx_only 三重锁

| 层 | 机制 |
|---|---|
| 1 | 编译期 GPON_ALLOW_TX 未定义 -> 代码不存在 |
| 2 | 运行时 /etc/gpon/tx_authorized 文件（默认不存在）|
| 3 | 显式 CLI ack |

**自证测试**：一台默认配置的 ONU 被驱动到 O5 状态，us_staged=2 但 us_emitted=0。

### 5.4 文件

openwrt_packages/bcm6856-gpon-ploam/ 13 个文件 3,575 行。

---

## 六、M4 验收

### 6.1 bash -n（6/6 通过）

```
OK  install_to_slot_b.sh      OK  lib_gate.sh
OK  preflight_check.sh        OK  rollback_to_stock.sh
OK  switch_slot.sh            OK  sysupgrade_slot.sh
```

### 6.2 黑名单独立行为测试

```
/dev/mtd0 -> rejected    /dev/mtd2 -> rejected
/dev/mtd3 -> rejected    /dev/mtd4 -> rejected
/dev/mtd5 -> rejected（非目标）
/dev/mtd1 -> ALLOWED（正确）
```

### 6.3 sha256 门禁函数级测试

| 用例 | 结果 |
|---|---|
| 本地 != 设备端 | rejected |
| 设备端 != MANIFEST | rejected |
| 真写无对照值 | rejected |
| 全部一致 | passed |

### 6.4 唯一写入点

```
install_to_slot_b.sh:201:  gate_run ubiformat "${GATE_TARGET_DEV}" -f "${IMAGE}" -y
lib_gate.sh:23:            readonly GATE_TARGET_DEV="/dev/mtd1"
```

### 6.5 切槽诚实性

文档与脚本都明确标注「必须串口」，vendor-telnet 路径的 nvram 变量名标为「待实机确认」，未编造。

---

## 七、安全红线自检

| 红线 | 状态 | 证据 |
|---|---|---|
| 严禁 wincu | 未调用 | 全程只用 bash/ssh/python |
| 严禁 git gc | 未执行 | - |
| 严禁提交二进制 | **历史遗留 127 个** | docs/BINARY_CONTAMINATION_AUDIT.md |
| 严禁未批准解锁 TX | 遵守 | M2 零 TX 发光，M3 三重锁 |
| push 用 openssl | 遵守 | 每次都用了 |
| 不碰 mtd0/mtd2 | 遵守 | 全程未写 Flash |
| 未执行 ubiformat/切槽/冷启 | 遵守 | M1 未闭环，不做 |

---

## 八、当前阻塞

```
PVE 10.0.0.99   loadavg 36.35  cpu 36.5%
/mnt/data       I/O 挂死（本地 dir 存储，shared:0）
CT210           TCP 22 可连，无 SSH banner
```

**需人工在 PVE 宿主重启。** 步骤见 docs/PVE_RECOVERY_RUNBOOK.md。

---

## 九、commit 索引

| hash | 内容 |
|---|---|
| 8d35747 | v1.0.18 DTS 128 KiB + 微码验证探针 |
| b355e1e | 发现 DTS 映射缺陷 |
| 87c7d53 | 证明 U-Boot 不写微码 |
| 5b986ec | microcode_loader 零调用点 |
| 37e1e31 | v1.0.17 静默丢弃计数器 |
| e742bb7 | 二进制污染审计 |
| 843f2f1 | v1.0.16 PD FIFO dump |
| 132370c | PD FIFO 活 / RX 环死 |
| 650aea2 | PVE 恢复 runbook |
| 558501c | 根因 = /mnt/data I/O 挂死 |

---

## 十、距离 M5 还缺什么

1. **M1 必须闭环** —— 13 MB scp 通关是硬门槛，不过不能刷 mtd1
2. **微码状态必须确认** —— v1.0.18 探针回答「Runner 跑的是不是我们的固件」
3. **PVE 环境恢复** —— 当前硬阻塞

---

## 十一、诚实说明

本报告中：

- **M2/M3 的编译与单测** 是 CT210 实机输出，可信
- **M1 的八个版本失败** 有完整日志（v1.0.12 有 63KB 原始串口）
- **v1.0.13/14 计数器** 仅为转录，证据等级弱
- **v1.0.15~18 全部未编译、未上机**，只有源码级验证
- **DTS 缺陷与 U-Boot 不加载微码** 是静态分析结论，未经实机确认
