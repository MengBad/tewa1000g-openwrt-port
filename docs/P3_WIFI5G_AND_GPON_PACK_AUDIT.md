# P3 离线审计报告 — 5G Wi-Fi (BCM4352) 可行性 + GPON M2/M3 入镜像审计

> 时间：2026-12-15（Asia/Hong_Kong）
> 性质：**纯离线只读审计**。未接 COM3、未碰光猫、未做 CT210 编译、未做 git commit。
> 方法：只读取本仓库日志/源码/Makefile/manifest + 内核源码实证引用（存于仓库文档）。每条结论给出 file:line 或日志行。
> 结论分级：**[实证]** = 本地日志/源码逐行可复现；**[方向性]** = 交叉判断但未在本仓库逐行核；**[缺口]** = 当前不具备、需改代码（本任务不做）。

---

## 0. 一句话结论

1. **5G Wi-Fi（BCM4352）主线开源驱动不支持**，硬结论不是空猜：`b43`(SoftMAC) 认到芯片但 PHY Type11(AC) 直接 `-EOPNOTSUPP(-95)`；`brcmfmac`(FullMAC) 的 PCIe ID 表根本没有 `0x4360/0x4352`，返回 `-ENODEV`。唯一实验路径是强开内核标为 `BROKEN and crashes driver` 的 `CONFIG_B43_PHY_AC`，未实机验证过关联/吞吐。PCI 实证 ID 是 **`14e4:4360`**（不是任务里举例的 `14e4:43b1`）。
2. **当前 NAND 镜像里没有内置 `gpon-ploam`(M3) 和 `gpon-runner`(M2)**，只有 Phase-1 `kmod-bcm6856-gpon-rx`(r4)。M2/M3 源码与 Makefile 齐备且已过 CT210 编包门禁，下次编镜像只需勾选两个 config 即可内置。
3. 插光纤一趟采集：`gpon-watch` + 7 个 debugfs 节点能拿到 **GTC 同步 / PLOAM 计数 / BWMAP 寄存器 / 光功率 DOM / SerDes CDR lock**；但 **[缺口] 原始 13 字节 PLOAM 帧 payload 未导出**，因此「OLT 厂商特征 / 具体 PLOAM 消息内容」拿不到原始字节，只能靠计数器 + M3 状态机间接推断。

---

## 1. 5G Wi-Fi（`0000:01:00.0`, `b43-phy0`）硬核核验

### 1.1 精确 PCI Vendor:Device ID（实证）

| 设备 | BDF | Vendor:Device | 角色 | 证据 |
|---|---|---|---|---|
| PCIe Root Port | `0000:00:00.0` | **`14e4:6856`** | BCM6856 自带桥（pcie0） | `docs/logs/m1_v112_serial_full.log:243` — `pci 0000:00:00.0: [14e4:6856] type 01 class 0x060400 PCIe Root Port` |
| PCIe Endpoint（5G） | `0000:01:00.0` | **`14e4:4360`** | BCM4352/4360 WLAN，class `0x028000` | `docs/logs/m1_v112_serial_full.log:251` — `pci 0000:01:00.0: [14e4:4360] type 00 class 0x028000 PCIe Endpoint` |
| PCIe Root Port（第二桥） | `0001:00:00.0` | `14e4:6856` | pcie1 | `m1_v112_serial_full.log:276` |
| PCIe Endpoint（2.4G） | `0001:01:00.0` | `14e4:a8db` | BCM43217，2.4G | `m1_v112_serial_full.log:284` |

