# GPON .ko 移植完整计划（基于实测数据）

> 目标：**OpenWrt 运行 + GPON 光口工作 + 反制运营商拦截**
> 设备：TEWA-1000G / BCM6856 / 512MB DDR3 / 256MB NAND
> 数据来源：2026-12-01 实测（root shell + CFE + 串口）
> 状态：**前置信息已全部采集完成**

---

## 一、实测关键数据（已确认）

### 1.1 内核 ABI
```
vermagic: 4.1.51 SMP preempt mod_unload aarch64
```
**6 个 GPON 模块 vermagic 完全一致** → ABI 统一，可加载。

### 1.2 内核配置
```
文件：gpon_port/B1_config_gz.txt（79,083 字节）
格式：Linux/arm64 4.1.51 Kernel Configuration
CONFIG_ARM64=y, CONFIG_64BIT=y
CONFIG_LOCALVERSION=""
```
**✅ 完整 .config 已拿到 —— 这是编译匹配内核的前提。**

### 1.3 原厂源码路径线索
```
/lib/modules/4.1.51/source -> /home/publisher/Works/gpon/gponct10g/kernel/linux-4.1
```
**`gponct10g` = Broadcom BCM6856 GPON 平台工程名**
→ 搜索关键词：`BCM96856 SDK`、`gponct10g`、`bcm6856 bsp`

### 1.4 GPON 模块依赖树（实测）

```
模块              大小      依赖
────────────────────────────────────────────────────────
bcmgpon.ko       295KB    bdmf,rdpa_gpl,bcm_enet,pmd,gponstack,rdpa,rdpa_gpl_ext,bcm_pondrv
ngponstack.ko    845KB    bcm_pondrv,bdmf,pmd
gponstack.ko    1036KB    bcm_pondrv,bdmf,pmd
bcm_pondrv.ko    393KB    bdmf
laser_dev.ko      10KB    (无)
chipinfo.ko        5KB    (无)
────────────────────────────────────────────────────────
它们依赖的（必须一起移植）：
bdmf.ko         1.28MB    (顶层框架)
pmd.ko            55KB    (物理层)
rdpa.ko         6.42MB    (Runner数据面)
rdpa_gpl.ko       26KB
rdpa_gpl_ext.ko    ?       (需补采)
rdpa_cmd.ko      148KB
rdpa_mw.ko        40KB
rdpa_usr.ko       54KB
bcm_enet.ko      126KB
bcm_enet_ingress.ko ?      (需补采)
bcmvlan.ko       108KB
pktrunner.ko     558KB
pktflow.ko       219KB
redirect.ko        ?       (需补采)
bcm_pcie_hcd.ko   29KB
bcm_usb.ko         ?       (需补采)
────────────────────────────────────────────────────────
合计约 18-22 个模块，~9MB
```

### 1.5 硬件接口
```
CFE:        1.0.38-163.156 for BCM96856
内核加载:    0x00080000
DTB:        96856.dtb (2905 字节)
串口:       ttyS0 @ 115200
NAND:       MT29F2G08ABA (256MB, BCH-8, 2KB page)
DDR3:       512MB, 933MHz, 12-12-12
```

### 1.6 已下载的模块（本地）
```
gpon_port/KO_bcmgpon.ko        295,904 B
gpon_port/KO_ngponstack.ko     844,664 B
gpon_port/KO_bcm_pondrv.ko     392,840 B
gpon_port/KO_gponstack.ko    1,036,048 B
gpon_port/KO_laser_dev.ko       10,424 B
gpon_port/KO_chipinfo.ko         5,072 B
```

### 1.7 Flash 完整备份（已有）
```
backup_20261201_184512/flash/  8 个分区，383MB
  mtd0_rootfs.bin  mtd1_rootfs_update.bin  mtd2_data.bin  mtd3_nvram.bin
  mtd6_saf.bin     mtd7_frwk1.bin  mtd8_frwk2.bin  mtd9_apps.bin
```
**✅ 有完整回滚能力**

---

## 二、技术可行性判定

### 2.1 核心思路

**不替换内核，而是"嫁接" —— 把 OpenWrt 用户态跑到原厂内核上。**

