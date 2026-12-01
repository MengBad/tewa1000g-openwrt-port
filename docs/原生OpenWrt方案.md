# 原生 OpenWrt + GPON 完整方案

> 目标：**原生 OpenWrt 系统（非容器）+ GPON 光口工作 + 反制运营商**
> 前提：保留原厂 4.1.51 内核（GPON 模块 ABI 锁定）
> 结论：**可行，2-4 周**

---

## 一、为什么"原生 OpenWrt + GPON"必须保留原厂内核

### 硬约束

```
原厂 GPON 模块 vermagic: 4.1.51 SMP preempt mod_unload aarch64
```

`vermagic` 是内核 ABI 指纹。模块加载时内核会校验：
```
内核 vermagic ≠ 模块 vermagic → 拒绝加载（"invalid module format"）
```

**这意味着：**
- OpenWrt 官方内核（6.x）→ 无法加载原厂 GPON 模块 → 没有光口
- 必须用 **4.1.51 内核** → 才能加载 GPON 模块

### 但"原生 OpenWrt"不等于"OpenWrt 内核"

**关键认知：OpenWrt 是"内核 + rootfs"的组合。两者可以解耦。**

```
常规 OpenWrt = OpenWrt内核 + OpenWrt rootfs
我们要的      = 原厂4.1.51内核 + OpenWrt rootfs   ← 仍是"原生OpenWrt系统"
```

**只要 rootfs 是 OpenWrt（procd/uci/opkg/fw4/dnsmasq），就是原生 OpenWrt。**
内核只是"跑在下面的一层"，用户感知不到。

---

## 二、完整技术架构

```
┌─────────────────────────────────────────────────┐
│  应用层                                          │
│  OpenClash / AdGuard / Docker / 各类 opkg 包     │
├─────────────────────────────────────────────────┤
│  OpenWrt 用户态（原生！）                         │
│  procd  init  uci  opkg  fw4  dnsmasq  odhcpd   │
│  netifd  ubus  LuCI                             │
├─────────────────────────────────────────────────┤
│  Linux 4.1.51 内核（原厂，不动）                  │
│  ┌──────────────────────────────────────────┐   │
│  │ 原厂闭源模块                              │   │
│  │  bcmgpon / ngponstack / gponstack        │   │
│  │  bcm_pondrv / rdpa / bdmf / bcm_enet     │   │
│  └──────────────────────────────────────────┘   │
│         ↓                                        │
│  GPON 光口 ✅   以太网 ✅   硬件NAT ✅           │
└─────────────────────────────────────────────────┘
```

**用户视角：这就是一台原生 OpenWrt 光猫。**

---

## 三、分阶段实施方案

### 阶段 0：准备（已完成 ✅）

| 项目 | 状态 |
|---|---|
| 完整固件备份 | ✅ 383MB（8分区） |
| 内核配置 | ✅ 79KB .config |
| 全部驱动模块 | ✅ 36个 17.4MB |
| CFE 访问 | ✅ 串口 `ty` 中断 |
| LXC 验证 | ✅ 全部 enabled（备用方案） |

### 阶段 1：构建 OpenWrt rootfs（1-2 周）

#### 1.1 选择 OpenWrt 版本

**必须选兼容 4.1.51 内核的版本：**

| 版本 | 内核 | 兼容性 |
|---|---|---|
| OpenWrt 15.05 | 3.18 | ⚠️ 太老 |
| OpenWrt 17.01 | 4.4 | ⚠️ 接近 |
| **OpenWrt 18.06** | **4.9** | ✅ **推荐**（用户态最兼容） |
| OpenWrt 19.07 | 4.14 | ✅ 可用 |
| OpenWrt 21.02+ | 5.4+ | ❌ 需裁剪 |

**为什么选 18.06**：
- musl libc（和原厂 glibc 不冲突，各跑各的）
- procd/netifd/uci 成熟
- opkg 生态完整
- 体积小（适合 61MB 分区）

#### 1.2 构建方式：ImageBuilder（最快）

```bash
# 下载 OpenWrt 18.06 ImageBuilder (aarch64)
wget https://downloads.openwrt.org/releases/18.06.9/targets/armvirt/64/\
openwrt-imagebuilder-18.06.9-armvirt-64.Linux-x86_64.tar.xz

tar xf openwrt-imagebuilder-*.tar.xz
cd openwrt-imagebuilder-*/

# 关键：不用它生成内核，只要 rootfs
make image PROFILE=Default PACKAGES="\
  base-files libc busybox procd opkg uci netifd ubus \
  dnsmasq firewall4 odhcpd dropbear \
  luci luci-base luci-mod-admin-full \
  kmod-nf-nat kmod-ipt-core \
"
```

**产出**：`rootfs.tar.gz`（约 8-15MB）

#### 1.3 关键：处理内核模块路径

**问题**：OpenWrt rootfs 期望 `/lib/modules/<内核版本>/`