- 更正任务里的猜测：5G 芯片 PCI ID 是 **`14e4:4360`**，不是 `14e4:43b1`。`43ba/43bb/43bc` 是 43602 系列（`docs/Milestone1D_WiFi_Ethernet_Roadmap.md:31`），与板上这颗不同。
- bcma 内部 chip id 是 `0x4352` rev `0x03`（`Milestone1D...md:15`），即：PCI `4360` / bcma core chip `4352` / 802.11 core `0x812` rev `0x2A`(=42) / Analog 12, Type 11 (AC), Rev 1。原厂 `wl` 驱动则把它叫 BCM4360（`docs/logs/m1_ramread_boot.log:128` `wl0: Broadcom BCM4360 ...`）——同一颗卡的三套命名，硬件一致。
- 关于 cb5 日志：`m1_cb5_coldboot.log` 含串口控制字符被工具判为 binary；但同机同板的 `docs/logs/m1_cb5_overlay_verify.log:176,282` 列出完全相同的 4 个 PCI 设备（`0000:00:00.0 0000:01:00.0 0001:00:00.0 0001:01:00.0`），`:222-224` 明确 `b43-phy0: Broadcom 4352 ... FOUND UNSUPPORTED PHY (Analog 12, Type 11 (AC), Revision 1) ... probe with driver b43 failed with error -95`。精确 Vendor:Device ID 取自同板同冷启序列的 `m1_v112_serial_full.log`，与 cb5 结论一致。

### 1.2 SoftMAC 还是 FullMAC（实证）

- **是 SoftMAC。** 判据：日志出现 `b43-phy0`，由 `bcma` PCI bridge 绑定 802.11 core `0x812` 后交给 `b43`（SoftMAC）接管。`bcma/host_pci.c:292` 的 `{ PCI_DEVICE(PCI_VENDOR_ID_BROADCOM, 0x4360) }` 在 `bcma_pci_bridge_tbl` 中（`Milestone1D...md:23-24`）。`CONFIG_B43_BCMA=y` 生效。
- 原厂闭源链路另一说：原厂 4.1.51 用 `wl.ko`（5MB FullMAC 风格闭源驱动）驱动这颗卡，但它绑死 4.1.51 内核 API（`docs/BSP移植可行性分析_实测驱动.md:49-59`），主线 6.12 用不了。

### 1.3 主线开源驱动（Linux 6.12 / OpenWrt 25.12）支持矩阵

| 驱动 | 类型 | 对 BCM4352/4360 的结论 | 证据级别 | 源码/文档实证 |
|---|---|---|---|---|
| `b43` | SoftMAC | **识别到芯片，但 AC PHY 不支持**：`FOUND UNSUPPORTED PHY` → `-EOPNOTSUPP`(-95) | [实证] | `main.c:4538` 打印并返回 `-EOPNOTSUPP`；fallthrough 在 `main.c:4529-4536`。`.config` 无 `CONFIG_B43_PHY_AC` → `B43_PHYTYPE_AC` 落 `default: unsupported=1`（`Milestone1D...md:37-51`） |
| `brcmfmac` | FullMAC | **完全不支持**：PCI ID 表无 `0x4360`/`0x4352` → `-ENODEV` | [实证] | `brcmfmac/pcie.c:2683-2719` 全表无这两项；`:2414-2419` 未匹配直接 `return -ENODEV`。全树搜 `0x4352`/`BRCM_CC_4352` 无命中（仅 `BRCM_CC_43525` 属 4365C 系列，`pcie.c:88`/`chip.c:729`）。`brcm_hw_ids.h` 无 `BRCM_PCIE_4360_DEVICE_ID`（`Milestone1D...md:26-32`） |
| `brcmsmac` | SoftMAC | **不支持**：仅覆盖 BCM4313/43224/43225 等遗留 bgn 芯片，不含 4352 AC PHY；本项目也从未用它 | [方向性] | 本仓库 docs 对 `brcmsmac` 零命中；结合 b43 已接管、`brcmfmac -ENODEV` 交叉判断。未在仓库内逐行核 `brcmsmac` 源码，故降为方向性 |

**硬结论**：OpenWrt 25.12 / Linux 6.12 的三款主线开源驱动里，**没有任何一款能驱动这颗 BCM4352 AC PHY**。`b43` 的路径被内核 Kconfig 硬性堵死：

```
b43/Kconfig:151-157:
  config B43_PHY_AC
      bool "Support for AC-PHY (802.11ac) devices (BROKEN)"
      depends on B43 && B43_BCMA && BROKEN
      help: Say N, this is BROKEN and crashes driver.
init/Kconfig:176-177:  config BROKEN  是无提示、无 default 的 bool，主线从不置 y
```

