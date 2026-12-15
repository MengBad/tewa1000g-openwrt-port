# v0.4.7 弱电箱实插光纤 60 秒验收单（O1 → O2）

> 生成：2026-12-16 · 适用镜像：`v0.4.7-phase1.14-cb6`（已落盘 `/overlay`，软件冷启复测通过）
> 性质：**纯 RX 安全**验收。全程 `TX_Bias = 0.000 mA`，不解锁 TX、不碰 mtd0/mtd2、不切槽。
> 前置已证：书桌无光锁相 `PLL_LOCK(0xd128)=0x010b (bit8=1)`、`CAL_STATUS(0xd01e)=0x4800`；
> `gpon-fiber-logger.sh` 已打防打断补丁（`serdes_rx_45=1 && PLL_LOCK bit8=1` 时跳过旧重插）。

---

## 一、弱电箱现场（一趟，约 60 秒）

1. 只带**光猫 + 电源适配器 + 光纤跳线**，不带串口线、不做任何刷机。
2. 光纤 **PON 口**插牢（SC/APC 接头对准、卡扣到位），接上电源。
3. 上电后静置 **60–90 秒**，期间只看前面板 LED（不用电脑）：

| LED | 无光 / O1 预期 | 命中 O2 预期 |
| :--- | :--- | :--- |
| `tewa:red:los` | **亮**（无光） | **灭**（收到下行光） |
| `tewa:green:pon` | 灭或有光后**闪烁**（O1） | **常亮**（`LOF=0`，O2-Standby） |

4. 可选实时观察：手机连 Wi-Fi `OpenWrt-TEWA1000G`，浏览器/SSH 到 `192.168.1.1` 跑
   `gpon-watch -w`（现场不方便就跳过，证据已自动落盘，回书桌读即可）。
5. 拔电源、拔光纤，**带回书桌**。全程未执行任何写寄存器/发光命令。

> 注意：若下行光点亮但 `LOF=1` 持续 30 s，logger 会自动切 `serdes_rx_45=1` 一次再采；
> v0.4.7 已锁相，正常应直接跳过该分支并记 `=== AUTO-SWITCH SKIPPED serdes_rx_45=1 PLL_LOCK bit8=1 ===`。

---

## 二、回书桌：一条命令拉回日志

连 Wi-Fi `OpenWrt-TEWA1000G` 后，在电脑执行（单条，纯读）：

```sh
scp root@192.168.1.1:/root/fiber_test.log ./fiber_test.log
```

`logger` 每 5 s 追加一行，含 `overall / TX_Bias / RX_Power / PLL_LOCK / CAL_STATUS / LOF / state` 及
`ploam_rx_raw` 原始下行帧。判读看现场那 60–90 s 时间窗内的采样行。

---

## 三、O1 → O2 判定硬标准（五项全满足才算通过）

| # | 判据 | 通过阈值 |
| :-- | :--- | :--- |
| 1 | `RX_Power` | **> -28 dBm**（实网典型 -18 ~ -26 dBm） |
| 2 | `LOF` | **1 → 0**（`RCVR_STATUS` 中 LOF 位清零） |
| 3 | `PLONUCNT / PLBCSTCNT` | **> 0**（PLOAM 定向/广播计数在增长） |
| 4 | `ploam_rx_raw` | **抓到真实下行帧**（非 `empty (fifo_count=0)`） |
| 5 | `TX_Bias` | **全程恒为 0.000 mA**（五重熔断 LOCKED，零发光） |

同时应见 `PLL_LOCK=0x010b (bit8=1)`、`CAL_STATUS=0x4800`、`overall : LOCKED`、状态进入 `O2-Standby`。

- **五项全绿** = O1→O2 物理层同步通过，可进入 O3→O5 衔接评估（见 `docs/GPON_O2_TO_O5_NEXT_STEPS.md`）。
- **任一不达标** = 如实记录缺项，不宣称 O2；重点回看 `TX_Bias`（若非 0 立即断电停测）。

---

## 四、一键回滚（现场/书桌均可）

驱动回 v0.4.4（保留的备份，纯 UBIFS overlay 操作，不刷 mtd）：

```sh
cp /root/bcm6856_gpon_rx.ko.v044.bak /lib/modules/6.12.120/bcm6856_gpon_rx.ko && sync && reboot
```

如需连 logger 一起还原：

```sh
cp /root/gpon-fiber-logger.sh.v047.bak /usr/sbin/gpon-fiber-logger.sh && sync && /etc/init.d/gpon-fiber-logger restart
```

备份基线：驱动 `52872 B` / MD5 `a032f340ae3dd0cf0f653e0cbd042e7f`；logger 补丁版 `1950 B` / MD5 `cf52cd8d6c9a52adfc4527dd6493917d`。

---

## 五、授权边界（approvals_allowed）

本验收**仅授权**：弱电箱纯 RX 实插、Wi-Fi/SSH 只读拉日志、上述 overlay 备份回滚。
**未授权**：任何 TX 解锁发光、写 `dev=0x900` / TX 黑名单寄存器、mtd 刷写、CFE 切槽、Git 提交。
O3–O5 真正上网属后续阶段，须单独书面批准 + 光功率计/衰减器或迷你 OLT 验证 LBE 突发时序后再议。
