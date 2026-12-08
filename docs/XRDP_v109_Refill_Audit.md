# v1.0.9 Feed-Ring Refill 静态复核 — Gate 1 审计结论

> 审计时间：2026-12-09 03:55 (Asia/Hong_Kong)
> 审计对象：`mainline_6.12_patches/0006-bcm6856-xrdp-eth-diagnostic-driver.patch`（v1.0.9，driver 2973 行）
> 审计者：DSH Coordinator（Lead），**只做静态复核，未触碰 COM3 / 未访问 192.168.1.1**
> 权威证据：`docs/XRDP_514_Freeze_Disasm_Findings.md`（`cferam.000` + `rdpa.ko` 反汇编）

本文件只记录**能定位到具体代码行 + 具体指令**的结论。凡是推断，明确标注「推断」。
铁律沿用 playbook §3.2 / §5.3：未拿到确凿指令前不改内核；同一假设实机失败后禁止连续盲改超过 2 轮。

---

## 一、结论速览

| # | 项 | 结论 | 证据等级 |
|---|---|---|---|
| D1 | `xrdp_feed_refill_one()` 的 ENOSPC 保护读 `feed[+0x06]` 用了 `le16_to_cpup` | **缺陷**：该字段是大端（`rev16` 后 `strh`），且驱动自己就用 `cpu_to_be16` 写它 | 铁证（指令级） |
| D2 | 该 ENOSPC 保护拿 `feed[+0x06]`（写索引）当读指针比较 | **缺陷**：`+0x06` 是**写**索引；原厂比的是 `shadow_read_idx`（`76c1c: cmp w1, w6`） | 铁证（指令级） |
| D3 | feed 描述符的字节序变换 | **缺陷**：驱动实现了完整 64 位 REV，原厂是 **REV32**（每个 32 位字内各自换序，字位置不变） | 铁证（指令级） |
| — | 五重 TX 熔断 / PON 寄存器 / mtd 分区 | **零触碰**（grep 为空），安全红线无违规 | 铁证（grep） |

---

## 二、D1：ENOSPC 保护的大小端写反

驱动源码（`bcm6856_xrdp_eth.c:1948-1952`）：

```c
	/* Do not overrun the read pointer the Runner has published. */
	if (next == (le16_to_cpup((const __le16 *)
				  ((const u8 *)priv->cfe_pool +
				   priv->feed_ring_off + 0x06)) & 0xffff))
		return -ENOSPC;
```

同一个函数稍后写这个字段时（`:1969-1973`）用的是**大端**：

```c
		writew(cpu_to_be16((u16)next),
		       (void __iomem *)((u8 *)priv->cfe_pool +
					priv->feed_ring_off + 0x06));
```

原厂 `rdpa.ko` 在 `773d0` 明确 `rev16` 后才 `strh` 到 `+6`：

```
773d0: dac00463  rev16 x3, x3        ; ← 转回 16 位大端
773ec: 78216843  strh w3, [x2, x1]   ; ★ 写 feed ring WRITE INDEX（16 位 BE）
```

**结论**：读回时用 `le16_to_cpup` 得到的是字节交换后的垃圾值。这个保护条件实际上在比较一个无意义数字，**既不能防止越界，也可能误触发 `-ENOSPC` 把 refill 全部丢掉**。

---

## 三、D2：比较的是写索引，不是读索引

`docs/XRDP_514_Freeze_Disasm_Findings.md` §2.4 铁证 3 与 §13.5 明确：

> `0x7ad7c: strh w1,[x3,#12]` → **CPU RX ring 的 read_idx 在 `+0x0C`**，而 **feed ring 的 write_idx 在 `+0x06`** —— 两个环的字段布局不同，不能混用。

原厂的满环判定（`76c1c`）比的是**自己维护的 `shadow_read_idx`**，不是 MMIO 里的 `+0x06`：

```
76c08: b9478a62  ldr  w2, [x19, #1928]   ; num_of_entries
76c10: 794fc266  ldrh w6, [x19, #2016]   ; shadow_read_idx
76c14: 1ac20881  udiv w1, w4, w2
76c18: 1b029021  msub w1, w1, w2, w4     ; slot = wr % entries
76c1c: 6b06003f  cmp  w1, w6
76c20: 54000a40  b.eq 76d68              ; 满 -> 走「回收 + 统计」
```

而 `shadow_read_idx` 是由 recycle 线程从**硬件 read_idx 指针**同步来的（`76ee0: strh w0, [x25, #98]`），那个指针在 ring 结构体 `+112`，**不是 feed 环 MMIO 头部的 `+0x06`**。

**结论**：即使把 D1 的大小端修好，`next == feed[+0x06]` 仍然是把「我们自己上次推出去的写索引」当成「Runner 的读指针」来比，语义完全不对。当前证据**不足以**在驱动侧正确实现这个保护 —— feed 环的硬件读指针偏移尚未从反汇编中定位。

**处置**：v1.0.10 不猜偏移，改为**保守上限**策略（见 §五），并在 dmesg 里把 `feed[+0x00..+0x0F]` 的原始字 dump 出来，用一次实机启动把读指针字段坐实。

---

## 四、D3：REV32 被实现成了完整 64 位 REV

驱动源码（`:1955-1957`）：

```c
	val = ((u64)(paddr + FEED_HEADROOM) & 0xffffffffffULL) | FEED_OWN_BIT;
	be = ((u64)__builtin_bswap32((u32)(val >> 32))) |
	     (((u64)__builtin_bswap32((u32)val)) << 32);
```

