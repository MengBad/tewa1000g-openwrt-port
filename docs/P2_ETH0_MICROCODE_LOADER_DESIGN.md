# P2：冷启 eth0 —— 完整 ETH-only Runner 微码加载器设计（100% 离线产出）

> 时间：2026-12-15 · 纯离线研发，未碰 COM3 / 未 SSH CT210 / 未重启光猫 / 未写任何 flash 或 GPON 寄存器
> 产物：`poc/xrdp_coldboot_eth0_init.c`、`poc/xrdp_fw.h`（自动生成）、`poc/Makefile`、`poc/gen_fw_header.py`
> 性质：等待大脑交付 CT210 + COM3 排他锁后上机验证；本轮只交付代码 + 设计 + 静态自检。

---

## 0. 结论前置（一页纸）

| 项 | 结论 |
|---|---|
| **选定路线** | **路线2 为主（原厂完整 7 槽微码 `fw_binary_0..6` + `fw_predict_0..6`），吸收路线1 的停核/写微码/唤醒序列** |
| **微码来源** | `uboot/net_port/fw/fw_binary_{0..6}.bin`（各 32768 B）+ `fw_predict_{0..6}.bin`（各 1024 B），共 7 槽覆盖 8 核（core6/core7 共用 slot6），合计 236544 B |
| **加载序列来源** | `uboot/net_port/microcode_loader.c`（停核 `QM_SW_RST_CTRL=0x82100004` → 写 8192 words → 释放 `0xffffffff` → `writel(1,0x82d00004)`）+ `runner_drv/rdp_drv_rnr.c:130-209`（真加载器 + PRED 写） |
| **core→image 映射** | `{0,3,2,1,4,5,6,6}`（Broadcom 6856 `rdp_core_to_image_map`，可用模块参数覆盖） |
| **INST@0x82c10000=9869f5ba… 定性** | **既不是 U-Boot `fw_binary_0`，也不是可识别微码 — 高熵、无 NOP(`fc000000`)特征，判为 CFE 自有微码 或 上电未初始化 SRAM 随机值；无论哪种，都证明冷启态与本地 7 槽微码不一致** |
| **真正硬墙（2K/Step2 实证）** | CFE 微码的 CPU-TX 线程不消费我们写的 PD 环（`wakeup` 不自清、PC_STS/egress 静止）= "nobody is listening"；需按完整 7 槽重载 + RC 域复位重配 |
| **绕开 memremap -6** | 用 `dma_alloc_coherent`（挂一个最小 platform device 提供 `struct device`）生成 payload 物理地址，彻底不碰 `memremap(0x10000, WC)` |
| **静态自检** | 括号全配平、7×2 微码头文件逐字节 = 源 bin、禁用地址 0 命中、无 `memremap`/`0x10000`、字节序 roundtrip 精确 |
| **下一步（需排他锁）** | arm=0 只读 → arm=1 加载校验 → arm=2 ARP+门铃；二值判据 `GTPKT 0→1` |

---

## 1. 取证材料清单（全部本地，已读）

| 文件 | 提供的关键事实 |
|---|---|
| `docs/P2_ETH0_COLDBOOT_PROBE_RESULTS.md` | 冷启实测：SBPM/QM/UNIMAC 就绪，唯一硬墙 `GTPKT=0`；写精准 CFE PD `w1=3c008041` + 真门铃 `writel(1,0x82d00004)` 后门铃卡 1 不自清、PC_STS 静止 |
| `mainline_6.12_patches/README.md` (2J/2K) | 真门铃=image0/thread1；`0x82c00800` 是 RX FIFO index 非 TX 门铃；CFE 与 rdpa 配的是**不同 XRDP image**；恢复 TX 需完整 `fw_binary_0..7` + RC 域电源周期 |
| `docs/M1_UBOOT_NO_MICROCODE_PROOF.md` | U-Boot `data_path_6856.c` 不写微码（只 MMU 页表项）；`microcode_loader.c`/`rnr_recover.c` 死代码未编译未调用 → 路线1 的 U-Boot 自带加载链在本地是**残缺**的 |
| `docs/M1_DECISION_TX_MICROCODE.md` | 旧 M2 因写 GPON `0x82db209c` 等 TX 寄存器触红线被卡；本轮 ETH-only 方案**完全绕开这批地址** |
| `uboot/net_port/microcode_loader.c` | 停核→写 8192 words(`MWRITE_I_32`/bswap)→释放 reset→唤醒 的完整骨架；`RNR_NOP=0xfc000000` |
| `uboot/net_port/runner_drv/rdp_drv_rnr.c:130-209` | 真加载器：`drv_rnr_load_microcode()` 用 `MEMSET_32(NOP)` 预填 + 逐字 `MWRITE_I_32` 写 `fw_inst_binaries[rnr][inst]`；`drv_rnr_load_prediction()` 写 PRED |
| `uboot/net_port/drivers/net/bcmbca/xrdp/access_macros.h:30-40` | **`MWRITE_I_32(a,i,r) = *((u32*)(a)+i) = swap4bytes(r)`** — 字节序权威定义 |
| `uboot/net_port/drivers/net/bcmbca/xrdp/bcmbca_xrdp_rnr_recover.c:34-48` | 8 核 INST 基址 `0x82c10000+core*0x20000`；`PC_STS@0x82d0005c`；CFE 加载后 INST 硬件写保护 |
| `uboot/net_port/drivers/net/bcmbca/xrdp/data_path_6856.c` | 1132 条 `access_log` 寄存器序列；其中 `0x41c1xxxx` 562 条映射到 `0x82c1xxxx`（CFG 别名），含 `0x82140000` **红线项，未纳入本模块** |
| `hardware/bcm6856_src/xrdp/bcmbca_xrdp_api.c:18-19` | `IMAGE_0_CFE_CORE_CPU_TX_THREAD_NUMBER=1`；`cfe_core_runner_image=0` |
| `uboot/net_port/fw/*` | 7+7 完整微码实物（本轮新确认，推翻 pmc_probe.c 里"只有 fw_binary_0"的过时断言） |

