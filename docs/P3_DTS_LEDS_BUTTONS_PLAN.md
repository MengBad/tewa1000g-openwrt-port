# P3 板级 DTS 取证与补丁方案：LED / 物理按键 / USB

> 任务：TEWA-1000G（TY968560D9CT / BCM6856）板级引脚离线取证，准备可直接打入 OpenWrt 25.12（Linux 6.12.120）DTS 的补丁片段。
> 日期：2026-12-15 ｜ 性质：**纯离线只读取证 + 单文档产出**；未改 DTS、未编译、未 commit、未碰 COM3/光猫/CT210。
> 证据分级：原厂 `boardparms`（板级事实）> 实机串口日志（运行时事实）> patch 源码（工程现状）> 文档（线索）。

---

## 0. 结论前置

1. **本机确切板型是 `TY968560D9CT`**，原厂 `boardparms` 里有它的完整板级表（`g_ty968560_ctd9`，文件 579–651 行）。LED/按键/USB 的 GPIO 全部从这里提取，**这是本机最硬的板级证据**。
2. **LED 共 10 路可确认**（含 4 路 LAN PHY LED），全部 `active-low`；**按键只有 Reset 1 路**（GPIO 82，active-low，走外部中断 EXT_INTR_1），**没有 WPS/Wi-Fi 独立实体键**。
3. **USB 供电 GPIO 在本机 boardparms 里根本没有定义**（`TY968560D9CT` 表无 `bp_usUsbPwrOn0/1`、`bp_usUsbPwrFlt0/1`）——这是"xhci USB2 root hub has no ports"的一个直接线索；xHCI 控制器、PHY、EHCI/OHCI 在 DTS 里已完整声明，缺的是 **PHY 时钟属性**和 **VBUS 供电_gpio**。
4. **OpenWrt 25.12 目标 DTS 源文件 = `arch/arm64/boot/dts/broadcom/bcmbca/bcm6856-tewa-1000g.dts`**（由 `mainline_6.12_patches/0004-arm64-dts-bcmbca-add-tewa-1000g.patch` 新增）。当前该 DTS **完全没有 gpio controller 节点、没有 leds、没有 keys**——`bcm6856.dtsi` 上游也没有 GPIO 控制器（`bcm6856-uboot-v3.patch` 100 行原话确认）。要让 `gpio-leds`/`gpio-keys` 工作，**必须先补一个 `brcm,bcm6345-gpio` 控制器节点**。
5. **原厂 CFE 没有任何 GPIO 按键采样**（`CFE_Button_Web_Audit.md` 铁证），所以 Reset 键只能用于 **Linux 内核态 OpenWrt Failsafe**，不能用于 CFE 救砖。

---

## 1. 证据来源清单（原始文件路径）

| 证据 | 路径 | 说明 |
|---|---|---|
| 原厂板级配置 | `01_router-openwrt_光猫与路由器\backups_关键备份与镜像\rootfs_orig\etc\boardparms` | 742 行，`g_ty968560_ctd9` @579–651 为**本机板型** |
| 本机 DTS 补丁 | `tewa1000g-openwrt-port\mainline_6.12_patches\0004-arm64-dts-bcmbca-add-tewa-1000g.patch` | 新增 `bcm6856-tewa-1000g.dts`（455 行） |
| GPIO 控制器原型 | `tewa1000g-openwrt-port\uboot\net_port\bcm6856-uboot-v3.patch` @34–42 | `gpio0: gpio-controller@500`，`brcm,bcm6345-gpio` |
| Reset 键 U-Boot 处理 | 同上 @96–176 | 手工探测 pin，`0xff800528` data / `0xff800500` dir |
| 原厂 DTB（4.1.51） | `tewa1000g-openwrt-port\hardware\device_tree.txt` | 无 gpio 节点，LED 走 boardparms，不走 DT |
| USB 运行时日志 | `tewa1000g-openwrt-port\docs\logs\m1_v112_serial_full.md` @228–355 | PHY 时钟缺失 + xhci no ports |
| cb5 冷启外设状态 | `tewa1000g-openwrt-port\docs\M1_CB5_COLDBOOT_VERIFICATION.md` @21–22 | USB 驱动就绪；LED `/sys/class/leds` 空 |
| CFE 按键审计 | `tewa1000g-openwrt-port\docs\CFE_Button_Web_Audit.md` | CFE 零 GPIO 按键采样 |
| GPIO 地址映射 | `tewa1000g-openwrt-port\hardware\iomem.txt`、`docs\20261202_工作总结.md` @64 | `PMB_BASE=0xffb20100`；GPIO dir/data 寄存器基址 |

---

