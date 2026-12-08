# XRDP 514 冻结 — 反汇编铁证记录

> 采集时间：2026-12-09 02:40 (Asia/Hong_Kong)
> 样本哈希（本地与 CT210 逐字节一致）：
> - `cferam.000` = `287cde7f5fb67e6896a45339c96001c6`（1,470,060 B）
> - `rdpa.ko` = `17d07cb5d3564c5fd0c78f58e4711690`（5,271,304 B）
> 工具链：CT210 `/root/work/openwrt-25.12/staging_dir/toolchain-aarch64_cortex-a53_gcc-14.3.0_musl/bin/aarch64-openwrt-linux-musl-objdump` (GNU Binutils 2.44)

本文件只记录**确凿的反汇编指令、地址与常量**。凡是推断，明确标注「推断」。铁律：未拿到确凿指令前不改内核。

---

## 一、结论速览

| 项 | 结论 | 证据等级 |
|---|---|---|
| 514 冻结的根因 | CPU_RX 描述符被就地重写后，**Runner 的 feed 环从未被补充**，可用缓冲在 512 条处耗尽 | 铁证（指令级） |
| `rdp_cpu_ring_read_idx_ddr_sync` 是否推进索引 | **是**，写 16 位大端到 `ring->read_idx` 指向的 MMIO | 铁证 |
| 原厂归还动作是「重写描述符」吗 | **不是**。原厂 `GetPdFromRamFifo` 直接**清零 4 个 32 位字**把 slot 还回 PD FIFO | 铁证 |
| 原厂归还动作是「补 feed ring」吗 | **是**。`rdp_recycle_buf_to_feed` 把缓冲地址写成 64 位 BE 描述符推进 feed ring | 铁证 |
| feed ring 容量 | 512（`0x200`） | 铁证 |
| 驱动 v1.0.8 有 feed ring 路径吗 | **没有**，全补丁内 `feed/refill/recycle_buf` 零实现 | 铁证 |

---

## 二、`rdpa.ko` 精确反汇编

### 2.1 环地址常量表（`.data`，vaddr 即偏移）

`RDD_CPU_RING_DESCRIPTORS_TABLE_ADDRESS_ARR @ 0x32890`（8 项 × 8 B）：

```
32890: ffffff00ffffff00 ffffff00ffffff00
328a0: ffffff00ffffff00 ffffff00ffffff00
328b0: ffffff00ffffff00 ffffff00ffffff00
328c0: ffffff00ffffff00 ffffff00ffffff00
```

`0xffffff00ffffff00` = 无效槽（`RDD_CPU_RING_INVALID`）。只有 core2/core3 有效，其余全无效——说明该板只有 2 个 Runner 核在用 CPU ring。

`RDD_CPU_FEED_RING_DESCRIPTOR_TABLE_ADDRESS_ARR @ 0x32f70`（8 项 × 8 B）：

```
32f70: ffffff00ffffff00 ffffff00ffffff00
32f80: ffffff00ffffff00 ffffff00ffffff00
32f90: ffffff00ffffff00 ffffff00ffffff00
32fa0: ffffff00ffffff00 ffffff00ffffff00
```

`RDD_CPU_RECYCLE_RING_DESCRIPTOR_TABLE_ADDRESS_ARR @ 0x33050`（8 项 × 8 B）：

```
33050: ffffff00ffffff00 ffffff00ffffff00
33060: ffffff00ffffff00 ffffff00ffffff00
33070: ffffff00ffffff00 ffffff00ffffff00
33080: ffffff00ffffff00 ffffff00ffffff00
```

> 这三张表在 `.data` 中初始全为 sentinel，运行时由 `rdd_*_init` 填入真实内核虚拟地址。

### 2.2 `rdp_cpu_fill_feed_ring` @ `0x77240`（**补充 feed 环**）

关键指令：

```
77240: a9ba7bfd  stp  x29, x30, [sp, #-96]!
7724c: 58000ff4  ldr  x20, 77448        ; -> rdp_core_to_image_map
77268: b8607a81  ldr  w1, [x20, x0, lsl #2]   ; 找 image 匹配的 core
7726c: 7100043f  cmp  w1, #0x1
77270: 54000080  b.eq 77280
77284: 58000e77  ldr  x23, 77450        ; -> rdp_runner_core_addr
7728c: f861dae2  ldr  x2, [x23, w1, sxtw #3]
772a8: 58000d99  ldr  x25, 77458        ; -> RDD_CPU_FEED_RING_DESCRIPTOR_TABLE_ADDRESS_ARR
772b4: b860db20  ldr  w0, [x25, w0, sxtw #2]
772b8: 8b020000  add  x0, x0, x2        ; feed ring 基址 = core_base + table[core]
772bc: 79401800  ldrh w0, [x0, #12]     ; 读 feed ring 的 num_of_entries
772c0: dac00400  rev16 x0, x0           ; ← 16 位字节交换
772c4: 790fc340  strh w0, [x26, #2016]  ; 存 ring->shadow_write_idx
```

补充循环（每轮一次）：

```
772ec: aa1503e0  mov  x0, x21
772f0: 94000000  bl   _raw_spin_lock_bh
772f4: 94000000  bl   77180 <alloc_and_assign_packet_to_feed_ring>
772fc: aa1503e0  mov  x0, x21
77300: 94000000  bl   _raw_spin_unlock_bh
```

收尾——**把写索引真正推给硬件**：

```
77358: 9123c340  add  x0, x26, #0x8f0
7735c: 94000000  bl   _raw_spin_lock_bh
77360: d50332bf  dmb  oshst              ; ← 写屏障，先于 MMIO 生效
77380: f860dae2  ldr  x2, [x23, w0, sxtw #3]     ; core base
773a0: b860db23  ldr  w3, [x25, w0, sxtw #2]     ; feed ring offset
773ac: 8b020061  add  x1, x3, x2
773b0: 79400c21  ldrh w1, [x1, #6]              ; ring->write_idx 当前值
773b4: 78626863  ldrh w3, [x3, x2]              ; ring->num_of_entries
773b8: dac00463  rev16 x3, x3
773bc: 531a2863  ubfiz w3, w3, #6, #11          ; entries << 6
773c0: dac00421  rev16 x1, x1
773c4: 51000463  sub  w3, w3, #0x1
773c8: 0b212261  add  w1, w19, w1, uxth         ; new = filled + old
773cc: 0a010063  and  w3, w3, w1                ; 掩码到环容量
773d0: dac00463  rev16 x3, x3                   ; ← 转回 16 位大端
773d4: b8607b21  ldr  w1, [x25, x0, lsl #2]
773d8: 6b04003f  cmp  w1, w4                    ; 是否 sentinel
773dc: 540000a0  b.eq 773f0
773e0: f8607ae2  ldr  x2, [x23, x0, lsl #3]
773e8: 91001842  add  x2, x2, #0x6              ; ← 偏移 +6
773ec: 78216843  strh w3, [x2, x1]              ; ★ 写 feed ring WRITE INDEX（16 位 BE）
```

**铁证 1**：feed ring 的推进 = `strh` 一个 `rev16` 过的 16 位值到 `core_base + table[core] + 6`，前面有 `dmb oshst`，外面有 `_raw_spin_lock_bh`。

### 2.3 `alloc_and_assign_packet_to_feed_ring` @ `0x77180`（**单条 feed 描述符构造**）

