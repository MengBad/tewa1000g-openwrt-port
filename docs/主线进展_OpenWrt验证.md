# OpenWrt 原生方案主线进展（2026-12-02）

## 一、决定性验证：兼容性 ✅

**OpenWrt 18.06.9 armvirt/64 rootfs 能在原厂 4.1.51 内核上运行。**

验证方法：
```
FTP 上传 openwrt-18.06.9-armvirt-64-default-rootfs.tar.gz (2,065,234B) → /var/owrt.tgz
tar xzf → /var/lxc-test/rootfs/
lxc-execute -n owrt-test -- /bin/busybox echo LXC_OPENWRT_WORKS
→ LXC_OPENWRT_WORKS
lxc-execute -n owrt-test2 -- /bin/sh -c "uname -a"
→ Linux 127.0.0.1 4.1.51 ... aarch64
```

rootfs 内容验证：
- `/etc/banner`: OpenWrt 18.06.9, r8077-7cbbab7246 ✅
- `/etc/os-release`: ID=openwrt, VERSION=18.06.9 ✅
- `/bin/busybox`, `/sbin/init` 存在 ✅

**结论**：原生 OpenWrt 方案可行，无需换内核（原厂 4.1.51 直接跑 OpenWrt 用户态）。

## 二、设备访问能力（已验证）

| 能力 | 状态 | 方法 |
|---|---|---|
| root shell | ✅ | telnet root/admin + `;`（虽然报语法错但 UID 变 0） |
| telnet 用户 | root（UID 0 after `;`） | Web 8080 telandftpcfg.cmd 配置 |
| FTP 上传任意路径 | ✅ | `STOR /var/filename`（支持绝对路径） |
| FTP 读取 | 仅 /mnt | `cwd /mnt; RETR filename`（需先 cp 到 /mnt） |
| mtd 设备 | ✅ 可读写 | `/dev/mtd1`, `/dev/mtdblock1` root:root 600 |
| dd | ✅ | busybox dd 可用 |
| 内存 | 456MB (275MB free) | /var 是 224MB tmpfs |
| LXC | ✅ 完整工具集 | /bin/lxc-* + /sbin/init.lxc |

## 三、存储架构（关键澄清）

**不是纯 UBI rootfs，是 squashfs + UBI 混合：**

```
/dev/root  = squashfs (ro)  ← 内核外挂的只读根
ubi0 (mtd10, 59MB):
  - rootfs_ubifs (54MB, dynamic)   ← 实际文件系统
  - METADATA (124KB)
  - METADATACOPY (124KB)
  - filestruct_full.bin (4MB, static)
ubi1 (mtd9, 100MB): apps → /opt/upt/apps
ubi2 (mtd7, 11MB):  frwk1
ubi3 (mtd8, 11MB):  frwk2 → /opt/upt/framework (squashfs ro)
```

**CFE 启动镜像 mtd4/mtd0 头部都是 UBI# magic** —— 说明 CFE 加载的是 UBI 格式的镜像，不是老式 bcm963xx_fs_kernel 裸格式。

## 四、下一步选项

### 选项 A：LXC 长期运行（最快，已验证可行）
- 在设备 /var 跑 OpenWrt LXC 容器
- 用 lxc-execute 已验证
- 需解决 init.lxc 动态库依赖
- 优点：零风险，不动 flash
- 缺点：非原生启动

### 选项 B：构造 UBI 镜像写 A/B 分区
- 用 ubinize 构造含 OpenWrt rootfs 的 UBI 镜像
- 写入 mtd1 (rootfs_update)
- CFE 切 Boot image=1
- 失败切回 0
- 需解决：CFE 能否直接引导 UBI rootfs

### 选项 C：先解决 init.lxc 依赖，完整 LXC 启动
- 复制原厂 /lib 的 .so 到 OpenWrt rootfs
- lxc-start 完整启动 OpenWrt init
- 这是选项 A 的完善版

## 五、关键文件

- `openwrt/openwrt-18.06.9-armvirt-64-default-rootfs.tar.gz` (本机)
- 设备上: `/var/owrt.tgz`, `/var/lxc-test/rootfs/`

