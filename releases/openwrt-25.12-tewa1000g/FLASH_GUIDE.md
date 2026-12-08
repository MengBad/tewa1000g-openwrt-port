# TEWA-1000G OpenWrt 25.12 社区刷机手册（免串口 · 双槽 · 可回退）

设备：天邑 TEWA-1000G（Broadcom BCM6856，ARM64 Cortex-A53，256 MiB NAND，512 MiB DDR）
固件：OpenWrt 25.12-SNAPSHOT，Linux 6.12.120，包管理器 **apk**

> **本手册假设引导由原厂 CFE 完成。** 原厂 CFE 不认 OpenWrt 的标准
> `bcm4908img` 容器，只认它自己的 `filestruct_full.bin` 静态 UBI 卷。
> 本项目产出的 `*-cfe.ubi.bin` 就是按原厂格式复刻的镜像。
>
> **先读这一句**：本流程全程只写 `mtd1`（`rootfs_update`，备用槽），
> 原厂 `mtd2`（`rootfs`）**一个字节都不动**。所以最坏情况也只是设备停在
> CFE 提示符 —— 敲 `c` 把 Boot image 改回 `1` 就回原厂，不会变砖。
>
> **但有一个必须说清楚的事实**：切换启动槽这一步仍然**需要串口**。
> 详见第 2.4 节。免串口能做到的是「写入」和「升级」，不是「切槽」。

---

## 0. 术语与分区表

| 分区 | 起始 | 大小 | 用途 | 本项目策略 |
|---|---|---|---|---|
| `nvram` (mtd0) | `0x00000000` | 1 MiB | CFE 板级参数（MAC、无线校准等） | **只读，永不写入** |
| `rootfs_update` (mtd1) | `0x00100000` | 61 MiB | 备用固件槽（B 槽） | **唯一可写** |
| `rootfs` (mtd2) | `0x03e00000` | 61 MiB | 原厂主固件槽（A 槽） | **只读，回退底座** |
| `saf` (mtd3) | `0x07b00000` | 128 MiB | 厂商保留 | **不动** |
| `data` (mtd4) | `0x0fb00000` | 4 MiB | 厂商数据 | **不动** |

`rootfs` 与 `rootfs_update` 互为备份，所以刷机永远只动其中一个 —— 另一个就是你的救砖底牌。

**槽位与 CFE `Boot image` 的对应关系（本板实测）：**

| Boot image | 从哪个分区启动 | 说明 |
|---|---|---|
| `0` | mtd1 `rootfs_update` | OpenWrt |
| `1` | mtd2 `rootfs` | 原厂固件 |

出厂默认 `Boot image = 1`（原厂）。

---

## 1. 准备工作

### 1.1 硬件

- 一根网线，直连光猫任意 LAN 口
- 电脑有线网卡设为静态 IP **`192.168.1.2 / 255.255.255.0`**（不填网关）
- （切槽时）USB-TTL 串口线，115200 8N1，3.3V 电平

### 1.2 拿 root shell（免串口）

原厂固件开着 telnet。在电脑上：

```bash
telnet 192.168.1.1
```

```
Login: root
Password: admin
```

登录后拿到的是 `$` 提示符，uid 是 100，**没有写 Flash 的权限**。提权方法：

```
$ ;
sh: syntax error: unexpected ";"
$ echo $USER
root
```

那个语法错误是**预期的**。原厂 telnetd 前面挂了一层指令过滤器，遇到非法语法
`;` 时异常退出但**不回退权限上下文**，之后所有命令以 `uid=0` 执行。
自己确认一下：

```bash
cat /proc/self/status | grep -E 'Uid|CapEff'
# 应看到 Uid:	0	0	0	0
#        CapEff:	0000003fffffffff
```

> 这一步是实机验证过的。如果 `Uid` 还是 100，说明固件版本不同，本手册的免串口
> 写入路径不适用 —— 那种情况下只能走串口 TFTP。

### 1.3 把镜像传上去

原厂 `/mnt` 只有 16 KB，传不了 12.5 MB 的镜像。用 `/var`（224 MB tmpfs）：

