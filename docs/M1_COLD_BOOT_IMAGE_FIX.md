# M1 备用槽冷启：镜像级两个 bug 已修复，rootfs 挂载成功

> 记录时间：2026-12-13
> 证据等级：真机冷启实测 + 串口日志 + 离线字节级验证
> 状态：rootfs 挂载已闭环；剩余 eth0 驱动 open() panic（需重编内核）

---

## 1. 结论（结论前置）

上一轮 `M1_COLD_BOOT_ROOTFS_BLOCKER.md` 记录的两个镜像级 bug **本轮已全部修复并真机验证**：

1. **DTB bootargs**：`ubi.mtd=rootfs` → `ubi.mtd=rootfs_update`（指向镜像实际所在槽 mtd1）
2. **UBI 卷表空记录 CRC**：pack 脚本 `vtbl_record()` 把空记录写成 `alignment=1 + 反射CRC`，
   内核 `vtbl_check()` 要求 = 零结构 + `crc32(全零168B)` = `0xf116c36b`

修复后冷启日志（真机）：
```
Boot image (0=latest, 1=previous) : 0
Booting from latest image (address 0x00100000, flash offset 0x00100000) ...
Linux version 6.12.120
ubi0: attaching mtd1
ubi0: attached mtd1 (name "rootfs_update", size 61 MiB)
block ubiblock0_0: created from ubi0:0(rootfs)
VFS: Mounted root (squashfs filesystem) readonly on device 254:0.
```
**从 mtd1 冷启挂载 OpenWrt 25.12 squashfs rootfs 成功。**

---

## 2. 两个 bug 的定位与修复（可复现）

### 2.1 Bug A：bootargs 指向原厂槽

- 现象：`ubi0: attaching mtd2 (name "rootfs")`，`image sequence number: 81591078`（原厂值），
  随后 `Waiting for root device /dev/ubiblock0_0` 死等
- 根因：`0004-...dts.patch` 的 bootargs 写死 `ubi.mtd=rootfs`；在 6.12 分区表
  `rootfs`=mtd2（原厂槽），而镜像刷在 mtd1=`rootfs_update`
- 修复：DTB 里 `ubi.mtd=rootfs` → `ubi.mtd=rootfs_update`；
  `ubi.block=0,rootfs` / `root=/dev/ubiblock0_0` 不变（UBI 内卷名仍是 `rootfs`）
- 验证：冷启日志 `ubi0: attaching mtd1`

### 2.2 Bug B：UBI 卷表空记录 CRC（根因更深）

- 现象（Bug A 修复后才暴露）：
  ```
  ubi0 error: vtbl_check: volume table check failed: record 4, error 2
  ```
  再修一版后又变成：
  ```
  ubi0 error: vtbl_check: bad CRC at record 4: 0xf116c36b, not 0x000000
  ```
- 根因：`scripts/tewa-cfe-pack.py` 的 `vtbl_record()`：
  - 原版空记录 = `struct.pack(">III", 0, 1, 0)`（alignment=1）+ 反射CRC → 内核 memcmp 判 error 2
  - 一版修复改成全 136 字节零 → 记录长度错（应 172），且 CRC=0 → 内核报 bad CRC not 0
  - 内核 `empty_vtbl_record` 实际 = **168 字节零 + `crc32(零, init=0xffffffff)` = `0xf116c36b`**
- 修复（最终，已入仓库 `scripts/tewa-cfe-pack.py`）：
  ```python
  if reserved_pebs == 0:
      z = b"\x00" * (VTBL_REC_SIZE - 4)   # 168
      return z + struct.pack(">I", crc32r(z))   # crc32r init=0xffffffff, xorout=0
  ```
- 验证：离线逐记录校验 123 条空记录 CRC 全 OK；真机 attach mtd1 成功

### 2.3 打包链路字节级可信

用 release 镜像提取的 6 个组件（96856.dtb / cferam.000 / vmlinux.lz / image_ident /
image_version / vol0 squashfs）原样重打包，SHA256 = `1b8fe837...` 与 release **字节级一致**，
证明"只改 DTB + 改卷表生成"的重打包路径可靠，其余组件未动。

---

## 3. 镜像版本链（本轮产出，均在 CT210 `/root/work/openwrt-25.12/_stage/`）

| 镜像 | SHA256 | 改动 | 冷启结果 |
|---|---|---|---|
| release 原版 | `1b8fe837...` | — | attach mtd2，rootwait 死等 |
| fixed | `3abb3bd8...` | 仅 bootargs | attach mtd1，vtbl error 2 |
| v3 | `9aa86f03...` | bootargs + 空记录全零(错误) | bad CRC `0xf116c36b not 0` |
| **v4** | **`a9b7f05a...`** | bootargs + 空记录正确CRC | **UBI attach OK，rootfs mount OK** |

v4 已刷入 mtd1（`ubiformat` RC=0，488 块 100%，SHA256 设备端一致）。

---

## 4. 剩余阻塞：eth0 驱动 open() panic（需重编内核）

v4 冷启挂载 rootfs 后，在 preinit 阶段触发 Kernel panic，反复重启：

```
Internal error: synchronous external abort: 0000000096000210
pc : xrdp_rnr_global_dump.part.0+0x34/0x140
lr : bcm6856_xrdp_open+0x88/0x5c0
Comm: ip  PID: 441
Call trace: bcm6856_xrdp_open -> xrdp_rnr_global_dump
Kernel panic - not syncing: synchronous external abort: Fatal exception
```

- 触发点：`ip` 命令 open eth0 → `bcm6856_xrdp_open()` → `xrdp_rnr_global_dump()`
  读 `priv->global + RNR_PC_STS(0x5c)` 等 Runner 寄存器 → 该物理地址在冷启 squashfs
  路径下未映射/clock 未使能 → external abort
- RAM 引导（initramfs）不触发：运行环境差异（DTB memory 节点/clock 初始化路径不同）
- 当前源码树 `DRV_VERSION="v2.2.3"`（含被证伪的 DQM 代码，红线禁刷）；
  v1.0.8 源码在 git commit `76baecf`
- 修复方向（未执行，需用户确认是否重编内核）：
  从 `76baecf` 恢复 v1.0.8 驱动源码，把 `->open()` 里的诊断 dump 用 `xrdp_debug` gate
  （默认 off），增量编译 `make -j4`，重新提取 vmlinux.lz 打包
- **注意**：M1 数据面本身仍未打通（13MB 门禁未过）；本 panic 是独立问题，
  即使修掉也只解决"系统能稳定起来"，不等于 M1 闭环

---

## 5. 设备状态

已按红线回切 `Boot image = 1`，原厂 4.1.51 恢复，22/80/443 全开。
mtd1 里的 v4 镜像完好保留（可再次切槽尝试）。零变砖。

## 6. 提交内容

- `scripts/tewa-cfe-pack.py`：修复 UBI 卷表空记录 CRC（实质代码改动）
- 本文件：记录两个镜像级 bug 的定位和修复（证据）
