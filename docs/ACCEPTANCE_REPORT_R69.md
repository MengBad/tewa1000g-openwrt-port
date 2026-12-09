# M1–M4 验收报告（第 69 轮，含全部撤回记录）

> 生成：2026-12-09
> HEAD：e3f7d02
> 门：24/24 · 自测 14/14 · 入库日志 11 篇

---

## 一、一句话状态

**M2/M3/M4 已交付并通过编译/单测；M1 未闭环，卡在硬件串口（光猫 USB-TTL 不在系统里）。**

---

## 二、里程碑

| 里程碑 | 状态 | 证据 |
|---|---|---|
| M1 eth0 13MB | ❌ 未闭环 | 见 §3 |
| M2 Runner 微码 | ✅ 编译验证(r2) | src 1315 行；.ko 148,840 B aarch64 BuildID 0e33f35e；含 ERR_PTR/复位门符号 |
| M3 PLOAM/OMCI | ✅ 交付 | 8 文件 SHA256 本地/CT210 一致；重新编译跑 166 passed/0 failed；rx_only 三重锁 |
| M4 安装脚本 | ✅ 交付 | 6 个 .sh bash -n 6/6；mtd1 专属 + mtd0/mtd2/mtd3/mtd4 黑名单 |

---

## 三、M1 真实进展（12 个版本 + 4 次撤回）

### 3.1 版本对照

| 版本 | 改动 | 结果 |
|---|---|---|
| v1.0.8 | 修 SBPM BN 泄漏 | FAIL 19.2s |
| v1.0.9 | feed ring refill | FAIL 20.3s |
| v1.0.10 | refill 字节序 REV32 | FAIL 19.3s |
| v1.0.11 | 写 rx_ring+0x0C | FAIL 19.5s（地址错）|
| v1.0.12 | 只读探测 | 数据有效 |
| v1.0.13/14 | 观测 ri / 清零归还 | FAIL（格式非瓶颈）|
| v1.0.15~19 | 四探针（SCAN/PDFIFO/drop/INST）| 已上机，见下 |
| v1.0.20 | 启用 PD FIFO 消费者 | FAIL（已撤回）|
| v1.0.21 | RINGHDR 只读探针 | 编译完成，**未上机**（串口阻塞）|

### 3.2 实测硬结论（保留）

| 结论 | 判据 |
|---|---|
| 微码不是我们的 | INST swap_match=0/8 raw_match=0/8 |
| UMAC 在收包 | GRPKT=0xd8ec (55,532) |
| Runner 在执行 | PCSTS 持续变化 |
| CPU RX ring 无投递 | ri=wi=57 恒定 11 秒 |
| PD FIFO 无真实包 | 0 个 plen>0 的槽 |
| drop_inval 是空扫计数 | 每秒 +14 万，非丢包 |

### 3.3 四次撤回（重要，避免重走）

| 撤回 | 原因 | 文档 |
|---|---|---|
| PD FIFO 是投递路径 | 那 3 个非零槽是 6-entry 索引表，plen=0 | M1_V118_CORRECTION.md |
| core3+0x2680 是收包表 | 文档记载 CFE 下全 0 + Synchronous Abort | M1_CORE3_RETRACTED.md |
| v1.0.16/19/20 方向 | 重走 playbook §3.2 已证伪路径（PD FIFO 1..63、0xdfc）| M1_PLAYBOOK_VIOLATION.md |
| COM3 变 JTAG 通道 | 实际是 ESP32-S3 占用 COM3，非光猫串口 | ENV_SERIAL_CORRECTION.md |

### 3.4 当前唯一未验证的假设

**READ INDEX 应写 `ring->base[0]` = 0x0127e368（16 位 BE），不是 rx_ring+0x0C。**

依据：rdpa.ko 反汇编 `rdp_cpu_ring_read_idx_ddr_sync @ 0x7acc8`：

```
7aeb8: ldr x3, [x4, #104]   ; ring->base
7aec0: ldrh w2, [x3]        ; base[0]
7aecc: add w2, w7, w2       ; accum_inc + base[0]
7aed8: strh w1, [x3]        ; 写 READ INDEX
```

驱动 `xrdp_rx_ridx_advance()` 门槛算对了（256 = 1024/4）但只计数不写硬件。

