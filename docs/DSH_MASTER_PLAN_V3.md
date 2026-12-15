# TEWA-1000G 主线 OpenWrt 25.12（Linux 6.12.120）Master Plan v3（GPT 6.3 Astra low 执行总纲）

> 生成时间：2026-12-15 14:15 · 大脑（Antigravity）基于最新实机铁证重新设计  
> 执行手：DSH（`openai-codex / gpt-6.3-astra`，`reasoningEffort: low`）  
> 唯一主线：**OpenWrt 25.12（Linux 6.12.120 LTS）+ 全开源 GPON + 双槽安全冷启**（绝不回退 `4.1.51` 闭源 HAL）

---

## 0. 实时同步进度基线（截至 2026-12-15 14:15，全部实机核实）

| 模块 | 当前状态 | 实机/编译证据 |
| :--- | :--- | :--- |
| **双槽安全冷启 (`cb6`)** | ✅ 已闭环 | `/dev/mtd1` (`Boot image = 0`) 免串口冷启，UBIFS `/overlay` 0 错，原厂 `mtd2`/`mtd0` 完好未动 |
| **板级外设 & 通道** | ✅ 已闭环 | 2.4G Wi-Fi AP `OpenWrt-TEWA1000G` LIVE（`b43-phy1`, `NOHT`, ch6, Dropbear+uHTTPd `192.168.1.1`）；10 颗 GPIO LED 与 Reset 键实测通过；`COM3` `BRIDGE v4 (GPIO6=RX, GPIO7=TX, 115200)` 稳定可用 |
| **M2 / M3 / M4 地基** | ✅ 已闭环 | M2 `bcm6856_gpon_runner.ko` 已进 NAND；M3 `gpon-ploamd` 23/166 单测通过并自启 `rx_only`；M4 6 脚本 `bash -n` 6/6 通过 |
| **光口实插光纤硬件** | ✅ 物理收光证实 | 两次实插光纤收到真实下行光 `7.0–7.1 uW (-21.5 ~ -21.6 dBm)`；五重硬件 TX 熔断全程 `LOCKED` (`TX_Bias=0.000 mA`) |
| **线 A：GPON SerDes 书桌锁相 (`v0.4.4`)** | 🟡 **重大突破，差临门一脚** | `v0.4.4` 热推成功，PMI 写回显逐位命中（`0xd080=0xc000`/`0xd092=0xab04`/`0xd070=0x5003`），`MISC_2=0x004002be`、`SERDES_PLL=0x00000005`；**`PLL_LOCK (0xd128)` 已从死零 `0x0000` 活跳为 `0x000b`**，但 `bit8=0`、`CAL_STATUS (0xd01e)=0x0000` |
| **线 B：冷启有线 `eth0`** | 🟡 **已编译待首测** | 已找齐全部 7×2 完整 Runner 微码（`uboot/net_port/fw/fw_binary_{0..6}.bin` + `fw_predict_{0..6}.bin`，236,544 B，映射 `{0,3,2,1,4,5,6,6}`）；`poc/xrdp_coldboot_eth0_init.ko`（253,680 B，`.ko.gz` 87,770 B，MD5 `c4e97b2ba11edee82b70cf3be6dd0b05`，`vermagic=6.12.120`）已在 CT 210 0-error 编好拉回，只差 `COM3` 上机跑 `arm=0→1→2` 验 `GTPKT 0→1` |

---

## 1. 核心架构策略（为什么这样重新排期）

1. **单会话独占排他锁（消灭锁冲突）**：由本 `GPT 6.3 Astra (low)` 会话顺序独占 `COM3` + CT 210，绝不再出现双会话争抢串口或编译锁。
2. **先拿 2 分钟就能见分晓的 `eth0` 首测结果，再集中火力一举攻破 GPON 书桌 `PLL_LOCK bit8=1`**：
   - 线 B 的 `xrdp_coldboot_eth0_init.ko.gz` 已经编译好躺在本地，上机跑 `arm=0→1→2` 只需 ~2 分钟即可拿到决定性二值证据（`GTPKT 0→1` 还是 `WRITE-PROTECTED` 还是缺 `data_path` 配置）；
   - 线 A 的 `v0.4.4` 已经把 `0xd128` 从 `0x0000` 拉活到 `0x000b`，且已经在 `pondrv.dis` 发现明确线索（`set_pll_refclk@0x121a0` 漏了 `WAN_SERDES_PLL |= 0x100`、`rx45` 之外还有 ~49 条非 TX 的 `writePONSerdesReg` 及校准触发序列），**不插光纤在书桌原地就能验证 `PLL_LOCK bit8=1` + `CAL_STATUS=0x4800`**！
