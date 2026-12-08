# TEWA-1000G (BCM6856) OpenWrt 25.12 全能力开源攻坚 — DSH 独立推进总纲与多 Agent 协同作战手册

> **生效日期**：2026-12-09 | **仓库路径**：`D:\UserData\666\tewa1000g-openwrt-port\` | **远端**：`https://github.com/MengBad/tewa1000g-openwrt-port.git`
> **编写目的**：本手册汇聚了截至 2026-12-09 全部真机实测铁证、寄存器映射、已证伪坑点、安全红线、分阶段路线图与多 Agent 并行协同协议。**DSH（DeepSeek Harness）可直接以本文件为最高行动纲领，无须 Antigravity 介入即可独立、安全、零踩坑推进至最终目标。**

---

## 一、项目终极目标与当前精确基线（2026-12-09 03:29）

### 1.1 终极目标
1. **全能力主线 OpenWrt `25.12`（Linux `6.12.120` LTS）**：稳定千兆满 MTU `eth0`、Wi-Fi、USB、双槽安全 NAND 冷启动、`sysupgrade`、社区免焊串口一键刷入方案。
2. **Route 3 完全开源 GPON 光口**：先在书房把全套软件地基（Runner 14 核 PON 微码 + GEM 数据面 + PLOAM `O2→O5` + 轻量 OMCI + SN/LOID/VLAN 配置）做到位并双槽落盘，让用户**只跑一趟光纤房**完成 `O1→O2` 物理层验收；后续在严格 TX 突发安全门禁下再冲刺 `O3→O5` 真正光口上网。

### 1.2 当前已实机验证的资产基线
| 子系统 | 当前状态 | 权威路径 / Commit |
| :--- | :--- | :--- |
| **仓库基线（本地已提交、未推送）** | 📌 HEAD = `e7fcea4`（M2/M3/M4 交付提交为 `c1c6677`）；`origin/main` 仍为 `76baecf`，**领先 2 个提交，推送待网络恢复** | `git rev-parse HEAD` → `e7fcea442c08…` |
| **OpenWrt 25.12 + Linux 6.12.120** | ✅ 纯 RAM 稳定启动、SSH/LuCI HTTP 200 | PVE CT 210 `/root/work/openwrt-25.12/` |
| **U-Boot `2025.10` v3** | ✅ 纯 RAM `ping 192.168.1.2 is alive` | `bcm6856-uboot-v3.patch`、`u-boot-512M-0x10000000-v3.bin` |
| **GPON Phase 1 (`v0.4.0-phase1.7-rxonly`)** | ✅ 已内置 `AUTOLOAD@90` + `/usr/bin/gpon-watch`；五重 TX 熔断 `LOCKED`（`TX_Bias=0.000 mA`）；I2C DOM + SerDes PMI 只读实机打通；支持 `serdes_rx_45=1` | `openwrt_packages/bcm6856-gpon-rx/`（`commit da20442`） |
| **GPON Phase 2 静态逆向蓝图** | ✅ 100% 完成（SerDes PMI/95 步分类、PMD、Runner 14 核微码窗口） | `docs/BCM6856_GPON_Phase2_Blueprint.md` 及 5 份 `GPON_P2_*.md` |
| **原厂 CFE 按键/Web 恢复审计** | ✅ 实锤无 GPIO 按键轮询、Web POST 拒收裸 UBI，确定社区免串口走原厂 Telnet `;` 提权 | `docs/CFE_Button_Web_Audit.md` |
| **双槽格式与分区核验** | ✅ `cfe.ubi.bin` 100% 兼容原厂 CFE 冷启；`mtd1`=备槽，`mtd2`=原厂主槽，CFE `Boot image=1` | 零写 Flash，原厂 `mtd2` 完好 |
| **M1 `eth0` XRDP 满 MTU 514 包冻结** | ❌ **未闭环**：v1.0.8 / v1.0.9 / v1.0.10 三版实测全 FAIL（19.2 / 20.3 / 19.3 s Broken pipe，`retok` 冻在 514）。根因已定位到指令级方向（CPU RX ring `+0x0C` 硬件 READ INDEX 从未被推进），v1.0.11 未生成。补丁内 `DRV_VERSION` 仍为 `v1.0.9` | `mainline_6.12_patches/0006-bcm6856-xrdp-eth-diagnostic-driver.patch`；`docs/M1_Test_Record.md`、`docs/XRDP_v109_Refill_Audit.md`、`docs/XRDP_CPURX_Refill_Protocol.md` |
| **M2 Runner 微码 + GEM 数据面** | 🟡 **离线已交付 / 门禁未跑**（4 文件 1473 行；五重熔断 + `pon0` 零发射；CT210 编译门禁与真机门禁未执行） | `openwrt_packages/bcm6856-gpon-runner/`；`docs/GPON_M2_Runner_GEM_Design.md` |
| **M3 PLOAM/OMCI 用户态栈** | 🟡 **离线已交付 / 单测未留痕**（13 文件 3575 行；23 测试函数 / 166 条断言静态可数；仓库内无单测运行日志） | `openwrt_packages/bcm6856-gpon-ploam/`；`docs/GPON_M3_PLOAM_OMCI_Design.md` |
| **M4 社区免串口安装与 sysupgrade** | 🟡 **离线已交付 / 真机未验**（6 脚本 1544 行；`bash -n` 6/6、`ubiformat` 唯一写入点 `/dev/mtd1`、危险 CFE 命令 0 命中；免串口切槽仍待实机确认） | `scripts/community_install/`、`releases/openwrt-25.12-tewa1000g/FLASH_GUIDE.md`；`docs/GPON_M4_Community_Install_Design.md` |