## 2. 引脚对照表（源自 `g_ty968560_ctd9`，boardparms 579–651 行）

### 2.1 板载 LED（全部 `BP_LED_USE_GPIO`，极性 `_AL` = active-low）

| 功能 | boardparms 字段 | GPIO | 极性 | boardparms 行号 | DTS label 建议 |
|---|---|---|---|---|---|
| Power（开机指示） | `bp_usGpioLedBlPowerOn` | 16 | active-low | 632 | `led-power` |
| LOS / 光链路失败 | `bp_usGpioLedOpticalLinkFail` | 13 | active-low | 633 | `led-los` |
| PON / Xpon | `bp_usGpioLedXpon` | 17 | active-low | 634 | `led-pon` |
| Internet / WAN 数据 | `bp_usGpioLedWanData` | 15 | active-low | 635 | `led-internet` |
| VoIP | `bp_usGpioVoip1Led` | 2 | active-low | 636 | `led-voip` |
| USB | `bp_usGpioLedUSB` | 14 | active-low | 637 | `led-usb` |
| LAN1（Phy1） | `bp_usPhy1Gpio` | 48 | active-low | 639 | `led-lan1` |
| LAN2（Phy2） | `bp_usPhy2Gpio` | 51 | active-low | 640 | `led-lan2` |
| LAN3（Phy3） | `bp_usPhy3Gpio` | 53 | active-low | 641 | `led-lan3` |
| LAN4（Phy4） | `bp_usPhy4Gpio` | 54 | active-low | 642 | `led-lan4` |

> 说明：`bp_usNetLed0/1`（604–625 行）给的是 48/51/53/54，与 `bp_usPhy*Gpio` 一致，交叉印证 LAN LED 引脚。Wi-Fi LED 在 boardparms 中**未定义**（Wi-Fi 是 PCIe 卡 BCM4360/BCM43217，无独立 GPIO LED 条目）。

### 2.2 物理按键

| 功能 | boardparms 字段 | GPIO | 极性/触发 | boardparms 行号 | 备注 |
|---|---|---|---|---|---|
| Reset（恢复默认） | `bp_usExtIntrResetToDefault` + `bp_usGpio_Intr` | 82 | active-low，低电平触发（EXT_INTR_1，IRQ_LOW_LEVEL / SENSE_LEVEL） | 595–596 | Linux `KEY_RESTART`；U-Boot 侧同脚手工探测 |

- **WPS / Wi-Fi 键：本机 `TY968560D9CT` 表未定义**（`bp_usExtIntrSesBtnWireless` 只出现在 `968560REF`/`968360BG` 等参考板，不在本机表）。
- CFE 阶段零按键采样（见 §0.5）；按键只在 Linux 内核态生效，用于 OpenWrt Failsafe。

### 2.3 USB（控制器已全，供电 GPIO 缺失）

| 控制器 | 基址 | GIC SPI | 状态（运行时日志） |
|---|---|---|---|
| EHCI0 | 0x8000c300 | 125 | OK，USB2 1.00 起来，hub 1-0 |
| OHCI0 | 0x8000c400 | 124 | OK，hub |
| EHCI1 | 0x8000c500 | 123 | OK，USB2 1.00 起来，hub 2-0 |
| OHCI1 | 0x8000c600 | 122 | OK，hub |
| xHCI | 0x8000d000 | 121 | `USB2 root hub has no ports`；支持 USB3.0 SuperSpeed |
| USB PHY | 0x8000c200 | — | `Clock not found in Device Tree` / `USB3.0 clock not found` / `Suspend Clock not found` / `Wake interrupt missing` |

- 供电相关：其他板型（`968560SV`/`REF`/`XSV21`）定义 `bp_usUsbPwrOn0=77` / `PwrFlt0=76` / `PwrOn1=79` / `PwrFlt1=78`（均 active-low），但**本机 `TY968560D9CT` 表没有这几项**——不能直接照搬，必须实测 U 口 VBUS 由谁控制（可能是常供电，无 GPIO 开关）。
- 参考：`bp_ulNumUsbPorts = 1`（645 行）——本机只有 1 个 USB 口。

---

## 3. 目标 DTS 文件与现状