3. **硬门禁原则（绝不让用户白跑弱电箱）**：
   - 未在书桌实测 **`PLL_LOCK (0xd128) bit8=1`** 且 **`TX_Bias = 0.000 mA` (`LOCKED`)** 之前，绝不请用户去插光纤；
   - 未经大脑与用户明确授权，绝不刷写 `/dev/mtd1`、绝不碰 `/dev/mtd0`/`mtd2`/`mtd3`/`mtd4`、绝不执行 PMC/RC 域高危复位。

---

## 2. 分阶段执行计划（严格按序推进，每阶段最多 2 轮实机，遇硬墙即停报）

### Stage 1：冷启有线 `eth0` 7 槽微码首测（~2–3 分钟，纯内存零写 flash）
- **输入产物**：`D:\UserData\666\tewa1000g-openwrt-port\poc\xrdp_coldboot_eth0_init.ko.gz`（87,770 B，MD5 `c4e97b2ba11edee82b70cf3be6dd0b05`）
- **执行动作**：
  1. 经 `COM3` (`BRIDGE v4`, `115200`) 推入 `/tmp/xrdp_coldboot_eth0_init.ko.gz`（使用 `push_v044_verify.py` 已验证稳健的 192 字符/行 hex + 起止标记校验，双端 MD5 校验后 `gunzip`）；
  2. 依次单变量运行并完整落盘 `dmesg | grep XRDP_BOOT` 到 `docs/logs/p2_eth0_coldboot_7slot_test.log`：
     - `insmod /tmp/xrdp_coldboot_eth0_init.ko arm=0 && rmmod xrdp_coldboot_eth0_init`（只读基线）
     - `insmod /tmp/xrdp_coldboot_eth0_init.ko arm=1 && rmmod xrdp_coldboot_eth0_init`（停核 → 写全 7 槽微码 → 逐字回读校验 → 释放启动 → `PC_STS` 活跳）
     - 仅当 `arm=1` 无 `WRITE-PROTECTED` 且无 Oops 时，跑 `arm=2`（真实 ARP 帧 + CFE PD + 真门铃 `writel(1, 0x82d00004)` → 观测门铃自清零 & `GTPKT 0→1`）；
  3. 清理 `/tmp/xrdp_coldboot_eth0_init*`，复核 `gpon-watch` 仍为 `overall : LOCKED / TX_Bias = 0.000 mA`。
- **分叉决策**：
  - **分支 1A（`GTPKT > 0` ✅）**：冷启 Runner CPU-TX 正式打通！记录铁证并立刻规划/落地主线 `0006-bcm6856-xrdp-eth-coldboot-v108.patch` 集成（在 Stage 2 完成后一并推进或紧接落地）。
  - **分支 1B（`arm=1` 回读 `VERIFIED` 但 `arm=2` `GTPKT=0`）**：微码可写成功！精确比对 `uboot/net_port` / `data_path_6856.c` 中非禁区的 ETH 最小初始化寄存器（`BBH_RX/TX`、`QM`、RDD 内存表，绝不碰 `0x82dbxxxx` / `0x82d98000` / `0x82140000`），仅允许 **1 轮** 补充实测，若仍 0 则精确落盘缺失表项清单并转 Stage 2。
  - **分支 1C（`arm=1` 报 `WRITE-PROTECTED`）**：证实 CFE 锁死了 INST SRAM 写权限，**立即停止**，不盲动 PMC/RC 复位，整理精确 PMB 寄存器需求报告后直接转 Stage 2。

---

### Stage 2：攻破 GPON SerDes 书桌原地锁相（`PLL_LOCK reg=d128 bit8=1` & `CAL_STATUS=0x4800`）
- **当前现场**：`v0.4.4` 已证实 PMI 写通路 100% 正常（`0xd080=0xc000`/`0xd092=0xab04`/`0xd070=0x5003`）、`MISC_2=0x004002be`、`SERDES_PLL=0x00000005`、`PLL_LOCK=0x000b`（从 `0x0000` 活跳，但 `bit8=0`、`CAL_STATUS=0x0000`）。
- **深度反汇编审计（素材：`D:\UserData\666\_patch\pon_p2\pondrv.dis`，24,033 行）**：
  1. **必查疑点 1（已发现！）**：`set_pll_refclk@0x120c8` 的 GPON 分支（`w0==2`, `0x12168`）明确做了 `0x12188 and #~0x200` + **`0x121a0 orr #0x100`** + `0x121b4 orr #0x4` + `0x121d0 orr #0x1`，而 `v0.4.4` 只写了 `0x005`（**漏了 bit8 `0x100`！**）—— 必须核实 `WAN_SERDES_PLL`（`0x82db2050`）bit8/bit9/bit10 的精确含义与原厂完整写序列！
  2. **必查疑点 2（核心！）**：从 `wan_init` 到 `chk_pll_locked` 逐条比对原厂全部 ~95 条 `writePONSerdesReg` 调用与 `rx45[]`（46 条）的**精确差集**！找出每一条被 `rx45[]` 跳过的 **非 TX**（`dev == 0x800` 且不在黑名单 `d0b1/b2/b4/b6/b7/b8/b9` 且非 TX lane 控制）寄存器，特别聚焦：
     - PLL 校准触发与 `CORE_DP_S_RSTB` / `PLL_CAL_COM_CTL`（`0xd080` / `0xd081` / `0xd090..0xd09f` / `0xd0a0..0xd0af` / `0xd120..0xd12f` / `0xd150..0xd15f`）的精确顺序与延时（如 `msleep`/`udelay`）；
     - 破译 `0xd128 = 0x000b` 低 4 位在 Broadcom Merlin/PON SerDes 中的精确位义（为什么状态机停在 `0xb` 而没进入 `bit8=1` & `CAL_STATUS=0x4800`？）；
     - 核查 `WAN_TOP_MISC_0/1`、`RESCAL`、`GEARBOX_0` RX 侧复位位（**TXPG/TXFIFO bit0/bit1 严禁清零！**）、以及 `rx_pi_spacing` / `rx_sigdet_dis` 与时序关系。