---

## 二、绝对不可妥协的安全红线与项目规范

### 2.1 硬件防变砖红线
1. **严禁触碰 `mtd0`（CFE/nvram 代码区）、`mtd2`（原厂主槽 `0x03e00000`）、`mtd3`（`saf`）、`mtd4`（`data`）！** 双槽试刷只允许写非活跃备用槽 **`mtd1`（`rootfs_update`，offset `0x00100000`）**。
2. **严禁危险 CFE 命令**：绝对禁止执行 `i`、`e`、`w`、`wp`、`ws`、`kernp`、`otpcfg`、`saveenv`。进 CFE 执行 `c` 切槽时**只允许修改 `Boot image (0=latest, 1=previous)` 一项（`1 ↔ 0`）**，其余所有提示项一律直接回车保持原值！
3. **烧写前双校验铁律**：任何写入 `mtd1` 的镜像必须先在设备端 `sha256sum` 与本地 100% 字节一致，且必须使用 `ubiformat /dev/mtd1 -f <file> -y`（保留坏块表与擦写计数），**绝不**在传输不完整或未通过压测时盲刷。
4. **串口安全**：严禁向 `COM3` 发送 BREAK / RTS / DTR 复位脉冲；断电重启统一使用智能插座 `D:\UserData\666\vmwork\mijia_plug.py cycle`（`10.0.0.223`）。

### 2.2 现网光纤安全红线（防流氓光猫 Rogue ONT）
1. **用户没有假 OLT 和光衰减器！** 接入光纤房的是**电信现网分光器**。
2. **Phase 1.x 与首次光纤房测试（M5）必须永久锁死五重 TX 硬件熔断**（`killswitch_verify=1`、`TX_Bias = 0.000 mA`、`MISC_3 LASER_OE=0`、`MISC_2 bit7=1 bit9=1`、`FORCE_LBE=0x0d`、`TEN=0`、`GEARBOX_0=0x00010303`、`EARLY_TXEN=0x07181803`、`MISCAC2=0`）。
3. **任何解锁 TX 发光（O3–O5）的操作，必须先经过用户明确书面批准**，且强烈建议具备百元级光功率计/光衰减器或迷你 OLT 验证突发开关时序（LBE）后再上现网。

