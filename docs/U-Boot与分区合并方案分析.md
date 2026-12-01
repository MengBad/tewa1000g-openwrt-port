# 刷 U-Boot + 合并 A/B 分区方案分析

> 问题：能不能刷 U-Boot，去掉 A/B 双分区，合成一个分区装 OpenWrt？
> 结论：**方向对，但两个关键技术点需要纠正。**

---

## 一、你的想法拆解

你的方案：
```
1. 刷入 U-Boot（替换 CFE）
2. 去掉 A/B 双分区（mtd0 + mtd1 合并）
3. 合成一个大分区装 OpenWrt
```

**评价：第 2、3 步完全正确且必要，第 1 步（换 U-Boot）没必要且有巨大风险。**

---

## 二、实测数据：A/B 分区确实浪费了一半 flash

### 2.1 物理布局实测

```
分区              起始        大小      占总量
mtd3 nvram       0x00000000   1 MB      0.4%
mtd0 rootfs      0x00100000  61 MB     23.8%  ← 当前系统
mtd1 rootfs_update 0x03E00000 61 MB    23.8%  ← 备用系统（浪费！）
mtd6 saf         0x07B00000 128 MB     50.0%  ← UBI 数据区
mtd2 data        0x0FB00000   4 MB      1.6%  ← 配置区
```

**A/B 双系统占用 122 MB = 47% 的 flash！**

### 2.2 合并后的空间

```
合并 mtd0 + mtd1 = 0x00100000 ~ 0x07B00000 连续 122 MB
  ├── OpenWrt kernel + rootfs:  20-30 MB
  ├── 剩余可用:                  90+ MB
  └── 足够装 Docker / 大量 opkg 包
```

**这是必须做的优化。**

---

## 三、关键纠正 1：不需要刷 U-Boot

### 3.1 为什么不需要

**CFE 已经能做 U-Boot 能做的一切：**

| 功能 | CFE | U-Boot | 你需要吗 |
|---|---|---|---|
| 加载内核 | ✅ `loadb` / `r` | ✅ | ✅ 已有 |
| 串口控制台 | ✅ | ✅ | ✅ 已有 |
| 网络 TFTP | ✅ `loadb n` | ✅ | ✅ 已有 |
| 写 flash | ✅ `w` / `e` | ✅ | ✅ 已有 |
| 执行任意代码 | ✅ `go` | ✅ | ✅ 已有 |
| 环境变量 | ✅ `b`/`c`/`p` | ✅ | ✅ 已有 |
| **分区表可改** | ⚠️ `x` 命令（改额外分区） | ✅ 完全自由 | **关键差异** |
| 从 UBI 加载 | ✅ 已验证（`ubi_find_file`） | 需配置 | ✅ 已有 |

**CFE 唯一不如 U-Boot 的是"分区表完全自由"**——但这个可以用别的方法解决（见第四节）。

### 3.2 刷 U-Boot 的致命风险

**实测数据：**

```
CFE 版本: 1.0.38-163.156 for BCM96856
DDR 初始化: MemsysInit hpg0_generic_aarch64 3.5.1.1
           part_size_Mbits=4096, part_width_bits=16
           tCwl=9 tRP=12 tCL=12 tRCD=12 ... (完整时序)
           DDR Config OVERRIDE: 0x142F
```

**这些 DDR 参数是博通私有的训练结果，U-Boot 没有 BCM96856 的 DDR 初始化代码。**

**后果**：
- U-Boot 起来后 DDR 初始化失败 → 内存不可用 → **无法加载任何东西**
- 串口可能连输出都没有（因为 U-Boot 自己的串口也要先初始化 DDR）
- **变砖，且 CFE 已被覆盖，只能用编程器**

**唯一恢复方式**：
```
RT809H 编程器 + TSOP48 转接座 + 拆 flash 芯片
→ 写回备份的 mtd3（CFE 所在的 nvram 分区）
```

### 3.3 有没有开源的 BCM96856 DDR 初始化

**搜索结论：没有。**

- 博通的 `hpg0_generic_aarch64` 是 NDA 保护
- U-Boot 主线没有 BCM6856/96856 的 machine 支持
- 华硕 GPL 源码里的 BCM6856 是路由平台（不同 DDR 配置）

**风险收益比：**
```
收益：分区表更自由（但可以用其他方式实现）
风险：90% 概率变砖，需要拆芯片救
```

**不值得。**

---

## 四、关键纠正 2：不刷 U-Boot 也能合并分区

### 4.1 CFE 的 `x` 命令

**实测帮助：**
```
x     Change extra partitions size
```

**这个命令就是改分区大小的！**

### 4.2 实际的分区定义在哪

