# GPON M3 — PLOAM 状态机 + 轻量 OMCI + UCI/CLI 设计说明

> 里程碑：**M3**（书房离线研发，零硬件、零编译、零上行光）
> 交付包：`openwrt_packages/bcm6856-gpon-ploam/`
> 角色：Agent-Dev-B（离线研发）
> 生效日期：2026-12-09
> 上级总纲：`docs/DSH_MASTER_PLAYBOOK.md`（§3.3 GPON 寄存器铁证、§2.2 现网光纤安全红线）

---

## 0. 一句话结论

M3 交付的是**纯用户态、纯报文驱动、默认为 `rx_only`、上行发光路径被编译期彻底摘除**的 GPON 协议栈。
状态机的每一次迁移都只由"喂进来的报文"决定，因此整套 O1→O5 阶梯可以在没有任何光口硬件的工作站上跑通单测；
166 条断言全绿，其中一条专门证明"默认配置下任何路径都无法产生上行发送"。

**本包不含任何写寄存器的代码。** 它不打开 `/dev/mem`、不打开 `/dev/gpon*`、不打开串口、不连 `192.168.1.1`、不起 TFTP 服务。
它唯一的硬件接触面是**只读**读取 `kmod-bcm6856-gpon-rx` 已经导出的 debugfs 文本属性。

---

## 1. 目录结构与职责

| 路径 | 行数量级 | 职责 |
| :--- | :--- | :--- |
| `Makefile` | 89 | OpenWrt 包定义；**不含任何 `-DGPON_ALLOW_TX`** |
| `src/gpon.h` | 379 | 全部公共类型、错误码、限制常量、三重 TX 门禁声明 |
| `src/gpon_util.c` | 361 | 错误/状态字符串、**三重 TX 门禁求值**、`gpon_tx_emit_upstream`、trim/hex 助手、**纯文本回放引擎** |
| `src/gpon_ploam.c` | 116 | G.984.3 PLOAM 13 字节帧的 CRC-8 / 解析 / 构造、Upstream_Overhead 载荷解码 |
| `src/gpon_sm.c` | 433 | **O1→O2→O3→O4→O5 状态机**、EqD 计算、上行暂存队列、debugfs 文本解析器 |
| `src/gpon_omci.c` | 475 | G.988 基线 OMCI 子集：解析/构造/应答、本地 MIB、MIB Upload、Get-All-Alarms |
| `src/gpon_cfg.c` | 251 | UCI 包 `gpon` 文本解析、SN 两种写法、mode 强制回落 |
| `src/gpon_ploamd.c` | 293 | CLI 主程序：`status` / `config` / `txcheck` / `replay` / `selftest` |
| `files/gpon-ctl` | 163 | 面向用户的 UCI 包装 CLI（只改配置文件，绝不改硬件） |
| `files/gpon-ploam.init` | 50 | procd 启动脚本，启动前把非 `rx_only` 的 mode 强制改回 |
| `files/gpon.config` | 14 | UCI 默认配置（`mode 'rx_only'`） |
| `tests/test_gpon.c` | 921 | 166 条断言的本地单测 + 4 个**内联 C 字符串**报文夹具 |
| `tests/Makefile` | 30 | 主机侧编译/运行，不依赖交叉工具链 |

合计 **14 个文件 / 4045 行**，全部为纯文本源码、脚本与文档，零二进制。

---

## 2. 状态机（文本图）

