# BCM6856 TX 正确实现（GEN45 + SBPM 分支）

> 纠正：BCM6856 是 **`XRDP_SBPM` + `GEN45`**，不是 DSL。
> 之前的 `0xd60/0xd7c/0xe80` 是 DSL 偏移，用错了分支。

---

## 一、分支判定（决定性）

`drivers/net/bcmbca/xrdp/Makefile`：

```make
ifdef CONFIG_BCMBCA_XRDP_PON
KBUILD_CPPFLAGS += -DXRDP_SBPM -DGEN45     ← BCM6856 走这里
obj-y += rdp_drv_sbpm.o
else # CONFIG_BCMBCA_XRDP_DSL
KBUILD_CPPFLAGS += -DXRDP_DIRECT
endif
```

`configs/bcm96856_defconfig` 里有 `CONFIG_BCMBCA_XRDP_PON=y`，
所以实际编译宏是 **`-DXRDP_SBPM -DGEN45`**。

TX 函数是 `rdd_cpu_tx_sbpm()`（`bcmbca_xrdp_api.c` L309-357），
不是 `rdd_cpu_tx_fpm()`。

---

## 二、正确地址（GEN45 + SBPM）

`rdd_data_structures.h` L63-87（`#ifdef GEN45`），
`rdp_runner_core_addr[0] = RNR_MEM_ADDRS[0] = 0x82c00000`：

| 常量 | 偏移 | 地址 |
|---|---|---|
| `RDD_BBH_TX_RING_TABLE_PTR(0)` | `+0x50` | **`0x82c00050`** |
| `RDD_BBH_TX_BB_DESTINATION_TABLE_PTR(0)` | `+0xdc` | **`0x82c000dc`** |
| `RDD_DS_TM_BBH_TX_EGRESS_COUNTER_TABLE_PTR(0)` | `+0x180` | **`0x82c00180`** |
| `RDD_SRAM_PD_FIFO_PTR(0)` | `+0x800` | **`0x82c00800`** |

> DSL 分支才是 `+0xd60 / +0xd7c / +0xe80 / +0x0`，那个不适用。

---

## 三、GEN45 描述符位域（32 字节）

`rdd_data_structures.h` L63-75：

| 字段 | 位置 | 值 | 说明 |
|---|---|---|---|
| `SOF` | `p+0` bit7 | 0 | |
| `LAST` | `p+4` bit7 | 1 | |
| `BN_NUM` | `p+4` bits[20:14] | bns_num | |
| `PACKET_LENGTH` | `p+6` bits[13:0] | len | **最后写，触发硬件** |
| `TARGET_MEM_1` | `p+8` bit6 | 1 | |
| `BN1_FIRST` | `p+8` bits[17:0] | bn1 | |
| `AGG_PD` | `p+12` bit7 | 0 | |
| `TARGET_MEM_0` | `p+12` bit6 | 1 | |
| `ABS` | `p+12` bit5 | **0** | SBPM 用 BN 寻址，不是绝对地址 |
| `SOP` | `p+12` bits[12:2] | 0 | |
| `BN0_FIRST` | `p+12` bits[17:0] | bn0 | |

### 位域重叠注意

`p+12` 的 `BN0_FIRST[17:0]` 与 `AGG_PD(7)` / `TM0(6)` / `ABS(5)` / `SOP[12:2]` 重叠。
原厂顺序是**先写 AGG/ABS/SOP(0)，再写 BN0_FIRST，最后重写 TARGET_MEM_0(1)**。
必须保持这个顺序，否则低 18 位被覆盖或标志丢失。

---

## 四、原厂 TX 完整序列（`rdd_cpu_tx_sbpm`）