---

## 六、B 方案（写 A/B 分区）实测进展

### 已完成
1. ✅ OpenWrt rootfs 兼容性验证通过（LXC）
2. ✅ root 权限 + mtd 设备可写 + FTP 绝对路径写入
3. ✅ 完整 UBI 布局解析
4. ✅ rootfs 已传设备 /var

### 卡点：CFE 引导镜像格式

```
mtd4 (image) 和 mtd5 (image_update) 是 CFE 实际引导的镜像分区
mtd4/mtd0 头部都是 UBI# magic（Broadcom 定制 UBI）
```

要从 Linux 内读 mtd4 失败（dd 返回空）——可能 mtd4 有读保护。

### 前置条件（需先解决）
1. 搞清楚 CFE 加载 mtd4 时的镜像结构：kernel 在哪个偏移、rootfs UBI 怎么组织
2. 构造 CFE 可识别的镜像（kernel + OpenWrt squashfs/UBIFS）
3. 用 CFE loadb + go 零风险内存测试
4. 成功后写 mtd1/mtd5，CFE 切 Boot image

### 风险
- 写错 mtd1/mtd5 会导致无法启动
- 必须先用 `go` 内存测试
- 原厂 mtd0/mtd4 备份完好（383MB），可恢复

### 关键结论
B 方案理论可行，但**不是简单替换 rootfs**：
- 原厂是 kernel(在 mtd4 image) + squashfs(只读) + UBI(数据)
- OpenWrt rootfs 需要能作为 CFE 引导的根文件系统
- 需要构造完整的 CFE 镜像，不是只换 rootfs

### 建议
先用选项 C（完整 LXC 启动）验证 OpenWrt 用户态完整性，
再决定是否投入 B 方案的镜像构造工作。

---

## 七、CFE 镜像格式逆向（突破性进展）

### mtd4/mtd5 (image/image_update) 结构

CFE 引导镜像 = **UBI 容器**，卷布局：
```
vol 1,2 : UBI layout (PEB0, PEB1)
vol 10  : 数据卷，PEB4 起 12 个 PEB
```

vol10 内的文件容器（Broadcom 定制格式，PEB4 起始）：
```
PEB4: 96856.dtb (设备树)
      - header: size 0xb73, 文件类型 0x12
      - 内含: Broadcom-v8A, cpus/cortex-a53, memory, reserved-memory,
              nand-bcm63xx, brcm96xxx-wdt, chosen(pcie_bus_safe)
PEB5+: aarch64 代码 (cferam.000 内容, kernel/loader)
```

卷表（block1, PEB1+2048）实测：
```
"committed"       - UBI 卷表标记
"cferam.000"      - kernel + ramdisk 卷
"squash"          - squashfs rootfs 卷
```

CFE 加载日志印证：
```
ubi_find_file: got 96856.dtb size 2905
```

### UBI 头格式（Broadcom 定制）

```
EC header  (PEB+0):    "UBI#" (0x55424923 BE), version=1, ec, crc
VID header (PEB+2048): "UBI!" (0x55424921 BE), version=1,
                       vol_id(+8 BE), lnum(+12 BE), ...
```

### 关键结论

**CFE 能识别 UBI 并按文件名加载文件**（ubi_find_file）。
所以理论上的 B 方案：
1. 保留 96856.dtb + cferam.000 (kernel)
2. 用 OpenWrt squashfs 替换 squash 卷
3. 重建 UBI 写入 mtd1/mtd5
4. CFE 切 image=1

### 未完成的构造步骤

- 提取原厂 squash 卷的完整内容和边界
- 用 mksquashfs 构造 OpenWrt squashfs
- 重建 Broadcom UBI 容器（需 ubinize 或自定义工具）
- 内存测试 (loadb + go) 后再写 flash

### 数据文件

- `mtd4_2m.bin` : mtd4 前 2MB dump
- `mtd4_blk1.bin` : 卷表区
- `mtd4_head.bin` : 头部