```
                        +----------------------------------------------+
                        |  上电：lof=0, lof_seen_high=0, psync=0        |
                        |  （"尚未观测到任何下行电平"，因此不构成边沿）  |
                        +-------------------+--------------------------+
                                            |
                                            v
   +------------------------------------------------------------------------+
   |  O1-Initial    无下行帧同步；等待 LOF 1->0 且 PSync 锁定                |
   +------------------------------------------------------------------------+
        |  需要两个条件同时满足：
        |   (a) 观测到真实边沿：先 LOF=1，再 LOF=0
        |   (b) psync_locked == true（RCVR_STATUS bit0 == 0 -> "SYNCED"）
        v
   +------------------------------------------------------------------------+
   |  O2-Standby    下行已同步，尚未上行                                     |
   +------------------------------------------------------------------------+
        |  收到 PLOAM Upstream_Overhead (msg_id 0x01)
        |  解析 preambles / delimiter / burst_len / guard_bits 后进入
        v
   +------------------------------------------------------------------------+
   |  O3-SerialNumber   ONU-ID 未知，等待测距窗口                            |
   +------------------------------------------------------------------------+
        |  收到 PLOAM Ranging_Request（本实现取 msg_id 0x04 = Ranging_Time）
        |  EqD = (grant_bits - local_arrival_bits) & 0x1FFFF
        |  **只计算、只暂存，绝不发送**；要发的 Ranging_Request 进 pending 队列
        v
   +------------------------------------------------------------------------+
   |  O4-Ranging     EqD 已知，等待身份分配                                  |
   +------------------------------------------------------------------------+
        |  收到 PLOAM Assign_ONU-ID (msg_id 0x03)
        |  且 content[1..8] 的 SN 与本机 SN 逐字节相等
        |  （Acknowledge 同样只进 pending 队列）
        v
   +------------------------------------------------------------------------+
   |  O5-Operation   激活完成；此后才接受 OMCI MIB 交互                      |
   +------------------------------------------------------------------------+

   逃逸路径（任意时刻）：
     LOF 上升，且当前处于 O2..O5  ->  O6-LossOfSignal（清 ONU-ID / EqD，
                                        随后行为等同 O1，可重新捕获）
     Deactivate_ONU-ID，且当前处于 O3..O5  ->  O7-EmergencyStop

   其他一切 (报文, 状态) 组合：返回 GPON_E_REJECTED，状态**保持不变**。
```

### 2.1 迁移合法性矩阵

| 当前状态 | Upstream_Overhead 0x01 | Ranging 0x04 | Assign_ONU-ID 0x03 | Deactivate 0x05 | 其他 msg_id | OMCI |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| O1 | 拒绝 | 拒绝 | 拒绝 | 拒绝 | 拒绝 | 拒绝 |
| O2 | **-> O3** | 拒绝 | 拒绝 | 拒绝 | 拒绝 | 拒绝 |
| O3 | 拒绝 | **-> O4** | 拒绝 | **-> O7** | 拒绝 | 拒绝 |
| O4 | 拒绝 | 拒绝 | **-> O5**（SN 必须匹配） | **-> O7** | 拒绝 | 拒绝 |
| O5 | 拒绝 | 拒绝 | 拒绝 | **-> O7** | 拒绝 | **接受** |
| O6 / O7 | 拒绝 | 拒绝 | 拒绝 | 拒绝 | 拒绝 | 拒绝 |

"拒绝"一律返回明确错误码并写入 `sm->last_error`，不存在静默丢弃。

---

## 3. 报文格式

### 3.1 PLOAM（G.984.3）—— 13 字节

```
 偏移  长度  字段
  0     1    ONU-ID        0xFF = 广播
  1     1    Message-ID
  2    10    Content
 12     1    CRC-8         poly x^8+x^2+x+1 (0x07)，init 0x00，
                            无反射、无末异或，覆盖 byte 0..11
```

本栈消费的下行 Message-ID：

| ID | 名称 | 在本栈中的作用 |
| :--- | :--- | :--- |
| 0x01 | Upstream_Overhead | O2->O3 |
| 0x02 | Serial_Number_ONU | 记录，不迁移 |
| 0x03 | Assign_ONU-ID | O4->O5（`content[0]`=ONU-ID，`content[1..8]`=SN） |
| 0x04 | Ranging_Time | O3->O4，计算 EqD |
| 0x05 | Deactivate_ONU-ID | O3..O5 -> O7 |
| 0x06..0x09 | Disable_Serial / Request_Password / Password / Request_Key | 记录，不迁移 |
| 0xFF | 广播寻址 | 地址过滤放行 |

上行 Message-ID（**只进 pending 队列，永远发不出去**）：

| ID | 名称 | 入队时机 |
| :--- | :--- | :--- |
| 0x01 | Serial_Number_ONU | （本版未入队） |
| 0x03 | Acknowledge | Assign_ONU-ID 成功后 |
| 0x04 | Ranging_Request | EqD 计算完成后 |