```
原厂 Linux 4.1.51 内核（不动！）
  ├─ 原厂 GPON 模块（bcmgpon/ngponstack/gponstack/bcm_pondrv）
  │     ↓
  │  GPON 光口正常工作 ✅
  │
  ├─ 原厂 rdpa/bdmf（Runner 数据面）
  │     ↓
  │  以太网/NAT/硬件加速正常工作 ✅
  │
  └─ OpenWrt 用户态（替换 rootfs！）
        ↓
     opkg / procd / uci / fw4 / dnsmasq / odhcpd / OpenClash
```

**关键洞察：内核保持原厂，只换用户态。这是唯一可行的路。**

### 2.2 为什么不能"完整 OpenWrt 内核"

| 方案 | 问题 |
|---|---|
| 用 OpenWrt 官方内核 | 版本 6.x，原厂 .ko 是 4.1.51，**ABI 不兼容** |
| 用 4.1.51 自编译内核 | 需要：①完整 .config ✅ ②源码 ⚠️ ③精确的 toolchain |
| **保留原厂内核 + 换 rootfs** | **✅ 唯一务实方案** |

### 2.3 三个方案的可行性

| 方案 | 时间 | GPON | OpenWrt | 风险 |
|---|---|---|---|---|
| **A. LXC 容器** | 1-2 天 | ✅ | 用户态 | 零 |
| **B. 替换 rootfs** | 2-4 周 | ✅ | 接近完整 | 中（有备份） |
| **C. 全内核移植** | 数月 | ❌ 无解 | 完整 | 高 |

**推荐 A → B，放弃 C。**

---

## 三、分阶段执行计划

### 阶段 0：信息补全（今天，1 小时）

**还需采集的：**

| 项目 | 命令 | 用途 |
|---|---|---|
| 剩余 .ko 下载 | `cp /lib/modules/4.1.51/extra/*.ko` | 完整依赖闭包 |
| `/proc/config.gz` 完整校验 | 已有 79KB | 确认是否 `=y` 还是 `=m` |
| 原厂 rootfs 结构 | `ls /`、`/etc/init.d/` | 了解启动流程 |
| 原厂启动脚本 | `cat /etc/init.d/rcS` 等 | 移植参考 |
| GPON 用户态工具 | `cqct_*`、`gponctl`、`omcicli` | 光口控制接口 |
| LXC 配置 | `lxc-ls`、`/etc/lxc/` | 容器方案验证 |

### 阶段 1：LXC 容器跑 OpenWrt（1-2 天）⭐ 先做这个

**为什么先做**：零风险、当天见效、验证用户态可行性。

```
步骤：
1. 确认 LXC 可用
   lxc-checkconfig
   lxc-ls -f

2. 准备 aarch64 OpenWrt rootfs
   - 从 OpenWrt 下载 armvirt/64 的 rootfs.tar.gz
   - 或用 Docker 的 openwrt/rootfs:aarch64

3. 创建容器
   lxc-create -n owrt -t none
   解压 rootfs 到 /var/lib/lxc/owrt/rootfs/

4. 配置网络
   - veth 桥接到 br0
   - 容器内配 10.0.0.x 或独立网段

5. 启动并验证
   lxc-start -n owrt -F
   lxc-attach -n owrt
   opkg update
```

**成果**：
- ✅ OpenWrt 用户态（opkg/procd/uci）
- ✅ GPON 正常（宿主内核负责）
- ✅ 可以装 AdGuard/OpenClash/任意包
- ⚠️ 网络走宿主 br0（NAT 由 rdpa 做）

### 阶段 2：替换 rootfs（2-4 周）⭐ 核心目标

**这是实现"真正 OpenWrt"的关键。**

```
原理：
  原厂内核 4.1.51（保留）
    ↓ 挂载
  新的 rootfs（OpenWrt 用户态）
```

**技术方案：**

```
方案 2A：A/B 双系统（最安全）
  mtd0 = 原厂系统（保留，可回滚）
  mtd1 = OpenWrt rootfs
  CFE 的 c 命令切 Boot image

方案 2B：叠加挂载（更灵活）
  原厂 rootfs（squashfs，只读）
    ↓ overlay
  OpenWrt 用户态（可写层）
  
方案 2C：完全替换 mtd0
  直接写 OpenWrt 到 mtd0
  ⚠️ 风险最高，但有完整备份
```