```bash
# 电脑侧：在 releases 目录起一个 HTTP 服务
python -m http.server 8000

# 光猫侧（提权后的 shell）
cd /var
wget -O owrt.ubi.bin http://192.168.1.2:8000/openwrt-bcm4908-generic-tianyi_tewa-1000g-cfe.ubi.bin
ls -l owrt.ubi.bin
# 应该是 13107200 字节
```

### 1.4 校验镜像完整性

**不要只看文件大小。** 从 `MANIFEST.txt` 或 `sha256sums` 取期望值：

```bash
# 电脑侧
sha256sum openwrt-bcm4908-generic-tianyi_tewa-1000g-cfe.ubi.bin

# 光猫侧
sha256sum /var/owrt.ubi.bin
```

两个值必须逐字符相同。

---

## 2. 一键安装（写入 B 槽）

本节用仓库里的 `scripts/community_install/` 脚本族。**所有脚本默认干跑**，
不加 `--yes-i-understand` 绝不会写任何东西。

> 脚本是给**设备上的 shell** 用的（需要 `/proc/mtd`、`/dev/mtd*`、`ubiformat`）。
> 把 `scripts/community_install/` 整个目录传到光猫 `/var` 下再跑：
>
> ```bash
> cd /var
> wget -O ci.tar http://192.168.1.2:8000/community_install.tar
> mkdir -p ci && tar xf ci.tar -C ci && cd ci
> chmod +x *.sh
> ```

### 2.1 第一步：写前体检（只读，零风险）

```bash
./preflight_check.sh --image /var/owrt.ubi.bin --expect-sha256 <MANIFEST里的sha256>
```

它会检查 5 件事，任何一项失败都 `exit 1`：

1. 目标槽确实是 `mtd1` / `rootfs_update` / `0x00100000` / 61 MiB
2. 当前**不是**从 mtd1 运行（否则就是自我擦除）
3. 镜像 sha256 三方一致（本地 / 设备 / MANIFEST）
4. 设备剩余空间够用
5. 原厂槽 mtd2 完好（名字、大小、`UBI#` 魔数）

输出长这样：

```
[preflight] ================================================================
[preflight]  M4 写前体检 preflight_check.sh v1.0.0
[preflight]  目标槽: /dev/mtd1 (rootfs_update) offset=0x00100000 size=0x03d00000
[preflight]  模式  : DRY-RUN（不写任何 Flash）
[preflight] ================================================================
[preflight] OK   目标槽确认：/dev/mtd1 = rootfs_update @ 0x00100000 size 03d00000 erase 00020000
[preflight] OK   目标设备通过黑名单校验：/dev/mtd1
[preflight] 当前运行槽判定：stock
[preflight] OK   当前运行槽是 mtd2(rootfs) 原厂槽，mtd1 为非活跃槽，可安全写入
[preflight] OK   镜像存在：/var/owrt.ubi.bin（13107200 B = 12.50 MiB）
[preflight] OK   镜像未超过槽位上限（13107200 <= 63963136）
[preflight] OK   镜像 UBI# 魔数正确（55424923）
[preflight] 本地 sha256 : 1b8fe837962c5debc173f7b858cef18bed9e073ccb9f6e2870ef3207c285b128
[preflight] 设备 sha256 : 1b8fe837962c5debc173f7b858cef18bed9e073ccb9f6e2870ef3207c285b128
[preflight] OK   本地 / 设备端 sha256 100% 一致
[preflight] OK   sha256 与期望值（MANIFEST / sha256sums）一致
[preflight] OK   设备剩余空间充足（210.00 MiB）
[preflight] WARN Boot image 值：无法在 Linux 侧读取（原厂 nvram 工具缺失 / 无 /proc/nvram 视图）。切槽前请按文档用 CFE 或原厂 Telnet 确认。
[preflight] OK   原厂槽 mtd2 完好（rootfs @ 0x03e00000, UBI# 魔数正确）
[preflight] OK   工具可用：ubiformat
[preflight] OK   工具可用：ubiattach
[preflight] OK   工具可用：ubinfo
[preflight] ------------------------------------------------------------
[preflight] OK   preflight 全部检查通过
```

### 2.2 第二步：干跑看计划

```bash
./install_to_slot_b.sh --image /var/owrt.ubi.bin --expect-sha256 <MANIFEST里的sha256>
```

输出长这样（注意最后一行是 `[dry-run]`，什么都没写）：