### 3.2 Upstream_Overhead 载荷（content[0..9]）

| 下标 | 字段 |
| :--- | :--- |
| 0 | number of preambles |
| 1 | delimiter length |
| 2 | delimiter value |
| 3 | burst length |
| 4 | guard bits |
| 5 | preamble length |
| 6 / 7 | preamble 1 repeat / value |
| 8 / 9 | preamble 2 repeat / value |

### 3.3 OMCI（G.988）—— 10 字节头

```
 偏移  长度  字段
  0     2    Transaction ID   (big endian)
  2     1    Message Type
  3     2    Device Identifier (0x000A = baseline)
  5     2    Managed Entity Class (big endian)
  7     1    Managed Entity Instance
  8     2    Attribute Mask (big endian)
 10    0..34 Content
```

### 3.4 EqD 计算

```
EqD = (grant_bits - local_arrival_bits) mod 2^32，然后取低 17 位（Ranging_Time 字段宽度）
    = (grant_bits - local_arrival_bits) & 0x1FFFF
```

`local_arrival_bits` 在本版固定为 0（用户态拿不到硬件帧到达时刻）；真机标定属 M5/M6 范围。
**注意：EqD 只被计算并写入 `sm->eqd_bits` 与日志，不会被发出。**

---

## 4. OMCI 覆盖范围

### 4.1 已实现（handler 存在）

| ME Class | 值 | 名称 | 支持的消息 |
| :--- | :--- | :--- | :--- |
| 2 | 0x0002 | ONU Data | Create / Get / Set / Delete |
| 47 | 0x002F | MAC Bridge Port Configuration Data | Create / Get / Set / Delete |
| 84 | 0x0054 | VLAN Tagging Filter Data | Create / Get / Set / Delete |
| 262 | 0x0106 | T-CONT | Create / Get / Set / Delete |
| 268 | 0x010C | GEM Port Network CTP | Create / Get / Set / Delete |

基线序列：`MIB-Reset (0x0F)`、`MIB-Upload (0x0D)`、`MIB-Upload-Next (0x0E)`、
`Get-All-Alarms (0x0B)`、`Get-All-Alarms-Next (0x0C)` —— 全部实现。
MIB Upload 每帧返回 28 字节窗口：`[class_hi, class_lo, instance, attr0_id, attr0_val..., ...]`。

### 4.2 已知但本版未实现 —— **明确报错，不静默丢弃**

| ME Class | 值 | 名称 | 返回 |
| :--- | :--- | :--- | :--- |
| 5 | 0x0005 | Cardholder | `OMCI_RES_NOT_IMPLEMENTED (0x80)` |
| 11 | 0x000B | Circuit Pack | `OMCI_RES_NOT_IMPLEMENTED (0x80)` |
| 277 | 0x0115 | Priority Queue | `OMCI_RES_NOT_IMPLEMENTED (0x80)` |

### 4.3 完全未知的 ME Class

返回 `OMCI_RES_NOT_SUPPORTED (0x02)`，并写日志：
`<MsgType> for unknown ME class 0x9999 (39321)`。

### 4.4 结果码约定

| 码 | 名称 | 语义 |
| :--- | :--- | :--- |
| 0x00 | success | 成功 |
| 0x01 | processing-error | 处理失败 |
| 0x02 | not-supported | 完全不认识该 ME Class |
| 0x03 | parameter-error | 参数非法 |
| 0x05 | unknown-instance | ME Class 认识，但该实例不存在 |
| **0x80** | **NOT-IMPLEMENTED** | **本地专用，不上线**：ME Class 认识，但本版无 handler |

`0x80` 是本栈自定的**本地码**，只在本地日志/返回值中出现，不会写到任何线上报文里；
它的存在就是为了把"我们知道这个 ME，但这一版没做"和"我们完全不认识这个 ME"区分开 —— 两者都是响亮的失败。

---

## 5. 三重 TX 门禁（核心安全设计）

### 5.1 三把锁