- **路径**：`arch/arm64/boot/dts/broadcom/bcmbca/bcm6856-tewa-1000g.dts`（内核源码树；仓库内以 patch 形式存在于 `mainline_6.12_patches/0004-...patch`，`Makefile` 已加 `bcm6856-tewa-1000g.dtb`）。
- **当前内容**：SMP spin-table、UART0、512MB RAM、NAND 固定分区、syscon-reboot、PMB power-controller、I2C0、USB2/3 host（EHCI×2/OHCI×2/xHCI + `brcm,bcm4908-usb-phy`）、PCIe RC×3、XRDP ethernet。
- **缺失**：① gpio controller 节点；② `gpio-leds`；③ `gpio-keys`；④ USB PHY clock 属性；⑤ USB VBUS 供电（本机未知）。
- **controller phandle 结论**：Linux 侧尚无 GPIO 控制器。U-Boot 已验证 `brcm,bcm6345-gpio` 驱动 usable（v3 patch），寄存器 `dirout@0xff800500` / `dat@0xff800528`，各 0x28 字节（40 GPIO/寄存器，覆盖 GPIO0–39 与 40–79 两组 bank）。**注意**：Reset 键 GPIO 82 > 79，落在第三组，需要确认 `bcm6345-gpio` 的 bank 划分能否覆盖；见 §5 待确认。

---

## 4. 可直接应用的 DTS 片段（Linux 6.12）

> 以下片段**追加/合并**到 `bcm6856-tewa-1000g.dts`，均基于已确认的 `&pmb`/`&bus@80000000` 等现有节点。全部引脚来自 §2 boardparms 证据。应用前请按 §5 校验 GPIO bank 与 PHY clock 名称。

### 4.1 GPIO 控制器（前置依赖，必须最先加）

```dts
/* bcm6856.dtsi 无 GPIO 控制器；参照 U-Boot v3 patch @34-42 的 brcm,bcm6345-gpio */
&{ /bus@ff800000 } {
	gpio0: gpio-controller@500 {
		compatible = "brcm,bcm6345-gpio";
		reg-names = "dirout", "dat";
		reg = <0x500 0x28>, <0x528 0x28>;   /* dirout @0xff800500, dat @0xff800528 */
		#gpio-cells = <2>;
		gpio-controller;
		ngpios = <80>;                      /* 0x28 bytes x 8 bits x 2 regs = 80; GPIO82 见 §5 */
	};
};
```

> `<dt-bindings/gpio/gpio.h>` 需在文件头 include（用 `GPIO_ACTIVE_LOW`）。

### 4.2 gpio-leds（10 路，全部 active-low）

```dts
#include <dt-bindings/gpio/gpio.h>

/ {
	leds {
		compatible = "gpio-leds";

		led-power: led-power {
			label = "tewa:green:power";
			gpios = <&gpio0 16 GPIO_ACTIVE_LOW>;
			default-state = "on";
		};
		led-los: led-los {
			label = "tewa:red:los";
			gpios = <&gpio0 13 GPIO_ACTIVE_LOW>;
		};
		led-pon: led-pon {
			label = "tewa:green:pon";
			gpios = <&gpio0 17 GPIO_ACTIVE_LOW>;
		};
		led-internet: led-internet {
			label = "tewa:green:internet";
			gpios = <&gpio0 15 GPIO_ACTIVE_LOW>;
		};
		led-voip: led-voip {
			label = "tewa:green:voip";
			gpios = <&gpio0 2 GPIO_ACTIVE_LOW>;
		};
		led-usb: led-usb {
			label = "tewa:green:usb";
			gpios = <&gpio0 14 GPIO_ACTIVE_LOW>;
		};
		led-lan1: led-lan1 {
			label = "tewa:green:lan1";
			gpios = <&gpio0 48 GPIO_ACTIVE_LOW>;
		};
		led-lan2: led-lan2 {
			label = "tewa:green:lan2";
			gpios = <&gpio0 51 GPIO_ACTIVE_LOW>;
		};
		led-lan3: led-lan3 {
			label = "tewa:green:lan3";
			gpios = <&gpio0 53 GPIO_ACTIVE_LOW>;
		};
		led-lan4: led-lan4 {
			label = "tewa:green:lan4";
			gpios = <&gpio0 54 GPIO_ACTIVE_LOW>;
		};
	};
};
```

> 极性说明：10 路 LED 全部按 boardparms 的 `_AL`（active-low）用 `GPIO_ACTIVE_LOW`，片段可直接应用。应用者仍应逐路对照 §2.1 复核。`label` 里的颜色是推测（见 §5.6），只影响显示、不影响功能。

### 4.3 gpio-keys（Reset 键 → KEY_RESTART，用于 OpenWrt Failsafe）

```dts
#include <dt-bindings/input/input-event-codes.h>

/ {
	keys {
		compatible = "gpio-keys";

		reset {
			label = "Reset";
			linux,code = <KEY_RESTART>;
			gpios = <&gpio0 82 GPIO_ACTIVE_LOW>;  /* EXT_INTR_1, GP82_AL, 低电平有效 */
			debounce-interval = <60>;
		};
	};
};
```

