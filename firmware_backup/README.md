# 原厂固件完整备份（383 MB）

TEWA-1000G 原厂 flash 完整镜像，用于变砖恢复。

## 文件清单

| 文件 | 大小 | 分区 | 物理偏移 | 格式 | MD5 |
|---|---|---|---|---|---|
| `mtd3_nvram.bin` | 1 MB | nvram | 0x00000000 | 原始 | `3d1af9d4704ff35d...` |
| `mtd0_rootfs.bin` | 61 MB | rootfs | 0x00100000 | UBI | `b54bc91fdcf9659d...` |
| `mtd1_rootfs_update.bin` | 61 MB | rootfs_update | 0x03E00000 | UBI | `6a2db0c0fb724dd1...` |
| `mtd7_frwk1.bin` | 12 MB | frwk1 | 0x07B00000 | UBI | `6003d3f72d8b135f...` |
| `mtd8_frwk2.bin` | 12 MB | frwk2 | 0x08700000 | UBI | `d3f2ae3d1685ecdf...` |
| `mtd2_data.bin` | 4 MB | data | 0x0FB00000 | JFFS2 | `41fe6ec32129342e...` |
| `mtd6_saf.part01.bin` | 64 MB | saf (前半) | 0x07B00000 | UBI | — |
| `mtd6_saf.part02.bin` | 64 MB | saf (后半) | — | UBI | — |
| `mtd9_apps.part01.bin` | 64 MB | apps (前半) | 0x09300000 | UBI | — |
| `mtd9_apps.part02.bin` | 40 MB | apps (后半) | — | UBI | — |

## 大文件拆分说明

GitHub 单文件限制 100MB，所以拆分：

```bash
# 合并 mtd6_saf（128MB）
cat mtd6_saf.part01.bin mtd6_saf.part02.bin > mtd6_saf.bin

# 合并 mtd9_apps（104MB）
cat mtd9_apps.part01.bin mtd9_apps.part02.bin > mtd9_apps.bin
```

## 物理布局（256MB 完整覆盖）

```
偏移        大小    分区
0x00000000   1MB    nvram        ← 最关键（配置/校准）
0x00100000  61MB    rootfs       ← 当前系统
0x03E00000  61MB    rootfs_update ← A/B备份系统
0x07B00000 128MB    saf          ← 含 ubi0/ubi3
0x0FB00000   4MB    data         ← 配置区
                    合计 255MB + 1MB 剩余 = 256MB ✅
```

## 恢复方法

### 方法 1：系统能启动时

```sh
# 传文件到光猫 /mnt
flash_erase /dev/mtd3 0 0
nandwrite -p /dev/mtd3 /mnt/mtd3_nvram.bin
```

### 方法 2：CFE 串口恢复

```sh
# CFE 里配好 host IP（电脑设 192.168.1.100）
loadb n 0x80000000 192.168.1.100:mtd0_rootfs.bin
# 然后用 w 命令写入（极危，必须有备份）
```

### 方法 3：编程器（变砖时）

- RT809H + TSOP48 转接座
- 直接写 chip 对应偏移

## 校验

```bash
md5sum *.bin
# 对照 docs/备份清单_20261201.md 里的完整 MD5
```

## 警告

⚠️ **这些是唯一能救回设备的文件，请勿删除**

⚠️ `mtd3_nvram.bin` 包含设备唯一标识（MAC/SN/校准），泄露可能被别人克隆
