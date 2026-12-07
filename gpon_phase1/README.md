# BCM6856 GPON Phase 1 — RX-only 只读光口驱动

> 里程碑 3E/3F · 目标：在 **不写 Flash、不碰 COM3、不碰光猫** 的前提下，
> 用主线 Linux 6.12 从零构建一个**物理上无法发光**的 GPON 下行侦测驱动。
> 静态依据全部来自 [`docs/BCM6856_GPON_Blackbox_Recon.md`](../docs/BCM6856_GPON_Blackbox_Recon.md)。

## 目录内容

| 文件 | 作用 |
|---|---|
| `extract_pon_fw.py` | 从原厂 `rdpa.ko` 提取 14 份 Runner PON 微码（7×32 KB + 7×1 KB），逐项 MD5 校验 |
| `FIRMWARE_MANIFEST.txt` | 14 份微码的 offset/size/MD5 + 版权边界声明 |
| `firmware/` | 提取出的 `.bin`（**不提交 git**，见 `firmware/.gitignore`） |
| `bcm6856_gpon_rx.c` | Phase-1 RX-only 驱动源码 |
| `Makefile` | 外部模块编译（不改主内核树） |
| `bcm6856_gpon_rx.ko` | 编好的内核模块（编译后填入） |

## 1. 微码提取（可复现）

```bash
python3 extract_pon_fw.py --strict
# 14/14 MD5 OK；输出 firmware/ 与 FIRMWARE_MANIFEST.txt
```

- 来源：`tewa1000g-openwrt-port/modules/rdpa.ko`（5,271,304 B，`4.1.51 SMP preempt mod_unload aarch64`）
- 偏移是**绝对文件偏移**（已 4/4 验证，非 `.data` 段内相对）
- 命名：`bcm6856_pon_fw_0..6.bin`（Runner Core 指令流）+ `bcm6856_pon_predict_0..6.bin`（配对常量表）
- 配对规则：`fw_N` 必须与 `predict_N` 同序号配对加载
- 运行时路径：`/lib/firmware/brcm/bcm6856_pon_fw_0.bin` 等

**版权边界**：`.bin` 派生自 Broadcom 闭源 `rdpa.ko`，仅供自有硬件本地离线研究。
**只提交脚本与清单，不提交 `.bin`。**

## 2. 驱动安全设计（铁律）

1. **probe() 的第一条硬件写就是三重激光器熔断**，在任何其他初始化之前：
   - 保险 1（最强）：`FORCE_LBE_CONTROL @ 0x82db209c` 写 `0x0000000D`
     → CFG_FORCE_LBE=1 / OE=1 / OE_VALUE=1 / **VALUE=0**，LBE 恒低
   - 保险 2：`TEN @ 0x82db0001` 清 bit0 TXEN + bit7 MISCTXEN
   - 保险 3：`GEARBOX_0 @ 0x82db2004` 置 bit0/bit1 保持 TX FIFO/PG 复位
   - 补充：`EARLY_TXEN @ 0x82db2030` 置 bit26 BYPASS
2. **回读校验**（`(lbe&0x0b)==0x0b && (lbe&0x02)==0 && (ten&0x81)==0 && gbx&3==3 && early&bit26`），
   任一失败 → `probe()` 返回 `-EIO`，**拒绝加载**。
3. **全文件无任何 TX 发光/测距/突发/序列号发送代码**。只有寄存器读 + O1→O2 下行同步侦测。
4. `unload` 时再次触发熔断；`tx_killswitch` debugfs 节点写 `1` 只会**重新拉紧**熔断，永不放开。

## 3. debugfs 只读接口

挂载 debugfs 后位于 `/sys/kernel/debug/bcm6856_gpon_rx/`：

| 节点 | 权限 | 内容 |
|---|---|---|
| `status` | 0444 | TX_DISABLED 状态、O1/O2 判定、LOF/FEC/LCDG、21 个 PM 计数器 |
| `regs` | 0444 | WAN TOP / GPON MAC 关键寄存器实时值 |
| `tx_killswitch` | 0644 | 三重熔断逐位回读（写 `1` = 重新熔断，仅此一种写被接受） |
| `rx_sync` | 0444 | GTC PSync/Superframe 同步、PLOAM/PM 计数交叉验证 |

## 4. 编译（CT210，独立目录，零改动主树）

```bash
# 在 PVE 宿主：
pct exec 210 -- bash -lc 'mkdir -p /root/gpon_phase1_build'
# 上传源码/Makefile 到 /root/gpon_phase1_build/ 后：
pct exec 210 -- bash -lc 'cd /root/gpon_phase1_build && make -j4 -C <KDIR> M=$(pwd) ARCH=arm64 \
  CROSS_COMPILE=/root/work/openwrt-25.12/staging_dir/toolchain-aarch64_cortex-a53_gcc-14.3.0_musl/bin/aarch64-openwrt-linux-musl- modules'
pct exec 210 -- bash -lc 'modinfo /root/gpon_phase1_build/bcm6856_gpon_rx.ko | grep vermagic'
```

验收：`vermagic=6.12.120 SMP mod_unload aarch64`，零 Error / 零 Warning。

## 5. module 参数

- `dry_run=1`（默认 0）：不写任何硬件寄存器，仅打印；用于安全自检。
- `request_firmware("brcm/bcm6856_pon_fw_0.bin")` 仅**检查存在性**，不灌入 Runner（RX-only 不需要微码）。

## 6. 硬件寄存器基址（来自侦察报告）

- GPON MAC：`0x82db0000`，窗口 `0x1c00`
- WAN TOP：`0x82db2000`，窗口 `0x1000`
- O1 = `LOF=1`；O2 = `LOF=0 且 LCDG_STATE=1`（全程 TX 熔断不解除）