- 依据：`boardparms` 595–596 行 `bp_usExtIntrResetToDefault` = EXT_INTR_1、`bp_usGpio_Intr = BP_GPIO_82_AL`（低电平 + 电平触发）。
- 用途：内核态 `gpio-keys` → `KEY_RESTART` → procd/openwrt failsafe（网页串口日志已见 `Press the [f] key ... for failsafe`，说明 failsafe 框架在跑，只是实体键未接）。

### 4.4 USB 补全（PHY clock + VBUS 占位）

```dts
&usb_phy {
	/* 消除 "Clock not found in Device Tree"：brcm,bcm4908-usb-phy 需要这些 clock phandle */
	clocks = <&usb30_clock>, <&usb30_clock>, <&usb30_clock>; /* TODO：见 §5，需确认实际 clock provider */
	clock-names = "usb", "usb3", "suspend";
	/* "Wake interrupt missing" 可忽略（系统不支持 wake） */
	status = "okay";
};

/* VBUS 供电：本机 boardparms 未定义，先不要照搬别板 GPIO77/79，实测后再加：
&xhci {
	...
	vbus-supply = <&reg_usb_vbus>;   // 或 gpio 控制，待定
};
*/
```

---

## 5. 缺信息 / 待确认清单（必须实测或补证，才能定稿合入）

1. **LED 极性复核**：§2.1 全部来自 `BP_LED_USE_GPIO` + `_AL`（active-low），这是原厂驱动语义，片段已按此写成全 `GPIO_ACTIVE_LOW`，可直接应用。合入前建议实机逐路验证点亮方向（原厂 AL 语义在 Linux `gpio-leds` 下应一致，但如有反接以实测为准）。
2. **GPIO bank / ngpios 覆盖**：Reset 键 GPIO 82 > 80。`brcm,bcm6345-gpio` 每个 reg 覆盖 40 位（0x28 字节），两个 reg 覆盖 0–79；**GPIO 82 需要第三个 bank 或不同控制器绑定**。U-Boot v3 patch 只读单一 `0xff800528`（40 位），对 pin>31 直接报错——说明 U-Boot 侧并未真正验证 82。需在 Linux 侧确认 BCM6856 的 GPIO 分组（可能 `0xff800500/528/550` 三组）后再定 controller reg 数量。这是**最关键缺口**。
3. **USB PHY clock provider 名称**：6.12 树里 `brcm,bcm4908-usb-phy` 的 clocks 绑定需要具体 provider；当前 DTS 没有可用 clock 节点。需查 `bcm6856.dtsi` 是否有 `usb30_clock`/`clocks` 节点，或从 vendor `bcm_usb.ko`/`mainline_6.12_patches/0003` 反推。日志已证 PHY clock 缺失但不阻断 EHCI/OHCI，属"能容忍但不完整"。
4. **USB VBUS GPIO**：本机 boardparms 未定义供电脚。U 口是否常供电需实测（插 U 盘看是否枚举）。若常供电，则无需 vbus-supply；若有 GPIO 开关，需串口读数定位。
5. **WPS/Wi-Fi 键**：本机确认无独立按键；若产品外壳有该键，可能是复用 GPIO 82 或走 PCIe Wi-Fi 卡，需拆机/原理图确认。**当前按"不存在"处理**。
6. **LED label 颜色/命名**：`tewa:green:xxx` 中的颜色是推测（boardparms 不含颜色），需看实机外壳或原厂 `led` 脚本确认；不影响 GPIO 功能，只影响 LuCI 显示。
7. **目标 DTS 是否已被 real 文件覆盖**：仓库内只有 patch，无落盘的 `.dts` 源文件；合入需在内核源码树应用 `0004` patch 后再打本方案片段。

---

## 6. 红线复核（本轮合规）

- 未碰 COM3 / 光猫 / 串口 / 电源；未走 TFTP；未改 CFE 字段。
- 未编译（CT210 未触碰）；未改任何 DTS 源文件；未 git commit/push。
- 未用 wincu；未改 Windows 网卡 IP；未 git gc。
- 仅新增本文本文件 `docs/P3_DTS_LEDS_BUTTONS_PLAN.md`。

---

## 7. 一句话交付

本机 LED（10 路，全 active-low，GPIO 2/13/14/15/16/17/48/51/53/54）+ Reset 键（GPIO 82，active-low，EXT_INTR_1）+ USB（控制器全、供电 GPIO 本机未定义）已从原厂 `boardparms g_ty968560_ctd9` 精确提取；DTS 片段已写好可直接应用；**唯一硬缺口是 GPIO82 的 bank 覆盖与 USB PHY clock provider 名称**，其余信息完整。
