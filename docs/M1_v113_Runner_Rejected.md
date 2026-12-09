# M1 v1.0.13 实测：Runner 拒绝了 514 次归还（决定性判据）

> 实测：2026-12-09，v1.0.13 纯 RAM 上机
> 日志：`docs/logs/m1_v113_serial.log`
> 结论：**Oops 已修掉，但 13MB 仍失败；首次拿到 Runner 的明确反馈**

---

## 一、Oops 已修掉

v1.0.13a 删除了 `xrdp_rnr_ringhdr_probe()`（该函数用 `priv->global`（映射 0x82d00000）
去读 `0x82c00000 + 0x1000`，属越界访问，是 `bcm6856_xrdp_open+0xa4` Oops 的直接原因）。

删除后启动持续 200+ 秒无 PANIC，SSH 正常：

```
Linux 6.12.120
[   16.673018] XRDP eth0 opened (v1.0.13, BE descriptors, SBPM TX, xrdp_debug=0)
```

---

## 二、13MB 仍然失败

```
$ scp -O squashfs.ubi.bin.v113 root@192.168.1.1:/tmp/cfe.ubi.bin
Connection reset by 192.168.1.1 port 22
squashfs.ubi.bin.v113: Broken pipe
lost connection
```

---

## 三、首次拿到 Runner 的明确反馈（最有价值）

```
HWSNAP POLL rx_idx=0 retok=515 retbad=0 recycled=515 have_rest=1 badphys=0
  feed_ok=1 feed_refilled=515 feed_pushes=4 feed_wr=3
  ridx_push=2 ridx_accum=3 ridx_head=0231
  ri=53  wi=53  ri_adv=1  ri_stall=514
```

### 3.1 逐项解读

| 计数 | 值 | 含义 |
|---|---|---|
| `ri=53` `wi=53` | 相等 | 环在 Runner 侧是**空**的 |
| `ri_adv=1` | **1** | Runner **只接受了 1 次**归还 |
| `ri_stall=514` | **514** | Runner **拒绝了 514 次**归还 |
| `recycled=515` | 515 | 驱动尝试归还 515 次 |

**`ri_adv=1` / `ri_stall=514` 是本轮最重要的数字。**

这证明：
1. 读 `ri` 的路径**完全正确**（值在动，从 51 涨到 53）
2. 归还**动作确实发出了**（`recycled=515`）
3. 但 Runner **几乎全部拒绝** —— 归还的格式/条件不对

### 3.2 与 514 冻结的关系

`ri_stall=514`，`retok=515`，`recycled=515`。
三个数字都指向 514/515 这个 magic number —— 正是 feed ring 容量 512 + 2 在途。

**结论：驱动归还在「把描述符还给 Runner」这一步失败，而不是「找不到该还给谁」。**

---

## 四、下一步方向

`ri` 能读、能观测、能反馈 —— 这套机制是对的，保留。

要解决的是**归还格式**。原厂 `GetPdFromRamFifo` 的归还做法：

```c
writel(0, desc_addr + 3);
writel(0, desc_addr + 2);
writel(0, desc_addr);
writel(0, desc_addr + 1);
```

驱动 v1.0.13 的归还做法（`bcm6856_xrdp_eth.c:2632` 附近）：

```c
writel(cpu_to_be32(paddr), ent + 0);        /* 写回缓冲区地址 */
writel(priv->rx_rest_w1, ent + 4);          /* 写回 rest 指纹 */
writel(priv->rx_rest_w2, ent + 8);
writel(priv->rx_rest_w3, ent + 12);
```

**两者根本不同**：

| | CFE | 驱动 |
|---|---|---|
| 归还方式 | **全部清零 4 个字** | 写回地址 + rest 指纹 |
| 语义 | 「这个槽我空了，你随便用」 | 「这个槽还你，原样」 |

**`ri_stall=514` 强烈提示：Runner 期望的是「清零释放」，驱动给的是「原样送回」。**

---

## 五、M1 状态

**仍未闭环。** 但这是五轮以来第一次有**端点反馈**，不再是盲猜。

未执行：`ubiformat`、切槽、冷启验机。`mtd0` / `mtd2` 全程未碰。
