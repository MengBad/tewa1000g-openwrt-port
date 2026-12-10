# M1–M5 决策简报（一页结论）

> 更新：2026-12-10 · 门 24/24 · 自测 14/14
> 用途：让用户在一分钟内判断项目下一步方向

---

## 一句话结论

**书房全量地基（M1–M4）尚未闭环；两条技术路线各有致命缺口，M5 光纤房一趟验收的完备条件尚未满足。需要用户在"全开源攻坚"与"闭源基座实用"之间做方向决策。**

## 状态表

| 项 | 路线 A（playbook 主线·全开源）| 路线 B（v13 发布基线·闭源 HAL）|
|---|---|---|
| 内核 | 6.12.120 mainline | 4.1.51 Broadcom |
| 槽位 | mtd1 / Boot=0 | mtd5 / Boot=1 |
| eth0 | ❌ 13MB 死锁（15+ 假设证伪）| ✅ 10/10 0% 丢包 |
| WiFi/USB/NAT | 未验证 | ✅ 全通 |
| M2/M3/M4 | ✅ 离线交付 | 不适用（不同基座）|
| M5 光口工具 | ✅ gpon-watch（但驱动卡 eth0）| ❌ 无 gpon-watch/RX_Power |

## 关键证据（强）

1. **原厂 4.1.51 同硬件 13MB scp 两次通关**（SHA256 一致）→ 硬件/网线/环境全正常
2. **mainline 6.12 自研驱动 13MB 稳定死锁** → 故障在 mainline 与 CFE 数据面交互层
3. **rdpa 是 CFE 闭源固件**，不在 mainline 内核；bcm_enet 用 rdpa/BDMF + 中断，我们裸 ring + 轮询 → 架构不同
4. **v13 LAN/WiFi/USB 全通**，但镜像内无 gpon-watch/RX_Power → 不能直接做 M5

## 三个选项与代价

| 选项 | 内容 | 代价 | 产出 |
|---|---|---|---|
| **1. 转路线 B + 补光口工具** | 用 v13 做基座，为 4.1.51 写光功率读取（bdmf_shell/opticaldetect）| 中（1-2 周）| 最快具备 M5 条件，但非全开源 |
| **2. 死磕路线 A** | 开源重写 rdpa/BDMF 数据面或深度逆向 rdpa_cpu_send_sysb | 高（数周+）| 全开源地基，符合 playbook |
| **3. 混合** | v13 先做功能基座验收，mainline 作长期并行 | 中 | 兼顾实用与开源目标 |

**推荐：选项 3（混合）** —— v13 已实证可用，先补光口工具达成 M5 一趟验收（用户的核心诉求是"一趟验收"，不是"全开源 purity"）；mainline 全开源作为长期目标继续，不阻塞 M5。

## 红线状态（不变）

未解锁 TX、未碰 mtd0/mtd2/mtd4、未 ubiformat/切槽/冷启落盘、push 用 openssl、无二进制提交。
设备当前运行原厂 4.1.51，健康。

## 下钻路径

- M1 根因链：docs/M1_RUNNER_INIT_PATH.md（19 节）、docs/M1_CFE_RDPA_DISCOVERY.md
- 路线 A 验收：docs/UNIFIED_ACCEPTANCE_REPORT.md
- 路线 B 验收：docs/FINAL_REPORT_owrt_v13.md、FINAL_REPORT_owrt_v9.md（工作区根）
- 战略岔路：docs/HANDOFF_INDEX.md 置顶