原厂只有一条 `rev32`：

```
76c5c: b2580042  orr  x2, x2, #0x10000000000   ; bit40 = OWN/valid
76c60: dac00842  rev32 x2, x2                  ; ← 注意：rev32，不是 rev
76c64: f82558c2  str  x2, [x6, w5, uxtw #3]    ; ★ 写 feed 描述符
```

AArch64 `REV32 <Xd>, <Xn>` 的语义是**在每个 32 位字内部反转字节，字的位置不变**；完整 64 位反序是 `REV`。

设原始 64 位值 `V = H:L`（H 高 32 位、L 低 32 位），`str x2` 以**小端**落内存：

| 实现 | 内存 bytes[0..3] | 内存 bytes[4..7] |
|---|---|---|
| 原厂 `rev32` | `bswap32(L)` | `bswap32(H)` |
| 驱动 `be` 表达式 | `bswap32(H)` | `bswap32(L)` |

**两者相差一次「高低 32 位字互换」。** 驱动写进 feed 描述符的 8 字节，物理地址字段被搬到了另一个 32 位字里 —— Runner 读到的地址是错的。

> 这与 `docs/XRDP_514_Freeze_Disasm_Findings.md` §2.3 铁证 2 的原文一致：「`rev32`（**两个 32 位字各做 BE 交换**）」。
> 驱动注释写的是 "two 32-bit BE words"，但代码实现的是完整 64 位反序 —— 注释与实现不符，实现与反汇编不符。

**数值实证**（`paddr = 0x01170000`，`val = 0x0000010001170140`，`H=0x00000100`、`L=0x01170140`）：

| 实现 | `str` 落内存的 8 字节 | 字0（应放地址） | 字1（应放标志） |
|---|---|---|---|
| 原厂 `rev32` @`76c60` | `01 17 01 40 00 00 01 00` | `0x01170140` ✅ | `0x00000100`（bit8=OWN）✅ |
| 驱动 v1.0.9 | `00 00 01 00 01 17 01 40` | `0x00000100` ❌ | `0x01170140` ❌ |
| v1.0.10 候选 | `01 17 01 40 00 00 01 00` | `0x01170140` ✅ | `0x00000100` ✅ |

驱动与原厂**相差一次高低 32 位字互换**，物理地址与 OWN 标志被整体对调。Runner 读到的地址字段是 `0x00000100`，即一个位于 256 字节处的非法缓冲。

**推断（未实证）**：即便 D1/D2 都修好，D3 单独就足以让 refill 发布的缓冲全部不可用，Runner 仍会在 512 处耗尽，`retok` 依旧冻在 514。这与 v1.0.8「修了 SBPM 泄漏仍卡 514」的现象并不矛盾 —— 两条路径都指向同一个观测值，但只有 D3 属于「本次新增代码自身有 bug」。

---

## 五、v1.0.10 候选修复（已生成补丁，未编译、未上机）

| 缺陷 | v1.0.10 处置 |
|---|---|
| D1 | 读回统一用 `be16_to_cpup`，与写入的 `cpu_to_be16` 对称 |
| D2 | 删除「拿 `+0x06` 当读指针」的错误比较；改为**保守窗口上限** `feed_entries - 64` 未推送即拒绝 refill，并在 dmesg 一次性 dump `feed[+0x00..+0x0F]` 原始 16 位字，供实机坐实真正的读指针偏移 |
| D3 | 改为 `REV32` 语义：`be = bswap32(L) | (bswap32(H) << 32)`，并加注释说明与原厂 `76c60` 的对应关系 |

**未做**：不改 `0x82c00800` doorbell、不改 CFE-TX publish、不改八槽 OWN 扫描、不引入任何 SBPM 分配。PON 相关寄存器零触碰。

---

## 六、与实机的关系（Gate 3 前置条件）

1. v1.0.9 的 13 MB 压测**仍必须跑完并留证**：它是判断 D3 推断是否成立的唯一手段。若 v1.0.9 意外通过，说明 D3 推断错误，需重新解释（例如 Runner 对描述符另有一套解释）。
2. 无论 v1.0.9 结果如何，D1 都是**无条件缺陷**（大小端写反，与硬件行为无关），必须修。
3. `scripts/m1_gate3_audit.py` 是只读审计器，只解析日志文件，**不打开 COM3、不访问 192.168.1.1**，用于把压测日志转成 PASS/FAIL 判定。

---

## 七、Gate 1 安全红线复核（grep 实证）

```
$ grep -n '82db209c|82db0004|82db2004|82db2030|82db00e0|82db2048|82db204c|LASER_OE' bcm6856_xrdp_eth.c
（空）

$ grep -n 'mtd0|mtd2|mtd3|mtd4|ubiformat|saveenv' bcm6856_xrdp_eth.c
（空）

$ grep -n 'writel(0.*800|memset.*800' bcm6856_xrdp_eth.c
（空）
```

- **PON 寄存器零触碰**：v1.0.9 是纯以太网驱动，不碰任何 `0x82db****` GPON/WAN_TOP 寄存器，不存在解锁 TX 发光的可能。
- **分区零触碰**：驱动内无任何 mtd/ubiformat 逻辑。
- **doorbell 未被清零**：v1.0.4 的教训（`0x82c00800` 清零导致 TX 死锁）在 v1.0.9 中未被回退。
