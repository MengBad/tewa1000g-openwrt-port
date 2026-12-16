# TEWA-1000G 主线 OpenWrt 25.12（Linux 6.12.120）硬件支持矩阵与开源边界

> 整理：2026-12-16 · 纯离线只读快照 · 证据口径：`0004-arm64-dts-bcmbca-add-tewa-1000g.patch` + `docs/` 实测记录
> 状态标记：**[验]** 有实机/日志铁证 · **[就绪]** 已进 DTS/镜像或 RAM 验证、未持久化 · **[规划]** 未实现 · **[边界]** 开源侧受限
> 本文件不替代任何实机验收；版本与口径冲突处如实标注，不把推断写成结论。

## 一、硬件支持矩阵总表

| 项 | 规格 | 状态 | 证据 / 备注 |
|---|---|---|---|
| CPU | BCM6856，双核 ARM Cortex-A53 aarch64 @1.5GHz（RDP 1.4GHz） | [验] | `硬件档案.md`/`CFE完整信息档案.md`；DTS `brcm,bcm6856` + spin-table @0xfff8（无 PSCI/ATF） |
| RAM | 512MB DDR3，933MHz，16-bit（CFE MEMC part_size 4096Mbit） | [验] | CFE meminfo 0x0–0x1fffffff；DTS `memory@0` 0x20000000 |
| NAND | 256MiB SLC（Micron MT29F2G08，id 0x2cda，128KB 擦除块，BCH-8） | [验] | 5 个 fixed-partition，见 §二；nvram/saf/data 只读 |
| 以太网 eth0 | XRDP p0 / UNIMAC，MTU 1500（MAX_FRAME 1522），PHYAD1 ↔ p0 | [就绪] | 镜像代号 cb7；R15#3：13107200 B `scp -O` 端到端 6.554 MB/s（非纯链路吞吐）、RX/TX error=0、drops 不增长、`free_bn 2032→2032` 无净 BN 泄漏。当前为**百兆**链路（`STAT1000=0000`，对端未通告 1000BASE-T），千兆硬门禁未过 |
| 多铜口 | PHYAD 3/4 待逐口插线扩展 | [规划] | PHYAD3/4 BMSR 有值但未 link up；PHYAD2 读全零，判为无效端口；未臆造 p1..p3 映射 |
| Wi-Fi 2.4G | BCM43217，`14e4:a8db`，PCIe（pcie1），开源 `b43` | [就绪] | DTS `pcie1` status=okay；`14e4:a8db` 与 `硬件档案.md` 一致 |
| Wi-Fi 5G | `14e4:4360`（任务标 BCM4352 rev3；早期 `硬件档案.md` 记 BCM4360），PCIe（pcie0） | [边界] | **上游 Linux 6.12 无可用开源 AC PHY 驱动**：`b43` 仅覆盖 b/g 卡，`brcmfmac` 无该卡可用 AC firmware；项目坚持纯开源，**不引入闭源 `wl.ko`**，故 5G 暂不可用 |
| USB | EHCI×2 + OHCI×2 + xHCI×1（共 5 控制器节点）+ brcm USB PHY | [验] | Milestone 1C；PMB 先给四区上电再 probe，实机 `COM3` 已核验 `usb1..usb5` 5 条总线全部枚举（含 USB 3.0 SuperSpeed） |
| LED | 10 颗前面板 GPIO LED，全 GPIO_ACTIVE_LOW | [就绪] | power/los/pon/internet/voip/usb/lan1-4；O1→O2 现场以 `los` 灭 / `pon` 常亮判光同步 |
| 按键 | Reset，GPIO82（bank2 bit18）→ KEY_RESTART → procd failsafe | [就绪] | `gpio-keys-polled`，poll=60ms；OpenWrt 层已清理 `gpio_button_hotplug` 与重复 `gpio-keys-polled` 冲突，仅保留一处 |
| I2C / DDM | i2c@ff802100（brcm,brcmper-i2c，100kHz），SFF-8472 光模块 EEPROM/DDM | [就绪] | Milestone 2A；gpon-watch 只读 Temp/Vcc/TX_Bias/TX_Power/RX_Power |
| GPON 光口 | RX-only 驱动 v0.4.7-phase1.14-cb6 | [验/边界] | 书桌无光锁相 `PLL_LOCK(0xd128)=0x010b (bit8=1)`、`CAL_STATUS(0xd01e)=0x4800`；五重 TX 硬件熔断 LOCKED、`TX_Bias=0.000 mA`；O1→O2 实插验收单就绪。O2→O5 须单独授权 + 光功率计/OLT 时序验证，当前未放行 |
| Watchdog / Thermal | wdt0 syscon@ff800480（现仅 syscon-reboot）；Thermal 无 DTS 节点 | [规划] | 软件 reboot 已用；真正 watchdog 驱动与 thermal 归入 P2 |

