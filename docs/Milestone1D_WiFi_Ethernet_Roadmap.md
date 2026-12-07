# Milestone 1D — WiFi / 以太网源码实证路线图

- 内核：主线 **Linux 6.12.120**（`/root/work/linux-6.12`）
- 硬件：Tianyi TEWA-1000G（Broadcom BCM6856 / TY968560D9CT）
- 实证来源：内核源码、`D:\UserData\666\mainline_6.12\boot11.log` / `boot13.log`、厂商源码 `hardware\bcm6856_src\`
- 结论级别：本文每条判断均给出源码位置或日志行，未验证项单列于文末。

---

## 1. 5GHz Wi-Fi：`0000:01:00.0`（PCI ID `14e4:4360`，bcma `0x4352` rev3）

### 1.1 设备实际枚举（`boot11.log` 754–767 / `boot13.log` 754–767）

```
bcma-pci-bridge 0000:01:00.0: bus0: Found chip with id 0x4352, rev 0x03 and package 0x01
bcma-pci-bridge 0000:01:00.0: bus0: Core 1 found: IEEE 802.11 (manuf 0x4BF, id 0x812, rev 0x2A, class 0x0)
bcma-pci-bridge 0000:01:00.0: bus0: Core 2 found: ARM CR4 (manuf 0x4BF, id 0x83E, rev 0x02, class 0x0)
b43-phy0: Broadcom 4352 WLAN found (core revision 42)
b43-phy0 ERROR: FOUND UNSUPPORTED PHY (Analog 12, Type 11 (AC), Revision 1)
b43 bcma0:1: probe with driver b43 failed with error -95
```

- PCI 侧 `14e4:4360` 由 **`bcma` PCI bridge** 绑定：`drivers/bcma/host_pci.c:292` `{ PCI_DEVICE(PCI_VENDOR_ID_BROADCOM, 0x4360) }` 在 `bcma_pci_bridge_tbl` 中。
- bcma 枚举出 802.11 core `0x812` rev `0x2A`(=42)，由 **`b43`（SoftMAC）** 接管，而不是 `brcmfmac`。这就是“SoftMAC 设备”的判定依据：`b43-phy0` 出现在日志里、`CONFIG_B43_BCMA=y` 生效。

### 1.2 `brcmfmac` 是否支持：完全不支持

- `brcmfmac` 是 **FullMAC** 驱动（`drivers/net/wireless/broadcom/brcm80211/brcmfmac/Kconfig:2`：`tristate "Broadcom FullMAC WLAN driver"`）。
- 其 PCIe ID 表 `brcmfmac/pcie.c:2683–2719` _full list_ 中**没有 0x4360，也没有 0x4352**；只有 `4350/4354/4355/4356/43567/43570/4358/4359/43602/4364/4365/4366/4371/43596/4377/4378/4387`。`brcmfmac/pcie.c:2414–2419` 在未匹配 ID 时直接 `return -ENODEV`。
- 全树搜索 `0x4352` / `BRCM_CC_4352` 在 `brcmfmac/` 内零命中（唯一相近项是 `BRCM_CC_43525_CHIP_ID`，`pcie.c:88` / `chip.c:729`，属 4365C 系列，不是 4352）。
- `0x4360` 在 `brcm_hw_ids.h` 中也没有 `BRCM_PCIE_4360_DEVICE_ID`；`0x43ba/0x43bb/0x43bc` 是 43602（`brcm_hw_ids.h:84–86`），与板上的 `0x4360` 不是同一设备。

**结论：`0x4352`/`0x4360` 是 SoftMAC 设备，由 `bcma` + `b43` 处理；`brcmfmac` 从 PCI ID 表到驱动模型均不支持它。**

### 1.3 `b43` 为什么失败：PHY 开关未编入内核

- 失败点：`drivers/net/wireless/broadcom/b43/main.c:4538`：
  ```c
  b43err(dev->wl, "FOUND UNSUPPORTED PHY (Analog %u, Type %d (%s), Revision %u)\n", ...);
  return -EOPNOTSUPP;
  ```
  对应分支在 `main.c:4529–4536`：
  ```c
  #ifdef CONFIG_B43_PHY_AC
      case B43_PHYTYPE_AC:
          if (phy_rev > 1) unsupported = 1;
          break;
  #endif
  default: unsupported = 1;
  ```
  当前 `.config` 中 **没有 `CONFIG_B43_PHY_AC`**，所以 `B43_PHYTYPE_AC` 落入 `default` → `unsupported = 1`，直接返回 `-EOPNOTSUPP`（即日志里的 `-95`）。
- **关键阻碍：`CONFIG_B43_PHY_AC` 在主线 6.12 实际不可启用。** `b43/Kconfig:151–157`：
  ```kconfig
  config B43_PHY_AC
      bool "Support for AC-PHY (802.11ac) devices (BROKEN)"
      depends on B43 && B43_BCMA && BROKEN
      help: Say N, this is BROKEN and crashes driver.
  ```
  而 `init/Kconfig:176–177` 的 `config BROKEN` 是无提示、无 default 的 `bool`，主线从未置 y（`.config` 中 `CONFIG_BROKEN` 不存在）。因此即使写 `CONFIG_B43_PHY_AC=y`，`olddefconfig` 也会清除它。板上 PHY 是 **Rev 1**，虽在 `if (phy_rev > 1)` 临界值以内，但标准配置路径无法到达该分支。

### 1.4 5GHz 后续可行方案（按务实度排序）

1. **方案 A：本地打 Kconfig 补丁强开 `CONFIG_B43_PHY_AC=y`。**
   去掉 `b43/Kconfig:152` 的 `&& BROKEN` 依赖后重编译，才会编入 `b43/phy_common.c:63` 的 `b43_phyops_ac`（实现在 `b43/phy_ac.c:79`）。所需固件已随 Milestone 1D 放进 initramfs：`b43/ucode42.fw`、`b43/ac1initvals42.fw`、`b43/ac1bsinitvals42.fw`（`main.c:2318–2320/2440/2498` 的请求名）。
   风险：内核明确标注 "BROKEN and crashes driver"，AC PHY 支持不完整；SPROM 缺失导致校准数据全零，即使越过 `main.c:4538` 也需实机验证能否关联/吞吐，存在崩溃风险。
2. **方案 B：换用 brcmfmac 需换硬件/换 PCI ID**（例如 43602 `0x43ba`），不适用于本板载 BCM4352；返回 `-ENODEV` 是 ID 表缺失所致（`pcie.c:2414–2419`）。
3. **不推荐：给 brcmfmac 硬加 0x4360 ID**——FullMAC 需要芯片内置固件与 NVRAM，4352 是 SoftMAC，协议不匹配。

### 1.5 顺带：2.4GHz `b43-phy1` 的 `No SPROM` 不是阻断项

- `drivers/bcma/main.c:424–428`：`bcma_sprom_get()` 返回 `-ENOENT` 时仅 `bcma_err(bus, "No SPROM available")`，**不 return、不 abort**，随后继续初始化 CC/PCIe core 并注册所有 core。
- `b43/main.c:5563–5603`：`b43_wireless_init()` 用 `sprom->et1mac`/`il0mac` 设置 MAC（全零时是无效地址，但不会拒绝注册）。
- `b43/main.c:5630–5646`：`b43_bcma_probe()` 完成 `b43_one_core_attach()` 并 `schedule_work(&wl->firmware_load)`；`ieee80211_register_hw()` 在 `b43/main.c:2594`，仅在固件加载成功后调用。
- 实测 `boot11.log:807–823` / `boot13.log:807–828`：`No SPROM available` 之后依然出现 `b43-phy1: Broadcom 43217 WLAN found (core revision 30)` 与 `Found PHY ... N ... Rev 17`，失败原因明确是缺 `b43/ucode30_mimo.fw`，**不是 SPROM**。
- Milestone 1D 已把 `ucode30_mimo.fw`、`n16initvals30.fw`、`n16bsinitvals30.fw`、`pcm5.fw` 装入 initramfs（`main.c:2395–2404/2402` 对 core rev30 实际请求的是 `n16initvals30`，不是 `n0initvals30`）。

---

## 2. 有线网口 / 交换机 / XRDP 路径

### 2.1 BCM6856 数据面走 XRDP Runner，不是 BCM4908 unimac/sf2 直连

厂商源码 `hardware\bcm6856_src\` 给出的硬件事实：

- `逆向完整成果.md:79–86` / `硬件地址汇总.md:12–16`：
  ```
  XRDP_PHYS_BASE              0x82000000     ← Runner 数据面核心
  UNIMAC_BASE                 0x82DA0000     ← XRDP + 0xDA0000
  MST_PORT_NODE_B53           0x83020000     ← CPU 端口（B53 交换机）
  ```
- `逆向完整成果.md:61–71`：地址分布 `0x41C00000` 570 项（Runner 数据面核心）、`0x40D00000` 536 项（XRDP 配置）。
- `enet_impl7/port_types.h:39–58`：端口类型首列是 `PORT_TYPE_RUNNER_SW / RUNNER_PORT / RUNNER_GPON / RUNNER_MAC / RUNNER_WIFI`，`SF2`/`SYSP` 类型排在后面——说明 6856 的主数据面是 Runner。
- `uboot_net/Kconfig` 明确：
  ```kconfig
  config BCMBCA_XRDP_ETH
      default y if BCM6856
  config BCMBCA_XRDP
      default y if BCM6856
  config BCMBCA_XRDP_PON
      default y if BCM6856
  ```
  即 U-Boot 主线树对 BCM6856 默认启用的是 **XRDP 驱动**，而非 RDP（后者仅 63138/63148）。
- `xrdp/data_path_6856.c`（32 KB）是 BCM6856 专用数据通路；`bcmbca_xrdp_api.c`、`rdp_drv_sbpm.c`（缓冲池）配套。
- `逆向完整成果.md:163–177` 的初始化序列 `bcm_enet_init_post()` → `crossbar_finalize()` → `mac_drivers_init()` → `sw_init(root_sw)` → `enetxapi_queues_init()`，是典型的 XRDP Runner 模型：MAC/交换/DMA 由 Runner 固件统一调度。

### 2.2 主线驱动为什么都不覆盖 BCM6856

| 主线驱动 | 匹配 / 实现 | 与 BCM6856 的关系 |
|---|---|---|
| `drivers/net/ethernet/broadcom/bcm4908_enet.c` | `of_match` 仅 `{ .compatible = "brcm,bcm4908-enet" }`（:782）；`#include "unimac.h"`（:18）；自有 ENET_DMA_* 描述符环 | BCM4908 的 **UNIMAC + 直连 DMA** 模型，无 XRDP Runner，不匹配 |
| `drivers/net/ethernet/broadcom/bcmsysport.c` | compatible `brcm,systemport*` / `brcm,systemportlite*`（:2467–2471） | BCM63158/63178 系列 SystemPort，非 6856 |
| `drivers/net/ethernet/broadcom/bgmac-platform.c` | compatible `brcm,amac` / `brcm,nsp-amac` / `brcm,ns2-amac`（:286–288） | BCMA/NSP 的 AMAC，非 6856 XRDP |
| `drivers/net/dsa/b53/b53_srab.c`、`b53_mmap.c` | `brcm,bcm53xx-srab`、`brcm,bcm63xx-switch` 等 | 独立交换芯片的 MDIO/MMAP 访问；6856 的 B53 是 XRDP 内部 CPU 端口，路径完全不同 |
| `drivers/net/` 全树搜 `xrdp`/`runner` | 零命中（只有 microchip/3com/hippi 等同名字符串） | **主线 Linux 6.12 没有任何 XRDP 数据面驱动** |