即使手工写 `CONFIG_B43_PHY_AC=y`，`olddefconfig` 也会清掉（`mainline_6.12_patches/README.md:149`）。

### 1.4 唯一实验路径（未验证，仅记录）

- 本地打 Kconfig 补丁去掉 `b43/Kconfig:152` 的 `&& BROKEN`，才会编入 `b43/phy_common.c:63` 的 `b43_phyops_ac`（实现在 `b43/phy_ac.c:79`）。固件已备齐：`b43/ucode42.fw`、`ac1initvals42.fw`、`ac1bsinitvals42.fw`（`Milestone1D...md:63-64`，已在 1D 阶段放入 initramfs）。板上 PHY Rev 1 正好在 `if (phy_rev > 1) unsupported=1` 的临界值内。
- 风险（内核明示）："BROKEN and crashes driver"，AC PHY 支持不完整 + SPROM 校准全零；能否关联/吞吐**未实机验证**。不推荐 brcmfmac 硬加 `0x4360` ID（FullMAC 需芯片内置固件+NVRAM，4352 是 SoftMAC，协议不匹配；`Milestone1D...md:66-67`）。

### 1.5 SPROM 核查（本地原厂文件 + 2.4G 是否需要补）

- **本地原厂 SPROM 文件存在，但在 CT210 上、不在 Windows 仓库**：`/root/work/v12_build/etc/wlan/bcm43217_TY968560D9CT_map.bin`（440 B，SPROM rev 11）是这块板的真实校准镜像（`mainline_6.12_patches/0005-...sprom-fallback.patch:23-25`）。Windows 仓库内 `glob *sprom* / *map.bin` 无该文件本身。
- **它的值已固化进补丁**：`0005-bcma-tewa1000g-bcm43217-sprom-fallback.patch` 新增 `drivers/bcma/sprom_tewa1000g.c`，通过 `bcma_arch_register_fallback_sprom()` 只为 `BCMA_CHIP_ID_BCM43217` 提供 fallback SPROM；关键字段 `il0mac=02:68:56:00:10:01`、`fem.ghz2.extpa_gain=2`（IPA，消除 `No 2GHz EPA gain table available`）、boardflags/PA 值来自 map.bin（patch `:38-45,60-66`）。对 5G BCM4352 明确返回 `-ENOENT`，不触碰（patch `:29`）。
- **2.4G `b43-phy1` 是否需要补 SPROM 提升稳定性/功率 → 已经补过并且生效，无需再补**：
  - 2A 阶段引入上述 fallback，2B 补齐 boardflags，2D 打开 PCIe inbound UBUS remap（修 `Fatal DMA error: 0x00001000`），2C 修 INTx 过度 unmask（`mainline_6.12_patches/README.md:60-66,126-128`）。
  - 实机结果：`iw dev wlan0 scan` 稳定扫出 8+ 个真实 2.4G 热点、固件 784.2 加载、零 DMA 错误（README.md:126-128）。cb5 冷启 `m1_cb5_overlay_verify.log:225-230` 再次确认 `b43-phy1: 43217 ... firmware 784.2 loaded, phy1-ap0 up`。
  - 补充：`m1_ramread_fdt.log:108` / `m1_ramread_boot.log:134` 的 `Neither SPROM nor OTP has valid image` 是**原厂 `wl` 驱动**链路（BCM4360 `wl0`）的日志，与 mainline `b43` 链路是两条独立路径，不能混为一谈。
- **5G 的问题不在 SPROM**：即便补 SPROM，`b43` 仍在 PHY 层就 `-EOPNOTSUPP` 了，根因是 AC PHY 主线无实现。

---

## 2. GPON M2 / M3 入镜像与光纤一趟采集审计

### 2.1 三个包现状（源码齐备）