---

## 2. 路线选择与理由

### 2.1 为什么路线1（U-Boot 极简 ETH-only 微码）不作为主路

- `M1_UBOOT_NO_MICROCODE_PROOF.md` 用静态调用链证明：U-Boot 只调用 `data_path_init()` 的 `access_log_restore()` 寄存器表，**`data_path_6856.c` 全文只有一行 `0x82c10000` 且是 MMU 页表属性，不写任何微码**。
- 唯一会写 INST 的 `microcode_loader.c` 与 `rnr_recover.c` 均**未加入 Makefile、无调用者**，是设计半成品。
- 结论：所谓"U-Boot 自带极简 ETH-only 微码数组"在本地源码树里**不存在完整实现**，只有寄存器写入意图（562 条 CFG 别名写）+ 裸微码二进制。路线1 的价值退化为提供"停核/写/释放/唤醒"序列骨架，已吸收进本模块。

### 2.2 为什么路线2（原厂 7 槽微码）是主路

- 本地实物齐全：`fw_binary_0..6.bin` 各 32768 B = 8192 u32 = `RNR_INST_WORDS`，与 `rdp_drv_rnr.c` 的 `mem_inst_word_num` 完全对上；`fw_predict_0..6.bin` 各 1024 B = 512 u16 = `RNR_PRED` 容量。
- 7 槽覆盖 8 核（`core6/core7` 共用 slot6，与记忆中 `rdp_core_to_image_map={0,3,2,1,4,5,6,6}` 一致），正是 2K 里程碑说的"完整 `fw_binary_0..7`"的本地等价形态。
- 字节序已用 Broadcom `MWRITE_I_32=swap4bytes` 权威定义闭环验证（见 §4 自检）。

---

## 3. 微码来源、字节数、core 映射（交付标准 1）

```
uboot/net_port/fw/
  fw_binary_0.bin   32768 B   md5 F1E89B68DBE1
  fw_binary_1.bin   32768 B   md5 353288227C6A
  fw_binary_2.bin   32768 B   md5 64E0945AD1CF
  fw_binary_3.bin   32768 B   md5 07B0783CA1FE
  fw_binary_4.bin   32768 B   md5 B4931B6BAAE0
  fw_binary_5.bin   32768 B   md5 EBEF84AB9B92
  fw_binary_6.bin   32768 B   md5 67B23FB89A35
  fw_predict_0.bin   1024 B   md5 8CBCA2BCF8E6
  ... (fw_predict_1..6 各 1024 B)
```
- INST 每槽 32768 B；PRED 每槽 1024 B；7 槽合计 236544 B。
- core→image slot 映射：`{0,3,2,1,4,5,6,6}`（模块参数 `core_image_map` 可现场覆盖）。
- 8 核 INST 物理基址：`0x82c10000 + core*0x20000`（core0..7 → `0x82c10000/30000/50000/70000/90000/b0000/d0000/f0000`）。
- PRED 物理基址：`0x82c1c000 + core*0x20000`。
- 生成方式：`python3 poc/gen_fw_header.py` → `poc/xrdp_fw.h`（自动逐字节内嵌，运行期零文件依赖）。