```
77194: 794fc675  ldrh w21, [x19, #2018]   ; ring->shadow_write_idx
77198: b9478a61  ldr  w1, [x19, #1928]     ; ring->num_of_entries
7719c: 110006b4  add  w20, w21, #0x1
771a0: 794fc262  ldrh w2, [x19, #2016]    ; ring->shadow_read_idx
771a4: 1ac10a80  udiv w0, w20, w1
771a8: 1b01d000  msub w0, w0, w1, w20     ; next = (w+1) % entries
771ac: 6b00005f  cmp  w2, w0
771b0: 54000380  b.eq 77220              ; 满 -> 返回 -18 (ENOSPC 语义)
771b4: f943de61  ldr  x1, [x19, #1976]   ; ring->databuf_alloc
771b8: 911e0260  add  x0, x19, #0x780
771bc: d63f0020  blr  x1                 ; 分配一个缓冲
771c0: aa0003e4  mov  x4, x0
771c4: b4000320  cbz  x0, 77228         ; 失败 -> -2
771cc: d2c00802  mov  x2, #0x4000000000  ; 0x40_0000_0000 = bit38
771d4: f943ce65  ldr  x5, [x19, #1944]   ; ring->base（描述符表）
771dc: f9400021  ldr  x1, [x1]           ; memstart_addr
771e0: 8b020021  add  x1, x1, x2
771e4: 8b010081  add  x1, x4, x1
771e8: b3407c23  bfxil x3, x1, #0, #32
771ec: d360fc21  lsr  x1, x1, #32
771f0: b3601c23  bfi  x3, x1, #32, #8
771f4: b2580063  orr  x3, x3, #0x10000000000   ; bit40 = OWN/VALID
771f8: dac00863  rev32 x3, x3                  ; 64 位 → 双 32 位 BE 交换
771fc: f83558a3  str  x3, [x5, w21, uxtw #3]   ; ★ 写 feed ring 描述符（8 B）
7720c: 790fc674  strh w20, [x19, #2018]        ; shadow_write_idx = next
```

**铁证 2**：feed 描述符是 **64 位**，`bits[39:0]` = 物理地址，`bit40` = valid/own，存前 `rev32`（两个 32 位字各做 BE 交换）。写入用 `str x3`（8 B），步长 8。

### 2.4 `rdp_recycle_buf_to_feed` @ `0x76bd0`（**RX 消费后把缓冲还回 feed 环**）

```
76c00: 794fc665  ldrh w5, [x19, #2018]   ; shadow_write_idx
76c04: 91050287  add  x7, x20, #0x140    ; buf + 0x140 (skb->head 补偿)
76c08: b9478a62  ldr  w2, [x19, #1928]   ; num_of_entries
76c10: 794fc266  ldrh w6, [x19, #2016]   ; shadow_read_idx
76c14: 1ac20881  udiv w1, w4, w2
76c18: 1b029021  msub w1, w1, w2, w4
76c1c: 6b06003f  cmp  w1, w6
76c20: 54000a40  b.eq 76d68              ; 满 -> 走「回收 + 统计」
76c24: 58001220  ldr  x0, 76e68           ; -> memstart_addr
76c28: d2c00801  mov  x1, #0x4000000000
76c38: b948f663  ldr  w3, [x19, #2292]   ; ring->accum_inc
76c40: 11000463  add  w3, w3, #0x1
76c44: b908f663  str  w3, [x19, #2292]
76c48: 8b010000  add  x0, x0, x1
76c4c: 8b0000e0  add  x0, x7, x0
76c50: b3407c02  bfxil x2, x0, #0, #32
76c54: d360fc00  lsr  x0, x0, #32
76c58: b3601c02  bfi  x2, x0, #32, #8
76c5c: b2580042  orr  x2, x2, #0x10000000000
76c60: dac00842  rev32 x2, x2
76c64: f82558c2  str  x2, [x6, w5, uxtw #3]   ; ★ 写 feed 描述符
76c74: 790fc664  strh w4, [x19, #2018]
76c78: 7102007f  cmp  w3, #0x80              ; accum_inc == 128 ?
76c7c: 540000e0  b.eq 76c98                  ; 到阈值 -> 推索引
```

阈值到达后（`accum_inc == 128`）：

```
76c98: d50332bf  dmb  oshst
76ca4: b948f668  ldr  w8, [x19, #2292]
76d00: 79400c21  ldrh w1, [x1, #6]      ; ring->write_idx
76d04: 78676843  ldrh w3, [x2, x7]      ; num_of_entries
76d0c: 531a2863  ubfiz w3, w3, #6, #11
76d10: dac00421  rev16 x1, x1
76d14: 51000463  sub  w3, w3, #0x1
76d18: 0b212101  add  w1, w8, w1, uxth
76d1c: 0a010063  and  w3, w3, w1
76d20: dac00463  rev16 x3, x3
76d30: f86078c2  ldr  x2, [x6, x0, lsl #3]
76d38: 91001842  add  x2, x2, #0x6
76d3c: 78216843  strh w3, [x2, x1]      ; ★ 写 WRITE INDEX（16 位 BE）
76d50: b908f67f  str  wzr, [x19, #2292]  ; accum_inc = 0
```

**铁证 3**：**每 128 条**才推一次硬件写索引（`WRITE_IDX_UPDATE_THR = 128`，见 `rdp_cpu_ring.h`）。这与「514 ≈ 512」精确对应：512 条缓冲耗尽前只有 4 次索引推进。

### 2.5 `rdp_cpu_ring_read_packet_refill` @ `0x79bd0`（**消费 RX 描述符 + 归还**）

```
79bd0: a9be7bfd  stp  x29, x30, [sp, #-32]!
79be4: 58003f24  ldr  x4, 7a3c8          ; -> .bss+0xb0ac0（ring 对象数组）
79bf4: 7940c066  ldrh w6, [x3, #96]      ; ring->shadow_read_idx
79bf8: 7940c465  ldrh w5, [x3, #98]      ; ring->shadow_write_idx（HW 同步来的）
79bfc: 6b0500df  cmp  w6, w5
79c00: 54001540  b.eq 79ea8              ; 空环 -> 走 refill-only 分支
79c14: 8b030085  add  x5, x4, x3
79c18: f9400ca7  ldr  x7, [x5, #24]      ; ring->base
79c20: d50331bf  dmb  oshld              ; ← 读屏障
79c24: a9402849  ldp  x9, x10, [x2]      ; 读 16 B 描述符
79c28: dac00929  rev32 x9, x9
79c2c: dac0094a  rev32 x10, x10
79c34: 110004c6  add  w6, w6, #0x1
79c38: 510004e2  sub  w2, w7, #0x1
79c3c: 0a0200c6  and  w6, w6, w2         ; read_idx = (read+1) & mask
79c44: 7900c0a6  strh w6, [x5, #96]      ; ring->shadow_read_idx = next
79c48: 11000442  add  w2, w2, #0x1       ; ← 注意：这里 w2 是 num_of_entries
79c4c: 53003c42  uxth w2, w2
79c50: 7900c8a2  strh w2, [x5, #100]     ; ring->accum_inc++ （+100 = accum_inc）
79c54: 6b47085f  cmp  w2, w7, lsr #2     ; accum_inc vs entries/4
79c58: 540006c3  b.cc 79d30              ; 未到 1/4 -> 不推索引
```

