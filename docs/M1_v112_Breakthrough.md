# M1 突破：CFE ring object 的读索引在 DRAM 里，可直接读

> 实测：2026-12-09，v1.0.12 纯 RAM 上机
> 日志：`v112_serial_full.log`（62,183 B，串口完整抓取）
> 性质：**只读探测，零写入**

---

## 一、决定性数据

v1.0.12 的 `xrdp_cfe_ring_probe()` 首次成功解析出 CFE 遗留的 ring-object 数组：

```
XRDP v1.0.12 PROBE feed-obj@0116c9b8:
    id=16 valid=1 entries=512 esz=8 maxf=2048 type=2
    mem=01175b80  base=01175a18  ri=51  wi=50

XRDP v1.0.12 PROBE cpuring-obj@0116c0b8:
    entries=1024 esz=16 type=0
    mem=0127e4c0  base=0127e368  ri=51  wi=51

XRDP v1.0.12 PROBE feed-hdr@01175a18:
    w00=0000 w02=0000 w06=0000 w08=00000000 w0c=0800 w0f=00
```

---

## 二、这三行数据改变了什么

### 2.1 `ri=51 / wi=51` 是真实可读的运行时索引

之前所有版本都在猜「读索引在哪」。现在有了直接证据：

| 环 | 读索引 | 写索引 | 位置 |
|---|---|---|---|
| CPU RX ring（1024×16B） | **51** | **51** | ring object `0x0116c0b8` +112/+116 |
| Feed ring（512×8B） | **51** | **50** | ring object `0x0116c9b8` +112/+116 |

**这两个值在 DRAM 里，不在 MMIO。** 驱动原本就能映射这块区域（`rx_pool` 的 `devm_memremap` 覆盖 `0x011aa000..0x013c0000`），
而 `0x0116c0b8` 位于 `0x011aa000` **之前** —— 所以当前映射**够不到**，需要额外映射。

### 2.2 `ri` 与 `wi` 相等说明环是空的

CPU RX ring `ri=51 wi=51` → Runner 认为环里没有待消费描述符。
这与 `retok=514` 后冻结的现象**完全吻合**：环被填满又未被正确归还，Runner 停在 51 不动。

### 2.3 `0x82c00000` 空间不是环形头

v1.0.12 的 `RNRHDR` 探测结果：

```
RNRHDR 82c00000: 01bb ba00 0000 ba00 0000 ba00 0000 ba00
RNRHDR 82c00800: 01bb ba00 0000 ba00 0000 ba00 0000 ba00
RNRHDR 82c00900: ddda ba00 ddda ba00 ddda ba00 ddda ba00
RNRHDR 82c00c00: ddda ba00 ddda ba00 ddda ba00 ddda ba00
```

- `82c00000` 与 `82c00800` **内容完全相同** → 两者是同一块 PD FIFO 的镜像视图
- 字模式 `01bb ba00` / `ddda ba00` 是 PD FIFO 的**指针/状态字**，不是环头结构
- **没有** 出现 `num_entries`（应为 1024 = `0x0400`）这样的字段

**结论：CPU RX ring 的头不在 MMIO 0x82c00000 空间，而在 DRAM ring object 里。**
这解释了为什么 v1.0.11 往 MMIO 方向找永远找不到。

---

## 三、下一步该做什么（有据可依，不是猜）

驱动需要：

1. **额外映射 `0x0116c0b8` 所在的 DRAM 页**（当前 `rx_pool` 映射从 `0x011aa000` 起，够不到 `0x0116xxxx`）
2. **读取 `+112`（ri）与 `+116`（wi）**，得到 Runner 的真实消费进度
3. **用 `ri` 而不是自己维护的 `rx_idx`** 来判断哪些槽可以安全归还

伪代码：

```c
u32 ri = readl(ring_obj + 112);   /* Runner 已消费到哪 */
u32 wi = readl(ring_obj + 116);   /* Runner 已生产到哪 */
if (((wi - ri) & 1023) < 1024 - 64) {
    /* 环还有空间，可以继续投递 */
}
```

**注意**：`ri/wi` 是 u32 计数器（CFE 语义），不是 rdpa 的 u16 硬件指针。
`XRDP_514_Freeze_Disasm_Findings.md` §12 表已标注这一差异，现在被实测证实。

---

## 四、这轮还暴露了一个工具缺陷（已修）

首次 v1.0.12 启动落到原厂槽，根因是**我的 TFTP 去重逻辑有竞态**：

```
[TFTP] RRQ Image.v112 27817992
[TFTP] DONE Image.v112
[TFTP] RRQ Image.v112 27817992   <- CFE 重传，被当成新请求
[CFE] loadb -> OK               <- 误判：CFE 其实是超时返回
```

第二个 27 MB 传输占住了 socket，DTB 与 U-Boot 的 RRQ 收不到响应，
CFE 超时后自行回落原厂镜像。

**修复**：per-(ip,filename) 的 20 秒活跃锁 + 每次传输独占 socket + 传输线程化。
修复后 U-Boot 正常接管：

```
U-Boot 2027.01-rc3-g55e5c6c34c51-dirty (Dec 01 2026 - 15:38:06 +0000) Broadcom BCM6856
Model: Broadcom BCM96856 Reference Board
DRAM:  512 MiB   NAND:  256 MiB
=>
```

---

## 五、M1 状态

**仍未闭环。** 但方向从「猜地址」变成了「读已知地址的真实值」。

未执行：`ubiformat`、切槽、冷启验机。`mtd0` / `mtd2` 全程未碰。