---

## 4. 冷启 INST@0x82c10000 = 9869f5ba bf6f5f2f df5cadc7 f86c4dbb 定性（交付标准 2）

**判定：不是本地这套 `fw_binary_0`；是可识别度极低的 CFE 自有微码或上电 SRAM 随机值。两种可能都不影响结论——冷启 INST 内容与本地 7 槽微码不一致，必须重载。**

证据链（穷举三种字节序 + 全文搜索）：

| 检查 | 结果 |
|---|---|
| `fw_binary_0` 首 4 字 native LE 视图 | `06800016 fc000000 fc000000 06800024` |
| 按 Broadcom `MWRITE_I_32=swap4bytes` 写入后 SRAM readl 原始视图 | `16008006 000000fc 000000fc 24000000` |
| `fw_binary_0` 首 4 字 big-endian u32 视图 | `00000006 000000fc 000000fc 00000006` |
| 冷启实测 readl | `9869f5ba bf6f5f2f df5cadc7 f86c4dbb` |
| 冷启字 `baf56998`（`bswap(9869f5ba)`）字节序在 `fw_binary_0.bin` 全文出现次数 | **0** |
| 冷启 4 字在全部 `mtd*.bin` dump 中出现次数 | **0**（mtd0/1 实为 UBI 镜像，非裸 CFE，本地无裸 CFE 微码副本） |
| 冷启字是否符合 Runner NOP 模式 `fc000000` | 否（高熵、全字非零、无 NOP 规律） |

**独立交叉验证（历史产物 `poc/xrdp_fw_6856.h`）**：本地另有一份早先生成的微码头（748854 B，采用 pre-bswap32 约定，首字 `0x16008006`，写入即 verbatim）。本轮新生成的 `poc/xrdp_fw.h`（native 约定 + 运行时 `swab32`）与之在 SRAM 原始视图上 **8192 字逐字全等**（`EQUIVALENT=True`）。冷启 `9869f5ba…` 与这两个头文件所代表的同一套微码 SRAM 视图**都不匹配**（`cold==hist SRAM raw? False` / `cold==mine SRAM raw? False`）——两份独立产物、两种字节序约定共同支撑证伪结论。

补充反证：`docs/P2_ETH0_COLDBOOT_PROBE_RESULTS.md:14` 曾判"INST 前 4 字全非零随机微码 = CFE 已加载"，属**把"非零"误当"有效微码"**。真正判据应与已知微码精确比对——本轮比对证明不匹配。因此 §4.2/§8.6 的"复用 CFE 已加载微码"路线前提不成立，正好解释为何 arm=3 逐位命中 CFE PD 格式却 `GTPKT delta=0`（微码不认我们的环）。

---

## 5. 模块设计（`poc/xrdp_coldboot_eth0_init.c`）

### 5.1 三段探针（单变量，`arm` 参数）

- `arm=0`：**纯只读**，dump QM_RST/GLOBAL/WAKEUP/PC_STS/GTPKT + 8 核 INST[0..3]/PRED[0]，零写入。
- `arm=1`：assert reset (`writel(0, 0x82100004)`) → 每核先用 `RNR_NOP=0xfc000000` 预填 8192 words → 逐字 `mwrite_i32` 写全 32 KiB → PRED 逐 u16 写 → **逐字读回与源数组比较（等价 `memcmp==0`）** → release reset (`0xffffffff`) → 两次采样 `PC_STS`（判断是否活跳）。
- `arm=2`：`arm=1` 全部 + `dma_alloc_coherent` 生成 60B ARP 帧 payload → 向 `0x82c40780` 写 16B CFE 格式 PD（`w0=0, w1=3c008041, w2=00100014, w3=00000020`，逐字节大端）→ 敲真门铃 `writel(1, 0x82d00004)` → 轮询门铃自清零 + `GTPKT` 变化。

### 5.2 红线遵守（代码级）

| 禁区 | 代码中出现次数 |
|---|---|
| `0x82db0000..0x82dbffff`（GPON/WAN_TOP） | 0 |
| `0x82d98000/+0x14/+0x18`（UBUS） | 0 |
| `0x82140000` | 0 |
| `memremap` / `0x10000` 低端窗 | 0 |

允许写入的 MMIO 严格限于：QM_SW_RST_CTRL `0x82100004`、8×INST/PRED、RNR_GLOBAL `0x82d00000(+0/+4/+0x5c)`、UNIMAC MIB `0x82da8000(+GTPKT)`、CFE PD ring `0x82c40780`。**无任何 flash/mtd/槽位/CFE 配置写。**