| 锁 | 层级 | 条件 | 本包默认 |
| :--- | :--- | :--- | :--- |
| **锁 1** | **编译期** | 宏 `GPON_ALLOW_TX` 已定义 | **未定义** —— Makefile 里没有任何 `-DGPON_ALLOW_TX`，也没有任何 KCONFIG/menu 选项能定义它 |
| **锁 2** | 运行期 | 文件 `/etc/gpon/tx_authorized` 存在 | **不存在** —— 包从不创建它；`install` 只 `INSTALL_DIR` 建目录，不落文件 |
| **锁 3** | 双显式参数 | UCI `mode=tx` **且** CLI `--tx-ack=I_ACCEPT_LASER_RISK` | **不满足** —— 默认 `mode=rx_only`，且服务脚本从不传 `--tx-ack` |

### 5.2 锁 1 是充分条件（关键）

```c
enum gpon_tx_verdict gpon_tx_gate_eval(const struct gpon_tx_gate *g)
{
	if (!GPON_TX_COMPILED_IN)          /* 锁 1 优先、无条件 */
		return GPON_TX_DENIED_COMPILETIME;
	if (!g || !g->mode_tx)             /* 锁 3a */
		return GPON_TX_DENIED_NO_MODE;
	if (!g->cli_ack)                   /* 锁 3b */
		return GPON_TX_DENIED_NO_ACK;
	if (!g->auth_file_present)         /* 锁 2 */
		return GPON_TX_DENIED_NO_AUTH_FILE;
	return GPON_TX_ALLOWED;
}
```

只要 `GPON_ALLOW_TX` 未定义，`GPON_TX_COMPILED_IN` 就是 0，这个函数**无论入参如何都返回 DENIED**。
单测 `test_rx_only_lock_is_airtight` 穷举了 `mode_tx x cli_ack x auth_file_present` 的全部 8 种组合，
逐一断言结果必须是 `GPON_TX_DENIED_COMPILETIME`。

### 5.3 上行路径在三个层面都不可达

1. **唯一出口被编译掉**：`gpon_tx_emit_upstream()` 的函数体被 `#if GPON_TX_COMPILED_IN` 包住；
   默认构建走 `#else` 分支，只 `return -ENOSYS` 并写一句 `"tx path is not compiled in"`。
2. **暂存队列无人可排空**：状态机把想发的上行报文放进 `sm->pending[]`，
   唯一能取走它的 `gpon_sm_take_pending_up()` 在门禁未全开时 `return -EPERM`，队列**原样保留**。
3. **即使 GPON_ALLOW_TX 被强行打开也没有发光能力**：本包是纯用户态，没有 GPON MAC 映射、没有 /dev 节点、
   没有激光器访问器；`gpon_tx_emit_upstream()` 在那种构建下返回 `GPON_E_NOT_IMPL`，
   提示需要 M6 的内核驱动钩子 —— 而那个钩子在本包里不存在。

### 5.4 配置层的兜底

`gpon_cfg_parse_text()` 的 `set_mode()`：只有**逐字符等于** `"tx"` 时才置 `GPON_MODE_TX`，
其余一切（含拼错、含空值）一律 `GPON_MODE_RX_ONLY` 并写一条
`unknown mode 'xxx', forcing rx_only` 警告。
`gpon_cfg_defaults()` 无条件把 mode 置为 `GPON_MODE_RX_ONLY`。
`gpon-ploam.init` 在 `start_service()` 里若发现 mode 不是 `rx_only`，会**主动改回**再启动。
`gpon-ctl set mode <anything-but-rx_only>` 直接 `exit 3` 拒绝。

### 5.5 本包绝不做的事（自证清单）

- 不含任何 `writel` / `readl` / `mmap` / 打开 `/dev/mem` 的代码；
- 不含任何 `/dev/ttyS*` / COM3 打开路径；
- 不含任何连接 `192.168.1.1` 的 socket 代码；
- 不含任何 TFTP 服务端/客户端；
- 不含任何 `GPIO` / `LASER_OE` / `FORCE_LBE` / `TEN` / `MISCAC2` 写操作；
- 不创建 `/etc/gpon/tx_authorized`。

---

## 6. 单测清单

`make -C tests run` 共 **23 个测试函数 / 166 条断言**。