- **实现与书桌验真（最多 2 轮编译+上机）**：
  1. 修改 `openwrt_packages/bcm6856-gpon-rx/src/bcm6856_gpon_rx.c` → **`v0.4.5-phase1.12-cb6`**（严守双重白名单：`dev == 0x800` 且拒绝 TX 黑名单 `d0b1/b2/b4/b6/b7/b8/b9` 与任何 TX 使能位）；
  2. CT 210 `make -j4`（严禁 `-j8`）编译 stripped `.ko`；
  3. 经 `COM3` 热推至 `/lib/modules/6.12.120/bcm6856_gpon_rx.ko` 并重载 `serdes_rx_45=1`；
  4. **书桌原地硬判据**：
     - **`PLL_LOCK reg=d128` 的 `bit8 = 1`**（且 `CAL_STATUS reg=d01e` 命中原厂 `chk_pll_locked` / `0x4800`）；
     - **`overall : LOCKED`、`TX_Bias = 0.000 mA`**（五重硬件 TX 熔断 100% 锁死，零退化）；
     - 0 Oops / 0 Panic / 0 PMI write error；
     - 确认 `/etc/modules.d/90-bcm6856-gpon-rx` 与 `gpon-fiber-logger` 就绪。
  5. 结果落盘到 `docs/GPON_SERDES_PLL_LOCK_AUDIT.md`（追加 §6）与 `docs/P2_ETH0_COLDBOOT_7SLOT_RESULTS.md`。

---

### Stage 3：统一收口（Stage 1/2 完成后向大脑汇报，获批后再执行）
- 仅当 Stage 1 打通 `eth0` 或 Stage 2 达成书桌 `PLL_LOCK bit8=1`：
  1. 整理干净 git diff（仅源码与 `.md` 文档，**严禁提交 `.ko`/`.ko.gz`/`.bin`/`.hex`/`.log`/`.bak`**）；
  2. 如 Stage 2 已在书桌达成 `PLL_LOCK bit8=1`，即可通知用户去弱电箱做 **1 次 60 秒实插光纤验收**（验收 `O1 → O2`：`LOF: 1→0`、捕获真实下行 PLOAM/BWMAP，全程 `TX_Bias = 0.000 mA`）；
  3. 如 Stage 1 同时打通了冷启 `eth0`，再统一打包 `cb7` 镜像并按安全门禁请求用户确认刷入 `/dev/mtd1`。

---

## 3. 绝对安全红线（违反任意一条立即失败）
1. **GPON TX 五重硬件熔断 100% 锁死**：绝不写 `dev=0x900`、绝不写 TX 黑名单 `d0b1/b2/b4/b6/b7/b8/b9`、绝不解除 `FORCE_LBE` / `TEN` / `GEARBOX_0 TXPG+TXFIFO` / `EARLY_TXEN BYPASS` / `MISC_2 TX_H_PWRDN+TX_DISABLE` / `MISC_3 LASER_OE=0`。
2. **Flash & 槽位红线**：本轮全程零写 flash（绝不碰 `mtd0`/`mtd1`/`mtd2`/`mtd3`/`mtd4`，绝不切 CFE 启动槽）。
3. **ETH 禁区红线**：冷启 `eth0` 实验绝不写 `0x82db0000..0x82dbffff`、`0x82d98000/+0x14/+0x18`、`0x82140000`。
4. **工具与构建红线**：CT 210 一律 `make -j4`（严禁 `-j8`）；严禁改 Windows 网卡 IP；严禁用 `wincu`；严禁 `git gc`；严禁提交二进制/日志/备份文件。