### 5.3 绕开 `memremap(0x10000) -6`

Step2 实证 `memremap(0x10000, 0x8000, MEMREMAP_WC)` 在冷启内核返回 NULL（内核拒绝 WC 映射已归属 System RAM 的低端地址）。本模块改用 `dma_alloc_coherent` 申请 payload，直接用 DMA 物理地址；为拿到合法的 `struct device`（6.12 下 NULL 会 WARN_ON 且无 dma_mask），注册一个最小 `platform_device("xrdp-eth0-probe")`，退出时反注册。

### 5.4 字节序（关键）

`mwrite_i32()` = `writel(__swab32(native), addr+i*4)`；`mread_i32()` = `__swab32(readl(...))`；PRED 写 `writel(__swab32((u16)val), ...)`。与 `access_macros.h:37-40` 的 `swap4bytes` 语义、`rdp_drv_rnr.c:180-183` 的 `MWRITE_I_32` 调用完全一致。Python 模拟 roundtrip 验证 slot0 word0 `06800016 → 16008006 → 06800016` 精确还原。

---

## 6. 静态自检结果（本机，无交叉编译树）

| 检查项 | 结果 |
|---|---|
| 大括号 `{ }` / 小括号 `( )` / 方括号 `[ ]` 配平（剔除注释与字符串后） | 33/33、243/243、配平 0 下溢 ✅ |
| 词法级括号 depth=0 underflow=0 | ✅ |
| 微码头文件 7×binary(32768B) + 7×predict(1024B) 逐字节 = 源 `.bin` | 14/14 `OK`，`ALL_BYTE_EXACT=True` ✅ |
| 禁用地址 `0x82db` / `0x82d98000` / `0x82140000` | 各 0 命中 ✅ |
| `memremap` / `0x10000` | 0 命中 ✅ |
| `dma_alloc_coherent(NULL,...)` | 已消除（0 命中）✅ |
| 字节序 `swap4bytes` roundtrip | slot0 两字精确 ✅ |
| 与历史 `xrdp_fw_6856.h`（pre-bswap 约定）SRAM 视图逐字等价 | 8192/8192 words `True` ✅ |
| 必需文件齐全 | 4/4 OK ✅ |

> 说明：本机无 gcc/clang/ARM 内核树，无法做真实 `make`。上机后第一步就是 CT210 `make -j4`（见 §7），以真实编译器为准；静态自检只保证词法/红线/数据一致性。

---

## 7. 上机验证命令（待大脑交付 CT210 + COM3 排他锁后执行）

### 7.1 编译（CT210）

```sh
cd /root/work/cbprobe        # 或大脑指定的独立临时目录
# 拷贝本轮 4 个文件：xrdp_coldboot_eth0_init.c / xrdp_fw.h / Makefile / gen_fw_header.py
# 若需在 CT210 现场重生成头文件：python3 gen_fw_header.py /root/work/fw ./xrdp_fw.h
make -j4 \
  KDIR=/root/work/openwrt/build_dir/target-aarch64_cortex-a53_musl/linux-bcm4908_generic/linux-6.12.120 \
  ARCH=arm64 CROSS_COMPILE=aarch64-openwrt-linux-musl-
gzip -9 -c xrdp_coldboot_eth0_init.ko > xrdp_coldboot_eth0_init.ko.gz
md5sum xrdp_coldboot_eth0_init.ko
# 预期 vermagic: 6.12.120 SMP mod_unload aarch64
```

### 7.2 传输（COM3，沿用 BRIDGE v4，逐块 hex + prompt 确认）

```sh
# 与 Step2 相同：gzip → hex → printf '\xNN' 分块 64B/块推入
# 目标 /tmp/xrdp_coldboot_eth0_init.ko.gz，推完 md5 双端核对
```

### 7.3 加载与判据（单变量逐级）

```sh
insmod /tmp/xrdp_coldboot_eth0_init.ko arm=0        # 只读快照，核对 before 状态
rmmod xrdp_coldboot_eth0_init
insmod /tmp/xrdp_coldboot_eth0_init.ko arm=1        # 加载 7 槽微码 + 读回校验
dmesg | grep XRDP_BOOT     # 看 "VERIFIED" 还是 "WRITE-PROTECTED / VERIFY FAILED"
rmmod xrdp_coldboot_eth0_init
insmod /tmp/xrdp_coldboot_eth0_init.ko arm=2        # + ARP + 门铃
dmesg | grep XRDP_BOOT     # 看 doorbell consumed 与 GTPKT delta
rmmod xrdp_coldboot_eth0_init
```

