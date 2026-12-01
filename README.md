# TEWA-1000G OpenWrt/GPON 移植工程

> 设备：天邑 TEWA-1000G（BCM6856 / BCM96856）
> 目标：OpenWrt 用户态 + 保留 GPON 光口 + 反制运营商拦截
> 状态：**信息采集完成，进入实施阶段**

## 设备概况

| 项目 | 值 |
|---|---|
| 型号 | TEWA-1000G（SCTY 天邑） |
| 设备标识 | C4A151-3D845C4A1510F16D2 |
| SoC | Broadcom BCM6856（Board: TY968560D9CT, BCM68560_B1） |
| CPU | ARM Cortex-A53 双核 aarch64 @ 1.5GHz（RDP 1400MHz） |
| 内存 | 512MB DDR3-933（Micron 9MP45D9SHD LPDDR） |
| Flash | Micron MT29F2G08ABA NAND 256MB（TSOP48, BCH-8 ECC, 2KB page） |
| WiFi | BCM4360（PCIe 14e4:4360）+ 14e4:a8db |
| 内核 | Linux 4.1.51 #2 SMP PREEMPT aarch64 |
| Bootloader | **CFE 1.0.38-163.156** for BCM96856 |
| 固件版本 | Tianyi_V1.0.2 |

## 关键技术数据

### 串口
```
接口: ttyS0（已焊接引出）
波特率: 115200 8N1
中断CFE口令: ty（在 "Press 'ty' to stop auto run" 时输入）
```

### 内核 ABI
```
vermagic: 4.1.51 SMP preempt mod_unload aarch64
（36 个模块全部一致）
```

### 原厂源码路径线索
```
/lib/modules/4.1.51/source -> /home/publisher/Works/gpon/gponct10g/kernel/linux-4.1
→ 平台工程名: gponct10g（Broadcom BCM6856 GPON）
```

### CFE Boot Line
```
Board IP address                  : 192.168.1.1:ffffff00
Host IP address                   : 192.168.1.100   ← TFTP刷机用
Run from flash/host/tftp (f/h/c)  : f
Default host flash file name      : bcm963xx_fs_kernel
Boot delay (0-9 seconds)          : 1
Board Id                          : TY968560D9CT
Base MAC Address                  : c4:a1:51:0f:16:d2
Partition 1 Size (MB)             : 128M
Partition 4 Size (MB) (Data)      : 4M
```

### Flash 布局（实测 offset）
```
mtd3 nvram          0x00000000   1MB
mtd0 rootfs         0x00100000  61MB
mtd1 rootfs_update  0x03E00000  61MB
mtd6 saf            0x07B00000 128MB
mtd7 frwk1          0x07B00000  12MB
mtd8 frwk2          0x08700000  12MB
mtd9 apps           0x09300000 104MB
mtd2 data           0x0FB00000   4MB
总计                          256MB
```

## 核心方案

**不换内核，只换用户态：**

```
原厂 Linux 4.1.51 内核（完全保留）
  ├── GPON 模块（bcmgpon/ngponstack/gponstack/bcm_pondrv）→ 光口正常
  ├── rdpa/bdmf（Runner 数据面）→ 以太网/NAT/硬件加速正常
  └── OpenWrt 用户态（LXC 容器 或 替换 rootfs）→ opkg/防火墙/DNS/代理
```

**为什么必须这样**：OpenWrt 官方内核是 6.x，原厂 .ko 是 4.1.51，ABI 不兼容。保留原厂内核是唯一能保住 GPON 的路。

## 仓库结构

```
├── README.md                          本文件
├── docs/
│   ├── CFE完整信息档案.md               CFE命令/bootline
│   ├── 硬件档案.md                      CPU/内存/Flash/分区
│   ├── GPON移植计划.md                  分阶段执行计划
│   ├── 硬破可行性实测报告.md            五层能力分析
│   └── BSP移植可行性分析.md             驱动依赖分析
├── hardware/                          硬件原始数据
│   ├── kernel_config.txt               完整内核.config (79KB) ★
│   ├── vermagic.txt                    全模块vermagic
│   ├── lsmod.txt                       运行中模块
│   ├── kallsyms_gpon.txt               GPON符号表
│   ├── iomem.txt                       内存映射
│   ├── interrupts.txt                  中断表
│   ├── net_devices.txt                 网络设备
│   ├── device_tree.txt                 设备树结构
│   ├── mtd.txt                         分区表
│   ├── ubiinfo.txt                     UBI卷信息
│   └── cpuinfo.txt                     CPU信息
├── modules/                           原厂驱动模块（36个，17.4MB）★
│   └── *.ko
├── poc/                               工具脚本
│   ├── backup_all.py                   完整备份工具
│   ├── gpon_info_collect.py            GPON信息采集
│   ├── serial_daemon.py                串口守护进程
│   ├── cfe_console.py                  串口交互终端
│   └── cfe_ty2.py                      CFE中断脚本
└── backup/                            备份清单（不含大文件）
    └── 备份清单.md
```