> 版本口径：`v3.0.0-cb7` 已合入 `mainline_6.12_patches/0006-bcm6856-xrdp-eth-coldboot-v108.patch`（commit `a254516`），5GHz 卡 `14e4:4360` 实机 `bcma0` 读出 `chip id 0x4352 rev 0x03`。

## 二、双槽安全策略与回滚指引

主线镜像 5 分区（`/proc/mtd` 偏移顺序），双槽 = `mtd1` / `mtd2`：

| mtd | label | 偏移 / 大小 | 策略 |
|---|---|---|---|
| mtd0 | nvram | 0x00000000 / 1MB | **禁触**：工厂 MAC + WLAN 校准 |
| mtd1 | rootfs_update | 0x00100000 / 61MB | **唯一可写槽**，OpenWrt 落盘（`ubi.mtd=rootfs_update`），刷写/UBI 更新只在此 |
| mtd2 | rootfs | 0x03e00000 / 61MB | **禁触**：原厂系统保留槽 |
| mtd3 | saf | 0x07b00000 / 128MB | **禁触**：UBI 容器 |
| mtd4 | data | 0x0fb00000 / 4MB | **禁触**：配置 jffs2 |

- 当前从 `Boot image=0`（mtd1）启动；刷机/切槽前必读 `/proc/mtd` 与 cmdline 复核分区和 Boot image。
- **一键退回原厂**：CFE 交互（`ty`）执行 `c` 改 `Boot image` 为 1 → 从 mtd2 原厂系统启动；全程不擦不写任何 mtd。
- **GPON 驱动软件回滚**（纯 UBIFS overlay，不刷 mtd）：`cp /root/bcm6856_gpon_rx.ko.v044.bak /lib/modules/6.12.120/bcm6856_gpon_rx.ko && sync && reboot`；logger 用 `/root/gpon-fiber-logger.sh.v047.bak` 还原。备份基线：驱动 52872 B / MD5 `a032f340ae3dd0cf0f653e0cbd042e7f`。

## 三、下一步路线图（单变量、判据前置、可回滚）

1. **cb7 / mtd1 冷启验收**：沿用 R15 口径补千兆——换已知可达千兆的网线，核对双方 1000BASE-T 广告/协商，carrier 稳定后跑 ping/SSH/13MB 门禁（SHA256 一致、`rx_bad_phys=0`、0 Oops）。当前百兆 SCP 已过，千兆未过。
2. **弱电箱 60 秒 O1→O2 实插**：只带光猫 + 电源 + 跳线，看 `los` 灭 / `pon` 常亮；回书桌 `scp root@192.168.1.1:/root/fiber_test.log`，五项全绿（`RX_Power > -28dBm`、`LOF 1→0`、PLOAM 计数 >0、抓到真实下行帧、`TX_Bias` 恒 0）。
3. **多 LAN 口 p1..p3 + Watchdog（cb8）**：逐口插线对照 PHYAD ↔ MAC/BBH ↔ 源端口映射，清掉暖态 Dispatcher 遗留后扩展；补真正 watchdog 驱动。
4. **O2→O5 评估**：须单独书面授权 + 光功率计/衰减器或迷你 OLT；逐锁释放 TX 三锁、`dev=0x900` 页、LBE ns 级突发、真实 SN/LOID、GEM 数据面，全程 fail-safe。

approvals_allowed：本文件为纯离线只读整理，唯一写入为本文档；未触 COM3/串口/光猫，未连 PVE/CT210，未改 `openwrt_packages/`、`mainline_6.12_patches/`、`poc/`，未生成临时产物，未 git commit/push。