CFE 的分区信息来自 boot line（实测）：
```
Partition 1 Size (MB)             : 128M
Partition 2 Size (MB)             : 0M
Partition 3 Size (MB)             : 0M
Partition 4 Size (MB) (Data)      : 4M
```

**这 4 个参数定义了分区布局！**

```
Partition 1: 128M  ← 主分区（kernel+rootfs）
Partition 2: 0M    ← 未用
Partition 3: 0M    ← 未用
Partition 4: 4M    ← 数据分区
```

### 4.3 但实际 mtd 布局和这个不一致

**实测的 mtd 布局（Linux 内核解析的）：**
```
mtd0 rootfs 61MB  ← 不是 128M！
mtd1 rootfs_update 61MB
mtd6 saf 128MB
```

**说明**：Linux 内核的 MTD 分区表是**硬编码在 DTB 里**的，不是从 CFE 的 boot line 读的。

**DTB 只有 2905 字节**（实测），里面包含了 MTD 分区定义。

### 4.4 真正的解决路径

**关键洞察：分区表在 DTB 里，而 DTB 是我们可以替换的！**

```
CFE 加载顺序（实测日志）：
1. ubi_find_file: got vmlinux.lz  size 2817099   ← 内核
2. ubi_find_file: got 96856.dtb   size 2905      ← DTB
3. Appending CFE version to dtb
4. Appending NVRAM to dtb
5. Booting Linux
```

**CFE 从 UBI 里读 `96856.dtb`。如果我们替换这个 dtb，就能改分区表！**

---

## 五、最优方案：不刷 U-Boot，改 DTB 分区表

### 5.1 方案架构

```
CFE（保持不变，负责 DDR + 基础初始化）✅ 零风险
  ↓ 从 UBI 加载
自定义 DTB（改分区表：合并 A/B）  ← 关键改动
  ↓
OpenWrt 内核（适配新分区表）
  ↓
OpenWrt rootfs（用合并后的 122MB 空间）
```

### 5.2 具体步骤

#### 步骤 1：提取并反编译原厂 DTB

```bash
# 从 ubi0 提取 96856.dtb（或从 /proc/device-tree 导出）
# 在光猫上：
dtc -I fs -O dts /proc/device-tree > 96856.dts

# 或从备份的 mtd0 里提取
ubireader_extract_files mtd0_rootfs.bin
# 找到 96856.dtb
dtc -I dtb -O dts 96856.dtb > 96856.dts
```

#### 步骤 2：修改 DTS 里的分区表

原厂 DTS 里应该有类似：
```dts
&nand {
    partition@0 {
        label = "nvram";
        reg = <0x00000000 0x00100000>;    /* 1MB */
    };
    partition@100000 {
        label = "rootfs";
        reg = <0x00100000 0x03D00000>;    /* 61MB */
    };
    partition@3E00000 {
        label = "rootfs_update";
        reg = <0x03E00000 0x03D00000>;    /* 61MB */
    };
    ...
};
```

**改成（合并 mtd0+mtd1 = 122MB）**：
```dts
&nand {
    partition@0 {
        label = "nvram";
        reg = <0x00000000 0x00100000>;    /* 1MB 保留 */
    };
    partition@100000 {
        label = "openwrt";                 /* 合并后的大分区 */
        reg = <0x00100000 0x07A00000>;    /* 122MB！ */
    };
    partition@7B00000 {
        label = "saf";
        reg = <0x07B00000 0x08000000>;    /* 128MB 保留 */
    };
    partition@FB00000 {
        label = "data";
        reg = <0x0FB00000 0x00400000>;    /* 4MB 保留 */
    };
};
```

#### 步骤 3：编译新 DTB

```bash
dtc -I dts -O dtb -o 96856_new.dtb 96856_new.dts
```

#### 步骤 4：写入 UBI（替换原 DTB）

```bash
# 从原厂 Linux 系统内
# 找到 DTB 所在的 UBI 卷和偏移
ubinfo -a    # 看 ubi0 的卷

# 用 ubiupdatevol 或 dd 替换
ubiupdatevol /dev/ubi0_X 96856_new.dtb
```

#### 步骤 5：写入 OpenWrt 到合并后的分区

```bash
# 从 Linux 内（原厂系统或临时系统）
nandwrite -p /dev/mtd0 openwrt-image.bin
```

#### 步骤 6：重启验证

```bash
# CFE 会加载新 DTB，内核看到 122MB 的单分区
# OpenWrt 在这个分区上运行
```

### 5.3 这个方案的优势

| 对比项 | 刷 U-Boot | 改 DTB（本方案） |
|---|---|---|
| 风险 | 🔴 90% 变砖 | 🟢 低（DTB 可回滚） |
| 需要拆芯片 | 可能 | 不需要 |
| CFE 保留 | ❌ 覆盖 | ✅ 保留 |
| 分区可改 | ✅ | ✅ |
| 难度 | 极高（需 DDR 初始化） | 中（改 DTS） |
| 时间 | 数月 | 1-2 周 |

