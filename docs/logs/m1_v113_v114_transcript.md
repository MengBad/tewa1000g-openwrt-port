# M1 v1.0.13 / v1.0.14 实测记录（补录）

> 补录时间：2026-12-09
> 原因：这两轮的计数器当时只保存在对话中，未写入 `docs/logs/`，违反「证据必须可复核」原则
> 数据来源：上机串口抓取（`dmesg | grep HWSNAP`），原文转录如下
> **注意**：原始串口日志文件未保留，本文件是转录，可信度低于 `m1_v112_serial_full.log`

---

## 一、v1.0.13（`xrdp_retire_mode` 未引入，归还=写回地址）

### 1.1 启动与版本确认

```
$ ssh root@192.168.1.1 'uname -r; cat /proc/uptime; dmesg | grep "XRDP eth0 opened"'
6.12.120
155.21 152.78
[   16.673018] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP eth0 opened (v1.0.13, BE descriptors, SBPM TX, xrdp_debug=0)
```

### 1.2 13MB 压测结果

```
$ scp -O squashfs.ubi.bin.v113 root@192.168.1.1:/tmp/cfe.ubi.bin
Connection reset by 192.168.1.1 port 22
squashfs.ubi.bin.v113: Broken pipe
lost connection
```

**FAIL**

### 1.3 HWSNAP 计数器（冻结后串口读取）

```
XRDP HWSNAP POLL rx_idx=0 retok=515 retbad=0 recycled=515 have_rest=1 badphys=0
  feed_ok=1 feed_refilled=515 feed_pushes=4 feed_wr=3
  ridx_push=2 ridx_accum=3 ridx_head=0231
  ri=53 wi=53 ri_adv=1 ri_stall=514
```

**关键判据**：`ri_adv=1` / `ri_stall=514`

### 1.4 错误已修（对比 v1.0.12 的 Oops）

v1.0.12 曾出现：

```
[   10.227092] Unable to handle kernel paging request at virtual address ffffffc081b36000
[   10.343465] pc : bcm6856_xrdp_open+0xa4/0x7d8
[   10.488013] Kernel panic - not syncing: Oops: Fatal exception
```

v1.0.13 删除 `xrdp_rnr_ringhdr_probe()` 后，无 Oops，uptime 达 155 秒。

---

## 二、v1.0.14（`xrdp_retire_mode=0`，归还=清零 4 字，CFE 形式）

### 2.1 参数确认

```
$ ssh root@192.168.1.1 'cat /sys/module/bcm6856_xrdp_eth/parameters/xrdp_retire_mode'
0
```

### 2.2 13MB 压测结果

```
$ scp -O squashfs.ubi.bin.v114 root@192.168.1.1:/tmp/cfe.ubi.bin
Connection reset by 192.168.1.1 port 22
squashfs.ubi.bin.v114: Broken pipe
lost connection
```

**FAIL**

### 2.3 HWSNAP 计数器

```
XRDP HWSNAP POLL rx_idx=0 retok=514 retbad=6 recycled=514 have_rest=1 badphys=0
  feed_ok=1 feed_refilled=514 feed_pushes=4 feed_wr=2
  ridx_push=2 ridx_accum=2 ridx_head=0230
  ri=51 wi=51 ri_adv=1 ri_stall=513
```

**关键判据**：`ri_adv=1` / `ri_stall=513`，另新增 `retbad=6`

---

## 三、单变量对照（这两轮的核心价值）

| 版本 | 归还格式 | ri_adv | ri_stall | retok | retbad | 13MB |
|---|---|---|---|---|---|---|
| v1.0.13 | 写回缓冲区地址 | 1 | 514 | 515 | 0 | FAIL |
| v1.0.14 | 清零 4 字（CFE） | 1 | 513 | 514 | **6** | FAIL |

**唯一变量（归还形状）改变，`ri_adv` 都是 1，`ri_stall` 只差 1。**

结论：**归还格式不是瓶颈**，Runner 根本不消费这条环。

`retbad` 从 0 变为 6 说明清零确实改变了什么，但不是朝正确方向 —— 清零让 6 个描述符变得无法解析。

---

## 四、证据等级声明

| 数据 | 等级 | 说明 |
|---|---|---|
| v1.0.12 全部输出 | **强** | 完整串口日志 `m1_v112_serial_full.log`（63 KB）已入库 |
| v1.0.13/1.0.14 计数器 | **弱** | 仅转录，无原始串口文件 |
| 13MB scp 失败 | 中 | 命令与输出已记录，但设备已失联无法复测 |

**后续实机必须把原始串口日志直接落盘到 `docs/logs/`，不再只保留转录。**

---

## 五、M1 状态

**未闭环。** 六版写入型全败。

未执行：`ubiformat /dev/mtd1`、CFE 切槽、冷启验机。
`mtd0` / `mtd2` 全程未碰。