- **二值判据**：`GTPKT after - before > 0` 且门铃自清零 → 冷启 eth0 数据面打通。
- 若 arm=1 显示 `WRITE-PROTECTED`：证实 CFE 的 INST 硬件写保护，需按 2K 结论做 **RC 域电源周期**（`drivers/net/bcmbca/xrdp/pmc_probe.c` 的 PMB keyhole off→on 序列）——**该步骤的 PMB 基址与合法性须大脑确认后单独实施，本轮未纳入**。
- 若 arm=1 VERIFIED 但 arm=2 `GTPKT delta=0`：说明微码已换但 CPU-TX 线程仍需 `data_path_6856.c` 的完整 CFG 重放（`0x41c1xxxx` 562 条，其中 `0x82140000` 红线项需大脑裁决是否豁免），进入下一变量。

### 7.4 红线遵守与清理（上机时）

- 全程纯内存；不写 mtd0/1/2/3、不切槽、不刷 CFE。
- 实验前后核 `gpon-watch` 五重熔断 `LOCKED / TX_Bias=0`、Wi-Fi `OpenWrt-TEWA1000G`、`gpon-fiber-logger` 存活、ping 0% loss。
- 结束时 `rmmod` + 删 `/tmp/xrdp_coldboot_eth0_init.ko*`。

---

## 8. 与主线补丁 `0003` 的接入方案（交付标准：核实收发闭环）

- 用户点名的 `mainline_6.12_patches/0003-net-broadcom-add-bcm6856-xrdp-enet.patch` 在本地文件名是 **`0003-pci-brcmstb-add-bcm6856-support.patch`**（229 行），并非 enet 驱动；XRDP eth 驱动实际在 **`0006-bcm6856-xrdp-eth-coldboot-v108.patch`**（诊断驱动 `bcm6856_xrdp_eth.c`，v0.5.x）。这是需要在回报里向大脑澄清的命名差异。
- 当前 `0006` 驱动走"复用 CFE 微码 + 塞 PD"路径（§4 已证伪其前提）。本模块验证成功后，接入路线：
  1. 把 `xrdp_coldboot_eth0_init.c` 的 `load_microcode()` + `publish_pd_and_kick()` 提炼为驱动 probe 阶段的 `xrdp_rnr_coldboot_init()`（`nda` 之前调用一次）。
  2. `ndo_start_xmit()` 沿用 `publish_pd_and_kick()` 的 PD 格式 + `writel(1,0x82d00004)` 门铃，payload 改用驱动 `skb` 的 `dma_map_single`（替代本探针的 `dma_alloc_coherent`）。
  3. RX 侧仍走 `rdd_cpu_ring.c`/`GetPdFromRamFifo()` 的 CFE 16B PD 环（`0x82c40780`），与硬件自洽。
  4. 全链路严格保持 ETH-only 地址集；GPON 寄存器一个不碰。

---

## 9. approvals_allowed 摘要（交付标准 4）

| 类别 | 本轮状态 |
|---|---|
| 离线读取本地全部资料（源码/ko/bin/docs） | ✅ 已执行，无需额外授权（工作区写权限内） |
| 生成并写入 `poc/*`、`docs/P2_ETH0_MICROCODE_LOADER_DESIGN.md` | ✅ 已执行（工作区写权限内） |
| COM3 串口 / CT210 SSH 编译 / 光猫重启 | ⛔ **未执行**，等待大脑交付排他锁后单独授权 |
| 写 GPON `0x82dbxxxx` / UBUS 禁区 / `0x82140000` | ⛔ 未执行且代码级 0 命中；`0x82140000` 若在后续 CFG 重放中需要，须单独裁决 |
| RC 域电源周期 / PMB keyhole 写 | ⛔ 未纳入本模块，需大脑确认地址与合法性后单独授权 |
| flash/mtd/槽位/CFE 配置变更 | ⛔ 全程零写入 |
| git commit / push | ⛔ 未执行（无显式要求） |

---

## 10. 一句话总结

**路线2（本地完整 7 槽原厂微码）+ 路线1 的停核/唤醒序列，已产出严格 ETH-only 的 `poc/xrdp_coldboot_eth0_init.c` 并通过全部离线静态自检；冷启 `INST@0x82c10000=9869f5ba…` 经三字节序+全文比对证伪为本地微码（高熵随机/CFE 自有），印证"复用 CFE 微码"前提不成立；模块就绪，等 CT210+COM3 排他锁到位后按 arm=0→1→2 上机，以 `GTPKT 0→1` 为二值判据。**