```
[install] ================================================================
[install]  M4 写入 B 槽 install_to_slot_b.sh v1.0.0
[install]  目标槽: /dev/mtd1 (rootfs_update) offset=0x00100000 size=0x03d00000
[install]  模式  : DRY-RUN（不写任何 Flash）
[install] ================================================================
[install] OK   目标槽确认：/dev/mtd1 = rootfs_update @ 0x00100000 size 03d00000 erase 00020000
[install] OK   目标设备通过黑名单校验：/dev/mtd1
[install] 当前运行槽：stock
[install] OK   镜像：/var/owrt.ubi.bin（13107200 B = 12.50 MiB）
[install] OK   镜像 UBI# 魔数正确
[install] OK   设备端 sha256 与 MANIFEST 期望值一致
[install] OK   sha256 校验通过
[install] OK   mtd1 未被 UBI 附着，可直接 ubiformat
[install] OK   原厂槽 mtd2 完好（rootfs @ 0x03e00000, UBI# 魔数正确）
[install] OK   ubiformat 可用：/usr/sbin/ubiformat
[install] ------------------------------------------------------------
[install] 写入计划：
[install]   设备节点 : /dev/mtd1
[install]   分区名   : rootfs_update
[install]   物理偏移 : 0x00100000
[install]   槽位大小 : 0x03d00000 (61 MiB)
[install]   镜像     : /var/owrt.ubi.bin (13107200 B)
[install]   命令     : ubiformat /dev/mtd1 -f /var/owrt.ubi.bin -y
[install]   说明     : -y 保留坏块表与擦写计数，不裸 dd 整槽
[install] ------------------------------------------------------------
[install] [dry-run] 将执行: ubiformat /dev/mtd1 -f /var/owrt.ubi.bin -y
[install] [dry-run] 跳过写后回验
[install] ============================================================
[install] OK   B 槽写入流程结束（原厂 mtd2 全程未动）
```

**逐行读一遍，确认：**
- `设备节点` 是 `/dev/mtd1`
- `物理偏移` 是 `0x00100000`
- `命令` 里的 `-y` 在
- 没有任何一行提到 `mtd0` / `mtd2` / `mtd3` / `mtd4` 作为写入目标

### 2.3 第三步：真写

确认无误后加 `--yes-i-understand`：

```bash
./install_to_slot_b.sh \
  --image /var/owrt.ubi.bin \
  --expect-sha256 <MANIFEST里的sha256> \
  --yes-i-understand
```

写 12.5 MiB 大约 30~60 秒。脚本最后会做一次只读回验：

```
[install] OK   写后回验：mtd1 头 4 字节 = 55424923 (UBI#)
```

看到这一行才算写完。

### 2.4 第四步：切槽（**需要串口**）

```bash
./switch_slot.sh --to-update --method cfe-serial
```

它会打印一张逐项应答卡。你需要：

1. 串口终端连 `ttyS0`，115200 8N1，无流控，不发 BREAK
2. 断电再上电，看到 `*** Press 'ty' to stop auto run (N seconds) ***` 时立刻敲 `t` `y`
3. 看到 `CFE>` 后输入 `c`
4. 逐项回车，**只有 `Boot image (0=latest, 1=previous)` 这一项填 `0`**
5. 看到 `command status = 0` 后断电重启

> **为什么不免串口？** 因为切槽要改 CFE 的 NVRAM，而 NVRAM 在 `mtd0`（永久只读）。
> 本项目**没有证据**证明 Linux 侧可以安全地改写这一项。原厂确实自带 `nvram` 和
> `bcm_bootstate` 工具，但「Boot image 对应哪个 nvram 变量名」「写完 CFE 认不认」
> 这两个关键问题**都还没有实机验证**。所以本手册如实写明：**必须串口**。
> 想知道怎么帮忙验证，见 `docs/GPON_M4_Community_Install_Design.md` §3.2。

### 2.5 第五步：验证

重启后设备应该从 mtd1 启动 OpenWrt。串口应看到：

```
ubiblock0_0: created from ubi0:0(rootfs)
VFS: Mounted root (squashfs filesystem) readonly
```

登录方式（三选一）：

1. **Wi-Fi**：搜 `OpenWrt-TEWA1000G`（无密码），浏览器开 `http://192.168.1.1`
2. **有线**：接任意 LAN 口（`br-lan` 已桥接 `eth0`）
3. **串口**：`ttyS0` 115200 8N1