**对策**：
```bash
# 解压 rootfs
tar xf rootfs.tar.gz -C rootfs/

# 把原厂模块放进去
mkdir -p rootfs/lib/modules/4.1.51/
cp our_modules/*.ko rootfs/lib/modules/4.1.51/

# 生成 modules.dep（关键！）
# 用原厂的 modules.dep 或手工生成
```

#### 1.4 移植原厂启动脚本

原厂 `/etc/init.d/` 里的关键服务（已采集）：
```
bcm-base-drivers.sh    ← 加载 bcm_enet/bcmvlan 等基础驱动
mount_ubi_volume_ng.sh ← 挂载 UBI 卷
wanconf.sh             ← WAN 配置
system-config.sh       ← 系统配置
saf.sh                 ← SAF 启动
```

**需要移植的**：
```bash
# GPON 必需
bcm-base-drivers.sh    → 加载 GPON 依赖链
mount_ubi_volume_ng.sh → 挂载 GPON 数据卷

# 网络必需
wanconf.sh             → WAN/VLAN 配置

# 可替代
smbd.sh                → OpenWrt 有 samba4
wifi.sh                → OpenWrt 有 hostapd
```

#### 1.5 保留原厂配置工具

GPON 控制依赖这些工具（二进制，从原厂 rootfs 复制）：
```
/sbin/cqct_ponstat     光功率状态
/sbin/cqct_wan         WAN 配置
/sbin/cqct_wanlist     WAN 列表
/bin/gponctl           GPON 控制
/usr/sbin/omcicli      OMCI 调试
```

**这些是 ARM64 二进制，直接复制到 OpenWrt rootfs 就能用**（都是静态或依赖 glibc——需验证）。

### 阶段 2：写入并启动（1 周）

#### 2.1 A/B 双系统（安全第一）

```
mtd0 (0x00100000, 61MB) = 原厂系统（保持不动）
mtd1 (0x03E00000, 61MB) = OpenWrt 系统
```

**为什么用 mtd1**：
- CFE 支持 `Boot image (0=latest, 1=previous)`
- 原厂系统完整保留，随时切回
- 写坏了用 CFE 的 `c` 命令切回 image 0

#### 2.2 构造 OpenWrt 镜像（CFE 格式）

CFE 认识的格式是 `bcm963xx_fs_kernel`：
```
[CFE Header] + [Kernel] + [Rootfs]
```

**关键**：CFE 会检查 header 里的 chipid。对策：
- `force` 命令可跳过 chipid 检查
- 或者伪造正确的 header

**构造工具**：
```bash
# 博通的 bcmImageBuilder 或手工构造
# header 格式（BCM963xx）：
#   0x00: magic "BFCB" 或 tag version
#   0x04: chipid
#   0x08: kernel length
#   0x0C: rootfs length
#   ...
```

⚠️ **这一步需要逆向 CFE 的 header 格式**（可以从原厂 mtd0 的前 256 字节分析）。

#### 2.3 启动测试

```bash
# 1. 串口进 CFE
# 2. 用 loadb 加载测试镜像到内存
CFE> loadb n 0x80000000 192.168.1.100:openwrt_test.bin

# 3. 用 go 直接启动（不写 flash！）
CFE> go 0x80000000

# 4. 看串口输出
#    成功 → 写入 flash
#    失败 → 改代码重试（不伤设备）
```

**关键：先用 `go` 在内存里测试，成功才写 flash。这零风险。**

#### 2.4 正式写入

```bash
# 测试成功后，写入 mtd1
CFE> loadb n 0x80000000 192.168.1.100:openwrt_prod.bin
# 用 nmandwrite 或 w 命令写到 offset 0x03E00000
```

⚠️ **CFE 的 `w` 命令是写 flash 起始（0x0），会覆盖 CFE 自己！**
必须用其他方式写偏移，或者：
- 从 Linux 系统内用 `nandwrite /dev/mtd1`
- 或研究 CFE 是否支持带偏移的写

#### 2.5 切换启动

```bash
CFE> c                    # 进 boot line 修改
Boot image (0=latest,1=previous) : 1    # 改为 1
# 保存退出
CFE> reset
```

### 阶段 3：GPON 验证（3 天）

启动 OpenWrt 后：

```bash
# 1. 检查模块加载
lsmod | grep -E "gpon|rdpa|bdmf"

# 2. 检查 GPON 状态
cqct_ponstat
cat /proc/ploam/status

# 3. 检查光口
ip link show gpon0
ifconfig gpon0

# 4. 检查 PON 注册
cat /proc/omci/status
```

**如果 GPON 没起来**：
- 检查 `/lib/modules/4.1.51/modules.dep` 是否完整
- 检查依赖模块加载顺序
- 检查 `/etc/init.d/bcm-base-drivers.sh` 是否执行

### 阶段 4：反制运营商（1 周）

在 OpenWrt 里做：