**关键工作：**
```
1. 构建 OpenWrt rootfs（aarch64，适配 4.1.51 内核）
   - 用 OpenWrt SDK 或 ImageBuilder
   - target: armvirt/64 或自建
   - 必须包含原厂内核模块的依赖

2. 移植原厂启动脚本
   - /etc/init.d/ 下的 GPON 相关服务
   - cqct_* / gponctl 的启动流程

3. 保留原厂关键组件
   - /lib/modules/4.1.51/（全部 .ko）
   - GPON 用户态工具
   - nvram/psi 配置读写

4. 网络集成
   - br0 桥接（原厂方式）
   - PPPoE 拨号
   - VLAN 41/45/46
```

### 阶段 3：反制运营商（1 周，可并行）

**在阶段 1/2 完成后立刻能做：**

| 手段 | 具体做法 | 效果 |
|---|---|---|
| **删 TR069** | 移除 `1_TR069_VOICE_R_VID_46` 连接 | 运营商无法远程管理 |
| **改 ACS 地址** | 改 psi 里的 TR069 URL 指向本地 | 假响应 ITMS |
| **自建 DNS** | AdGuard Home / dnsmasq | 防 DNS 劫持 |
| **关 SNMP** | 停 snmpd | 防探测 |
| **自定义 PPPoE** | 自己拨号（已知账号） | 绕过运营商拨号限制 |
| **改 SN** | CFE `otpcfg` 或系统内 | 换机不受限 |
| **禁 ITMS 上报** | 改 `/data/psi` | 防设备指纹上报 |

**注意**：GPON 物理层（PLOAM 注册）绕不开，但**业务层完全自主**。

---

## 四、关键技术难点与对策

### 难点 1：OpenWrt rootfs 与 4.1.51 内核的兼容性

**问题**：OpenWrt 现代版本假设内核 5.x/6.x 的接口（如 nftables、cgroup v2）

**对策**：
```
1. 用 OpenWrt 18.06 或 19.07（兼容 4.x 内核）
2. 或手工裁剪现代版本的依赖
3. 关键：保留原厂 /lib/modules，OpenWrt 只管用户态
```

### 难点 2：原厂启动流程复杂

**问题**：原厂有大量 `cqct_*`、`zysh`、`dms` 等服务

**对策**：
```
1. 先抓完整启动日志（已有 79KB）
2. 逐个分析哪些是 GPON 必需
3. 只移植必需的，其余用 OpenWrt 替代
```

### 难点 3：配置系统（psi/nvram）

**问题**：原厂用 LZW 压缩的 psi + nvram

**对策**：
```
1. 保留原厂的配置读写工具（cqct_*、psictl）
2. OpenWrt 的 uci 与原厂配置并存
3. 或者写转换层
```

### 难点 4：网络架构（rdpa/bdmf）

**问题**：数据面走博通 Runner，不是标准 Linux 网络栈

**对策**：
```
1. 保留原厂 bcm_enet/bcmvlan/rdpa
2. OpenWrt 的防火墙/NAT 跑在 br0 之上
3. 硬件加速仍由 rdpa 做（性能好）
```

---

## 五、需要准备的东西

### 硬件（已有）
- ✅ 串口（ESP32-C3 + 焊接）
- ✅ 完整备份（383MB）
- ⬜ 冗余备份（复制到 U 盘/网盘）**← 立刻做**

### 软件
| 项目 | 用途 | 获取 |
|---|---|---|
| Linux 编译机 | 构建 rootfs | WSL2 Ubuntu 22.04 |
| OpenWrt SDK | ImageBuilder | 官网下载 |
| aarch64 工具链 | 编译 | SDK 自带 |
| `aarch64-linux-gnu-gcc` | 交叉编译 | apt install |
| LXC 工具 | 容器方案 | 光猫自带 |

### 资料
| 项目 | 用途 |
|---|---|
| 原厂内核 .config | ✅ 已有（79KB） |
| 原厂全部 .ko | ⚠️ 还需补采 |
| OpenWrt 18.06 源码 | 兼容 4.x 内核 |
| BCM96856 SDK（如有） | 参考实现 |