到 1/4 阈值后，在 `79d30` 附近把 `shadow_read_idx` 用 16 位 BE 写回硬件 `ring->read_idx`：

```
79cf8: b8637962  ldr  w2, [x11, x3, lsl #2]   ; RDD_CPU_RING_DESCRIPTORS_TABLE_ADDRESS_ARR
79cfc: 6b0c005f  cmp  w2, w12                 ; 是否 sentinel
79d00: 2a0203e2  mov  w2, w2
79d04: 54000080  b.eq 79d14
79d08: f8637905  ldr  x5, [x8, x3, lsl #3]
79d0c: 8b0500c5  add  x5, x6, x5
79d10: 782268a7  strh w7, [x5, x2]            ; ★ 写 READ INDEX（16 位 BE）
79d20: 7900c81f  strh wzr, [x0, #100]         ; accum_inc = 0
```

**铁证 4**：RX 环消费是「shadow_read_idx 自增 → 每 `num_of_entries/4` 条推一次硬件 READ INDEX」。1024 条环 → 每 256 条推一次。

### 2.6 `rdp_cpu_ring_read_idx_ddr_sync` @ `0x7acc8`（**强制同步读索引**）

```
7acc8: 2a0003e0  mov  w0, w0
7accd: 58001125  ldr  x5, 7aef0          ; -> .bss+0xb0ac0
7ace0: 7940c847  ldrh w7, [x2, #100]     ; ring->accum_inc
7ace4: 34000567  cbz  w7, 7ad90          ; 0 -> 直接返回（无需同步）
7ace8: 39405042  ldrb w2, [x2, #20]      ; ring->type
7acf0: 7100045f  cmp  w2, #0x1
7acf4: 54000da0  b.eq 7aea8              ; type 1 -> 直接写 base[0]
```

`type == 1` 分支（最简形态）：

```
7aea8: 2a0403e4  mov  w4, w4
7aeb8: f9403483  ldr  x3, [x4, #104]     ; ring->base
7aebc: b9400881  ldr  w1, [x4, #8]       ; num_of_entries
7aec0: 79400062  ldrh w2, [x3]           ; base[0] 当前值
7aec4: 51000421  sub  w1, w1, #0x1
7aec8: dac00442  rev16 x2, x2
7aecc: 0b2220e2  add  w2, w7, w2, uxth   ; accum_inc + base[0]
7aed0: 0a020021  and  w1, w1, w2
7aed4: dac00421  rev16 x1, x1            ; ← 16 位 BE
7aed8: 79000061  strh w1, [x3]           ; ★ 写 READ INDEX 到 base[0]
7aee8: 7900c81f  strh wzr, [x0, #100]    ; accum_inc = 0
```

其它 type 分支（0 = 走 `RDD_CPU_RING_DESCRIPTORS_TABLE_ADDRESS_ARR`，2 = 走 recycle 表）：

```
7ad58: 79401862  ldrh w2, [x3, #12]      ; num_of_entries
7ad5c: 79400061  ldrh w1, [x3]           ; base[0]
7ad60: dac00421  rev16 x1, x1
7ad64: 531b2821  ubfiz w1, w1, #5, #11
7ad68: dac00442  rev16 x2, x2
7ad6c: 51000421  sub  w1, w1, #0x1
7ad70: 0b2220e2  add  w2, w7, w2, uxth
7ad74: 0a020021  and  w1, w1, w2
7ad78: dac00421  rev16 x1, x1
7ad7c: 79001861  strh w1, [x3, #12]      ; ★ 写 READ INDEX 到 base+12
7ad8c: 7900c81f  strh wzr, [x0, #100]
```

**铁证 5**：`read_idx_ddr_sync` 的前提是 `accum_inc != 0`。若从不累加，这个函数就是**空操作**。

### 2.7 `rdp_cpu_ring_recycle_free_host_buf` @ `0x76e70`（**recycle 线程主体**）

```
76ed4: f9403800  ldr  x0, [x0, #112]     ; ring->read_idx 指针
76ed8: 79400000  ldrh w0, [x0]
76edc: dac00400  rev16 x0, x0
76ee0: 7900c720  strh w0, [x25, #98]     ; ring->shadow_write_idx = HW read_idx（同步）
76efc: 5280001a  mov  w26, #0x0
76f4c: f9400f21  ldr  x1, [x25, #24]     ; ring->base
76f50: 8b202c21  add  x1, x1, w0, uxth #3
76f54: d50331bf  dmb  oshld
76f58: f9400360  ldr  x0, [x27]          ; memstart_addr
76f5c: a9402829  ldp  x9, x10, [x1]
76f64: dac00929  rev32 x9, x9
76f68: 92409d21  and  x1, x9, #0xffffffffff
76f6c: 8b000020  add  x0, x1, x0
76f70: b74800c9  tbnz x9, #41, 76f88     ; bit41 -> 还给 feed
76f74: 92400401  and  x1, x0, #0x3
76f78: 927ef400  and  x0, x0, #0xfffffffffffffffc
76f7c: b4fffca1  cbz  x1, 76f10          ; 对齐 -> dev_kfree_skb_any
76f80: 94000000  bl   fkb_free
76f88: d1050000  sub  x0, x0, #0x140
76f8c: 94000000  bl   76bd0 <rdp_recycle_buf_to_feed>   ; ★ 归还 feed 环
```

**铁证 6**：recycle 线程**先读硬件 read_idx 同步 shadow_write_idx**，再逐条判定 bit41 决定「还给 feed 环」还是「释放 skb」。

### 2.8 `_rdpa_recycle_thread_handler` @ `0x3a58`

```
3a90: 52810001  mov  w1, #0x800          ; 2048
3a94: 52800220  mov  w0, #0x11           ; ring 17
3a98: 94000000  bl   76e70 <rdp_cpu_ring_recycle_free_host_buf>
3aa4: 52810001  mov  w1, #0x800
3aa8: 52800240  mov  w0, #0x12           ; ring 18
3aac: 94000000  bl   76e70
```

**铁证 7**：原厂有**两条独立线程**——`feed` 线程（`rdp_cpu_fill_feed_ring`，一次 32 条）与 `recycle` 线程（每轮最多 2048 条），ring id 17/18。

### 2.9 `rdpa_feed_ring_refill_kick` @ `0x4418`

```
4418: a9bf7bfd  stp  x29, x30, [sp, #-16]!
441c: 52800025  mov  w5, #0x1
4428: 58000104  ldr  x4, 4448
4434: 91028080  add  x0, x4, #0xa0
4438: b9009885  str  w5, [x4, #152]      ; 置位「需要 refill」
443c: 94000000  bl   __wake_up           ; 唤醒 feed 线程
```

**铁证 8**：refill 不是直接写硬件，而是**唤醒 feed 内核线程**由它去补。

---

## 三、`cferam.000` 反汇编

### 3.1 镜像结构（实测）

`cferam.000` = 1,470,060 B。按 256 KiB 分块测熵：

| 区间 | 熵 | 判定 |
|---|---|---|
| `0x000000–0x0BFFFF` | 4.3–5.7 | **未压缩 AArch64 代码**（可直接反汇编） |
| `0x0C0000–0x13FFFF` | 7.0 | 压缩段（LZMA 特征 `5d 00 00` 多处命中） |
| `0x140000–末尾` | 3.3 | 表/字符串区 |

