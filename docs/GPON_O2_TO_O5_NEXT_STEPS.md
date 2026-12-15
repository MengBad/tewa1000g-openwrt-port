# O2 → O5 衔接审计清单（实插命中 O2 之后）

> 生成：2026-12-16 · 只读审计 `openwrt_packages/bcm6856-gpon-ploam/` 与 `openwrt_packages/bcm6856-gpon-runner/`
> 前置：`docs/LIVE_FIBER_O1_TO_O2_RUNBOOK.md` 五项全绿，状态进入 `O2-Standby`。
> 结论先行：**协议/状态机软件层已就位，但发光路径与 GEM 业务数据面仍是硬门禁**。
> O3→O5 属后续阶段，须用户单独书面批准 + 光功率计/衰减器或迷你 OLT 验证 LBE 突发时序后才放行。

---

## 零、当前边界（必须先认清）

现有 PLOAM 状态机是**纯用户态、消息驱动**（`gpon.h` 文件头明示：不开 `/dev/mem`、不碰串口、不连 192.168.1.1、不起 TFTP）。
所有上游（US）消息只 `stage_up()` 入队，**从不发射**：`GPON_TX_COMPILED_IN=0`、`gpon_sm_take_pending_up()` 在非 ALLOWED 三锁下恒返回 `-EPERM`、`us_emitted` 恒为 0。
因此"代码就绪"仅指**逻辑与协议解析层**；从 O3 起真正需要**向 OLT 发光**，那部分被硬锁，尚未实现/放行。

---

## 一、已在库就绪（软件/协议层，纯离线可验）

| 环节 | 代码位置 | 就绪内容 | 验证状态 |
| :--- | :--- | :--- | :--- |
| O2→O3 | `openwrt_packages/bcm6856-gpon-ploam/src/gpon_sm.c` `handle_upstream_overhead()` | 解析 `Upstream_Overhead`，`O2-Standby→O3-SerialNumber` | 单测覆盖 |
| O3→O4 | `openwrt_packages/bcm6856-gpon-ploam/src/gpon_sm.c` `handle_ranging_request()` | `gpon_eqd_compute(grant,0)` 算 EqD（17 bit，`0x1FFFF`），`stage_up(PLOAM_US_RANGING_REQUEST)` 入队不发射，`→O4-Ranging` | 单测 `test_eqd_computation` |
| O4→O5 | `openwrt_packages/bcm6856-gpon-ploam/src/gpon_sm.c` `handle_assign_onu_id()` | `content[0]`=ONU-ID、`content[1..8]`=SN 逐字节比对 cfg->sn，匹配才 `→O5-Operation`，stage ACK | 单测 `test_assign_onu_id_serial_mismatch` |
| 定向过滤 | `openwrt_packages/bcm6856-gpon-ploam/src/gpon_sm.c` `gpon_sm_feed_ploam_ds()` | ONU-ID 非本机且非广播 → 丢弃；未分配时 `0xFF` 视为"非本机" | 单测覆盖 |
| 逃逸路径 | `openwrt_packages/bcm6856-gpon-ploam/src/gpon_sm.c` `gpon_sm_feed_lof()` / `handle_deactivate()` | LOF 从 O2..O5 升 →O6-LOS；Deactivate_ONU-ID 从 O3..O5 →O7-EmergencyStop | 单测 `test_lof_drop_and_deactivate`、`test_illegal_transitions_rejected` |
| 完整阶梯 | `openwrt_packages/bcm6856-gpon-ploam/src/gpon_ploamd.c` `cmd_selftest()` | 内置 O1→O5 ladder（EqD=4096, ONU-ID=5, us_emitted=0） | selftest PASS |
| PLOAM 编解码 | `openwrt_packages/bcm6856-gpon-ploam/src/gpon_ploam.c` | CRC-8、13B DS/US 消息 build/parse、Overhead 解析 | 单测 `test_ploam_crc_and_parse` |
| OMCI（轻量） | `openwrt_packages/bcm6856-gpon-ploam/src/gpon_omci.c` | parse/build/handle，MIB upload，T-CONT/GEM/VLAN/MAC-Bridge ME（类 2/5/47/84/262/268/277），`gpon_sm_feed_omci_ds` **仅 O5 收** | 单测 8 项 OMCI 全绿 |
| 配置/CLI | `openwrt_packages/bcm6856-gpon-ploam/src/gpon_cfg.c` + `files/gpon-ctl` | UCI 包 gpon：sn(12/16 字符)/loid/password/vlan/mode；`gpon-ctl set sn/loid/password/vlan`、`status/txcheck/replay/selftest` | 单测 `test_cfg_*` |
| 重放引擎 | `openwrt_packages/bcm6856-gpon-ploam/src/gpon_util.c` `gpon_replay_run()` | 文本 fixture 逐行喂 LOF/PSYNC/PLOAM/OMCI/EXPECT_STATE，可驱动全程 O1→O5+OMCI | 单测 `test_replay_fixtures` |
| 状态可观测 | `openwrt_packages/bcm6856-gpon-ploam/src/gpon_ploamd.c` `print_status()` | 读 debugfs `rx_sync` 取 LOF/PSYNC 喂状态机，打印 state/counters | M3 已内置镜像 |
| TX 三锁判定 | `openwrt_packages/bcm6856-gpon-ploam/src/gpon.h` `gpon_tx_gate_eval()` | lock1 编译期 / lock2 授权文件 / lock3 mode+ack 全判定；`txcheck` 子命令输出 verdict | 单测 `test_rx_only_lock_is_airtight` |
| Runner 微码加载 | `openwrt_packages/bcm6856-gpon-runner/src/bcm6856_gpon_runner.c` | 7 image+7 predict、8 核 `{0,3,2,1,4,5,6,6}`、INST/PRED 写+读回、QM_SW_RST_CTRL reset gate | 离线编译，`runner_load=0` 默认不加载 |
| 五重熔断 | `openwrt_packages/bcm6856-gpon-runner/src/bcm6856_gpon_runner.c` `killswitch_assert/verify()` | probe 首写即熔断，全程 read-back，unload 复断言 | 源码审计，无 O5 实测 |