### 2.3 环境、构建与 Git 规范
1. **严禁调用 `windows-computer-use`（`wincu`）**；严禁修改 Windows 本机网卡 IP（当前 `192.168.1.2` 已绑定）。
2. **PVE CT 210（`10.0.0.221`，经 `ssh pve pct exec 210` 或 `bash vmwork/ctssh.sh`）编译一律 `make -j4`（或温和续编 `make -j2`），严禁 `-j8`**。
3. **OpenWrt 25.12 内核包内置三步法**：修改 `package/kernel/<pkg>` 后必须依次执行：
   ```bash
   make package/kernel/bcm6856-gpon-rx/compile -j4
   make package/install -j4          # 必须！无 package/kernel/<pkg>/install 目标
   make target/linux/install -j4
   ```
4. **内核补丁格式**：`patches-6.12/*.patch` 必须为**纯 LF（`CR=0`）且末尾带换行符 `\n`**；补丁目录内**严禁留 `.bak`/`.orig` 文件**（OpenWrt 会当作补丁重复应用导致编译失败）。
5. **Git 铁律**：
   - **严禁执行 `git gc`**（沙箱环境易损坏 `.git`）。
   - Windows 推送必须使用 **`git -c http.sslBackend=openssl push origin main`**（默认 `schannel` 会报 `SEC_E_UNTRUSTED_ROOT`）。
   - **严禁将任何闭源/二进制/凭据提交到 Git**：`.bin`、`.ko`、`.apk`、`.dtb`、`.manifest`、`.secrets`、`.mijia_plug.json` 一律不得入库；仅提交纯开源源码、补丁、脚本、文档、`MANIFEST.txt`、`sha256sums`。
   - **产物一致性**：`releases/openwrt-25.12-tewa1000g/` 下 `cfe.ubi.bin` 必须与 `squashfs.ubi.bin` 字节完全一致（`cmp -s` 验证），`Image` 必须与 `initramfs.bin` 一致，每次更新同步刷新 `sha256sums` 与 `MANIFEST.txt`。

### 2.4 DSH 模型调度与成本纪律
1. **第一梯队（优先轮调 0 倍率 Free 模型）**：
   - 国际站 `workbuddy-global`：`deepseek-v4.1-flash`、`hy4flash-free`；
   - 国内站 `workbuddy`（注意 provider 名是 `workbuddy`，不是 `workbuddy-cn`）：`hy4flash-free`。
2. **第二梯队（仅当两站所有 Free 账号均限流时兜底）**：国内站 `workbuddy/deepseek-v4.1-flash`（`0.11x`）。
3. **防上下文爆炸**：单个会话超过 ~1500 条消息或触发 `code 11115`/`11133` 时，立即新开空白会话并引用本手册 + 最新 `git log -n 5` 续接，绝不在超长会话里硬扛。

---

## 三、核心技术要点与已踩坑避雷库（必读！禁止重复踩坑）

### 3.1 硬件分区与冷启动机制（实机核验）
- `/proc/mtd` 布局：
  - `mtd0`: `0x00100000` (1 MiB) `"nvram"` — CFE + NVRAM（**禁写代码区**）
  - `mtd1`: `0x03d00000` (61 MiB) `"rootfs_update"` — **备用槽**，offset `0x00100000`
  - `mtd2`: `0x03d00000` (61 MiB) `"rootfs"` — **原厂主槽**，offset `0x03e00000`（**保留不动作回退底座**）
  - `mtd3`: `0x08000000` (128 MiB) `"saf"` / `mtd4`: `0x00400000` (4 MiB) `"data"`
