# v1.0.18 实测中真正有价值的结构数据

> 时间：2026-12-09
> 来源：`docs/logs/m1_v118_all_probes.md` raw 串口（强证据）
> 说明：本文只记录可直接观测的结构，不做未证实的因果推论

---

## 一、两个 ring object 的实时快照（open 时）

两次采样（7.6s 和 16.4s）完全一致：

```
feed-obj@0116c9b8: id=16 valid=1 entries=512 esz=8 maxf=2048 type=2
                  mem=01175b80 base=01175a18 ri=57 wi=56

cpuring-obj@0116c0b8: entries=1024 esz=16 type=0
                     mem=0127e4c0 base=0127e368 ri=57 wi=57
```

### 1.1 关键读数

| 环 | ri | wi | 状态 |
|---|---|---|---|
| feed ring (512×8) | 57 | **56** | wi < ri，异常 |
| CPU RX ring (1024×16) | 57 | 57 | **ri==wi，环空** |

**CPU RX ring 的 ri==wi 且两次采样不变 —— Runner 没有往里投包。**

这是实测，不再是转录：open 时环就是空的，16 秒后仍然空。

### 1.2 feed ring 的 wi=56 < ri=57

feed ring 的写索引比读索引小 1。若环是环形缓冲，wi 落后 ri 意味着
消费者（Runner）读得比生产者（驱动 refill）快，或索引回绕。
这个 1 的差值与 514=512+2 的冻结数有可能相关，但**不能据此下结论**。

---

## 二、SCAN 找到的非零指针（mem 前 344 字节）

```
mem-384: le32 faafa123     <- 魔数/校验值？
mem-368: le32 00000100
mem-352: le32 0127e340     <- 指向 0x0127e340（base 0x0127e368 前 0x28）
mem-080: le32 012824d8     <- 指向 DRAM 另一区
mem-064: le32 0127e490     <- 指向 mem+0x50
```

这些是描述符链的 next 指针或环管理结构，说明 CPU RX ring 的
描述符数组确实被初始化并互相链接。环存在，但没有数据流入。

---

## 三、Inst 探针（唯一无歧义的强结论）

```
verdict: swap_match=0/8 raw_match=0/8 -> firmware NOT ours
```

`0x82c10000` 的微码与 `fw_binary_0.bin` 完全不同，是 CFE 加载的。

---

## 四、这次实验没拿到什么（诚实边界）

1. **HWSNAP POLL 行 0 条** —— 脚本在探针打印后提前退出，
   没抓到 hrtimer 周期输出的 retok/ri/GRPKT 运行时数据。
2. **没有跑 13MB 压测** —— 这次只验证了探针，没做流量测试。
3. **PD FIFO 的结论已撤回**（见 M1_V118_CORRECTION.md）——
   那 3 个非零 slot 是 6-entry 管理索引表，不是包。

---

## 五、下一步（基于本次实测，不基于猜测）

需要一个**持续观测**实验，一次回答三个问题：

1. 跑 13MB scp 时，CPU RX ring 的 ri/wi 是否变化？
2. feed ring 的 wi 是否追上 ri？
3. GRPKT（UMAC 收包）与 retok（驱动交付）的差值如何演化？

方法：驱动加一个 debugfs 或周期打印，每 2 秒 dump 两个 ring object 的 ri/wi + retok + GRPKT；
启动后跑 scp，抓 20 秒。这是二值判据的实测版。

只要 ri 始终等于 wi 而 GRPKT 在涨，就能确认：Runner 根本不投 CPU RX ring，
无论格式怎么改。这将终结持续了 10 个版本的环格式探索。

---

## 六、红线

全程未写 mtd0/mtd2，未 ubiformat、切槽、冷启；镜像在 RAM 运行。