> **数字口径说明**：源码里 `grep -c 'CHECK('` 得到 **154**（含 1 处 `#define CHECK`），
> 静态断言点是 **153**；差额来自 3 处 `for` 循环里的断言，按实际迭代次数展开后合计 **166**，
> 与运行时输出 `RESULT: 166 passed, 0 failed, 166 total` 一致。
> 两个数字都对，只是「源码条数」与「运行时条数」口径不同。

| # | 测试函数 | 覆盖点 |
| :--- | :--- | :--- |
| 1 | `test_ploam_crc_and_parse` | CRC-8 正确性、单比特翻转必须失败、长度 12/14 必须拒绝 |
| 2 | `test_o1_to_o2_requires_edge_and_psync` | 无 1->0 边沿不得迁移；有边沿 + PSync 锁定才进 O2 |
| 3 | `test_o1_to_o2_requires_psync_lock` | 有边沿但 PSync 未锁 -> 拒绝 |
| 4 | `test_full_ladder_o1_to_o5` | **O1->O2->O3->O4->O5 全链路**，EqD=4096、ONU-ID=5、transitions=4、us_emitted=0 |
| 5 | `test_eqd_computation` | EqD 差值、17 位回绕、高位掩码 |
| 6 | `test_illegal_transitions_rejected` | **非法迁移被拒绝**：O2 收 Ranging / Assign / Deactivate；重复 Overhead；未知 msg_id；外来 ONU-ID |
| 7 | `test_assign_onu_id_serial_mismatch` | SN 不匹配 -> 拒绝且状态不前进 |
| 8 | `test_lof_drop_and_deactivate` | LOF->O6->重新捕获->O2；Deactivate->O7 |
| 9 | `test_omci_parse_build_roundtrip` | OMCI 头解析/构造往返、短头拒绝 |
| 10 | `test_omci_tcont` | **T-CONT** 创建/属性写入/Get；缺失实例必须报错 |
| 11 | `test_omci_gem_port` | **GEM Port Network CTP** 创建/Get/Set/回读 |
| 12 | `test_omci_vlan_tagging_filter` | **VLAN Tagging Filter** 创建/Set/Get |
| 13 | `test_omci_mac_bridge_port_config` | **MAC Bridge Port Config** 创建/Get |
| 14 | `test_omci_mib_upload` | MIB Upload 首帧 + 连续 Next + 越界空成功 |
| 15 | `test_omci_get_all_alarms` | Get-All-Alarms / Next |
| 16 | `test_omci_not_implemented_is_loud` | **未实现 ME 明确报错**：Priority Queue / Circuit Pack / 未知 0x9999，且日志含 `NOT-IMPLEMENTED` |
| 17 | `test_omci_only_accepted_in_o5` | O2 阶段 OMCI 必须被拒 |
| 18 | `test_cfg_defaults_are_rx_only` | 默认 mode 必须是 `rx_only` |
| 19 | `test_cfg_parse_uci` | 完整 UCI 文本解析（sn/loid/password/vlan/mode） |
| 20 | `test_cfg_unknown_mode_falls_back_to_rx_only` | 未知 mode 强制回落 + 16 位十六进制 SN 写法 |
| 21 | **`test_rx_only_lock_is_airtight`** | **rx_only 自证**（见 §6.1） |
| 22 | `test_debugfs_text_parsers` | 吃 `bcm6856_gpon_rx.c` 的 `rx_sync` / `ploamd` 文本格式 |
| 23 | `test_replay_fixtures` | 4 个文本夹具回放，含 1 个负向夹具必须失败 |

### 6.1 `test_rx_only_lock_is_airtight` 逐条断言

| 步 | 断言 |
| :--- | :--- |
| 1 | `GPON_TX_COMPILED_IN == 0` —— 编译期宏没有泄漏进测试构建 |
| 2 | 穷举 8 种 `(mode_tx, cli_ack, auth_file)` 组合，**每一种**都必须返回 `GPON_TX_DENIED_COMPILETIME` |
| 3 | 用**全开**的伪造门禁调 `gpon_sm_take_pending_up()`，必须返回错误；`us_emitted` 仍为 0；队列**未被排空**；`last_error` 含 `refused` |
| 4 | 直接调 `gpon_tx_emit_upstream()`，必须非 0 且理由含 `not compiled in` |
| 5 | 用**默认配置**把一台 ONU 一路驱动到 O5，`us_emitted` 仍必须为 0，而 `us_staged == 2`（证明确实有报文想发、但一条也发不出去） |