| 里程碑 | 包 | 类型 | 加载方式 | 关键产物 | 源码路径 |
|---|---|---|---|---|---|
| Phase 1 | `bcm6856-gpon-rx` | kernel mod (r4, v0.4.0-phase1.7-rxonly) | **AUTOLOAD@90**，开机自加载 | `bcm6856_gpon_rx.ko` + `/usr/bin/gpon-watch` | `openwrt_packages/bcm6856-gpon-rx/` |
| M2 | `bcm6856-gpon-runner` | kernel mod (r2) | **NO AUTOLOAD**，手动 insmod | `bcm6856_gpon_runner.ko` + `/usr/bin/gpon-runner-watch` | `openwrt_packages/bcm6856-gpon-runner/` |
| M3 | `bcm6856-gpon-ploam` | userspace (r1, `PKGARCH:=all`) | procd init `gpon-ploam` | `gpon-ploamd` + `gpon-ctl` + `/etc/config/gpon` | `openwrt_packages/bcm6856-gpon-ploam/` |

- Phase-1 rx 包 `Makefile:27`：`AUTOLOAD:=$(call AutoLoad,90,bcm6856_gpon_rx)`。
- M2 runner 包 `Makefile:22-33`：`NO AUTOLOAD ON PURPOSE`，默认 `runner_load=0`，`runner_core_mask=0x01`，每次编程前重跑 `killswitch_assert()`；是 RX-only 零发射设计（`docs/GPON_M2_Runner_GEM_Design.md:135`）。
- M3 ploam 包 `Makefile:9-13,43-48`：纯用户态 RX-only，三把 TX 锁（编译宏 `GPON_ALLOW_TX` 未定义 + 运行时 `/etc/gpon/tx_authorized` 不安装 + `mode=tx --tx-ack`），`Makefile:81-82` 明确不装 `tx_authorized`。

### 2.2 当前 NAND 镜像里到底内置了什么（实证）

权威 manifest：`releases/openwrt-25.12-tewa1000g/openwrt-bcm4908-generic-tianyi_tewa-1000g.manifest`（164 行，正式镜像包清单）：

| 目标包 | 是否在正式镜像 manifest | 证据 |
|---|---|---|
| `kmod-bcm6856-gpon-rx` | ✅ **有** (`6.12.120-r4`) | manifest 第 25 行 |
| `gpon-diag` | ✅ 有 (`1`) | manifest 第 16 行 |
| `kmod-bcm6856-gpon-runner` (M2) | ❌ **没有** | 全 manifest 164 行无此条目 |
| `bcm6856-gpon-ploam` / `gpon-ploamd` (M3) | ❌ **没有** | 全 manifest 164 行无此条目 |

- 交叉印证：`releases/.../MANIFEST.txt:73-75` 只列 `kmod-bcm6856-gpon-rx-6.12.120-r4.apk`；无 runner/ploam apk 的正式镜像条目。
- M2/M3 编包门禁是**独立验证，不等于入镜像**：`docs/M2_M3_BUILD_VERIFICATION.md:22` 显示是在 `.config` 临时追加
  `CONFIG_PACKAGE_kmod-bcm6856-gpon-runner=m` + `CONFIG_PACKAGE_bcm6856-gpon-ploam=m` 后编译，`docs/ACCEPTANCE_AUDIT.md:37-44` / `docs/DSH_MASTER_PLAYBOOK.md:24-25` 确认产出 `bcm6856_gpon_runner.ko`(144920 B)、`gpon-ploamd`(39776 B) apk，M3 单测 166/166 PASS——但这些 apk 在 `packages-test/`，**没有进上面那份正式镜像 manifest**。

**结论（回答用户原问「当前 NAND 镜像里是否已内置 gpon-ploam / 下次编镜像只需勾选即可内置吗」）**：
- 当前镜像**没有**内置 `gpon-ploam`、`gpon-runner`，只有 Phase-1 `gpon-rx`。
- **下次编镜像勾选即可内置**：源码和 Makefile 齐备、CT210 编译门禁已过，只需在 `.config` 加
  `CONFIG_PACKAGE_bcm6856-gpon-ploam=m` 与 `CONFIG_PACKAGE_kmod-bcm6856-gpon-runner=m`，然后走内核包三步法（`make package/kernel/bcm6856-gpon-rx/compile -j4` → `make package/install -j4` → `make target/linux/install -j4`，`DSH_MASTER_PLAYBOOK.md:46-51`）。
