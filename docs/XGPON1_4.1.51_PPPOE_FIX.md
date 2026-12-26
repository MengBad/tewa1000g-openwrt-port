# TEWA-1000G（Linux 4.1.51 / OpenWrt 21.02.7）XG-PON1 光口业务与 PPPoE 拨号修正指南

> **验证日期**：2026-12-22  
> **适用环境**：TEWA-1000G（`TY968560D9CT` · Broadcom BCM6856 · Semtech GN28L95 XG-PON1 BoB）+ Broadcom Linux `4.1.51` 原厂驱动栈 + OpenWrt `21.02.7` 用户态  
> **安全红线**：零改出厂 `SCTY` SN、零写 `mtd4` / `mtd0` 闪存

---

## 一、问题根因定位

在 Linux `4.1.51` 原厂驱动栈下，光口虽然可以完成 `O5` 物理层注册，但此前 OLT 仅下发多播 `GEM 65534` 与基础 `ME 171`，不下发业务单播 `Alloc ID` / `GEM Port`，导致 `veip0.41` 无法拨通 PPPoE。

经实机排查确认，真正阻断业务下发的根因如下：

- `/data/scratchpad` 中的 `RdpaWanType` 被误设为 **`GPON`**（而非 **`XGPON1`**）。
- `omcid` 启动时读取 `RdpaWanType=GPON` 后，强行覆盖 PSI 配置并向 OLT 上报 **`PonAppType=0 / PonIfType=248`**（对应 OMCI `ME 5/6 = 248`）。
- 现网 XG-PON1 OLT 识别到 ONU 类型不匹配后，拒绝下发业务 T-CONT 与单播 GEM。

---

## 二、修正方案与实测结果

在保留原机出厂 `SCTY` `onu_sn` 的前提下，将 `scratchpad` / 运行时 WAN 类型纠正为 **`XGPON1`** 后：

1. **光口健康基线（健康 `O5` 实读）**
   - 接收光功率（RX）：`-21.74 dBm`
   - 发射光功率（TX）：`+3.47 dBm`
   - 激光偏置电流（Bias）：`8.65 mA`
   - SFF-8472 状态字节：`A2h[0x6e] = 0x80`，告警标志 `0x70 / 0x71 / 0x74 / 0x75 = 0x00`

2. **完整 OMCI 业务下发**
   - `omcid` 正确上报 **`ME 5/6 = 237`**（XG-PON1）。
   - OLT 通过 `ME 262` (`0x8000`) 分配业务 **`Alloc ID 1034`**。
   - 自动创建单播 **`GEM 1034`** 及 `ME 266` / `ME 130` / `ME 84` / `ME 171`（含业务 `VLAN 41 / 45 / 46` 等）。
   - 全程 **`432 / 432` 条 OMCI 事务 `0` 拒收**。

3. **PPPoE 真拨号通网验收**
   - 经 `veip0.41 → ppp0` 成功拨通并获取公网/运营商地址。
   - `ping 223.5.5.5`：平均延迟 **`7.92 ms`**，`0%` 丢包。
   - `ping 119.29.29.29`：平均延迟 **`7.80 ms`**，`0%` 丢包。
   - `GEM 1034` 双向统计 **`0` 丢弃**。

---

## 三、已知统计显示说明

- 原厂 `bcmgpon.ko` 的 `gponctl` OMCI 统计输出中，`TX messages = 0`（及 `TX fragments` 显示随机大数）为驱动 `ioctl` 未填充对应字段所致，**并非实际未发包**；请以 `TX bytes` 与实际业务连通性为准。