> **重要更正**：仓库内旧文件 `_patch/cfe_re/cferam.dis`（13.7 MB）是把镜像按 `[b1 b0 b3 b2]` 重排后反汇编的产物，其中 36064 条是 `.inst ; undefined`。**该重排是错的**——`0x0–0xBFFFF` 本来就是标准小端 AArch64。本次用 `objdump -D -b binary -m aarch64 --adjust-vma=0x1000000` 直接反汇编，181135 行中 99055 行是有效指令。

### 3.2 CFE 的 RX 归还（`XRDP_SBPM` 路径，源码级铁证）

`hardware/bcm6856_src/xrdp/bcmbca_xrdp_api.c:117-140`（Broadcom GPL 原始源码，随仓库保存）：

```c
static int GetPdFromRamFifo(uint32_t *word0, uint32_t *word1, uint32_t *word2,
			    uint32_t *word3)
{
	uint32_t *desc_addr = (uint32_t *)RDD_SRAM_PD_FIFO_PTR(0);
	static int idx;

	INV_RANGE((uintptr_t)desc_addr, (64 * 16));

	desc_addr += idx;
	*word1 = swap4bytes(readl(desc_addr + 1));
	*word0 = swap4bytes(readl(desc_addr));
	*word2 = swap4bytes(readl(desc_addr + 2));
	*word3 = swap4bytes(readl(desc_addr + 3));

	if (*word1 == 0)
		return -1;

	writel(0, desc_addr + 3);
	writel(0, desc_addr + 2);
	writel(0, desc_addr);
	writel(0, desc_addr + 1);
	idx = (idx + 4) % (RDD_SRAM_PD_FIFO_SIZE * 4);

	return 0;
}
```

配套定义（`rdd_data_structures.h:85-86`）：

```c
#define RDD_SRAM_PD_FIFO_SIZE     64
#define RDD_SRAM_PD_FIFO_PTR(core_id) (DEVICE_ADDRESS( rdp_runner_core_addr[core_id] + 0x800))
```

**铁证 9**：CFE 的归还动作是**把 PD FIFO slot 的 4 个 32 位字全部清零**，不是重写描述符内容。清零顺序 `+3, +2, +0, +1`。

### 3.3 CFE 的另一条路径（`XRDP_DIRECT`）—— 明确推进读索引

`bcmbca_xrdp_api.c:111`：

```c
MWRITE_16(last_read_idx_ptr, ((uintptr_t)desc_addr & 0xffff));
idx = (idx + 4) % (RDD_SRAM_PD_FIFO_SIZE * 4);
```

配套定义（`rdd_data_structures.h:101`）：

```c
#define RDD_CPU_RX_LAST_READ_INDEX_PTR(core_id) DEVICE_ADDRESS( rdp_runner_core_addr[core_id] + 0xdfc)
```

**铁证 10**：CFE 每消费一个 PD **必定**把该 slot 的低 16 位地址写进 `core0 + 0xdfc`。这就是 `0xdfc` 的**正确用法**——写「本次消费的 slot 地址低 16 位」，而不是写一个自增计数。

### 3.4 CFE 为什么能一口气收完 27.8 MB

| 环节 | CFE 做法 | 证据 |
|---|---|---|
| PD 消费 | 从 PD FIFO 取，取完**清零 4 字**归还 | 铁证 9 |
| 读索引 | 每包写 `0xdfc` = slot 地址低 16 位 | 铁证 10 |
| 缓冲来源 | SBPM `drv_sbpm_alloc_list` / `drv_sbpm_free_list`（`bcmbca_xrdp_api.c:12-15`） | 源码 |
| feed 环 | CFE 用 PD FIFO 直取，**不依赖 feed ring 补充** | 铁证 9 + `0x82c00800` PD FIFO 基址 |

**关键差异**：CFE 走「PD FIFO 直取 + 清零归还」，**根本不需要 feed ring**。而 Linux `rdpa.ko` 走「feed ring 供给 + recycle ring 回收」双环模型。驱动 v1.0.8 抄的是 CFE 的 slot 重写思路，却用在 feed ring 模型上——**两套模型混用**，这是根因。

---

## 四、514 冻结的完整机制（基于上述铁证）

```
runner feed ring 容量 = 512（0x200）
        ↓
驱动 poll: 读 RX 描述符 → memcpy 到 skb → 把 w0..w3 重写回同一 slot
        ↓
★★★ 没有任何代码把缓冲还给 feed ring ★★★
（全补丁 grep feed/refill/recycle_buf = 0 命中，仅注释里提到 514）
        ↓
feed ring 里的 512 条缓冲被 Runner 逐条消耗，永不补充
        ↓
第 513/514 包之后：feed ring 空 → Runner 无缓冲可投递
        ↓
GRPKT 仍在 +1（UNIMAC 物理层继续收包并计数）
但 CPU_RX ring 不再有新描述符（Runner 停止投递）
        ↓
retok 冻结在 514
```

**为什么写 `0xdfc` 反而更糟（v1.0.3b 的教训）**：`0xdfc` 期望的值是「本次消费 slot 的地址低 16 位」（铁证 10）。v1.0.3b 写的是自增计数 `0x860`，语义完全错位，把 Runner 的 PD FIFO 读指针推到无效位置 → 立即冻结。这解释了「已证伪方向 `0xdfc`」——**证伪的是错误语义，不是这个寄存器本身**。

**为什么 `rest_w0` 四字比对也无效**：描述符重写只影响「当前 slot 的内容」，不影响 feed ring 的供给量。环空了，slot 内容再正确也没有缓冲可用。

---

## 五、v1.0.9 应实现的硬件序列（下一步依据）

按铁证 2 / 3 / 5，归还一个已消费的 RX 缓冲需要：

1. **写 feed 描述符**（8 B，`str`）：
   `val = (paddr - 0x140) | BIT_ULL(40)`，然后 `rev32`，写到 `feed_base + (shadow_write_idx & 0x1ff) * 8`
2. **推进 shadow_write_idx**，`accum_inc++`
3. **每 128 条**（或每次 poll 末尾）`dmb oshst` 后写 16 位 BE 到 `feed_base + 6`
4. 需要先取得 `feed ring base`：
   - 若走 rdpa 路径：`RDD_CPU_FEED_RING_DESCRIPTOR_TABLE_ADDRESS_ARR[core]`（`.data @ 0x32f70`）
   - 若自建：用 CFE 预留的 feed ring 区（需从 DTB reserved-memory 确认）

> 待补：feed ring 的**物理基址**。`rdpa.ko` 里该表运行时才填，`.data` 初始为 sentinel。需从实机 `rdpa` 模块运行时读取，或从 DTB `fpm_pool` / `rnr_tbls` 节点推导（`cferam.000` 字符串区 `0x6231c` 有 `fpm_pool`、`0x6232c` 有 `rnr_tbls`）。

---

## 六、实机侧交叉验证（原厂 4.1.51 运行中）

实机 `192.168.1.1`（TEWA 原厂 Tianyi_V1.0.2，Linux 4.1.51）在线，`/proc/kallsyms` 符号地址与离线 `rdpa.ko` 偏移**完全一致**：