- UBI 几何：`PEB = 131072 (128 KiB)`、`vid_hdr_off = 2048`、`data_off = 4096`。`cfe.ubi.bin` 已内置 `cferam.000`、`96856.dtb`（7166 B，`0xd00dfeed`）、`vmlinux.lz`（LZMA `5d0000`）、`committed`，与原厂 CFE 100% 兼容。
- 选槽机制：CFE NVRAM `Boot image (0=latest, 1=previous)` 当前为 `1`（指向 `mtd2`）。写 `mtd1` 后在 CFE 敲 `c` 仅改 `Boot image` 为 `0` 即可从 `mtd1` 冷启；随时敲 `c` 改回 `1` 即秒回原厂。
- **原厂 CFE 限制（已静态反汇编实锤）**：零 GPIO 按键轮询、仅 UART `ty`/`p` 可中断、Web POST 拒收裸 `UBI#`。社区免串口刷机必须走**原厂网口 Telnet `;` 提权 → `ubiformat` 写非活跃槽 + 切槽脚本**。

### 3.2 `eth0` XRDP 驱动核心要点与已证伪避雷清单
- **已验证架构**：16 MiB `no-map` `xrdp-cfe-pool@01000000`、`hrtimer 1ms`、BE 描述符、SBPM TX（`v1.0.8` 已修 `xmit()` SBPM BN 泄漏）。
- **已确认踩坑（禁止再走弯路！）**：
  1. **1514B 满 MTU 帧用 `abs=1`（`paddr=0x0117xxxx`，步长 `0x840=2112B`）**：必须经 `xrdp-cfe-pool` 虚拟地址读取，不可走 `fpm_idx()`（否则全部报 `rx_bad_phys` 丢包）。
  2. **`core0+0x800`（`0x82c00800`）是 CPU-TX doorbell handshake（`0x01000010 ↔ 0x01000030`）**：**绝不能清零**，否则 TX 死锁导致 `SSH never stable`（`v1.0.4` 教训）。
  3. **已实机证伪、勿再盲改的方向**：
     - 写 `0xdfc`（`LAST_READ_INDEX`）—— U-Boot/CFE 从不写此寄存器（`v1.0.6` 证伪）；
     - 扫 PD-FIFO index 1..63 —— Runner 没往这里投包（`v1.0.5` 证伪）；
     - `rest_w0` 四字比对 —— 破坏 SSH 握手（`v1.0.7` 证伪）；
     - SBPM TX 泄漏 —— 修复后仍卡 514（`v1.0.8` 证伪）；
     - 分片 `sleep` 绕路 —— 硬件缓冲池耗尽不会随时间自愈（已证伪）；
     - `loadb 0x01000000` —— 与 CFE 自身缓冲池冲突（已证伪）。
  4. **正确排障方法**：只信 **`cferam.000` / `rdpa.ko` 真实反汇编**（Feed Ring / Recycle Ring / FPM 归还指令）+ 实机 13 MB 标准 `MTU=1500` 单次 `scp -O`（验证 `retok > 9000`、`SHA256` 一致、`rx_bad_phys=0`、零 Oops）。

### 3.3 GPON 硬件寄存器铁证（绝对禁止用旧的 `0x57/0x58` 偏移！）
- **致命避坑**：原厂 `gponstack.ko` 里的 `0x57/0x58/0x5b/0x5e` 是**全局寄存器索引，不是字节偏移**！真实 GPON MAC 寄存器全为 32 位 `u32`：
  - `TEN @ 0x82db0004`、`MISCAC2 @ 0x82db00e0`
  - `RCVR_STATUS @ 0x82db1000`（`bit0=LOF`；无光纤实测 `0x00000001`）、`RCVR_CONFIG @ 0x82db1004`、`PLOAM_ONU_ID @ 0x82db1020`、`BWMAP_RECORD @ 0x82db1a80`
  - `PM` 计数器基址偏移必须 `* 4`（否则 ARM64 对齐异常 `FSC=0x21` Oops！）