```c
rc = __rdd_cpu_tx_poll(tx_port);           /* 等 BBH 有空位 */
if (rc) return rc;

tx_pd   = RDD_BBH_TX_RING_TABLE_PTR(0);           /* 0x82c00050 */
bb_dest = RDD_BBH_TX_BB_DESTINATION_TABLE_PTR(0); /* 0x82c000dc */

memset(tx_pd, 0, 32);
SOF_WRITE(0);        /* p+0  bit7 */
LAST_WRITE(1);       /* p+4  bit7 */
AGG_PD_WRITE(0);     /* p+12 bit7 */
ABS_WRITE(0);        /* p+12 bit5 */
SOP_WRITE(0);        /* p+12 [12:2] */
BN0_FIRST_WRITE(bn0);/* p+12 [17:0] */
BN1_FIRST_WRITE(bn1);/* p+8  [17:0] */
TARGET_MEM_0_WRITE(1);/* p+12 bit6 */
TARGET_MEM_1_WRITE(1);/* p+8  bit6 */
BN_NUM_WRITE(bns_num);/* p+4  [20:14] */

/* ★ 关键：写 BB 目标表，否则 Runner 丢包 ★ */
bb_id = __rdd_cpu_tx_get_bb_id(tx_port);
RDD_BB_DESTINATION_ENTRY_BB_DESTINATION_WRITE(bb_id, bb_dest);

/* 必须最后 */
PACKET_LENGTH_WRITE(length);  /* p+6 [13:0] */

bbh_ingress_counter[tx_port] += 1;
rnr_regs_cfg_cpu_wakeup_set(0, IMAGE_0_CFE_CORE_CPU_TX_THREAD_NUMBER);
```

### BB ID 映射（BCM6856）

`__rdd_cpu_tx_get_bb_id()` 走 `#else` 分支：

```c
return (BB_ID_TX_LAN + (tx_port << 6));   /* 32 + (port << 6) */
```

- port 0 → **32 (0x20)**
- port 1 → 96
- port 2 → 160

BCM6856 只有 `BB_ID_TX_LAN = 32`，没有 `BB_ID_TX_BBH_x`。

---

## 五、`0x82c40780` 是什么

CFE 日志：
```
cpu_tx_ring_init: TX ring initialized. PD ring at 0000000082c40780
```

`0x82c40780` 是 **CPU TX 描述符数据块的物理地址**（`RNR_MEM_ADDRS[2]=0x82c40000` + `0x780`），
不是 ring 表头。ring 表头在 `0x82c00050`（SRAM），表里存的是描述符指针。

---

## 六、已写入的代码

### 6.1 `xrdp_tx_sbpm.c`（新增）

`bcmbca_xrdp_tx_raw(data, len, bn0, bn1, bns_num, tx_port)`：

- 按 GEN45 位域、原厂顺序构造 32 字节描述符
- 写 BB destination = `32 + (port << 6)`
- 最后写 PACKET_LENGTH
- 唤醒 `0x82d00004`
- 读 `0x82c00180 + port` 做 egress 观测

`tx_wait_room()` 用 `PACKET_LENGTH==0 && (ingress - egress) < 8` 判断空位。

### 6.2 `tx_cmd.c`（新增命令）

| 命令 | 作用 |
|---|---|
| `txinfo` | 只读 dump ring 表 / bb_dest / egress / wakeup / 描述符字段 |
| `txbb <bbid>` | 只写 BB destination |
| `txsend <bn0> [len] [port]` | 构造描述符发出，观察 egress 变化 |

`txsend` 会打印 `RESULT=consumed` 或 `RESULT=not-consumed`。

---

## 七、镜像

```
ub-tx.bin  md5=4f87fa9ece66f499a1d11c28e0cbc226  (374,896 B)
```

编译零 error、零 warning。

---

## 八、待验证（下次上机）

### 8.1 只读先看

```
txinfo
```

重点看：
- `0x82c000dc` 是否 = **32 (0x20)**
- `0x82c00050` 的 `pkt_len` 是否 = 0（可发）
- egress counter 各 port 值

### 8.2 若 bb_dest 不是 32

```
txbb 20
```

再 `txinfo` 确认。

### 8.3 用小 BN 试发

先分配一个 SBPM buffer 拿 BN，或直接用 CFE 已分配的 BN（如 `0x8041`）：

```
txsend 8041 60 0
```

看 `RESULT=consumed` 和 egress 是否 +1。

### 8.4 注意

- BN 必须来自 FPM pool 的有效 buffer，随便填会读到垃圾
- 长度 < 60 会被抬到 60（`ETH_ZLEN`）
- 若 `RESULT=not-consumed` 且 egress 不变，说明 BBH 仍不取包，
  下一步要查 `0x82d90028 SBPMCFG` 或端口激活状态