**结论：BCM6856 的有线数据面在主线内核中完全无驱动；不能靠改 DTS compatible 复用 `bcm4908_enet`。**

### 2.3 Milestone 2 最务实有线方案

**路线 A（推荐）：基于厂商实测经验编写极简开源 XRDP Linux 驱动。**
- 复用资产：`hardware\bcm6856_src\xrdp\data_path_6856.c`、`bcmbca_xrdp_api.c`、`rdp_drv_sbpm.c`、`access_macros.h`、`rdd_data_structures.h`；`enet_impl7\enet_ring.c` 与 `enet_shared\bcmenet_dma_inline.h` 的 DMA 描述符定义；`uboot_net\` 的实测初始化顺序。
- 落地形态：一个 `platform_driver`（DT compatible `brcm,bcm6856-xrdp`），`devm_ioremap` XRDP 0x82000000 / UNIMAC 0x82DA0000 / B53 CPU 端口 0x83020000，沿用 U-Boot 已验证的 Runner 描述符初始化；先做单口、轮询或单一 IRQ，再逐步接 NAPI。
- 优势：描述符/寄存器地址已被 U-Boot 与 CFE 实测验证（`逆向完整成果.md` 1132 条寄存器表），风险集中在 Linux 侧内存模型/缓存一致性，而非硬件未知。
- 前置：需把 U-Boot 的 `dm_eth` 设备模型适配到 Linux `net_device`，并解决 Runner 固件加载（可能需从 CFE 固件区提取，只读不写 Flash）。

**路线 B（过渡，立即可用）：USB 网卡。**
- 现有 `.config` 已内置 `CONFIG_USB_NET_RNDIS_HOST=y`、`CONFIG_USB_NET_CDCETHER=y`、`CONFIG_USB_NET_CDC_NCM=y`，`CONFIG_USB_XHCI_PLATFORM=y`；5 个 HCD 在 1C 已全部 probe。
- 插一个 USB3 千兆网卡即可获得有线网络，用于 TFTP/SSH 调试，不触碰 Flash。适合作为路线 A 开发期间的调试通道。

**建议节奏**：Milestone 2 先插 USB 网卡打通网络调试 → 并行移植 XRDP 驱动 → XRDP 可用后撤掉 USB 网卡。

---

## 3. 需实机确认的风险点

1. 方案 A（去掉 `b43/Kconfig:152` 的 `&& BROKEN` 后强开 `CONFIG_B43_PHY_AC=y`）能否让 5GHz `b43-phy0` 越过 `main.c:4538` 的 `FOUND UNSUPPORTED PHY`——内核标为 BROKEN（"crashes driver"），需实机编译+启动验证是否崩溃，以及 AC PHY 在校准数据全零（No SPROM）下能否正常关联。
2. 2.4GHz 固件已就位，但发射功率/信道校准依赖 SPROM；无 SPROM 时可能功率异常，需实机 `iw` 观察并谨慎发射。
3. `iw` 为 OpenWrt 24.10 aarch64_generic 预编译包（`iw_6.9-r1`），依赖 `libnl-tiny.so.1`/`libgcc_s.so.1`/`libc.so`，已从 r2305 配齐并用 `aarch64-linux-gnu-readelf -d` 验证全部可解析；因本机是 amd64，无法本地执行验证，需 ARM64 实机确认可运行。
4. XRDP 驱动所需 Runner 固件的来源/加载方式未验证；`0x41C00000` 数据面寄存器表虽有 1132 条实测记录，但 Linux 侧访问时序需实机校验。
5. PCIe `pciec2` 仍 disabled；两路已启用的 PCIe 链路稳定性在长时间负载下未测。
