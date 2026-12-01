# TEWA-1000G CFE 完整信息档案（BSP移植用）

> 采集日期：2026-12-01
> 采集方式：串口 115200 直连，`ty` 中断进 CFE
> 目标：OpenWrt 移植 + 保留 GPON 光口

---

## 一、CFE 基本信息

| 项目 | 值 |
|---|---|
| CFE 版本 | **1.0.38-163.156** |
| 平台 | **BCM96856**（64bit, SP, LE） |
| 编译日期 | Wed Jan 20 16:42:41 CST 2021 |
| 编译者 | publisher@publisher.rd.scty |
| Base 版本 | 5.2_05DW1 |
| 中断口令 | **`ty`**（在 `Press 'ty' to stop auto run` 时输入） |
| Boot delay | 1 秒 |
| **Web 恢复界面** | **有！** `web info: Waiting for connection on socket 0` |

---

## 二、★ 完整 Boot Line（写 image/Makefile 用）

```
Board IP address                  : 192.168.1.1:ffffff00
Host IP address                   : 192.168.1.100
Gateway IP address                : (空)
Run from flash/host/tftp (f/h/c)  : f
Default host run file name        : vmlinux
Default host flash file name      : bcm963xx_fs_kernel
Boot delay (0-9 seconds)          : 1
Boot image (0=latest, 1=previous) : 0
Default host ramdisk file name    : (空)
Default ramdisk store address     : (空)
Default DTB file name             : (空)
Board Id                          : TY968560D9CT
Number of MAC Addresses (1-64)    : 11
Base MAC Address                  : c4:a1:51:0f:16:d2
PSI Size (1-512) KBytes           : 24
Enable Backup PSI [0|1]           : 0
System Log Size (0-256) KBytes    : 0
Auxillary File System Size Percent: 0
RNR_TBLS memory allocation (8-13) (MB) : 8
FPM_POOL memory allocation (MB)   : 32
DHD 0 memory allocation (MB)      : 0
DHD 1 memory allocation (MB)      : 0
DHD 2 memory allocation (MB)      : 0
WLan Feature                      : 0x00
Voice Board Configuration (0-2)   : SI32192_ISI_CB
Partition 1 Size (MB)             : 128M
Partition 2 Size (MB)             : 0M
Partition 3 Size (MB)             : 0M
Partition 4 Size (MB) (Data)      : 4M
```

### 关键参数解释

| 参数 | 值 | 意义 |
|---|---|---|
| **Board IP** | 192.168.1.1/24 | CFE 自己的 IP |
| **Host IP** | 192.168.1.100 | **TFTP 服务器地址**（刷机时电脑设这个 IP） |
| **Run mode** | f | 从 flash 启动（改 h 可从网络启动） |
| **Flash file** | bcm963xx_fs_kernel | CFE 认识的镜像格式名 |
| **Partition 1** | 128M | 主分区（kernel+rootfs 合并） |
| **Partition 4 (Data)** | 4M | 配置分区（对应 mtd2） |
| **PSI Size** | 24 KB | 配置结构大小 |
| **FPM_POOL** | 32 MB | Runner 数据面内存池 |

---

## 三、CFE 完整命令集（36 条实测）

### ★ 只读安全命令（可自由使用）

| 命令 | 用途 |
|---|---|
| **`p`** | **打印 Boot line 和板级参数** ← 最关键 |
| `help [cmd]` | 获取命令帮助 |
| `meminfo` | 显示 CFE 系统内存布局 |
| `db [addr] [len]` | Dump bytes（字节） |
| `dh [addr] [len]` | Dump half-words（半字） |
| `dw [addr] [len]` | Dump words（字） |
| `ddw [addr] [len]` | Dump dwords（双字） |
| `find` | 在 NAND 中查找字符串 |
| `comp` | 比较 NAND 块 |
| `fb` | 查找 NAND 坏块 |
| `dn` | Dump NAND 内容（含 spare 区） |
| `sar` | 显示 Runner→CPU 环 |
| `vrpd` | 查看 Ring 包描述符 |
| `net_stats` | 网络端口状态 |
| `unimac_stats` | UNIMAC 端口统计 |
| `swrp` | 枚举电源 |
| `swrd` | Dump SWREG（电源寄存器） |
| `swrr` | 读 SWREG |
| `pmdio` | 伪 MDIO 访问（外部交换芯片） |
| `spi` | Legacy SPI 访问（外部交换） |
| `otpcfg` | 读 OTP 位（**写会不可逆**） |
| `ddr` | 查看 DDR 配置 |
| `spi` | SPI 配置 |

