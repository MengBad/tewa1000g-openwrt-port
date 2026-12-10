# M1 路线A（Runner 微码 request_firmware）实测结果 — 单轮任务收尾

> 时间：2026-12-10 18:45 CST | 授权：用户明确选路线 A，单轮精确任务
> 结论：**微码加载链路已打通，但 INST SRAM 写入未生效；13MB 门禁未通关。已停机，设备回原厂。**

---

## 一、已完成的实质进展（3 项真突破）

### 1. 固件打包链路打通（首次成功）
- 照 b43 固件模式建 OpenWrt package `bcm6856-runner-fw`（CT210 本地，`package/firmware/`），把 14 个微码装进 `/lib/firmware/brcm/`。
- 关键：只放 `build_dir/.../root-bcm4908/` 无效（initramfs 从 `root.orig-bcm4908` 打包）；必须走 package。
- 实测设备侧 `/lib/firmware/brcm/` 已存在 14 文件，镜像从 27,817,992 → 28,080,136 B（+262 KB）。

### 2. `request_firmware()` 在 builtin probe 阶段成功（首次）
```
[0.477033] bcm6856-xrdp-eth: XR2: Runner microcode loaded for 8 cores (firmware from /lib/firmware/brcm)
```
之前失败是 `-2`（rootfs 未挂）与 `-110`（user-helper 超时）；打包进 initramfs 后 0.47 s 即加载成功。

### 3. bswap 算法逐字验证正确
`fw_binary_0.bin` 前 32 B 做 `bswap32` 后：
```
16008006 000000fc 000000fc 24008006 000000fc 000000fc 06f80b0a 00c03bad
```
与驱动探针 `expect` **完全一致**（8/8 字）。说明写入格式、`rev32` 语义、core→slot 映射均正确。

---

## 二、仍然失败的确切点

```
INST@82c10000 got   : 81ffc000 000fc000 00000000 810fc000 00000000 00400000 00000000 00004000
INST@82c10000 expect: 16008006 000000fc 000000fc 24008006 000000fc 000000fc 06f80b0a 00c03bad
INST verdict: swap_match=0/8 raw_match=0/8 -> firmware NOT ours
```

**关键排除**：读回值既不是我们写的 `16008006...`，**也不是** tuple 回放里 `{0x82c10000, 0xfc000000}` 会写成的 `0xfc000000`。说明对 `0x82c10000` 这个 INST SRAM 窗口的写入**根本没有落到硬件**，不是"被覆盖"。

已做过的单变量调整（v2.1.0 → v2.1.1）：
- 把微码加载从"tuple 回放之前"移到"tuple 回放之后、release reset 之前"，对齐原厂 `_data_path_init` 顺序（mem_init → tuples → microcode → pred → wake）。
- 结果**完全不变**（swap_match 仍 0/8），因此顺序不是原因。

---

## 三、精确到寄存器/函数的未解点

| # | 疑点 | 精确位置 | 待验证 |
|---|---|---|---|
| U1 | INST SRAM 窗口写不进去 | `0x82c10000 + 0x20000*core`；函数 `xr2_write_one_core_ucode()` 的 `iowrite32(..., mmio + inst_off + i)` | `mmio` 是 `devm_ioremap(0x82000000, 0xe00000)` 的普通映射。`0x82c00000` 段可能是**只读/需特定 quirk 的 SRAM**（`docs/GPON_P2_Runner_Findings.md` §10 已标注"0x82c00000 段内存属性静态无法确认，需按平台 DT 决定 ioremap_wc 还是 ioremap"）。下一步应在写入后立即 `ioread32` 回读同一地址，确认是"写不进"还是"写进去又被复位清掉"。 |
| U2 | Runner 是否真的处于 reset | `QM_SW_RST_CTRL @ 0x82100004`（assert=0 / release=0xffffffff） | 该寄存器不在 `6856_map_part.h`，只在 U-Boot `microcode_loader.c` 与 `bcm6856_gpon_runner.c` 中出现。需回读该寄存器确认 assert 生效；若 Runner 未真正停住，写 INST 会被硬件忽略。 |
| U3 | `xr2_rebuild` 是否与 CFE 状态冲突 | probe 里 `xr2_restore_datapath()` 在 0.47 s 执行，而 `xrdp_dump_state()` 在 8.2 s 读 INST | 中间 8 秒窗口内，Linux 其他子系统（`bcm6856-gpon-rx` 在 14 s 加载）或 CFE 遗留线程可能重配 XRDP。需在 `xr2_restore_datapath()` 返回前**就地回读** INST 并打印，区分"当时就没写进"与"后来被改回"。 |

---

## 四、本轮做了什么（可回滚）

- 补丁 `0006-...patch` 升级到 v2.1.0/v2.1.1：新增 `xr2_write_one_core_ucode()` / `xr2_load_runner_ucode()`、`#include <linux/firmware.h>`、`DRV_VERSION` 不变（v2.1.0）、GPON `0x82db0000-0x82dbffff` 硬过滤保留。
- CT210：新建 `package/firmware/bcm6856-runner-fw`（14 个 .bin 在 `files/brcm/`，**不入 git**）、`.config` 加 `CONFIG_PACKAGE_bcm6856-runner-fw=y`。
- 编译：`make -j4 V=s` RC=0，产物 28,080,136 B @10:39:37，驱动 C 含 v2.1.1 标记 + 2 处 `request_firmware`。
- 实机：纯 RAM TFTP 引导 3 次（v2.1.0 固件未打包 / v2.1.0 已打包 / v2.1.1 已打包），**全程零 flash 写入**。
- 设备：已断电恢复原厂 OpenWrt 21.02.7，串口 login 正常、eth0 UP/100Mbps、br0 link up、wl1 forwarding —— **零变砖**。

## 五、下一步（需你决定，不擅自执行）

1. **加就地回读探针**（最小改动）：在 `xr2_load_runner_ucode()` 写完后立刻 `ioread32` 比对，并在 `xr2_restore_datapath()` 返回前再读一次。这能一次性区分 U1/U2/U3，不用再猜。
2. **换映射属性**：若确认写不进，试 `devm_ioremap_wc()` 或按 DT 的 `no-map` 段改用 `devm_memremap`。
3. **回读 `0x82100004`** 确认 Runner reset 真的生效。

按你"未通关即停机、绝不空转"的要求，本轮到此停止。等你指定上面 1/2/3 任一条，我再动。