| 手段 | 具体操作 |
|---|---|
| 删 TR069 | `uci delete network.tr069` 或删 psi 里的连接 |
| 改 ACS | 改 `/data/psi` 里的 ACS URL |
| 自建 DNS | `opkg install adguardhome` |
| 关 SNMP | `opkg remove snmpd` |
| 自定 PPPoE | `uci set network.wan.username=...` |
| 防火墙 | `fw4` 自定义规则 |

---

## 四、关键技术难点清单

| # | 难点 | 难度 | 对策 |
|---|---|---|---|
| 1 | **CFE 镜像格式** | 🔴 高 | 分析原厂 mtd0 头部 + `force` 命令 |
| 2 | **写 flash 偏移** | 🔴 高 | CFE `w` 只能写 0x0，需从 Linux 内写 |
| 3 | rootfs 与 4.1.51 兼容 | 🟡 中 | 用 18.06，测试 libc 依赖 |
| 4 | 原厂工具依赖 glibc | 🟡 中 | 复制原厂 /lib 的 .so |
| 5 | modules.dep 生成 | 🟢 低 | 从原厂复制 |
| 6 | 启动脚本移植 | 🟡 中 | 逐个分析依赖 |
| 7 | UBI 卷挂载 | 🟡 中 | 保留原厂 mount 脚本 |

### 难点 1 详细：CFE 镜像格式

从原厂 mtd0 前 256 字节分析（已有 mtd0_rootfs.bin）：
```python
# 分析 CFE header
d = open('mtd0_rootfs.bin','rb').read(512)
print(d[:64].hex(' '))
```

BCM963xx 的 header 通常在偏移 0，magic 是 `0x0000000f` 或 tag。

### 难点 2 详细：写 flash 偏移

**CFE 的限制**：`w` 命令写"whole image start from beginning of the flash"（从 0x0 开始）—— 这会覆盖 CFE！

**解决方案**：
```
方案 A：先启动原厂系统，从 Linux 内写
  nandwrite -p /dev/mtd1 openwrt.bin

方案 B：用 CFE 的 loadb + go 加载一个小的 flash 写入程序
  go 到内存后执行我写的 dd 程序

方案 C：研究 CFE 是否有隐藏的偏移写命令
```

**方案 A 最简单：原厂系统能启动，从里面写 mtd1。**

---

## 五、最安全的实施顺序

```
Step 1: 原厂系统跑起来（正常）
Step 2: 从 Linux 内 dd 备份 mtd0/mtd1（已做）
Step 3: 从 Linux 内 nandwrite 写入 OpenWrt 到 mtd1
Step 4: CFE 切 Boot image = 1
Step 5: 重启，看 OpenWrt 是否起来
Step 6: 失败 → CFE 切回 0，原厂系统恢复
Step 7: 成功 → GPON 验证
```

**这个流程零风险**：任何一步失败都能切回原厂。

---

## 六、与 LXC 方案的对比

| 维度 | LXC 容器 | **原生 OpenWrt** |
|---|---|---|
| 系统性质 | 容器（非原生） | ✅ 原生 |
| 启动方式 | 原厂系统内起容器 | ✅ 独立启动 |
| GPON | ✅ 正常 | ✅ 正常 |
| OpenWrt 完整性 | 用户态 | ✅ **完整系统** |
| opkg | ✅ | ✅ |
| LuCI | ✅ | ✅ |
| 内核控制 | 无 | 有（4.1.51） |
| 反制运营商 | ✅ | ✅ |
| 风险 | 零 | 中（有备份可回滚） |
| 时间 | 1-2 天 | 2-4 周 |

**结论：原生 OpenWrt 是正确目标，LXC 只是快速验证的手段。**

---

## 七、立即行动

### 本周
1. ⬜ 分析 mtd0_rootfs.bin 的 CFE header 格式
2. ⬜ 下载 OpenWrt 18.06 ImageBuilder
3. ⬜ 构建第一个 aarch64 rootfs
4. ⬜ 验证 rootfs 能在 qemu 里跑起来

### 下周
5. ⬜ 把原厂模块 + 启动脚本集成进 rootfs
6. ⬜ 构造 CFE 格式镜像
7. ⬜ 用 `go` 在内存测试（零风险）
8. ⬜ 写入 mtd1 测试

### 第 3-4 周
9. ⬜ GPON 验证
10. ⬜ 网络配置
11. ⬜ 反制运营商

---

## 八、关键前提检查

**必须确认（决定成败）：**

```bash
# 1. OpenWrt rootfs 能否在原厂内核上运行
#    → 在 LXC 里先试（1天能验证）

# 2. 原厂 GPON 工具依赖哪些库
ldd /sbin/cqct_ponstat    # 需要原厂环境的 ldd
ldd /bin/gponctl

# 3. CFE 的镜像格式
#    → 分析 mtd0 头部

# 4. 能否从 Linux 写 mtd1
#    → 现在就能测：nandwrite -p /dev/mtd1 /dev/zero (危险，先备份)
```

**第 1 项用 LXC 验证是有意义的——不是最终方案，而是快速验证"OpenWrt 用户态能否跑在原厂内核上"。这个结论决定原生方案是否可行。**