- **五重 TX 硬件熔断寄存器**：`FORCE_LBE@0x82db209c=0x0d`、`TEN@0x82db0004=0`、`GEARBOX_0@0x82db2004=0x00010303`、`EARLY_TXEN@0x82db2030=0x07181803`、`MISCAC2@0x82db00e0=0`、`MISC_2@0x82db2048=0x0286`（`bit7=1` TX断电、`bit8=0` RX上电、`bit9=1` TX_DISABLE）、`MISC_3@0x82db204c=0`（`LASER_OE=0`）。
- **I2C 光模块 DOM**：`bus=0, slave=0x51`，SFF-8472 实时读 `Temp(0x60)`、`Vcc(0x62)`、`TX_Bias(0x64)`、`TX_Power(0x66)`、`RX_Power(0x68)`。
- **SerDes PMI 间接总线（`0x82db205c..0x82db2068`）**：
  - **真机硬件细节**：原厂 `readPONSerdesReg@0x119f8` **不轮询 `LP3 bit16 ACK`**！正确顺序是写 `LP1=(dev<<16)|reg16` → 写 `LP0=EN(bit1)` → 固定微秒延时 → 直接读 `LP3[15:0]` → 清 `LP0`。
  - A 类只读诊断（`dev=0x800`）：`0xd128`（`bit8=1` PLL LOCKED）、`0xd01e`（`==0x4800` CAL DONE）、`0xd005`（有符号 CDR 积分器 → RX PPM）。
  - B 类纯 RX 45 步安全子集（模块参数 `serdes_rx_45=1` 启用），严格屏蔽 C 类 TX 黑名单（`0xd0b1/b2/b4/b6/b7/b8/b9`）与所有 `dev=0x900` 写入。
- **Runner 14 核 PON 微码窗口（Phase 2 蓝图）**：
  - `INST = 0x82c10000 + 0x20000 * i`（`rev32` 8B 写入）
  - `PRED = 0x82c1c000 + 0x20000 * i`（`u16 << 16` 写入）
  - 非恒等映射：`rdp_core_to_image_map = {0, 3, 2, 1, 4, 5, 6, 6}`

---

## 四、端到端完整路线图（M1 → M6，书房全量做完 → 一趟光纤房验收）

