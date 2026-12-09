# M5 光纤房一趟验收 Runbook（纯 RX 安全）

> 生成：2026-12-10 · 依据 DSH_MASTER_PLAYBOOK.md 里程碑表 M5
> 前提：M1-M4 闭环。当前 M1 未闭环，本 runbook 是"具备条件即可执行"的预案。
> 证据等级：判据来自 playbook（最高权威）；命令来自已验证的 M3/M4 工具。

---

## 零、M5 是什么（不是什么）

M5 = 用户把光猫抱到光纤房，只跑一趟，纯 RX 验收。
- 只要不发光（TX_Bias=0.000 mA），就无"流氓光猫"风险
- M5 不含 TX 解锁——TX 解锁是 M6，需用户明确二次批准 + 光功率计/衰减器标定
- M5 全程纯网线 SSH，不接串口、不走 TFTP

红线（光纤房现场）：
- 绝不执行任何解锁 TX 的命令
- 绝不写 mtd0/mtd2（原厂主槽/代码区）
- 只在确认 TX_Bias=0.000 后才读取 RX 数据

---

## 一、出行前检查（书房桌边，出发前完成）

- [ ] M1 已闭环：13,107,200 B cfe.ubi.bin 单次 scp -O 通关（SHA256 一致、retok>9000、rx_bad_phys=0、0 Oops）
- [ ] mtd1 备槽已 ubiformat 写入，CFE 'c' 已切 Boot image=0
- [ ] 冷启验证通过：mijia_plug.py cycle 不按串口、不走 TFTP，直进 OpenWrt 25.12 + ping + SSH + gpon-watch + LuCI HTTP 200
- [ ] mtd2 原厂主槽完好未动（记录 mtd2 SHA256 基线）
- [ ] 记录当前槽状态：Boot image=0
- [ ] 备好网线、笔记本（SSH 客户端）、本 runbook

## 二、光纤房现场步骤（一趟完成）

### 步骤 1：接线上电
1. 光猫接光纤（PON 口）+ 网线（LAN 口接笔记本）
2. 上电，等 SSH 起来（约 20-90 秒）
3. ping 192.168.1.1 确认通

### 步骤 2：确认纯 RX 安全状态（最重要，先做）
   ssh root@192.168.1.1 gpon-watch -w

先只看两个值：
- TX_Bias 必须 = 0.000 mA（若非 0，立即停止，绝不继续）
- RX_Power 应在 -18 ~ -26 dBm（PON 光功率正常范围）

### 步骤 3：必要时加 RX 增强
若 RX_Power 读不到或偏低，当场加（这是 RX 侧参数，不改 TX，红线内）：
   ssh root@192.168.1.1 "serdes_rx_45=1 gpon-watch -w"

### 步骤 4：抓三项 M5 硬判据
- RX_Power: -18 ~ -26 dBm
- TX_Bias: 0.000 mA
- SerDes PLL_LOCK: 1
- CAL_STATUS: 0x4800
- LOF: 1 -> 0（进入 O2-Standby）
- OLT PLOAM/BWMAP 计数: 抓到真实电信 OLT 下发

### 步骤 5：留存证据
   ssh root@192.168.1.1 gpon-watch -w | tee /tmp/m5_accept.log

## 三、验收判定

全部满足才算 M5 通过：
1. RX_Power -18~-26 dBm 且 TX_Bias = 0.000 mA
2. PLL_LOCK=1、CAL_STATUS=0x4800
3. LOF 1->0 进 O2-Standby，抓到真实 OLT 下发 PLOAM/BWMAP

任一不满足：记录实测值，不强行继续，回书房分析（不解锁 TX）。

## 四、回滚预案（现场）

- 若需回原厂槽：CFE 下 'c' 切 Boot image=1（原厂 mtd2 未动，随时可回）
- 现场不改 Flash，只 SSH 读状态，回滚风险极低
- M4 的 rollback_to_stock.sh 可作参考（但光纤房不建议现场刷机）

## 五、M5 之后（不是 M5）

进入 O5 上网需 M6：用户明确二次批准 + 桌边光功率计/衰减器或迷你 OLT 验证 LBE 突发时序后，才可解锁 TX。本 runbook 不含任何 M6 操作。

## 六、当前状态

M1 未闭环（根因：CFE/mainline 跨固件世界，见 docs/M1_CFE_RDPA_DISCOVERY.md）。
本 runbook 是预案，待 M1 闭环后执行。