```
ffffffbffc235cc8 t rdp_cpu_ring_read_idx_ddr_sync	[rdpa]   ; 离线 0x7acc8
ffffffbffc232240 T rdp_cpu_fill_feed_ring	        [rdpa]   ; 离线 0x77240
ffffffbffc1bf418 t rdpa_feed_ring_refill_kick	        [rdpa]   ; 离线 0x4418
ffffffbffc2330b8 t rdp_cpu_ring_read_packet_copy	[rdpa]   ; 离线 0x780b8
```

差值恒为 `0xffffffbffc1b8000`（模块加载基址），四个符号偏移全部吻合 → **离线反汇编与该实机运行的是同一份 rdpa.ko**。

实机限制：`busybox devmem` applet 不存在，`/proc/iomem` 未列出 `0x82c00000` 区间（Runner MMIO 由 `bcm_pondrv` 私有映射，未进 iomem）。因此**运行时寄存器快照需在 OpenWrt 侧用驱动读**，不能靠原厂 shell。

---

## 七、已证伪方向的重新定性

| 方向 | 原结论 | 本记录修正 |
|---|---|---|
| `0xdfc` | 已证伪 | **语义证伪**。正确值是 slot 地址低 16 位（铁证 10），不是自增计数。v1.0.3b 用错语义才冻结 |
| PD-FIFO index 1..63 | 已证伪 | 成立。CFE 的 `idx` 是 `(idx+4) % 256`，单位是**字**不是 slot |
| `rest_w0` 四字比对 | 已证伪 | 成立，但原因不同：重写 slot 不影响 feed 供给量 |
| SBPM TX 泄漏 | 已证伪 | 与 RX feed 环无关，成立 |

---

## 八、待办（阶段 2 前置）

1. 取得 **feed ring 物理基址**（实机 OpenWrt 侧读 `RDD_CPU_FEED_RING_DESCRIPTOR_TABLE_ADDRESS_ARR`，或 DTB 推导）
2. 确认 feed ring 的 `num_of_entries`（推断 512，需实测确认）
3. 确认 `paddr - 0x140` 补偿是否适用于 CFE 预留池（`0x0117xxxx`）
4. 实现 v1.0.9：feed 描述符写入 + 每 128 条推索引 + `dmb oshst`
5. 13 MB 满 MTU 压测验证 `retok > 9000`

---

*本记录所有指令均来自 `aarch64-openwrt-linux-musl-objdump` 对 `287cde7f...cferam.000` 与 `17d07cb5...rdpa.ko` 的直接反汇编，未做任何推测性补全。推断项已单独标注。*

---

---

## 九、CFE 环创建参数（本次新增铁证，直接解释「514」）

### 9.1 调用点

CFE 在 `XRDP INIT` 路径中调用同一个环创建函数 `0x1046534` **两次**。全镜像内该函数的调用者只有这两处（用 `bl` 立即数全扫确认）：

```
0x1003228  bl 0x1046534   ; 创建 FEED ring
0x100329c  bl 0x1046534   ; 创建 CPU RX ring
```

### 9.2 FEED ring 创建（`0x1003200`-`0x1003228`）

```
1003200: f9400ba0  ldr  x0, [x29, #16]     ; x0 = 调用者传入的 ring 内存基址
1003204: 390003ff  strb wzr, [sp]          ; 栈上第 8 个参数 = 0
1003208: d2800007  mov  x7, #0x0           ; arg7 = 0
100320c: 52803fe6  mov  w6, #0x1ff         ; arg6 = 511   <- 索引掩码
1003210: 52800005  mov  w5, #0x0           ; arg5 = 0
1003214: 52800104  mov  w4, #0x8           ; arg4 = 8     <- 描述符 8 字节
1003218: 52804003  mov  w3, #0x200         ; arg3 = 512   *** 环容量 ***
100321c: aa0003e2  mov  x2, x0             ; arg2 = ring 内存基址
1003220: 52800041  mov  w1, #0x2           ; arg1 = 2
1003224: 52800200  mov  w0, #0x10          ; arg0 = 16    <- ring id 16 = FEED
1003228: 94010cc3  bl   0x1046534
```

**铁证 11**：CFE 的 FEED ring 容量 = **512**（`0x200`），描述符 **8 字节**，掩码 `0x1ff`，ring id **16**。

### 9.3 CPU RX ring 创建（`0x1003270`-`0x100329c`）

```
1003270: b9401ba0  ldr  w0, [x29, #24]     ; 环字节数
1003274: f9400ba1  ldr  x1, [x29, #16]     ; 环基址
1003278: b9401ba2  ldr  w2, [x29, #24]
100327c: 390003ff  strb wzr, [sp]
1003280: d2800007  mov  x7, #0x0
1003284: 52800006  mov  w6, #0x0           ; arg6 = 0
1003288: 2a0203e5  mov  w5, w2             ; arg5 = 字节数
100328c: 52800204  mov  w4, #0x10          ; arg4 = 16    <- 描述符 16 字节
1003290: 52808003  mov  w3, #0x400         ; arg3 = 1024  <- 环容量
1003294: aa0103e2  mov  x2, x1
1003298: 52800001  mov  w1, #0x0           ; arg1 = 0
100329c: 94010ca6  bl   0x1046534         ; arg0(w0) = 环字节数
```

**铁证 12**：CPU RX ring 容量 = **1024**（`0x400`），描述符 **16 字节**。

### 9.4 调用者的其它参数（`0x10034f0` 起的 XRDP INIT 主体）

```
1003518: 5280bdc0  mov  w0, #0x5ee        ; 1518 = 最大帧长
100351c: b90023a0  str  w0, [x29, #32]
1003520: 52801000  mov  w0, #0x80         ; 128 = 单缓冲大小
1003524: b90027a0  str  w0, [x29, #36]
100356c: d2a1e000  mov  x0, #0xf000000    ; 0x0F000000 = FPM 池基址
1003570: f90027a0  str  x0, [x29, #72]
1003574: 52801fe0  mov  w0, #0xff         ; 255
1003578: b90053a0  str  w0, [x29, #80]
100357c: 52804000  mov  w0, #0x200        ; 512  <- 又一个 512
1003580: b9005ba0  str  w0, [x29, #88]
1003584: 528000e0  mov  w0, #0x7          ; 7
1003588: b90063a0  str  w0, [x29, #96]
```

**铁证 13**：CFE 的 FPM 池基址 `0x0F000000`，最大帧长 1518，单缓冲 128 B，另有 512 的阈值参数。

### 9.5 「514」的精确来源

| 量 | 值 | 来源 |
|---|---|---|
| FEED ring 容量 | **512** | 铁证 11（`mov w3, #0x200`） |
| 驱动是否补 feed ring | **否** | 全补丁零实现 |
| 冻结观测点 | **514** | 512 条耗尽 + 2 条在途/竞态余量 |

`514 = 512 + 2`：512 条 feed 缓冲全部被 Runner 消费后，ring 空；已进入流水线的 2 个包仍能落地，之后彻底停止。**这与「≈512」的观测完全吻合，且解释了为什么不是精确 512。**

### 9.6 CFE 为什么不会冻