---

## 二、硬件门禁（缺，需专项设计 + 验收，且需二次授权）

### 门禁 1 — TX 解锁三锁（O3 起必须发光，当前全关）
- 位置：`openwrt_packages/bcm6856-gpon-ploam/src/gpon.h:23-32`（三锁定义）、`gpon_tx_emit_upstream()`（默认缺 `GPON_ALLOW_TX`，返回 `-ENOSYS`）。
- 现状：`GPON_TX_COMPILED_IN=0`、`/etc/gpon/tx_authorized` 不存在、`mode=rx_only` 且无 `--tx-ack`；`us_emitted` 恒 0，上游消息只 stage 不 emit。
- O3 需发 `Serial_Number_ONU`，O4 需发 `Ranging_Request` 突发 —— **这两条现在只会进 pending 队列，永远不上线**。
- 需专项设计：三锁释放的**分阶段授权流程**（编译宏 / 授权文件 / CLI ack 各自独立确认）、释放后 `us_emitted` 才允许增长、仍须默认拒绝。
- 验收：`gpon-ctl txcheck` 从 DENIED 逐锁变 ALLOWED 的**可回滚**记录；任何阶段 `TX_Bias` 失控即熔断。

### 门禁 2 — dev=0x900 TX PLL1 测距时序
- 位置：`docs/GPON_P2_SerDes_PMI_Protocol.md:21`（PMI ADDR=`0x82db2060`，`(dev<<16)|reg16`）、`docs/GPON_P2_SerDes_Classify.md`（`dev=0x900` 为第二页/第二通道，多为 TX lane；`0xd128=PLL1_Lock`，`chk_pll_locked` 轮询 bit8）。
- 现状：书桌锁相（`v0.4.7`）已采用实证后的 **38 步纯 `dev=0x800` `GPON_2_1_params` 分支**（其中 `dev=0x800` 的 `0xd0b1..0xd0b9` 已在 `GPON_SERDES_PLL_LOCK_AUDIT.md` 证实为 RX **PLL0 Frac-N VCO** 合成器寄存器，而非 TX 寄存器），全程 **0 次写入 `dev=0x900`**。`docs/DSH_MASTER_PLAN_V3.md:82` 红线：O2 阶段绝不写 `dev=0x900`。
- O4 测距需要精确 EqD（`(grant - local_arrival) mod 2^17`，现 `gpon_eqd_compute(grant,0)` 里 `local=0` 是占位），真实测距须在 TX PLL1 锁定下按 OLT grant 时序回突发。
- 需专项设计：`dev=0x900` 页切换的**最小必要写清单 + 逐条反汇编取证**（原厂 `ranging_request_message` 时序）、EqD 的本地到达时刻实测来源（当前无采样）、突发窗口对齐。
- 验收：光功率计/衰减器或迷你 OLT 下，测距突发落在 OLT 窗口内、无误发光、`TX_Bias` 仅在授权突发期间变化。