### 时间预算
```
阶段 0（补采）：     1 小时
阶段 1（LXC）：      1-2 天
阶段 2（rootfs）：   2-4 周
阶段 3（反制）：     1 周（并行）
────────────────────────────
总计：              3-6 周
```

---

## 六、立即行动清单

### 今天（1 小时）
1. ⬜ **备份冗余**（383MB 复制到 U 盘/网盘）
2. ⬜ 补采剩余 .ko（18-22 个模块全带走）
3. ⬜ 采集原厂启动脚本和 rootfs 结构
4. ⬜ 验证 LXC 可用性

### 明天（半天）
5. ⬜ 建 OpenWrt aarch64 rootfs
6. ⬜ 起第一个 LXC 容器
7. ⬜ 验证 opkg 能用

### 本周
8. ⬜ 完成 LXC 容器集成
9. ⬜ 测试 GPON 在容器环境下是否正常
10. ⬜ 开始反制运营商配置（删 TR069、改 DNS）

### 下周起
11. ⬜ 规划 rootfs 替换方案（A/B 双系统）
12. ⬜ 构建 OpenWrt rootfs（18.06 兼容版）
13. ⬜ 测试启动流程移植

---

## 七、风险与回滚

| 风险 | 概率 | 对策 |
|---|---|---|
| OpenWrt rootfs 启动失败 | 中 | A/B 双系统，CFE 切回 |
| GPON 模块加载失败 | 低 | 原厂内核不动，模块不动 |
| 网络配错 | 中 | 串口可救，有完整备份 |
| 变砖 | 低 | 编程器 + 完整备份 |
| 时间超预算 | 高 | 阶段 1 的 LXC 已能满足大部分需求 |

**止损点**：
- 阶段 1 完成即有价值（OpenWrt 用户态可用）
- 阶段 2 若 3 个月无进展，停留在 LXC 方案

---

## 八、这个方案能实现你的目标吗

| 你的目标 | 本方案 | 说明 |
|---|---|---|
| **OpenWrt 运行** | ✅ | 阶段 1 就能跑，阶段 2 更完整 |
| **GPON 光口工作** | ✅ | 原厂内核 + 原厂模块，完全不动 |
| **反制运营商拦截** | ✅ | 阶段 3 全面实施 |

**结论：目标可实现。** 关键是不碰内核，只换用户态。

---

## 九、文件清单

```
D:\UserData\666\
├── gpon_port\                          ← GPON 移植资料
│   ├── B1_config_gz.txt              79KB  内核配置 ★
│   ├── A2_vermagic.txt                      vermagic
│   ├── H2_vermagic.txt                      全模块 vermagic
│   ├── H3_gpon_modinfo.txt                  依赖
│   ├── C1_lsmod.txt                   6.4KB  运行模块
│   ├── D1_kallsyms.txt                 18KB  符号表
│   ├── E3_iomem.txt                         内存映射
│   ├── E4_interrupts.txt                    中断
│   ├── E5_net_devices.txt              10KB  网络设备
│   ├── F1_dt_tree.txt                  2.1KB  设备树
│   ├── KO_bcmgpon.ko                 296KB  ★
│   ├── KO_ngponstack.ko              845KB  ★
│   ├── KO_gponstack.ko              1036KB  ★
│   ├── KO_bcm_pondrv.ko              393KB  ★
│   ├── KO_laser_dev.ko                10KB
│   └── KO_chipinfo.ko                  5KB
│
├── backup_20261201_184512\            ← 完整备份 383MB
│   ├── flash\                          8个分区
│   ├── config\                         配置（含明文XML）
│   └── sysinfo\                        系统信息
│
├── cfe_logs\                          ← CFE 日志
│   └── cfe_ty3_*.log                   首次进CFE
│
├── CFE完整信息档案.md                  ← CFE 命令/bootline
├── 硬破可行性实测报告.md               ← 五层分析
├── BSP移植可行性分析_实测驱动.md       ← 驱动分析
├── 备份清单_20261201.md                ← 备份文档
├── TEWA-1000G_硬件档案.md              ← 硬件档案
└── GPON移植计划.md                     ← 本文档
```