- 注意事项：M2 是 kernel mod 且 NO AUTOLOAD，内置后**不会自动加载**，需现场 `insmod`；M3 装了就有 `gpon-ploamd`/`gpon-ctl`，但默认 `rx_only` 且三重 TX 锁全关。两个包都是零发射设计，内置本身不会让激光发光。

### 2.3 `bcm6856_gpon_rx` 的 `/sys` `/proc` 接口与一趟采集最大化

驱动导出 **8 个 debugfs 节点**（`/sys/kernel/debug/bcm6856_gpon_rx/`，`gpon_phase1/README.md:115-127`，源码 `bcm6856_gpon_rx.c:1206-1213`）：

| 节点 | 权限 | 内容 | 一趟采集价值 |
|---|---|---|---|
| `status` | 0444 | TX_DISABLED 总判、O1/O2 判定、LOF/FEC/LCDG/BIT_ALIGN、21 PM 计数器 | ★ 同步/告警状态 |
| `regs` | 0444 | WAN TOP（RESCAL/MISC_0..3/PLL）+ GPON TX/RX + BWMAP 全量实时值 | ★ 原始寄存器快照 |
| `tx_killswitch` | 0644 | 五重熔断逐位回读（唯一写：写 `1` 重熔断） | ★ 安全铁证（TX_Bias=0） |
| `rx_sync` | 0444 | GTC PSync/Superframe 同步、PLOAM/PM 计数交叉验证 | ★ OLT 下行是否同步 |
| `ploamd` | 0444 | `RX_PLOAM` ONU_ID/PARAMS + PLOAM 相关 PM 计数（PLONUCNT/PLBCSTCNT/PLOAMERR/PLENDERR） | ○ 仅计数/ID，无原始帧 |
| `bwmap` | 0444 | `BWMAP_RECORD` CONFIG/ENABLE/STATUS/READ_IF/RDATA（`RCD_DONE`、`LAST_PTR`） | ★ 证明有 grant 在跑 |
| `optical` | 0444 | SFF-8472 A2h DOM：Temp/Vcc/TX_Bias/TX_Power/RX_Power（raw I2C，板载 PMD mailbox 方案 0x51 常 N/A） | ★ 光功率 |
| `serdes_pmi` | 0444 | SerDes PMI 只读（实机读出 `0xd128/0xd01e/0xd005`）；可选 `serdes_rx_45=1` 应用 B-class 45 步 | ★ CDR lock 状态 |

**「插光纤一趟拿全套 OLT 侧真机参数」能力评估**：

| 目标参数 | 当前能力 | 判据 |
|---|---|---|
| GTC / Superframe 同步 | ✅ 具备 | `rx_sync` + `status`(LOF/BIT_ALIGN) |
| SerDes 锁定状态 | ✅ 具备 | `SERDES_STATUS`(CDR lock) + `serdes_pmi` 已实机读出非 N/A（`MANIFEST.txt:104-107`） |
| 光功率（RX_Power / TX_Bias） | ✅ 具备（部分 N/A） | `optical` DOM + `gpon-diag --all` 读 0x50 身份(SCTY/GPON_28L95)/0x51 DDM；板载 PMD 方案 0x51 可能 N/A（`gpon_phase1/README.md:110-113`） |
| BWMAP | ✅ 寄存器级 | `bwmap`/`regs` 有 BWMAP_RECORD 全套寄存器，能证明有 grant；**非逐 alloc-id 完整表解析** |
| PLOAM 消息 / OLT 厂商特征 | **[缺口]** 原始字节拿不到 | `ploamd_show()`（`bcm6856_gpon_rx.c:1121-1146`）只读 `RX_PLOAM_ONUID` 和 `RX_PLOAM_PARAMS` 两个控制寄存器 + PM 计数，**没有导出 13 字节 PLOAM 帧的 `content[0..9]` payload**。M3 的 `gpon_ploam_parse()` 能解析 13 字节帧（`gpon.h:144-150,170-175`），但 `gpon-ploamd` 是吃 debugfs 文本（`rx_sync` 那两行，`gpon_ploamd.c:27,190`），不是吃原始帧字节——所以 OLT 厂商特征、Serial_Number_ONU、Upstream_Overhead 具体字段等**无法从现有接口拿到原始 payload**。 |