**v1.0.21 的 RINGHDR 只读探针就是为了确认这一点，已编译待上机。**

---

## 四、当前阻塞（硬件）

```
COM 端口  : 仅 COM1；COM3 是 ESP32-S3 (VID_303A) 且状态 Unknown
光猫      : 192.168.1.1 不在线（ping 失败）
smart plug: 10.0.0.223 ON，cycle 命令有效
PVE       : 10.0.0.99:8006 OPEN
```

**光猫 USB-TTL 串口线不在本机**，无串口则无法加载 RAM 镜像、无法操作 CFE。

### 需要人工

1. 把光猫 USB-TTL 插回，记下新 COM 号（非 COM3 则改脚本第 85 行）
2. 拔掉 ESP32-S3 避免混淆
3. 光猫可能卡在 CFE，接上后发 `ty` 或 `boot`

---

## 五、恢复后立即执行（已就绪）

```bash
python scripts/boot_capture_all_probes.py   # 加载 Image.v121 并抓 RINGHDR
ssh root@192.168.1.1 'echo 1 > /sys/module/bcm6856_xrdp_eth/parameters/xrdp_debug'
scp 13MB -> 设备 ; dmesg | grep RINGHDR
```

判据：`base[0]` 是否随 `retok` 变化
- 变 → 假设成立，v1.0.22 按反汇编写回 base[0]
- 不变 → 假设证伪，撤回

---

## 六、安全红线

| 红线 | 状态 |
|---|---|
| wincu | 未调用 |
| git gc | 未执行 |
| 提交二进制 | 历史遗留 127 个，见 BINARY_CONTAMINATION_AUDIT.md |
| 未批准解锁 TX | 遵守（M2 零发光，M3 三重锁；未加载 M2 微码）|
| push openssl | 每次都用 |
| 不碰 mtd0/mtd2 | 全程遵守 |
| 未 ubiformat/切槽/冷启 | 遵守 |
| 未写 TX 寄存器 | 遵守（M2 微码加载需批准，未执行）|

---

## 七、距 M5 还缺

1. M1 闭环（13MB 通关）—— 卡在串口硬件
2. 若 RINGHDR 假设成立，还需一次编译+上机验证 13MB
3. 之后才能 ubiformat mtd1 + CFE 切槽 + 冷启

---

## 八、第 72 轮更新

- M2 r2 **真正编译通过**（c754bbe）：.ko 144,920 → 148,840 B，含新增符号；
  此前几轮所谓编译验证用的是 build_dir 缓存旧产物，本轮抓到并修复。
- 修复 M2 源码格式串断裂（rnr_map 的 \n 写成真实换行），这是此前从未编译
  暴露的 bug；修后 odd-quote=0，编译 rc=0。
- 验收门抓到 M2 源码 CRLF 并已修回 LF（工作树问题，git 版本本就正确）。
- 光猫 192.168.1.1 在线但运行旧镜像（RINGHDR=0），驱动内建；
  SSH(系统 ssh)可用，但 telnet 拒绝、paramiko key 不匹配、无 USB 串口。
  **无法加载 v1.0.21，M1 仍卡在串口硬件。**

## 九、第 73 轮：M2/M3/M4 验证层级复核

为避免 M2 那样的假验证，本轮逐一复核了 M3/M4：

- **M3**：8 个源码文件 SHA256 本地与 CT210 全一致；用其 Makefile 重新编译并运行，
  实测 `RESULT: 166 passed, 0 failed, 166 total`、`STATUS: PASS`。这是真实验证，
  不是转录。
- **M4**：6 个脚本 bash -n 全 OK；`GATE_TARGET_DEV="/dev/mtd1"` 与
  `GATE_BLACKLIST_DEV="/dev/mtd0 /dev/mtd2 /dev/mtd3 /dev/mtd4"` 实测确认。
- **M2**：上一轮已修正为真实编译（.ko 148,840 B，含 r2 符号）。

**教训**：M2 前几轮的“编译验证”其实是 build_dir 缓存的旧产物（144,920 B，无 r2 符号）。
rc=0 + 时间戳新 ≠ 真产物；必须核对符号。此教训已进入工作准则。

M1 仍卡在无 USB 串口：COM 只有 COM1；光猫 192.168.1.1 在线但运行旧镜像
（RINGHDR=0），SSH(系统)可用但无加载通道。
