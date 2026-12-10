# M1 v2.2.3 结果：DQM 路由写入导致全局失效

**日期**：2026-12-11
**轮次**：用户授权 A 方案，仅 1 轮，已用尽。
**13 MB 门禁**：未通过（前置条件不满足，未进入 `scp`）。
**设备状态**：已恢复原厂 OpenWrt 21.02.7（Linux `4.1.51`）。**零 flash 写入，零 mtd0/mtd1/mtd2 触碰，零槽位切换。**

---

## 一、本轮唯一改动

在现有 UBUS bring-up 的 `+0x04..+0x10`（VPB/APB）之后追加两行，`VPB/APB` 现值完全不动：

```c
writel(0x82180000UL, priv->ubus_slv + 0x14);   /* DQM base */
writel(0x0c000000UL, priv->ubus_slv + 0x18);   /* DQM mask */
```

依据：`rdpa.ko .rodata 0x10a68` 第三对；`ag_drv_qm_ubus_slave_set @0xe2ef8` 的 `str w4,[x2,#20]` / `str w3,[x1,#24]`。
动机：v2.2.2 实测 `DQM=00000000/ffffffff`（窗口禁用），推断这是 `BN_ALLOC_RPLY` 恒 0 的机制。

构建产物核对：`DRV_VERSION "v2.2.3"`，两行写入均在 `build_dir` 实际编译的 `.c` 中（第 4843/4844 行）。

---

## 二、实测结果：比 v2.2.2 更严重

```
XR2: UBUS slave windows set (VPB=deadbeaf/deadbeaf APB=deadbeaf/deadbeaf DQM=deadbeaf/deadbeaf)
XR2: UBUS master enabled (mstr0 en=deadbeaf)
XR2: UBUS slv @82d98000 (read-only) VPB=deadbeaf/deadbeaf APB=deadbeaf/deadbeaf DQM=deadbeaf/deadbeaf
XR2: SBPM free list @82d99000 deadbeaf -> deadbeaf get=deadbeaf (2047 bufs)
XR2: SBPM alloc=deadbeaf rply=deadbeaf gnrply=deadbeaf cnrply=deadbeaf
```

```
XRDP v1.0.16 PDFIFO done: slots_with_data=64/64
XRDP v1.0.18 INST@82c10000 got   : afbeadde afbeadde afbeadde afbeadde afbeadde afbeadde afbeadde afbeadde
XRDP v1.0.18 INST verdict: swap_match=0/8 raw_match=0/8
```

### 2.1 判据解读

- 写入 DQM 后，**连 VPB/APB 的读回都变成 `deadbeaf`**，说明整个 `0x82d98000` 窗口失联
- `UBUS_MSTR` 同样失联（`mstr0 en=deadbeaf`）
- `SBPM`（`0x82d99000`）也失联
- `INST@82c10000` 读回 `afbeadde`，`swap_match` 0/8

**结论：`+0x14/+0x18` 不是 DQM base/mask 的可写位置。** 写入它会让 UBUS 从站整体失去译码能力，波及 VPB/APB/MSTR/SBPM 全部依赖该路由的窗口。

### 2.2 与 v2.2.2 的对照

| 版本 | 写入 | `0x82d98000` 读回 | `swap_match` |
|---|---|---|---|
| v2.2.2 | 仅 `+0x04..+0x10` | VPB/APB 正常，DQM=0/ffffffff | 8/8 |
| v2.2.3 | 追加 `+0x14/+0x18` | **全部 deadbeaf** | **0/8** |

即：`+0x14/+0x18` 这两个偏移在此芯片上**不可写**，或写入会触发路由重配置失败。

---

## 三、这条方向已证伪

v2.2.2 的推断（「DQM 未配置 → 补上即可」）**被实测推翻**。`DQM=00000000/ffffffff` 不是「忘记配置」，而是**该寄存器组在此配置下本就不应被写**——CFE 交接后它的值就是硬件的正常状态。

三条 UBUS 写入路径现已全部证伪：

| 地址 | 结论 | 证据 |
|---|---|---|
| `0x82d98004..+0x10` | 可写且必需（v2.1.8 起一直正确） | `swap_match` 8/8 |
| `0x82d98014/+0x18` | **不可写，写入即全盘失效** | v2.2.3 `swap_match` 0/8，全部 `deadbeaf` |
| `0x82140000`（QM 参数） | 不译码 | v2.2.0 六字 `deadbeaf` |

---

## 四、13 MB 门禁与红线

- `ping 192.168.1.2` → 100% 丢包
- `GTPKT` 冻结
- **未进入 `scp`，未执行 `ubiformat`，未切换 CFE 槽位**
- `0x82db0000..0x82dbffff` 全程硬熔断
- 未提交二进制；CT 210 `make -j4`；补丁纯 LF，hunk 自检通过

---

## 五、状态判定

**M1 数据面在 UBUS 路由层面已无可写入的候选。** 三条路径全部证伪，剩下的方向（DQM 数据面三寄存器、Linux 自持 ring）都依赖一条可用的 DQM 路由，而该路由当前无法从 Linux 侧建立。

按用户既定安排，此处应转选项 2（先验光口 `O1→O2`）。