| 里程碑 | 核心交付物 | 验收硬标准（全满足才算过关） | 地点 |
| :--- | :--- | :--- | :--- |
| **M1：千兆 `eth0` 闭环 + 双槽冷启落盘** | 1. 基于 `cferam.000`/`rdpa.ko` 反汇编彻底根治 514 冻结（`v1.0.9+`）<br>2. 写入备槽 `mtd1` + CFE `c` 切 `Boot image=0` | 1. 标准 `MTU=1500` 单次 `scp -O` 完整传完 13,107,200 B `cfe.ubi.bin`（`SHA256` 一致、`retok > 9000`、`rx_bad_phys=0`、0 Oops）<br>2. `mijia_plug.py cycle` 不按串口、不走 TFTP 冷启直进 OpenWrt 25.12（`0x00100000`）+ ping + SSH + `gpon-watch v0.4.0` + LuCI HTTP 200<br>3. `mtd2` 原厂主槽完好未动 | 书房桌边 |
| **M2：Runner PON 微码 + GEM 数据面** | 1. 14 核 PON 微码加载器（按 `rdp_core_to_image_map`）<br>2. GEM ↔ `pon0`/`br-lan` 收发队列对接 | 1. 驱动支持可选加载微码且桌边实机加载零 Oops、零回归 `eth0`<br>2. `pon0` 网络接口正常注册、收发统计与 debugfs 可观测 | 书房桌边 |
| **M3：PLOAM 状态机 + 轻量 OMCI + 配置工具** | 1. `O1→O2→O3→O4→O5` PLOAM 状态机（**默认 `mode=rx_only` 硬件锁死 TX**）<br>2. 轻量 OMCI 解析/应答守护进程（T-CONT/GEM/VLAN）<br>3. UCI/CLI 配置（SN/LOID/Password/VLAN） | 1. 本地全量单元测试 + 仿真 OLT PLOAM/OMCI 报文回放 100% 通过<br>2. 集成进 OpenWrt 25.12 镜像并在桌边冷启自测零 Oops、TX 默认仍硬锁 | 书房桌边 |
| **M4：社区免串口一键刷机与升级体验** | 1. 原厂 Telnet `;` 提权 → 自动检测非活跃槽 → `ubiformat` + 切槽脚本<br>2. OpenWrt `sysupgrade` 双槽无缝升级支持<br>3. 完整中文/英文社区刷机文档 | 1. 干跑与真机安全校验通过，含一键回切原厂说明<br>2. 开源仓库零闭源/二进制污染 | 书房桌边 |
| **M5：光纤房一趟物理层总验（纯 RX 安全）** | 用户抱光猫去光纤房**只跑一趟**，纯网线执行 `ssh root@192.168.1.1 gpon-watch -w`（必要时当场加 `serdes_rx_45=1`） | 1. 读到真实 `RX_Power dBm`（`-18 ~ -26 dBm`）且 `TX_Bias = 0.000 mA`<br>2. `SerDes PLL_LOCK=1`、`CAL_STATUS=0x4800`<br>3. **`LOF: 1 → 0` 进入 `O2-Standby`**，抓到真实电信 OLT 下发 PLOAM/BWMAP 计数 | 光纤房（1 趟） |
| **M6：受控 TX 标定门禁 → `O5` 上网** | **须用户明确二次批准** + 建议桌边光功率计/衰减器或迷你 OLT 验证 LBE 突发开关时序后再解锁 TX | 1. 无授权时 0 发光、授权窗口精准突发（0 流氓光猫风险）<br>2. 现网 `O5-Operation` + OMCI 下发 VLAN + 桥接/PPPoE 正常上网 | 桌边标定 → 光纤房 |

---

## 五、DSH 多 Agent 并行协同作战方案（零资源冲突、全速推进）

为避免多 Agent 抢占串口、同时编译把 CT 210 撑爆或改乱同一个文件，DSH 内部采用 **“1 主控 + 2 独占执行者 + N 离线并行研发”** 的 4 角色锁机制：

### 5.1 角色分工与排他资源锁
| 角色 | 实例数 | 独占资源锁（严禁跨角色碰！） | 核心职责 |
| :--- | :--- | :--- | :--- |
| **Coordinator（主控大脑）** | 1 | Git `commit/push`、`MANIFEST.txt`、路线图状态文件 | 拆解里程碑、派发子任务、按验收门禁审计日志、执行 Git 提交推送、汇总汇报给用户 |
| **Agent-HW（实机硬件官）** | **严格 1** | **`COM3`、`mijia_plug.py`、`192.168.1.1`、TFTP 目录** | 一切串口监听、TFTP 纯 RAM 压测、13 MB `scp -O` 验证、`ubiformat /dev/mtd1`、CFE `c` 切槽、真断电冷启验机 |
| **Agent-Build（唯一构建官）** | **严格 1** | **PVE CT 210 `/root/work/openwrt-25.12/`（`make -j4`）** | 接收已审核补丁/源码 → CT 210 编译打包 → 校验 `cmp -s cfe.ubi.bin squashfs.ubi.bin` → 拉回并生成 `sha256sums` |
| **Agent-Dev-A / B / C（离线研发群）** | **2~3 并行** | **各自独立工作目录**（绝不碰 CT 210 编译锁和 `COM3`！） | **A**：静态逆向 + `eth0`/Runner 微码驱动；<br>**B**：PLOAM 状态机 + OMCI 协议栈 + 本地 C/Python 仿真单测；<br>**C**：社区免串口脚本 + `sysupgrade` + 文档整理 |