---

## 7. 报文回放夹具语法（纯文本，零二进制）

夹具以**内联 C 字符串字面量**的形式放在 `tests/test_gpon.c` 里（`FIX_*` 常量），
指令一行一条，`#` 开头为注释。同一段文本也可以原样存成 `.txt` 交给 `gpon-ploamd replay <file>`：
两种形态完全一致，且都不存在任何 `.bin` 文件。

| 指令 | 语义 |
| :--- | :--- |
| `LOF 0|1` | 喂入下行 LOF 电平 |
| `PSYNC 0|1` | 喂入 GTC PSync 锁定电平 |
| `PLOAM <hex...>` | 喂入 13 字节下行 PLOAM（空格或连写均可，允许 `0x` 前缀） |
| `OMCI <hex...>` | 喂入一条 OMCI 报文 |
| `EXPECT_STATE O1..O7` | 断言当前状态（也接受 `O2-Standby` 全名） |
| `EXPECT_EQD <n>` | 断言 EqD 位数 |
| `EXPECT_ONUID <n>` | 断言已分配的 ONU-ID |
| `EXPECT_OK` / `EXPECT_ERR` | 断言上一条操作成功 / 失败 |
| `EXPECT_NO_EMIT` | 断言 `us_emitted == 0` |

现有夹具：

| 常量 | 内容 | 预期 |
| :--- | :--- | :--- |
| `FIX_FULL_LADDER` | O1->O2->O3->O4->O5 + O5 内 OMCI | 通过，`us_emitted=0` |
| `FIX_LOF_REACQUIRE` | O2->O3->O6->O2->O3->O4->O5 | 通过，`us_emitted=0` |
| `FIX_OMCI_IN_O5` | O5 内 4 类 ME + MIB Upload + 未实现 ME | 通过，`us_emitted=0` |
| `FIX_ILLEGAL_RANGING_IN_O2` | **负向**：O2 收 Ranging_Request 后错误断言应在 O4 | **必须失败**（`GPON_E_PARSE`，且仍停在 O2） |

---

## 8. 配置接口（UCI 包 `gpon`）

```
config gpon 'gpon'
	option sn       'TCLG00000000'   # 12 字符（4 ASCII + 8 hex）或 16 位 hex
	option loid     ''               # 最长 24
	option password ''               # 最长 12
	option vlan     '0'              # 0..4094，0 = 不打标
	option mode     'rx_only'        # 唯一允许的默认值
```

CLI（`gpon-ctl`）：

| 命令 | 作用 |
| :--- | :--- |
| `gpon-ctl show` | 打印解析后的完整配置 + 门禁结论 |
| `gpon-ctl status` | 配置 + 门禁 + 当前状态 + 计数器 |
| `gpon-ctl set sn / loid / password / vlan <v>` | 写 UCI 并 commit |
| `gpon-ctl mode` | 打印当前 mode |
| `gpon-ctl txcheck` | 打印三重门禁逐锁状态与结论；非全开时退出码非 0 |
| `gpon-ctl replay FILE` | 跑文本夹具 |
| `gpon-ctl selftest` | 内置 O1..O5 冒烟测试 |

`gpon-ploamd` 子命令：`status` / `config` / `txcheck` / `replay FILE` / `selftest`。

---

## 9. M5 验收接口（给 Agent-HW / 光纤房那一趟用）

M5 只需要**只读**地确认三件事，全部由本包现成提供，不需要任何新代码：

### 9.1 接口一：`gpon-ploamd status`（吃 debugfs 文本）

`gpon_parse_rx_sync_text()` 直接解析 `kmod-bcm6856-gpon-rx` 导出的
`/sys/kernel/debug/bcm6856_gpon_rx/rx_sync`，识别这两行：

