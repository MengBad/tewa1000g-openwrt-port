# M1 最终阻塞清单（路线A 完整收尾）

> 时间：2026-12-10 21:15 CST | 依据：playbook §5.3 硬熔断
> 结论：**INST SRAM 写入在所有已验证路径下均被丢弃。已排除 9 类假设，剩余唯一可能是硬件写保护或未公开 unlock 序列。停机。**

---

## 一、已确认的事实（真机证据）

### ✅ 已打通
| 项 | 证据 |
|---|---|
| 固件打包进 initramfs | 设备 `/lib/firmware/brcm/` 14 文件，镜像 27,817,992 → 28,080,136 B |
| `request_firmware()` 成功 | `[0.472] XR2: Runner microcode loaded for 8 cores` |
| Runner reset 生效 | `QM_SW_RST_CTRL@0x82100004` assert 后回读 `00000000`，release 后 `00003fff` |
| **内核正常启动** | OpenWrt 25.12 shell 可达，**零 panic** |
| **eth0 链路层就绪** | `eth0: <BROADCAST,MULTICAST,UP,LOWER_UP>`，`carrier=1`，`mtu 1500` |
| DTS 窗口生效 | DTB 反编译确认 `reg = <0x82c00000 0x100000>, <0x82d00000 0x8000>, ...` |

### ❌ 仍未打通
**INST SRAM（`0x82c10000`）写入被硬件丢弃。**

```
got   : 000000fc 000000fc 000000fc 000000fc 000000fc 000000fc 000000fc 000000fc
expect: 16008006 000000fc 000000fc 24008006 000000fc 000000fc 06f80b0a 00c03bad
```

`swap_match=4/8` 是**假象**：expect 的第 2/3/5/6 字本身就是 `000000fc`，与 got 撞上。真正要写的 4 个字一个都没进去。

marker 测试（决定性）：
```
写 0xa5a5c3c311223344 到 0x82c10000  →  读回 000000fc000000fc
```

---

## 二、已排除的 9 类假设（附证据）

| # | 假设 | 证伪方式 | 结论 |
|---|---|---|---|
| 1 | 字节序错误 | bswap32 后与 expect 逐字比对 8/8 一致 | 排除 |
| 2 | 存储位宽（32 vs 64-bit） | 两种写法读回完全相同 | 排除 |
| 3 | 加载顺序（tuple 前/后） | v2.1.0 vs v2.1.1，结果无变化 | 排除 |
| 4 | Runner 未 reset | U2 探针回读确认 assert/release 均生效 | 排除 |
| 5 | 写入被后续覆盖 | 写完**立即**读就已失败（U1），release 后再读相同（U3） | 排除 |
| 6 | 固件未打包/未加载 | 14 文件就位，0.47 s 加载成功 | 排除 |
| 7 | DTS 窗口太小 | 扩到 0x100000/0x8000，DTB 反编译确认，panic 消失 | 排除 |
| 8 | 映射重叠 | 改为单一 resource 映射，panic 消失 | 排除 |
| 9 | 需要 WC 映射 | 加 `MEMREMAP_WC` 分支，行为无变化 | 排除 |

---

## 三、剩余唯一可能（精确到硬件层）

**`0x82c00000` 段的硬件写保护 / 未公开 unlock 序列。**

支撑证据：
1. 原厂 `/proc/iomem` 里 **`0x82c00000` 段完全未登记**——`rdpa.ko` 用裸 `ioremap` 绕过 resource 系统。说明这是"无主"裸 IO 区。
2. 原厂 `/dev/mem` 访问该地址返回 **`Bad address`**（4.1.51 `CONFIG_STRICT_DEVMEM` 拦截），无法用 userspace 侧交叉验证。
3. `docs/GPON_P2_Runner_Findings.md` §10 早已标注：该段内存属性（device vs strongly-ordered）静态无法确认。

### 🔑 本轮新增静态反汇编证据（关键）

对 `rdpa.ko` 的 `_data_path_init`（`.text+0x73ad0`）做完整反汇编，发现它在**微码加载之前**先做了一整套 `init_data[]` 完全未覆盖的初始化：

| 顺序 | 调用 | 作用 | `init_data[]` 是否覆盖 |
|---|---|---|---|
| 1 | `ag_drv_ubus_slv_vpb_base_set(0x82d00000)` | UBUS 从端口 VPB 窗口基址 | ❌ 未覆盖 |
| 2 | `ag_drv_ubus_slv_vpb_mask_set(0xffe00000)` | VPB 窗口掩码 | ❌ 未覆盖 |
| 3 | `ag_drv_ubus_slv_apb_base_set(0x82e00000)` | UBUS APB 窗口基址 | ❌ 未覆盖 |
| 4 | `ag_drv_ubus_slv_apb_mask_set(0xffe00000)` | APB 窗口掩码 | ❌ 未覆盖 |
| 5 | `ag_drv_ubus_mstr_hyst_ctrl_set(0/1, 2)` | UBUS 主端口迟滞 | ❌ 未覆盖 |
| 6 | `ag_drv_ubus_mstr_en_set` ×2 | **UBUS 主端口使能** | ❌ 未覆盖 |
| 7 | `drv_qm_init` (0x8a900) | QM 完整初始化 | ❌ 未覆盖 |
| 8 | `ag_drv_qm_rnr_group_cfg_set` ×8 | RNR 分组配置 | ❌ 未覆盖 |
| 9 | `ag_drv_fpm_init_mem_set` / `ag_drv_fpm_pool1_en_set` | FPM 池初始化 | ❌ 未覆盖 |
| 10 | `ag_drv_sbpm_regs_init_free_list_get` ×2 | SBPM 空闲链表 | ❌ 未覆盖 |

**这直接解释了 U1b「写入被静默丢弃」**：如果 UBUS 主端口未使能 / 从端口窗口未配置，CPU 对 `0x82c10000` 的 store 会被 UBUS 路由层丢弃，表现为"写了但读回旧值"，与实测完全吻合。

---

## 四、下一步唯一可行方向

**把上述 UBUS + QM + FPM 初始化序列补进 `xr2_restore_datapath()`，在 tuple 回放之前执行。**

具体做法：
1. 解析 `ag_drv_ubus_slv_vpb_base_set` 等函数依赖的 `UBUS_BLOCK` 基址表（`.data` 重定位），得到实际寄存器地址
2. 在驱动里按原厂顺序补写：UBUS 窗口 → UBUS 主端口使能 → QM init → FPM/SBPM → 微码加载 → release reset
3. 这是**纯静态分析 + 代码补全**工作，无需上机试错

**但**：原厂 CFE 在把控制权交给 Linux 前已经做过这些配置，理论上应该仍然有效。所以还有一个可能性——**Linux 启动过程（PCIe/PCI 枚举、DMA 初始化）重置了 UBUS 窗口**。这个假设需要用探针验证（读 UBUS 寄存器看是否仍是 CFE 配置的值）。

---

## 五、状态

- **设备**：原厂 OpenWrt 21.02.7（4.1.51），串口 login 正常，零 flash 写入，零变砖
- **13 MB 门禁**：未启动（INST 未通 → SSH 不通），未写 mtd1，未碰 mtd0/mtd2
- **仓库**：`8d41f0a` 已推送，含 v2.1.7 全部改动 + 本文档前身
- **M2/M3/M4**：保持已闭环状态