## 分阶段计划

| 阶段 | 时间 | 内容 | 状态 |
|---|---|---|---|
| 0 | 完成 | 信息采集 + 完整备份 | ✅ |
| 1 | 1-2天 | LXC 容器跑 OpenWrt | ⬜ |
| 2 | 2-4周 | 替换 rootfs（A/B双系统） | ⬜ |
| 3 | 1周并行 | 反制运营商 | ⬜ |

## GPON 依赖树（实测）

```
bcmgpon.ko       295KB  depends: bdmf,rdpa_gpl,bcm_enet,pmd,gponstack,rdpa,rdpa_gpl_ext,bcm_pondrv
ngponstack.ko    845KB  depends: bcm_pondrv,bdmf,pmd
gponstack.ko    1036KB  depends: bcm_pondrv,bdmf,pmd
bcm_pondrv.ko    393KB  depends: bdmf
laser_dev.ko      10KB  depends: (无)
chipinfo.ko        5KB  depends: (无)

基础依赖:
bdmf.ko          337KB  顶层框架
pmd.ko            79KB  物理层
rdpa.ko         5.27MB  Runner数据面
rdpa_gpl.ko       67KB
rdpa_gpl_ext.ko    5KB
rdpa_cmd.ko      199KB
rdpa_mw.ko        65KB
rdpa_usr.ko       91KB
bcm_enet.ko      152KB
bcm_enet_ingress.ko 54KB
bcmvlan.ko       169KB
pktrunner.ko      57KB
pktflow.ko       251KB
redirect.ko        8KB
bcm_pcie_hcd.ko   51KB
bcm_usb.ko         9KB
```

## CFE 命令速查（重要）

### 安全只读
```
p                打印 boot line + 板级参数 ★
help [cmd]       命令帮助
meminfo          内存布局
db/dh/dw/ddw     dump 内存（字节/半字/字/双字）
find/comp/fb     NAND 查找/比较/坏块
dn               dump NAND 内容
sar/vrpd         Runner 环/描述符
net_stats       网络端口状态
swrp/swrd/swrr  电源/SWREG 读
pmdio/spi       外部交换芯片访问
ddr             DDR 配置
```

### 危险（写操作）
```
w/ws/wp          写镜像到 flash ★极危★
e                擦除 NAND ★极危★
i                擦除持久存储（**不是"设备信息"！**）
x                改额外分区大小（**不是 hexdump！**）
kernp            更新内核参数（已知会崩溃）
sm/phy           写内存/寄存器
swrw             写 SWREG
otpcfg           烧 OTP（不可逆）
b/c/ddr/a        改板级参数/bootline/DDR/AFE
```

### 执行
```
go [address]                        跳到地址执行
loadb op addr [[hostip:]filename]   加载二进制（n=网络 s=串口 f=bootfs）
r                                   从 flash/host 运行
force                               跳过 chipid 检查
```

## LXC 能力验证（实测）

```
Namespaces:  enabled（Uts/Ipc/Pid/User/Network 全开）
Cgroups:     enabled（device/sched/cpu/memory/cpuset）
Veth pair:   enabled
Bridged:     enabled
Netfilter+NAT: enabled
FUSE:        enabled
```
**→ 阶段 1 的 LXC 方案完全可行**

## 反制运营商手段

| 手段 | 做法 | 效果 |
|---|---|---|
| 删 TR069 | 移除 `1_TR069_VOICE_R_VID_46` | 无法远程管理 |
| 改 ACS 地址 | 改 psi 里的 TR069 URL | 假响应 ITMS |
| 自建 DNS | AdGuard Home | 防劫持 |
| 关 SNMP | 停 snmpd | 防探测 |
| 自定义 PPPoE | 自己拨号 | 绕过拨号限制 |
| 改 SN | CFE otpcfg | 换机不受限 |

**注意**：GPON 物理层（PLOAM 注册）绕不开，业务层完全自主。

## 免责声明

本仓库仅用于**自有设备**的技术研究与学习。所有数据采集自本人合法拥有的设备。