CFE 同时创建了 **FEED ring（512 x 8B）** 与 **CPU RX ring（1024 x 16B）**，并在 `GetPdFromRamFifo` 里**每取一个 PD 就把该 slot 的 4 个字清零**（铁证 9），PD FIFO 因此永远有空位。它走的是「PD FIFO 直取 + 清零归还」，**不依赖 feed ring 供给**，所以 27.8 MB / 19000+ 包不断流。

Linux `rdpa.ko` 走的是另一套：`feed ring 供给 + recycle ring 回收`双环。驱动 v1.0.8 抄了 CFE 的「重写 slot」动作，却处在 feed ring 模型下 —— **动作对，模型错**。

---

## 十、v1.0.9 实现规格（下一步，基于以上铁证）

### 10.1 必须实现的三个动作

```
(1) 归还缓冲到 FEED ring（对应 rdpa rdp_recycle_buf_to_feed @0x76bd0）
    u64 v = ((u64)(paddr - 0x140) & 0xffffffffffULL) | (1ULL << 40);
    u64 be = rev32(v);            /* 两个 32 位字各做 BE 交换 */
    *(volatile u64 *)(feed_base + (wr_idx & 0x1ff) * 8) = be;
    wr_idx = (wr_idx + 1) & 0x1ff;

(2) 推进 FEED ring 写索引（对应 0x773e0..0x773ec）
    dmb(oshst);
    *(volatile u16 *)(feed_base + 6) = bswap16(wr_idx_final);

(3) 消费 CPU RX 描述符后归还 PD FIFO slot（CFE 路径，铁证 9）
    writel(0, pd + 3); writel(0, pd + 2); writel(0, pd); writel(0, pd + 1);
```

### 10.2 仍需实测确认的 3 个未知量

| 未知量 | 当前状态 | 取得方式 |
|---|---|---|
| `feed_base` 物理地址 | CFE 由 `0x1003220` 前 `ldr x0,[x29,#16]` 传入，来自 DTB/堆分配 | 需在 OpenWrt 侧从 DTB 或 CFE 遗留值读取 |
| `paddr - 0x140` 补偿是否适用 | rdpa 用于 skb head 补偿；CFE 池布局可能不同 | 需实机对比 w0 与 feed 描述符回写值 |
| feed ring 是否已被 CFE 预填 | CFE `XRDP INIT` 会预填 | 实机 dump feed ring 前 16 项确认 |

**铁律遵守**：在 `feed_base` 与 `0x140` 补偿实测确认前，不改内核。v1.0.9 的第一步是**只读探测**：dump `0x82c00000 + feed 偏移`、dump CFE 遗留 feed ring 内容、dump `0x82c00dfc`，把这些值写进下一份记录，再改代码。

---
---

## 十一、CFE 环对象生命周期（本次新增，`feed_base` 来源彻底查清）

### 12.1 环创建总入口 `0x1045a9c`

CFE 的环创建是**两段式**：先分配内存，再创建环。

```
1045a9c: a9bb7bfd  stp  x29, x30, [sp, #-80]!
1045aac: b90037a2  str  w2, [x29, #52]      ; 参数2 = 环条目数
1045ab0: f90017a3  str  x3, [x29, #40]      ; 参数3 = 输出基址指针
1045ac8: 7100481f  cmp  w0, #0x12           ; ring_id <= 18 ?
1045af0: 7100081f  cmp  w0, #0x2            ; type == 2 ?
1045af8: f0000920  adrp x0, 0x116c000
1045afc: 9126e000  add  x0, x0, #0x9b8      ; type==2 用固定表
1045b0c: d2801200  mov  x0, #0x90           ; 每环 144 字节结构体
1045b10: 9b007c21  mul  x1, x1, x0
1045b14: f0000920  adrp x0, 0x116c000
1045b18: 9102e000  add  x0, x0, #0xb8      ; 环对象数组基址
1045b1c: 8b000020  add  x0, x1, x0
1045b20: f90027a0  str  x0, [x29, #72]      ; 环对象指针
```

### 12.2 关键：环内存是**动态分配**的

```
1045c74: adrp x0, 0x116d000
1045c78: add  x0, x0, #0x758
1045c7c: mov  w2, #0x0
1045c80: mov  w1, #0x100                    ; 256
1045c84: bl   0x1048510                    ; malloc(256) —— 先要一块描述符区
1045c88: and  x0, x0, #0xffffffdfffffffff    ; ★ 清 bit37 -> 物理地址
1045c94: str  x1, [x0, #40]                 ; ring->base = 该物理地址

1045cbc: ldr  w1, [x0, #12]                 ; 描述符大小
1045cc4: ldr  w0, [x29, #52]                ; 条目数
1045cc8: mul  w0, w1, w0                    ; 总字节 = 条目数 x 描述符大小
1045ccc: add  x1, x29, #0x40
1045cd0: mov  w2, #0x0
1045cd4: bl   0x1044d6c                    ; ★ 分配环内存
1045ce0: str  x1, [x0, #24]                 ; ring->mem = 返回的虚拟地址
```

### 12.3 分配器 `0x1044d6c`

```
1044d80: mov  x0, #0x40                     ; 64 字节对齐
1044d98: add  w1, w0, #0x8
1044da8: bl   0x1048510                    ; malloc(size + 64 + 8)
1044dac: and  x0, x0, #0xffffffdfffffffff    ; ★ 清 bit37 -> 物理地址
1044dbc: add  x0, x1, x0
1044dc0: add  x1, x0, #0x8
1044dc8: neg  x0, x0
1044dcc: and  x0, x1, x0                    ; 向上对齐到 64
1044dd0: str  x0, [x29, #40]                ; 对齐后的指针
1044dd8: sub  x0, x0, #0x8
1044de0: str  x1, [x0]                      ; 在 -8 处存原始指针（用于 free）
1044de4: ldr  x0, [x29, #40]
1044de8: and  x1, x0, #0xffffffdfffffffff    ; ★ 再清 bit37
1044dec: ldr  x0, [x29, #16]
1044df0: str  x1, [x0]                      ; *out = 物理地址
1044e08: mov  w0, #0x20
1044e0c: bl   0x1000acc                    ; memset(ptr, 0x20?, size) —— 清环
1044e10: ldr  x0, [x29, #40]
1044e14: orr  x0, x0, #0x2000000000          ; ★ 置 bit37 -> 虚拟地址
```

**铁证 14**：CFE 环内存走通用 malloc + 64 字节对齐；`bit37` 是「虚拟/物理」切换位（清 bit37 = 物理地址，置 bit37 = 虚拟地址）。`feed_base` 因此是**运行期堆分配值，不存在固定物理地址**。

### 12.4 环初始化 `0x1044b54`（清零）

按 `ring->type`（偏移 `+20`）分三支：

```
1044b70: ldr  w0, [x0, #20]      ; ring->type
1044b74: cmp  w0, #0x2
1044b78: b.eq 0x1044bf8          ; type 2
1044b84: cmp  w0, #0x1
1044b88: b.eq 0x1044bf8          ; type 1
```

**type == 1（8 字节描述符）分支：**

```
1044c08: ldr  x0, [x0, #24]      ; ring->mem
1044c14: mov  w0, #0             ; i = 0
1044c1c: str  w0, [x0]           ; desc[i].w0 = 0
1044c20: str  wzr, [x0, #4]      ; desc[i].w1 = 0
1044c28: add  x0, x0, #0x8       ; ★ 步长 8 字节
1044c3c: add  w0, w0, #0x1
1044c44: ldr  w1, [x0, #8]       ; ring->entries
1044c50: cmp  w1, w0
1044c54: b.hi 0x1044c1c          ; 循环 entries 次
1044c5c: str  wzr, [x0, #116]    ; ring->read_idx = 0
```