### 门禁 3 — LBE 精准光脉冲突发开关
- 位置：`docs/BCM6856_GPON_Blackbox_Recon.md`（`FORCE_LBE_CONTROL@0x82db209c` bit0 CFG/bit1 VALUE/bit2 OE/bit3 OE_VALUE；`gpon_ngpon_wan_top_set_lbe_invert`@0x178 会翻转极性）、`docs/DSH_MASTER_PLAYBOOK.md:40-41`。
- 现状：`FORCE_LBE=0x0d`（VALUE bit1=0）把 LBE 恒拉低，`TEN=0`、`GEARBOX TX reset`、`EARLY_TXEN bypass` —— 五重熔断物理上不可能发光。
- O3/O4 突发需按 ns 级时序**短暂放开再拉回 LBE**，同时保证非突发窗口绝对关断（防"流氓 ONU"）。
- 需专项设计：LBE 极性/时序的原厂反汇编还原（`ngpon_wan_top_enable_transmitter` / Early-TXEN Setup/Hold/Off 时间）、突发/保护间隔的硬件证据、fail-safe（任何异常立即 `killswitch_assert()`）。
- 验收：示波器/光功率计确认突发宽度与保护间隔符合 G.984.3，非突发期 `TX_Bias=0.000 mA`。

### 门禁 4 — LOID / SN 真实配置与 OLT 对接
- 位置：`openwrt_packages/bcm6856-gpon-ploam/files/gpon.config`（当前 `sn=TCLG00000000`、`loid=''`、`password=''`、`vlan=0`、`mode=rx_only`，SN 为占位）、`gpon_cfg.c` `gpon_cfg_set_sn()`、`gpon_sm.c:263-269`（Assign_ONU-ID 时逐字节比对 `cfg->sn`）。
- 现状：SN 是测试占位值，`sn_valid=false` 默认；LOID/password 空。O5 的 Assign_ONU-ID 校验会因 SN 不匹配而拒绝（`GPON_E_SN_MISMATCH`）。
- 需专项设计：从运营商侧取得真实 SN/LOID/password 的写入流程（改前备份 UCI、校验 12/16 字符格式）；`Request_Password`/LOID 认证当前"记录但不迁移 → M6"（`docs/GPON_M3_PLOAM_OMCI_Design.md:459`）。
- 验收：真实 SN 下 O4→O5 通过且 ONU-ID 分配成功；配置写入可回滚、不误触 TX。

### 门禁 5 — GEM 数据面从"骨架"到"可用"
- 位置：`openwrt_packages/bcm6856-gpon-runner/src/bcm6856_gpon_runner.c:848-1081`（`pon0` netdev，TX 队列永久 stopped，drop-only xmit，无描述符环/GEM 头/T-CONT/DBA）。
- 现状：GEM 仅可观测骨架，无上行 PLOAMu/GEM 帧封装、无 T-CONT/DBA grant 处理；OMCI 的 T-CONT(262)/GEM(268) ME 只有解析/handle 骨架，未接真实数据面。
- 需专项设计：GEM 帧头/描述符环、T-CONT 与 DBA grant 映射、OMCI 配置落到真实端口/VLAN 桥接。
- 验收：O5 后 `pon0` 能承载真实上行流量且 `eth0`/Wi-Fi 桥接正确，全程受五重熔断约束。

---

## 三、衔接顺序建议（每一步单变量、可回滚、判据前置）

1. **O2 实插验收先行**：按 `docs/LIVE_FIBER_O1_TO_O2_RUNBOOK.md` 五项全绿，否则后续免谈。
2. **真实 SN/LOID 配置**（门禁4）：先只写 UCI、`gpon-ctl show` 核对，不动 TX。
3. **OMCI/O5 逻辑回放**（已在库）：用 `gpon-ctl replay` 喂真实下行 PLOAM/OMCI fixture，确认 O3→O4→O5 状态机与 OMCI 建链在**不发光**下走通（`us_emitted=0`）。
4. **TX 三锁逐锁释放演练**（门禁1）：每放一锁即 `txcheck` + `TX_Bias` 核验，任一异常立刻回锁。
5. **dev=0x900 / LBE 突发专项**（门禁2/3）：光功率计或迷你 OLT 下分段取证，先测距窗口、再突发开关，全程 fail-safe。
6. **GEM 数据面贯通**（门禁5）：最后接 T-CONT/DBA 与桥接，验真实流量。
7. 任一步失败 → 按 `docs/GPON_SERDES_PLL_LOCK_AUDIT.md` §9 回滚命令还原驱动/logger，保留现场日志。

---

## 四、授权边界（approvals_allowed）

本清单是**只读审计 + 规划**，不含任何执行：
- 已授权：离线只读审计、M3 单测复跑、写这两份文档。
- **未授权**：TX 解锁发光、写 `dev=0x900`/TX 黑名单寄存器、LBE 极性翻转、mtd 刷写、CFE 切槽、真实 SN/LOID 上线、Git 提交。
- O3→O5 任何实机动作须单独书面批准，并在光功率计/衰减器或迷你 OLT 保护下、分阶段验收。
