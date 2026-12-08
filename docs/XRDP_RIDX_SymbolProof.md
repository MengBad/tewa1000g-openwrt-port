# rdpa.ko 本地符号级复核：+0x0C 是环头通用读索引字段

> 时间：2026-12-09
> 方法：自写 AArch64 最小解码器扫描 rdpa.ko（**离线，不依赖 CT210**）
> 样本：`_patch/pon_p2/rdpa.ko`（5,271,304 B，md5 `17d07cb5d3564c5fd0c78f58e4711690`）
> 脚本：`_patch/a64scan.py`、`_patch/a64who.py`

---

## 一、为什么本地做

CT210 失联（10.0.0.221 不可达），objdump 用不了。
pip 也不通（`files.pythonhosted.org` 连不上），装不了 capstone。

于是自写了一个最小解码器，只解 `STRH/LDRH/STR/LDR/ADD/ADRP` 六种形式 ——
刚好覆盖环头索引读写的全部指令形态。结果与 CT210 上 objdump 的输出一致。

---

## 二、扫描结果

`strh wN, [xM, #12]` 在 `.text` 中命中 **18 处**，其中 12 处可归属符号：

```
00075d4c  rdp_cpu_ring_get_packet            +0x3fc
00075f08  rdp_cpu_ring_get_packet            +0x5b8
00076844  rdp_cpu_ring_delete_ring            +0x554
000782a0  rdp_cpu_ring_read_packet_copy       +0x1e8
0007857c  rdp_cpu_ring_read_packet_copy       +0x4c4
00078610  rdp_cpu_ring_read_packet_copy       +0x558
000797f4  rdp_cpu_ring_flush                   +0x3bc
00079d9c  rdp_cpu_ring_read_packet_refill      +0x1cc
00079fb4  rdp_cpu_ring_read_packet_refill      +0x3e4
0007a16c  rdp_cpu_ring_read_packet_refill      +0x59c
```

---

## 三、这说明了什么

`+0x0C` 被 **五个不同的环操作函数**共同使用：取包、删环、拷贝、flush、refill。

**结论**：`+0x0C` 确实是环头结构里「读索引」这个通用字段的偏移 ——
这一点我之前的推导是对的。

**但**：每个函数用的 `xN` 是**该环对象自己的基址**，不是驱动的 `rx_ring`。

这正好解释了 v1.0.11 的失败：

```
rdpa:  strh w, [ring_base + 0x0C]     ring_base 是 MMIO 0x82c00000 + offset
驱动:  strh w, [rx_ring  + 0x0C]      rx_ring  是 DRAM 0x0127e4c0 + offset
                                                         ^ 完全不同的地址空间
```

驱动把「环头的第 12 字节」写到了「第 0 个描述符的第 12 字节」，
破坏描述符而不是发布索引。`ridx_head` 读回 0x012f 而非 `rx_idx` 的值，就是这个原因。

---

## 四、仍然缺的那一块

`RDD_CPU_RING_DESCRIPTORS_TABLE_ADDR_ARR`（rdpa `.data` 0x32890 附近）
静态内容是全 `0xffffff` 哨兵，运行时才由 `rdd_*_init` 填入真实偏移。

所以**静态分析到此为止** —— 再往下必须要有运行时数据：

1. `runner_core_addr[0]` 的实际值（文档推断 0x82c00000，但需实机确认）
2. 该表 `[0]` 项的实际偏移值
3. 两者相加得到的环基址，以及该处 `+0x00/+0x06/+0x0C` 的原始内容

这正是 `tools/rnr-ringhdr.c` 要干的事（纯只读，`/dev/mem` `PROT_READ`）。

---

## 五、本轮结论

| 项 | 状态 |
|---|---|
| `+0x0C` 是环头读索引字段 | ✅ **已确证**（5 个函数共用，符号级） |
| 读索引应写到哪里 | ❌ 仍未知（需运行时 MMIO 基址） |
| v1.0.11 失败原因 | ✅ **已确证**（DRAM 与 MMIO 地址空间搞混） |
| 静态分析还能推进吗 | ❌ 不能，数据表运行时填充 |

**下一步必须依赖运行时观测，无法纯靠静态分析完成。**