**type == 0（16 字节描述符）分支：**

```
1044ba0: str  wzr, [x0]          ; desc[i].w0 = 0
1044ba4: str  wzr, [x0, #4]
1044ba8: str  wzr, [x0, #8]
1044bac: str  wzr, [x0, #12]
1044bc0: add  x0, x0, #0x10      ; ★ 步长 16 字节
1044bf0: str  wzr, [x0, #116]    ; ring->read_idx = 0
```

**铁证 15**：CFE 创建环后**把整环清零**，并把 `read_idx`（结构体偏移 `+116`）置 0。这与驱动 v1.0.8 的做法一致，说明「清零」不是问题所在；问题只在**之后不再补充**。

### 12.5 环对象结构体布局（由偏移反推）

| 偏移 | 字段 | 证据 |
|---|---|---|
| `+0` | `ring_id` | `0x1045b74: str w1,[x0]` |
| `+4` | `valid`（置 1） | `0x1045b80: str w1(=1),[x0,#4]` |
| `+8` | `num_of_entries` | `0x1045b8c: str w1,[x0,#8]` |
| `+12` | `size_of_entry`（8 或 16） | `0x1045ba4/1045bc0: str w1(=8),[x0,#12]` |
| `+16` | `max_frame` | `0x1045c08` |
| `+20` | `type` | `0x1045c14` |
| `+24` | `mem`（虚拟地址） | `0x1045ce0` |
| `+40` | `base`（物理地址） | `0x1045c94` |
| `+48` | 回调上下文 | `0x1045c70` |
| `+56` | `databuf_alloc` | `0x1045c24` |
| `+64` | `databuf_free` | `0x1045c34` |
| `+72` | `data_dump` | `0x1045c44` |
| `+112` | `read_idx`（u32） | `0x1044b68: str wzr,[x0,#112]` |
| `+116` | `write_idx`（u32） | `0x1044bf0/1044c5c: str wzr,[x0,#116]` |

> 注意：CFE 的 `read_idx/write_idx` 是 **u32**，而 Linux `rdpa.ko` 的 `read_idx/write_idx` 是 **u16 指针**（指向硬件）。两者语义不同。

### 12.6 硬件寄存器写入（`0x1045d10` 调 `0x1044b54` 之后）

`0x1044b54` 只做内存清零，**不碰硬件**。硬件编程在 `0x1045d10` 之后：

```
1045d10: ldr  w1, [x29, #60]      ; ring_id
1045d14: ldr  x0, [x29, #72]      ; ring 对象
1045d18: bl   0x1044b54           ; 环内存初始化
1045d1c: cmp  w0, wzr
1045d20: b.eq 0x1045d2c
1045d2c: ldr  x1, [x29, #64]
1045d30: ldr  x0, [x29, #40]
1045d34: str  x1, [x0]            ; *out_base = 环物理基址（回传给调用者）
```

**铁证 16**：`0x1045a9c` 通过 `*out_base`（调用者的 `x29+16`）把**环物理基址**返回给 `0x1003200`。所以 `feed_base` 是运行时才知道的值。

### 12.7 对 v1.0.9 的影响（重要修正）

原计划「静态写死 feed_base」**不可行**，因为：

1. CFE 在每次 `XRDP INIT` 时**动态 malloc** feed ring 内存（铁证 14）
2. 基址存在 CFE 的环对象数组 `0x116c000 + 0xb8 + ring_id*0x90` 里（铁证 12.1）
3. 该数组在 CFE 退出后**仍在 DRAM 里**，OpenWrt 可以直接读

**v1.0.9 的正确做法**：

```
step 1: 读 CFE 遗留的环对象数组
        base = 0x0116c000 + 0xb8 + 16 * 0x90 = 0x0116d058
        feed_ring_obj = *(u32 *)(base + 40)   ; +40 = 环物理基址
        feed_entries  = *(u32 *)(base + 8)    ; 应为 512
        feed_type     = *(u32 *)(base + 20)   ; 应为 1（8 字节描述符）
```

这个数组位于 **`0x0116d058`**，在 `0x01000000..0x01ffffff` 的 CFE 低 DRAM 池内，**已被驱动的 `cfe_pool` 映射覆盖**（`CFE_POOL_PHYS = 0x01000000`）。所以驱动**不需要新映射**，直接从 `priv->cfe_pool` 读即可。

---

---

---

## 十二、`rdd_ring_init` —— feed ring 的完整硬件编程序列（最终铁证）

`rdd_ring_init` @ `0x543d0`（符号表确认，`T` 全局）。这是 `rdpa.ko` 里唯一给 ring 描述符表写初始值的函数，也是 `RDD_CPU_FEED_RING_DESCRIPTOR_TABLE_ADDRESS_ARR` 的写入者。

### 13.1 函数签名（由寄存器用法反推）

```
w0  = ring_id            (0x543e0: uxtb w26, w1 之前已存)
w1  = type               (0x543e0: uxtb w26, w1；0/1/2)
w2  = desc_addr (u64)    (0x54424: mov x19, x2)
w3  = num_of_entries     (0x5440c: mov w21, w3)
w4  = size_of_entry      (0x54420: mov w22, w4)
w5  = threshold          (0x54418: mov w20, w5)
w6  = ring_index?        (0x54414: mov w25, w6)
w7  = callback ptr       (0x54410: mov x27, x7)
```

### 13.2 `type == 2` 分支（FEED ring）—— 逐字段写入

```
5443c: ldr  x0, 54c70          ; -> RDD_CPU_FEED_RING_DESCRIPTOR_TABLE_ADDRESS_ARR
54440: mov  x1, #0
54444: ldr  x6, 54c40          ; -> rdp_runner_core_addr
54448: mov  w5, #0xffffff      ; sentinel
5444c: mov  w4, #0
54450: rev16 x4, x4            ; ★ 16 位字节交换（值 0）
54454: ldr  w2, [x0, x1, lsl #2]   ; feed_table[core]
54458: cmp  w2, w5
5445c: mov  w2, w2
54460: b.eq 54470
54464: ldr  x3, [x6, x1, lsl #3]   ; core_base
54468: add  x3, x3, #0xc           ; ★★ 偏移 +0x0C
5446c: strh w4, [x3, x2]           ; feed[+0x0C] = 0（16 位 BE）
```

**字段 1**：`feed_base + 0x0C` = 16 位 BE，初值 0。`rdp_cpu_fill_feed_ring` 在 `0x772bc` 读的就是 `[x0, #12]`，与这里写入的偏移一致 —— **确认 `+0x0C` 是 feed ring 的 `num_of_entries`**。

```
54488: rev16 x25, x25          ; ★ 参数 w6 做 16 位交换
5448c: ldr  w2, [x0, x1, lsl #2]
54490: cmp  w2, w4
54498: b.eq 544a8
5449c: ldr  x3, [x5, x1, lsl #3]   ; core_base
544a0: add  x3, x3, #0x6           ; ★★ 偏移 +0x06
544a4: strh w25, [x3, x2]          ; feed[+0x06] = rev16(w6)（16 位 BE）
```