进 LuCI 后立刻改密码：

```sh
passwd
uci set wireless.tewa.key='your-password'
uci set wireless.tewa.encryption='psk2'
uci commit wireless && wifi reload
```

再确认自己确实跑在新槽上：

```sh
cat /sys/class/ubi/ubi0/mtd_num     # 期望 1
cat /proc/cmdline
```

---

## 3. 双槽 sysupgrade 升级（免串口）

**设备已经在跑 OpenWrt 之后**，后续升级不再需要串口。

### 3.1 关键规则：sysupgrade 写的是「你没在跑的那个槽」

| 你现在跑在 | sysupgrade 会写 | 后果 |
|---|---|---|
| mtd2（原厂） | mtd1（rootfs_update） | 正常，回退底座完好 |
| mtd1（OpenWrt） | mtd2（rootfs 原厂） | **覆盖你的回退底座** |

第二种情况是新手最容易踩的坑。仓库的 `sysupgrade_slot.sh` 默认**拒绝**这种情况，
必须显式 `--allow-stock-overwrite` 才放行。

### 3.2 用封装脚本升级（推荐）

```bash
# 干跑
./sysupgrade_slot.sh --image /tmp/owrt-new.ubi.bin --expect-sha256 <新镜像sha256>

# 真升级
./sysupgrade_slot.sh --image /tmp/owrt-new.ubi.bin --expect-sha256 <新镜像sha256> --yes-i-understand
```

它会额外挡掉三类错误：

- 文件名里带 `initramfs` 的纯 RAM 镜像（sysupgrade 吃不了）
- 头 4 字节不是 `UBI#` 的文件
- 无法判定当前运行槽时（干跑只告警，真升级直接拒绝）

### 3.3 直接用原生 sysupgrade

如果你清楚自己在做什么：

```sh
sysupgrade -v /tmp/owrt-new.ubi.bin      # 保留配置（rootfs_data 卷不动）
sysupgrade -n -v /tmp/owrt-new.ubi.bin   # 完全干净，丢弃 rootfs_data
```

sysupgrade 只会写 `rootfs_update`（`0x00100000..0x03d00000`）或
`rootfs`（`0x03e00000..0x07b00000`）中的一个槽位，另一个保持原样。
12.50 MiB 的镜像远小于 61 MiB 槽位。

---

## 4. 回切原厂（30 秒）

```bash
./rollback_to_stock.sh
```

它会先做只读体检（原厂槽 mtd2 是否完好、当前在哪个槽），然后打印一张操作卡。
实际操作只有三步：

1. 串口连上，断电重启，看到 `Press 'ty'` 时敲 `t` `y`
2. `CFE>` 下输入 `c`
3. `Boot image` 填 `1`，其余全部回车，`command status = 0` 后断电重启

**脚本自身耗时在 30 秒内**（体检 + 出卡），CFE 应答约 10 秒，
断电重启后 60~90 秒进原厂系统。

### 4.1 如果设备已经在跑 OpenWrt，想直接回原厂

同样是上面三步。因为 `Boot image` 改成 `1` 后 CFE 会从 mtd2 启动，
而 mtd2 从头到尾没被写过，所以原厂固件完好如初。

### 4.2 如果串口不在手边

设备断电重启后，如果 B 槽镜像坏了（比如升级失败），CFE 找不到可启动镜像，
会**自动落到 `CFE>` 提示符**。那时同样敲 `c` 改 `Boot image = 1` 即可。
这就是「B 槽刷坏也不会变砖」的根本原因。

---

## 5. 故障恢复（变砖自救）

### 5.1 分级：你到底有多糟

| 现象 | 严重程度 | 能不能救 |
|---|---|---|
| 能进 OpenWrt，但网络/Wi-Fi 不对 | 轻微 | 能，`sysupgrade` 或重刷 B 槽 |
| 进不去 OpenWrt，但串口能看到 `CFE>` | 轻 | 能，`c` 改 Boot image 回 1 |
| 串口能看到 CFE 但 `c` 后启动仍失败 | 中 | 能，先回 mtd2 再重刷 B 槽 |
| 串口完全无输出 | 重 | 需要硬件介入，见 5.5 |
| mtd2 也被写过 | 最重 | 见 5.5，且需要事先备份 |