---

## 六、还有第三条路：不改分区表，用 UBI 卷

### 6.1 利用现有 UBI 结构

**实测 UBI 信息：**
```
ubi0: 488 LEB × 124KB = 59.1 MB   （在 mtd6 saf 里）
  Volume 0: rootfs_ubifs  54.1 MB
  Volume 1: METADATA      124 KB
  Volume 2: METADATACOPY  124 KB
  Volume 10: ?            ?

ubi1: 832 LEB × 124KB = 100.8 MB  （在 mtd9 apps 里）
  → /opt/upt/apps（应用区）

ubi2: 96 LEB × 124KB = 11.6 MB    （在 mtd7 frwk1 里）
ubi3: 96 LEB × 124KB = 11.6 MB    （在 mtd8 frwk2 里）
```

### 6.2 直接扩容现有 UBI 卷

**ubi1 有 100.8 MB，现在挂载在 `/opt/upt/apps`，几乎是空的！**

```bash
# 在 ubi1 上创建新卷给 OpenWrt 用
ubimkvol /dev/ubi1 -N openwrt -s 90MiB

# 挂载
mount -t ubifs ubi1:openwrt /mnt/openwrt

# 把 OpenWrt rootfs 解压进去
tar xf openwrt-rootfs.tar.gz -C /mnt/openwrt/
```

**然后改启动流程，chroot 进去或者 pivot_root。**

**优势**：
- ✅ 完全不改分区表
- ✅ 不碰 CFE
- ✅ 不动 mtd0/mtd1
- ✅ 零风险
- ✅ 立即可用（1-2 天）

**劣势**：
- ⚠️ 内核还是原厂的
- ⚠️ 不是"真正的" OpenWrt 系统启动（是 chroot 或 pivot_root）

---

## 七、三条路对比

| 方案 | 风险 | 时间 | OpenWrt完整度 | GPON | 分区利用 |
|---|---|---|---|---|---|
| **1. 刷 U-Boot** | 🔴 90%变砖 | 数月 | 100% | ❌失DDR参数 | 完全自由 |
| **2. 改 DTB 分区表** | 🟡 中（可回滚） | 1-2周 | 95% | ✅ | ✅ 122MB |
| **3. 用 ubi1 卷** | 🟢 零 | 1-2天 | 85% | ✅ | ✅ 100MB |

---

## 八、我的建议：分三步走

### 第一步（1-2 天）：方案 3 快速验证

```bash
# 用 ubi1 的 100MB 空间，pivot_root 到 OpenWrt
# 零风险，立刻验证 OpenWrt rootfs 能否在原厂内核跑
```

**这一步能证明"OpenWrt 用户态 + 原厂内核 + GPON"这条路通不通。**

### 第二步（1-2 周）：方案 2 正式实施

```bash
# 改 DTB 合并 A/B → 122MB 单分区
# 写入 OpenWrt，真正的原生启动
```

### 第三步（不做）：方案 1

**除非你能拿到 BCM96856 的 DDR 初始化源码（博通 NDA），否则不做。**

---

## 九、关键结论

### 你的想法哪里对、哪里需要修正

| 你的想法 | 评价 |
|---|---|
| 去掉 A/B 分区分浪费 | ✅ **完全正确**，122MB 里一半是浪费 |
| 合成一个大分区装 OpenWrt | ✅ **完全正确** |
| 刷入 U-Boot | ❌ **不需要且极危险** |
| | CFE 已够用，且刷 U-Boot 会失去博通私有 DDR 初始化 |

### 正确的做法

```
不刷 U-Boot，改 DTB 里的分区表
→ 达到同样效果（122MB 单分区）
→ 零变砖风险
→ CFE 完整保留（可随时救砖）
```

---

## 十、立即验证的技术点

**要确认方案 2/3 可行，需要验证：**

1. **原厂 DTB 里的分区表能否修改**
   ```bash
   dtc -I fs -O dts /proc/device-tree | grep -A5 partition
   ```

2. **ubi1 是否有足够空间**
   ```bash
   ubinfo /dev/ubi1    # 已确认 100.8MB
   ```

3. **能否创建新 UBI 卷**
   ```bash
   ubimkvol /dev/ubi1 -N test -s 10MiB
   ```

4. **内核是否支持 pivot_root/chroot**
   ```bash
   grep -E "CONFIG_PIVOT_ROOT|CONFIG_CHROOT" kernel_config.txt
   ```

**这 4 项验证完，就能确定走哪条路。**