**不改代码前提下的「一趟最大值」采集清单**（插纤后一次性执行）：

```sh
gpon-watch                       # 一次打印全部节点快照
cat /sys/kernel/debug/bcm6856_gpon_rx/{status,regs,rx_sync,ploamd,bwmap,optical,serdes_pmi,tx_killswitch}
gpon-diag --all                  # 光模块 0x50 身份 + 0x51 DDM 换算值
# 若下次镜像已勾选 M3：
gpon-ploamd status               # config + TX 门 + PLOAM 计数（文本级）
```

**要拿到「最全 OLT 侧原始参数」的缺口与建议（本任务不改代码，仅列出）**：
- 在 `bcm6856_gpon_rx.c` 新增一个只读 debugfs 节点，导出 `RX_PLOAM` 的 10 字节 `content`（从 `0x82db1028` 起的 PARAMS/数据寄存器，按 G.984.3 13 字节帧布局），并把 `gpon-ploamd` 的输入从「吃 debugfs 文本」改为「吃原始 13 字节帧」——这样 Serial_Number_ONU / Upstream_Overhead / Assign_ONU-ID / 厂商特征字段才能逐字节解析。
- BWMAP 若要逐 alloc-id，需要在 `bwmap` 里增加对 `BWMAP_RECORD` 表项的循环读出（`READ_ADDR`/`RDATA` 已在寄存器层暴露，缺的是遍历逻辑）。
- 这两项都属改驱动代码，**超出本次「不改代码」边界**，仅作为后续 M5 光纤房一趟采集的增强建议。

---

## 3. 红线遵守声明

本轮全程只读：日志/源码/manifest 的 `read`/`grep`/`glob`，加本审计报告一个 md 文件写入。未接 COM3、未操作光猫、未触发 CT210 编译、未做任何 git commit。所有涉及 TX 发光/切槽/写 Flash 的操作均未在本次范围内。

---

## 附：关键证据文件索引

- `docs/logs/m1_v112_serial_full.log:243,251,276,284` — 精确 PCI Vendor:Device ID
- `docs/logs/m1_cb5_overlay_verify.log:176,222-228,282-284` — cb5 冷启 PCI 列表 + b43-phy0/phy1 状态
- `docs/Milestone1D_WiFi_Ethernet_Roadmap.md:23-75` — SoftMAC/FullMAC 判定 + 内核源码行号证据
- `mainline_6.12_patches/README.md:149` — 5G 不支持总结 + brcmfmac/b43 源码引用
- `mainline_6.12_patches/0005-bcma-tewa1000g-bcm43217-sprom-fallback.patch:23-29,38-66` — 原厂 SPROM 文件与 fallback 实现
- `releases/openwrt-25.12-tewa1000g/openwrt-bcm4908-generic-tianyi_tewa-1000g.manifest:16,25` — 正式镜像包清单（只有 gpon-rx + gpon-diag）
- `docs/M2_M3_BUILD_VERIFICATION.md:22` + `docs/ACCEPTANCE_AUDIT.md:37-54` — M2/M3 独立编包门禁（非入镜像）
- `docs/DSH_MASTER_PLAYBOOK.md:20-25,46-51` — 资产基线 + 内核包三步法
- `gpon_phase1/README.md:115-164` + `openwrt_packages/bcm6856-gpon-rx/src/bcm6856_gpon_rx.c:1121-1213` — debugfs 节点与 PLOAM/BWMAP 接口
- `openwrt_packages/bcm6856-gpon-ploam/src/gpon.h:144-175` + `src/gpon_ploamd.c:27,190` — M3 解析能力与输入源（文本级）