### 🔴 危险命令（写操作，谨慎）

| 命令 | 用途 | 风险 |
|---|---|---|
| `w` | **写整个镜像到 flash 起始** | 🔴 极高 |
| `ws` | 写整个镜像（JTAG 加载的） | 🔴 极高 |
| `wp` | 写 PMC 到 flash block 0 | 🔴 极高 |
| `e` | **擦除 NAND** | 🔴 极高 |
| `i` | **擦除持久存储**（不是"设备信息"！） | 🔴 极高 |
| `x` | **改额外分区大小**（不是hexdump！） | 🔴 高 |
| `erase_misc_parti` | 擦除 misc 分区 | 🔴 高 |
| `kernp` | 更新内核启动参数 | 🔴 已知会崩溃 |
| `sm` | Set memory or registers | 🔴 写 |
| `phy` | Set memory or registers | 🔴 写 |
| `swrw` | 写 SWREG | 🔴 写 |
| `b` | 改板级参数（Board Id/MAC） | 🟡 改配置 |
| `c` | 改 boot line 参数 | 🟡 改配置 |
| `ddr` | 改 DDR 配置 | 🟡 改配置 |
| `a` | 改 AFE ID | 🟡 |
| `otpcfg` | 读/**烧** OTP 位 | 🔴 写不可逆 |

### ⚠️ 执行类（用途明确但要小心）

| 命令 | 用法 | 用途 |
|---|---|---|
| **`go [address]`** | 跳到地址执行 | 跑任意代码 |
| **`loadb op addr [[hostip:]filename]`** | 加载二进制 | **刷固件** |
| | `op`: `n`=网络, `s`=串口, `f`=bootfs | |
| `r` | 从 flash/host 运行镜像 | 启动 |
| `force` | 覆盖 chipid 检查 | 刷非原厂镜像 |

---

## 四、内存布局（meminfo 实测）

```
System Memory     : 0x00000000 - 0x1fffffff   size 536870912 (512MB)
Reserved/Boot     : 0x00000000 - 0x01000000   (16MB, CFE 占用)
Reserved          : 0x01000000 - 0x031739a8
Free Memory       : 0x031739a8 - 0x1fffffff   size 485017176 (462MB)

Stack             : 0x0116d9a8 - 0x011739a8   size 0x6000
                    SP: 0x01173350
Heap              : 0x011739a8 - 0x031739a8   (32MB)
                    Free: 32389624 bytes
                    Allocated: 1140768 bytes (599 nodes)
```

### 内存实测（db 命令）
```
地址 0x00000000:  8a 05 00 14  1f 20 03 d5  ← ARM64 指令（NOP）
地址 0x00100000:  ef be 55 aa  1f 00 06 ... ← uImage 魔数！
```

**`ef be 55 aa` = uImage 头**，说明内核是 uImage 格式（不是 FIT）。

---

## 五、DDR 参数（实测）

### 芯片信息
```
CFE: Chip ID: BCM68560_B1, Broadcom B53 Dual Core: 1500MHz
     RDP: 1400MHz
DDR: DDR3, 12-12-12 时序

MEMC DRAM profile:
  part_speed_grade    = 14
  part_size_Mbits     = 4096 (512MB)
  part_row_bits       = 15
  part_col_bits       = 10
  part_ba_bits        = 3
  part_width_bits     = 16
  part_num            = 1
  total_size_Mbits    = 4096
  total_cs_bits       = 0
  total_width_bits    = 16
  total_burst_bytes   = 16
  total_max_byte_addr = 0x1fffffff
  ddr_2T_mode         = 0
  ddr_hdp_mode        = 1
  large_page          = 1
  ddr_dual_rank       = 0
  cs_mode             = 0

MEMC 时序:
  tCwl=9, tRP=12, tCL=12, tRCD=12
  tCCD_L=4, tCCD=4, tRRD_L=6, tRRD=6
  tFAW=33, tRTP=7, tRCr=44
  tWTR_L=7, tWTR=7, tWR_L=14, tWR=14
  tR2R=0, tR2W=2, tW2R=2, tW2W=0, tAL=0, tRFC=244

DDR 时钟: 933 MHz
DDR Config OVERRIDE: 0x142F
```

**这些参数对写 U-Boot/DTS 的 DDR 初始化至关重要。**

---

## 六、NAND Flash 实测

```
NAND flash device: Micron MT29F2G08ABA, id 0x2cda
  block 128KB, size 262144KB (256MB)
NAND ECC BCH-8, page size 0x800 (2KB), spare size used 108 bytes

NVRAM_MIRROR SCAN: NVRAM back up found at:
  add 31800 (0x31800)
  add 51800
  add 72000
  add 92000
  add b2800
  add d2800
NVRAM_MIRROR SCAN: OFFSET blk 8 0 addr 100000
```

**NVRAM 有 6 处镜像备份** —— 这是为什么改坏配置还能恢复。

---

## 七、内核启动信息

```
ubi_find_file: got vmlinux.lz  size 2817099    ← 内核 2.75MB
Decompression LZMA Image OK!
Entry at 0x0000000000080000
Starting program at 0x0000000000080000

ubi_find_file: got 96856.dtb  size 2905        ← DTB 只有 2.9KB
/memory = 0x20000000 bytes @ 0x0
Appending CFE version to dtb, ret:0
Appending NVRAM to dtb, ret:0

Linux version 4.1.51 (publisher@publisher.rd.scty)
  (gcc version 5.5.0 (Buildroot 2017.11.1))
Kernel command line: coherent_pool=4M cpuidle_sysfs_switch pci=pcie_bus_safe
console [ttyS0] enabled
Memory: 456452K/483328K available
```

### 关键点
- **内核加载地址：0x00080000**（不是常见的 0x8000）
- **DTB 大小 2905 字节**（很小，说明 DT 内容简单）
- **CFE 会往 DTB 里追加 CFE 版本和 NVRAM**
- **串口 = ttyS0**
- 内核 vmlinux.lz 是 **LZMA 压缩**

---

## 八、Flash 物理布局（实测 offset）

| mtd | 物理偏移 | 大小 | 名称 |
|---|---|---|---|
| mtd3 | 0x00000000 | 1MB | nvram |
| mtd0 | 0x00100000 | 61MB | rootfs |
| mtd1 | 0x03E00000 | 61MB | rootfs_update |
| mtd6 | 0x07B00000 | 128MB | saf |
| mtd7 | 0x07B00000 | 12MB | frwk1 |
| mtd8 | 0x08700000 | 12MB | frwk2 |
| mtd9 | 0x09300000 | 104MB | apps |
| mtd2 | 0x0FB00000 | 4MB | data |

**总 0x0FF00000 + 1MB = 0x10000000 = 256MB** ✅

---

## 九、对「OpenWrt + GPON」目标的可行性分析

### 你的目标拆解

| 需求 | 可行性 | 障碍 |
|---|---|---|
| OpenWrt 跑起来 | ✅ 可行 | 需自己写 DTS + 编译内核 |
| **GPON 光口能用** | ❌ **极难** | `ngponstack`+`bcmgpon`+`bcm_pondrv` 全闭源 |
| 反制运营商拦截（ITMS/TR069） | ⚠️ 部分可行 | 可绕开 ITMS，但 GPON 认证绕不开 |

### GPON 的三个死结

```
1. PLOAM 协议（物理层注册）
   → bcmgpon.ko (225KB) 闭源

2. OMCI 协议（业务配置下发）
   → ngponstack.ko (561KB) 闭源

3. GPON MAC 驱动（硬件访问）
   → bcm_pondrv.ko (256KB) 闭源
```

**没有这三个，光口物理上无法注册到 OLT。**

### 但有个突破口：保留原厂 GPON，OpenWrt 做上层

**架构：**
```
光纤
  ↓
原厂 GPON 协议栈（ngponstack + bcmgpon + bcm_pondrv）
  ↓  （保持原厂系统运行 GPON 部分）
   把 GPON 数据面暴露成标准以太网口
  ↓
OpenWrt（跑在容器或双系统）
  ↓
你的路由/防火墙/代理
```

**这才是唯一可行的路径。**

---

## 十、三条现实路线

### 路线 A：LXC 容器（最快，保留 GPON）

```
原厂系统（GPON 正常）
  └── LXC 容器跑 OpenWrt rootfs
        └── opkg 装软件
```
- 时间：1-2 天
- GPON：✅ 完全保留
- OpenWrt：⚠️ 用户态，非完整系统
- **反制运营商**：✅ 可以（容器内改 DNS/防火墙/代理）

### 路线 B：双系统切换（次优）

```
CFE 支持 A/B 双系统（mtd0/mtd1）
  → 保留原厂系统在 mtd0（GPON 用）
  → 刷 OpenWrt 到 mtd1
  → 需要时用 CFE 的 `c` 命令切换 Boot image
```
- 时间：1-2 个月
- GPON：✅ 切回原厂系统时可用
- OpenWrt：✅ 完整系统
- 但：**不能同时用**（要重启切换）

### 路线 C：全移植（不现实）

```
完全替换为 OpenWrt（含自己实现 GPON 协议栈）
```
- 时间：数年
- GPON：❌ 无法实现（协议栈闭源 + 需 OLT 配合）

---

## 十一、反制运营商拦截的具体手段

**在路线 A/B 下都可行的：**

| 手段 | 做法 | 效果 |
|---|---|---|
| **屏蔽 ITMS/TR069** | 删掉 `1_TR069_VOICE_R_VID_46` 连接 | 运营商无法远程改配置 |
| **改 DNS** | 容器内跑 AdGuard/自建 DNS | 防 DNS 劫持 |
| **改 TR069 URL** | 改 `/data/psi` 里的 ACS 地址 | 指向自己的服务器 |
| **禁 SNMP** | 关掉 161 端口 | 防探测 |
| **自定义 PPPoE** | 自己拨号（已知账号密码） | 绕过运营商拨号限制 |
| **保留 LOID 但换 SN** | CFE `otpcfg` 或系统内改 | 换机不受限 |

**注意**：GPON 层（PLOAM 注册）绕不开——OLT 必须认识你的 ONU。但**业务层（ITMS/TR069）可以完全自主**。

---

## 十二、下一步行动

### 立即（今天/明天）

1. **备份冗余** — 383MB 备份复制到 U盘/网盘
2. **试 CFE Web 恢复界面** — `web info: Waiting for connection on socket 0` 说明 CFE 有网页恢复功能，可能比串口更方便
3. **确认 `x` 命令真实行为** — 帮助说是"改额外分区大小"，不是 hexdump（我之前理解错了）

### 短期（1-2 周）

4. **试 LXC 容器** — 路线 A，最快见效
5. **导出完整 DTS** — 从 `/proc/device-tree` 转换
6. **下载 OpenWrt 源码 + 研究 bcm4908**

### 中期（1-2 个月）

7. **试双系统方案** — 路线 B
8. **编译自定义内核** — 先能启动

---

## 十三、重要文件索引

| 文件 | 内容 |
|---|---|
| `bsp_info/cfe_p_report_*.txt` | 完整 boot line |
| `bsp_info/cfe_key_report_*.txt` | 命令用法 |
| `bsp_info/bsp_info_*.txt` | 命令列表 |
| `cfe_logs/cfe_ty3_*.log` | 首次成功进 CFE |
| `cfe_logs/cfe_20261201_194625.log` | 完整启动日志（79KB） |
| `backup_20261201_184512/` | 完整备份（383MB） |

---

## 十四、经验教训（避免踩坑）

### 🔴 命令名反直觉（记住！）

| 命令 | 我以为是 | 实际是 |
|---|---|---|
| **`i`** | 设备信息 | **擦除持久存储** |
| **`x`** | 十六进制查看 | **改额外分区大小** |
| **`b`** | 启动参数（只读） | **修改板级参数** |
| **`e`** | 环境变量 | **擦除 NAND** |
| **`p`** | （没用过） | **打印 boot line（这才是只读！）** |

### ⚠️ 操作要点

1. **`tytyty` 前缀污染** — 进 CFE 时发的 `ty` 会残留在输入缓冲，下条命令变成 `tytytyp`。修复：发 `\x15`（Ctrl-U）清行再发命令
2. **`kernp` 会崩溃** — 触发 CPU 异常，60秒后自动重启
3. **`i` 会弹擦除确认** — 必须发 `n` 拒绝
4. **CFE 有 Web 界面** — 可能更安全方便