**关键判据：`mtd2` 有没有被写过。** 只要没写过，前四档都能救。

### 5.2 一档：能进 OpenWrt，只是配置乱了

```sh
# 恢复出厂配置（保留固件，只清 rootfs_data）
firstboot -y && reboot
```

### 5.3 二档：进不去 OpenWrt，串口能进 CFE

```
CFE> c
   ... 逐项回车 ...
   Boot image (0=latest, 1=previous) : 1      <== 回原厂
   ... 逐项回车 ...
CFE> （看到 command status = 0 后断电重启）
```

重启后进原厂系统。这时你可以在原厂里重新走第 1、2 节把 B 槽刷好。

### 5.4 三档：原厂也进不去，但 CFE 还在

先确认分区表还在：

```
CFE> p
```

看 `Boot image` 的值，以及 `Partition 1 Size (MB)` 是不是 `128M`。
如果参数被改乱了，`c` 命令逐项改回来（**只改需要改的，其余回车**）。

如果 CFE 报 `*** CFERAM ABORT DETECTED ***` 然后掉到 `CFE>`，
说明 CFE-RAM 自身出过错但落到了 shell —— 这时 `c` 命令通常仍然可用。

### 5.5 四档：串口完全无输出（硬救砖）

这一档需要拆机，**有物理风险**，请先确认：

1. 电源、串口线、GND 都接对了（3.3V 电平，不是 5V）
2. 波特率是 115200 8N1，无流控
3. 换一根串口线试试

确认是设备真挂了之后，BCM6856 的 NAND 在板上，需要：

1. 串口接 `ttyS0`（115200）
2. 上电时短接 NAND 的 `CS`/`WP`（板上有测试点）阻止 CFE 从 Flash 启动
3. CFE 会进入"无 Flash"模式，此时用 `flash` 命令写回 `mtd4_full.bin`

> **这一步有物理风险。** 建议事先把 `mtd4_full.bin` 与 `owrt_v12_image.bin`
> 各存三份（本机、网盘、U 盘），再考虑动硬件。

### 5.6 预防：刷之前该备份什么

**最小可用备份 = mtd2 + mtd0（nvram）**，约 62 MiB：

```bash
# 在原厂 telnet 提权后的 shell 里
dd if=/dev/mtd2 of=/var/mtd2_rootfs.bin bs=131072
dd if=/dev/mtd0 of=/var/mtd0_nvram.bin bs=131072
# 然后用 wget 反向上传，或 ftp 拉回电脑
```

`mtd0`（nvram）里有 MAC 地址和无线校准参数，**丢了设备就废了**，务必单独备份。

---

## 6. 已知限制

| 项 | 状态 |
|---|---|
| 有线 `eth0` TX | 未打通（XRDP TX ring 初始化未完成，只能收不能发） |
| BCM4352 5 GHz | 内核报 `FOUND UNSUPPORTED PHY (Analog 12, Type 11 (AC), Revision 1)`，不可用 |
| 2.4 GHz (BCM43217) | **可用**，已在真机验证扫到 9 个周边 SSID |
| `reboot -f` | 可用，能稳定回到 CFE |
| GPON 光口 | `gpon-diag` 可枚举，数据面未验证 |
| `rootfs_data` 持久化 | 依赖 `rootfs`/`rootfs_update` 去 `read-only`，本轮已放开 |
| 免串口切槽 | **不可用**，必须串口（见第 2.4 节） |

---

## 7. 参考文件清单

| 文件 | 说明 |
|---|---|
| `openwrt-bcm4908-generic-tianyi_tewa-1000g-cfe.ubi.bin` | 正式 CFE 可启动镜像 |
| `openwrt-bcm4908-generic-tianyi_tewa-1000g-initramfs.bin` | 纯 RAM 验证镜像 |
| `bcm6856-tewa-1000g.dtb` | 设备树 |
| `packages/` | 全部 kmod 与用户包 + `packages.adb` 索引 |
| `MANIFEST.txt` / `sha256sums` | 所有文件的大小、MD5、SHA256 |
| `mtd4_full.bin` | 原厂 61 MiB 全镜像（回滚用） |
| `owrt_v12_image.bin` | 已验证良好状态（回滚用） |
| `../../scripts/community_install/` | 一键安装脚本族（见第 2 节） |
| `../../docs/GPON_M4_Community_Install_Design.md` | M4 设计文档与证据链 |