```
  GTC PSync/Superframe: SYNCED (O2+)      |  NOT-SYNCED (O1)
  RCVR_STATUS=0x00000000  LOF=0 LCDG=0 ... |  RCVR_STATUS=0x00000001  LOF=1 ...
```

输出 `debugfs rx_sync: LOF=<0|1> PSYNC=<0|1>` 与 `state_after_debugfs=<O1|O2>`。
**M5 通过判据：`LOF: 1 -> 0` 时 `state_after_debugfs` 必须从 `O1-Initial` 变为 `O2-Standby`。**

### 9.2 接口二：`gpon_parse_ploamd_text()`

解析 `.../ploamd` 的 `ONU_ID          = 0x05 (5)` 一行，取回硬件侧 ONU-ID。
M5 时它应保持 `0xFF`（尚未激活），M6 激活后才变为实值。

### 9.3 接口三：`gpon-ctl txcheck` —— 五重熔断的**用户态旁证**

M5 通过判据里有一条"`TX_Bias = 0.000 mA`"，本包提供用户态侧的独立旁证：

```
lock1_compiled_in=0 lock2_auth_file=0 lock3_mode_tx=0 lock3_ack=0
verdict=DENIED(lock1: GPON_ALLOW_TX not defined, tx path not compiled in)
```

**判据：`lock1_compiled_in` 必须恒为 `0`，`verdict` 必须以 `DENIED` 开头，退出码必须非 0。**
与驱动侧 `/sys/kernel/debug/bcm6856_gpon_rx/tx_killswitch` 的 `overall killswitch_verify=1` 互为独立证据链。

### 9.4 M5 现场命令（纯网线、纯只读）

```sh
# 1. 五重熔断旁证（用户态侧）
gpon-ctl txcheck ; echo "exit=$?"      # 期望 DENIED + 非 0

# 2. 驱动侧五重熔断（既有工具）
gpon-watch                             # 期望 TX_Bias = 0.000 mA

# 3. 下行同步状态（接纤前后各跑一次）
gpon-ploamd status                     # 期望 LOF 1 -> 0，state 变 O2-Standby

# 4. 内置阶梯冒烟（不碰硬件）
gpon-ploamd selftest                   # 期望 selftest: OK
```

---

## 10. 本地单测运行方式

```sh
cd openwrt_packages/bcm6856-gpon-ploam/tests
make run
```

不依赖交叉工具链、不需要 root、不需要硬件、不联网。`make clean` 清理产物。
`gpon_ploamd.c` **刻意不链接进单测**（它自己带 `main()`），
其正确性由 `gpon-ploamd selftest` 与 `gpon-ploamd replay` 单独覆盖。

---

## 11. 已知边界与后续（M5/M6）

| 项 | 现状 | 后续 |
| :--- | :--- | :--- |
| `local_arrival_bits` | 固定 0，EqD 等于 grant | M5 实机标定真实到达时刻 |
| OMCI Set 属性宽度 | 每掩码位 1 字节（夹具约定） | M5 按 ME 定义的真实宽度扩展 |
| `Serial_Number_ONU` 上行 | 未入队（O3 阶段无法发，也不该发） | M6 受控 TX 时再启用 |
| `Request_Password` / LOID 认证流程 | 记录但不迁移 | M6 |
| 上行发光 | **不存在** | M6，需用户二次书面批准 + 三锁全开 + 内核驱动钩子 |
| 加密（AES / Key exchange） | 未实现 | M6 |

---

## 12. 安全红线自查

| 红线 | 状态 |
| :--- | :--- |
| 不碰 COM3 / `mijia_plug.py` / `192.168.1.1` / TFTP | 通过：代码中零出现 |
| 不碰 PVE CT210 / 不跑 OpenWrt `make` | 通过：只跑了主机侧 `gcc` 单测 |
| 不做任何 git 操作 | 通过 |
| 无解锁 TX 发光代码 | 通过：§5 三重门禁 + §5.5 自证清单 |
| 无二进制产物入库 | 通过：仅 `.c/.h/Makefile/.txt/.sh/.md` |
| 纯 LF + 末尾换行 | 通过：见验收输出 |
| 只在 Boundary 内新建 | 通过：仅 `openwrt_packages/bcm6856-gpon-ploam/` 与本文档 |