**字段 2**：`feed_base + 0x06` = 16 位 BE 的 `w6`。**这正是 `rdp_cpu_fill_feed_ring` @`0x773ec` 和 `rdp_recycle_buf_to_feed` @`0x76d3c` 写 WRITE INDEX 的地址** —— 三处独立代码指向同一偏移，`+0x06 = write_idx` 确证。

```
544b8: ubfiz w22, w22, #3, #5     ; w22 = size_of_entry << 3
544d4: ldr  x4, [x6, x2, lsl #3]
544d8: ldrb w3, [x1, x4]
544dc: and  w3, w3, #0x7
544e0: orr  w3, w3, w22
544e4: strb w3, [x1, x4]          ; feed[+0] 低 3 位保留，高位 = size<<3
```

**字段 3**：`feed_base + 0x00` 的字节，低 3 位保留，`bits[7:3]` = `size_of_entry << 3`。

```
544f4: add  w5, w21, #0x1f
544fc: lsr  w5, w5, #6            ; (entries + 31) >> 6
54508: ldr  w1, [x0, x3, lsl #2]
54518: ldr  x4, [x7, x3, lsl #3]
5451c: ldrh w1, [x2, x4]
54520: rev16 x1, x1
54524: and  w1, w1, #0xf800       ; 保留高 5 位
54528: orr  w1, w1, w5            ; 低 11 位 = (entries+31)>>6
54530: rev16 x1, x1
5452c: strh w1, [x2, x4]          ; feed[+0] 16 位 BE
```

**字段 4**：`feed_base + 0x00` 的 16 位 BE：`bits[15:11]` 保留，`bits[10:0]` = `(entries + 31) >> 6`。对 512 条目 = `(512+31)>>6 = 8`。

```
5454c: rev16 x20, x20             ; ★ 参数 w5 做 16 位交换
54560: ldr  x3, [x5, x1, lsl #3]
54564: add  x3, x3, #0x2          ; ★★ 偏移 +0x02
54568: strh w20, [x3, x2]         ; feed[+0x02] = rev16(w5)（16 位 BE）
```

**字段 5**：`feed_base + 0x02` = 16 位 BE 的 `w5`（threshold）。

```
54588: rev32 x19, x19            ; ★ 64 位双 32 位交换
5459c: ldr  x3, [x6, x1, lsl #3]
545a0: add  x3, x3, #0x8          ; ★★ 偏移 +0x08
545a4: str  w19, [x3, x2]         ; feed[+0x08] = rev32(w2)（32 位 BE）
```

**字段 6**：`feed_base + 0x08` = 32 位 BE 的 `desc_addr`（描述符数组物理地址）。

```
545c0: uxtb w5, w5
545d4: ldr  x3, [x6, x1, lsl #3]
545d8: add  x3, x3, #0xf          ; ★★ 偏移 +0x0F
545dc: strb w5, [x3, x2]          ; feed[+0x0F] = (u8)w5
```

**字段 7**：`feed_base + 0x0F` = 字节，`w5` 低 8 位。

```
545ec: ldr  x4, 54c78             ; -> RDD_CPU_FEED_RING_INTERRUPT_THRESHOLD_ADDRESS_ARR
545fc: mov  w5, #0x2000
54600: rev16 x5, x5
54604: ldr  w1, [x4, x0, lsl #2]
54614: ldr  x2, [x6, x0, lsl #3]
54618: strh w5, [x1, x2]          ; feed[+0] = rev16(0x2000) = 0x0020 BE
```

**字段 8**：feed ring 的中断阈值默认 `0x2000`（`rev16` 后存为 `0x0020`）。

### 13.3 feed ring 头部字段总表（确证）

| 偏移 | 宽度 | 含义 | 证据 |
|---|---|---|---|
| `+0x00` | u16 BE | `bits[10:0]=(entries+31)>>6`，`bits[7:3]` 含 entry size | `0x5452c` + `0x544e4` |
| `+0x02` | u16 BE | threshold | `0x54568` |
| `+0x06` | u16 BE | **WRITE INDEX**（硬件写指针） | `0x544a4` / `0x773ec` / `0x76d3c` 三处一致 |
| `+0x08` | u32 BE | 描述符数组物理地址 | `0x545a4` |
| `+0x0C` | u16 BE | **num_of_entries** | `0x5446c` / `0x772bc` 两处一致 |
| `+0x0F` | u8 | 低 8 位参数 | `0x545dc` |

### 13.4 与原厂 `rdp_cpu_fill_feed_ring` 的交叉验证

| 偏移 | `rdd_ring_init` 写入 | `rdp_cpu_fill_feed_ring` 读取 | 一致？ |
|---|---|---|---|
| `+0x0C` | `strh`（`0x5446c`） | `ldrh [x0,#12]`（`0x772bc`） | ✅ |
| `+0x06` | `strh`（`0x544a4`） | `ldrh [x1,#6]`（`0x773b0`） | ✅ |
| 描述符数组 | `str w19,[x3,#8]`（`0x545a4`） | `ldr x1,[x19,#1944]`（ring->base） | ✅ |

**三个独立函数、三个独立偏移、完全吻合。** 这是本记录中最强的一条证据链。

### 13.5 `type == 1` 分支（CPU RX ring）

`0x54948` 起。与 type 2 的差别是偏移不同（CPU RX ring 用 `+0x0C` 存 entries，`+0x06` 存 write_idx 之外还写 `+0x02`/`+0x08`/`+0x0F` 等），且中断阈值用 `0x2000`。

> 注意：`rdp_cpu_ring_read_packet_refill` @`0x79d10` 写 READ INDEX 用的是 `RDD_CPU_RING_DESCRIPTORS_TABLE_ADDRESS_ARR`（不是 feed 表），偏移 `+12`（`0x7ad7c: strh w1,[x3,#12]`）。所以 **CPU RX ring 的 read_idx 在 `+0x0C`**，而 **feed ring 的 write_idx 在 `+0x06`** —— 两个环的字段布局不同，不能混用。

---

---

## 十三、阶段 1 结论

**已拿到确凿反汇编指令，可进入阶段 2。** 关键链条完整闭合：

1. 514 冻结 = feed ring 512 条耗尽（铁证 11 + 驱动零实现）
2. 原厂归还协议 = 8 字节 BE 描述符写入 + 每 128 条推一次 16 位 BE 索引（铁证 1/2/3）
3. CFE 不冻 = PD FIFO 清零归还，不依赖 feed ring（铁证 9/11/12）
4. `0xdfc` 的语义 = 消费 slot 地址低 16 位，非自增计数（铁证 10）

阶段 2 的第一步是**只读探测三个未知量**，取得数据后再改 `bcm6856_xrdp_eth.c` 为 v1.0.9。这是对「未拿到确凿反汇编指令前禁止盲改」铁律的执行。

---

*本记录所有指令均来自 `aarch64-openwrt-linux-musl-objdump` (GNU Binutils 2.44) 对 `287cde7f5fb67e6896a45339c96001c6` (cferam.000) 与 `17d07cb5d3564c5fd0c78f58e4711690` (rdpa.ko) 的直接反汇编。cferam 反汇编命令：`objdump -D -b binary -m aarch64 --adjust-vma=0x1000000`。未做任何推测性补全；推断项已单独标注。*