---

## 附录 A — 正式 UBI 镜像卷表（verify-ubi.py 实测，BAD=0）

镜像 `openwrt-bcm4908-generic-tianyi_tewa-1000g-cfe.ubi.bin`

```
size              13,107,200 bytes = 12.50 MiB = 100 PEB
PEB size          131072 (128 KiB)
VID header offset 2048   (aligned 2048)
data offset       4096
image_seq         0x04dcfb26   (与原厂 mtd4 一致)
erasesize / LEB   126976
```

| vol_id | 卷名 | PEB 数 | 类型 | 作用 |
|---|---|---|---|---|
| 0x0 | `rootfs` | 38 | dynamic | squashfs 根文件系统（ubiblock0_0） |
| 0x1 | `METADATA` | 1 | dynamic | CFE 目录卷（`committed` / `cferam.000` / `squash`） |
| 0x2 | `METADATACOPY` | 1 | dynamic | CFE 目录卷副本（与 0x1 逐字节相同） |
| 0x3 | `rootfs_data` | 1 | dynamic, `flags=0x01` | **autoresize**，首启格式化 UBIFS，配置与 `apk add` 结果持久化 |
| 0xa | `filestruct_full.bin` | 41 | **static** | CFE 引导 payload 容器 |
| 0x7fffefff | (布局卷) | 2 | internal | UBI vtbl，copy_flag=1/2 |

### filestruct_full.bin 内部 5 条记录

记录格式：`u32 total_len | u32 flags | u32 data_len | u32 tag_crc | name\0 | data | u32 image_crc`

- `tag_crc`   = CRC-32/reflected(poly 0xEDB88320, init 0xFFFFFFFF, **xorout 0**) over 头 12 字节
- `image_crc` = 同一算法 over `name\0 + data`

| 顺序 | 名称 | data 长度 | flags | 说明 |
|---|---|---|---|---|
| 1 | `96856.dtb` | 7,162 | 0x12 | 本机 DTS 编译产物（CFE 按文件名查找，故沿用原名） |
| 2 | `cferam.000` | 1,470,060 | 0x13 | 原厂第二阶段 loader（AArch64，未改动） |
| 3 | `vmlinux.lz` | 3,608,557 | 0x13 | 我们的 6.12.120 内核 v0.7（`BRCM` 头 + lzma_alone，MD5 `8fc8bf1d8798ae1248522c8ea2622aea`） |
| 4 | `image_ident` | 72 | 0x14 | `@(#) $imageversion: Tianyi_V1.0.2 $` ×2 |
| 5 | `image_version` | 14 | 0x16 | `Tianyi_V1.0.2\n` |

> CFE 从 `METADATA` 卷读到 `committed` / `cferam.000` / `squash` 三条目录项后，
> 到静态卷 `filestruct_full.bin` 按名取出 dtb、cferam、vmlinux.lz 并引导。
> 这与 OpenWrt 官方 `Build/bcm4908img` 的 JFFS2 bootfs 方案**不同**，故本机型使用
> 自定义 `Build/tianyi-cfe`（`scripts/tewa-cfe-pack.py`）打包。

---

## 附录 B — 纯 RAM 试跑（不写 Flash）

刷 Flash 前想先确认内核、DTS、驱动、Wi-Fi 都正常，用 initramfs 镜像：

```
CFE> ip -addr=192.168.1.10 -mask=255.255.255.0
CFE> r openwrt-bcm4908-generic-tianyi_tewa-1000g-initramfs.bin
CFE> go 0x10000000
```

- 镜像 27,817,992 B（26.53 MiB，v0.7）< CFE TFTP 的 32 MiB 上限。
- 该镜像内含完整 squashfs（`hsqs` @13,051,295）与 cpio trailer @26,534,028，
  启动后直接得到可用的 OpenWrt 运行环境，**所有改动都在 RAM 里，断电即复原**。
- 串口：`ttyS0` 115200 8N1；登录后 `ifconfig br-lan` 应为 `192.168.1.1`。

> 这一步**完全不写 Flash**，是零风险验证。强烈建议每次换新镜像都先跑一遍。