### 5.2 标准流水线与防错门禁（Gate）
```
[Agent-Dev-A/B/C 并行研发 + 本地单测/静态检查]
        │  产出：纯 LF patch / 源码 + 单测日志 + 变更清单
        ▼ (Gate 1: Coordinator 审计红线：无 TX 越权、无寄存器偏移错、纯 LF、无二进制)
[Agent-Build 独占 CT 210 `make -j4` 编译打包]
        │  产出：0 Error 构建日志 + 字节对齐的 Image / cfe.ubi.bin / sha256sums
        ▼ (Gate 2: 校验产物 MD5/SHA256 确实更新且 cmp -s 通过)
[Agent-HW 独占 COM3/ONT 实机验证]
        │  产出：纯 RAM 压测日志（13 MB + rx_bad_phys=0 + 0 Oops）→ 仅通关后刷 mtd1 冷启
        ▼ (Gate 3: Coordinator 审计实机日志，确认零红线违规)
[Coordinator 更新文档 + `git commit` + `git -c http.sslBackend=openssl push origin main`]
```

### 5.3 异常处理与自动降级规则
1. **单次实验证伪即停（防死循环）**：同一个假设实机验证失败后，**禁止连续盲改超过 2 轮**；必须回退到静态反汇编（`objdump`）或硬件寄存器对比抓凶，拿到新证据后再改代码。
2. **PVE / CT 210 不可达**：先查本地 `ping`/`arp`/路由与 PVE `journalctl` 实证，不盲猜原因；恢复后先查 `build.done` 再决定是否 `-j2` 续编。
3. **模型限流（429）或会话超长（11115/11133）**：按 2.4 节顺位切到下一个 Free 账号/空白会话，首条消息直接引用本文件 `docs/DSH_MASTER_PLAYBOOK.md` + `git log -n 5` 实现零上下文损耗接力。

---

## 六、一键启动 DSH 的标准总控指令（复制即用）

> 当你需要让 DSH 独立长期推进（或新开会话续接）时，直接发送下面这段提示词给 DSH（推荐使用 `/goal` 或 `/teamwork`）：

```text
请严格阅读并遵守 D:\UserData\666\tewa1000g-openwrt-port\docs\DSH_MASTER_PLAYBOOK.md（本项目最高总纲、技术防坑库、安全红线与多 Agent 协同协议）。

请立即按以下流程推进：
1. 先核查当前最新状态（`git log -n 5`、`mainline_6.12/openwrt_initramfs/` 最新实测日志以及 `hrun-mxf15rab-cedbbe` 的 `eth0 v1.0.9` 13MB 压测结果）。
2. 启用多 Agent 协同模式（严格遵守 5.1 节排他锁：仅 1 个 Agent 碰 COM3/光猫，仅 1 个 Agent 在 CT 210 `make -j4` 编译，其余 Agent 离线并行开发与单测）：
   - 优先完成 **M1**（`eth0` 13MB 满 MTU 100% 通关 → `ubiformat /dev/mtd1` + CFE `c` 切 `Boot image=0` + 真断电冷启验机，绝不碰 `mtd2` 原厂与 `mtd0` 代码区）；
   - 同时离线并行推进 **M2**（Runner 14 核 PON 微码加载 + GEM 数据面）、**M3**（PLOAM O2–O5 状态机 + 轻量 OMCI + 单测，默认 `mode=rx_only` 五重 TX 熔断锁死）、**M4**（社区免串口双槽安装脚本 + `sysupgrade`）。
3. 严守全部安全红线（严禁 `wincu`、严禁 `git gc`、严禁提交二进制、严禁在未经用户批准前解锁 TX 发光、push 必须用 `git -c http.sslBackend=openssl push origin main`）。
4. 每完成一个里程碑（M1/M2/M3/M4）立即更新文档并推送 GitHub，给我一份带实测日志路径与 commit hash 的精炼验收报告，直到书房全量地基（M1–M4）全部闭环、具备“光纤房一趟验收 M5”的完备条件！
```