---

## 附录 C — 社区脚本族的离线自测

脚本族带一个只用于离线自测的环境变量 `GATE_ROOT_PREFIX`：
真机上它为空（所有路径就是真实绝对路径），PC 上指向一个假根目录就能跑完整流程。

```bash
# PC 侧（Linux/WSL）构造假环境
T=/tmp/m4test
mkdir -p "$T/root/proc" "$T/root/dev" "$T/root/sys/class/ubi/ubi0" "$T/bin" "$T/img"
printf 'mtd0: 00100000 00020000 "nvram"\n'        >  "$T/root/proc/mtd"
printf 'mtd1: 03d00000 00020000 "rootfs_update"\n' >> "$T/root/proc/mtd"
printf 'mtd2: 03d00000 00020000 "rootfs"\n'        >> "$T/root/proc/mtd"
printf 'UBI#' > "$T/root/dev/mtd1"; head -c 131072 /dev/zero >> "$T/root/dev/mtd1"
printf 'UBI#' > "$T/root/dev/mtd2"; head -c 131072 /dev/zero >> "$T/root/dev/mtd2"
echo 2 > "$T/root/sys/class/ubi/ubi0/mtd_num"
printf 'UBI#' > "$T/img/tewa.ubi.bin"; head -c 13107196 /dev/zero >> "$T/img/tewa.ubi.bin"
for t in ubiformat ubidetach ubiattach ubinfo; do
  printf '#!/bin/sh\necho "[stub] %s $*"\n' "$t" > "$T/bin/$t"; chmod +x "$T/bin/$t"
done

# 跑干跑
cd scripts/community_install
export GATE_ROOT_PREFIX="$T/root" PATH="$T/bin:$PATH"
./preflight_check.sh --image "$T/img/tewa.ubi.bin"
./install_to_slot_b.sh --image "$T/img/tewa.ubi.bin"
```

这个钩子在生产路径上是空的，不会影响真机行为。

---

## 附录 D — 已知限制（与第 6 节互补的工程细节）

| 项目 | 状态 |
|---|---|
| `eth0` TX | 未打通（RX 正常，DMA ring 已枚举） |
| BCM4352 (5 GHz, AC) | `FOUND UNSUPPORTED PHY`，b43 不支持，`phy0` 不可用 |
| BCM43217 (2.4 GHz, N) | 正常，`phy1`，firmware 784.2，可扫到周边 9 个 SSID |
| 默认 Wi-Fi | SSID `OpenWrt-TEWA1000G`，无密码，桥接 `br-lan`，首次启动由 `99-tewa-wifi` 按能力探测射频 |
| `reboot -f` | 可原生软重启回 CFE |
| `gpon-diag` | 仅枚举，未做业务层 |
| 包管理 | apk 3.0.5（`CONFIG_USE_APK=y`），无 opkg |
| vermagic | `6.12.120 SMP mod_unload aarch64`，apk 安装 kmod 无需 `--force-depends` |
| `nvram` / `saf` / `data` 分区 | 仍为 `read-only;`（防变砖） |
| `rootfs` / `rootfs_update` | 已放开 `read-only;`，供 `rootfs_data` 持久化 |

---

## 附录 E — 装 kmod 包（离线 / 局域网源）

镜像内 `/lib/firmware/b43/` 已有 155 个固件，`kmod-b43` 已内建。
其余模块用 release 里的 `packages/` 目录：

### E.1 离线单包装

```sh
apk add --no-network --allow-untrusted --force-non-repository /tmp/kmod-dummy-*.apk
modprobe dummy
ip link show dummy0
```

### E.2 局域网 HTTP 源

PC 侧：
```bash
python -m http.server 8000 --directory ./packages
```

设备侧：
```sh
mkdir -p /etc/apk/repositories.d
echo "http://192.168.1.2:8000/packages/packages.adb" > /etc/apk/repositories.d/local.list
apk update
apk add kmod-tun
```

### E.3 vermagic 校验（务必先做）

```sh
apk info -a kmod-dummy | head -5     # 看依赖的 kernel 版本
cat /proc/version                     # 6.12.120
```

两者必须都是 `6.12.120`，否则 `insmod` 会报
`version magic '6.12.120 SMP mod_unload aarch64' should be ...`。
