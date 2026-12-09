# M1 实时实测：ri=wi 恒定、GRPKT 增长、drop_inval 暴涨 —— 终结性数据

> 时间：2026-12-09 09:20 UTC
> 来源：v1.0.18 镜像运行后，xrdp_debug=Y，跑 13MB scp 时的 HWSNAP POLL 11 秒采样
> 证据等级：**实测**（本次抓到完整 HWSNAP POLL 行，非转录）

---

## 一、实验方法

```bash
ssh root@192.168.1.1 'echo 1 > /sys/module/bcm6856_xrdp_eth/parameters/xrdp_debug'
ssh root@192.168.1.1 'dmesg -c'          # 清空
scp 13mb.bin root@192.168.1.1:/tmp/      # 设备 RX 方向，13,107,200 B
sleep 25; ssh root@192.168.1.1 'dmesg | grep HWSNAP'
```

xrdp_debug 是 0644，运行时开启，**无需重新编译**。

---

## 二、11 秒采样的三个常量与一个变量

```
rx_idx=58  retok=147  retbad=6  feed_refilled=147  feed_wr=147
ri=57  wi=57  ri_adv=1  ri_stall=146        <- 全部恒定

drop_inval: 25,540,117 -> 27,092,088       <- 每秒 +141,000
```

### 2.1 ri=wi=57 恒定 —— Runner 没投 CPU RX ring

11 秒内读索引和写索引都停在 57，**一步不动**。
这是实测，终结了"环格式"方向：无论描述符格式、归还方式、feed 怎么改，
Runner 根本不往这条环写东西。

### 2.2 GRPKT=0xd8ec（55,532）—— UMAC 在收包

UMAC 硬件收包计数器很高，说明**包确实到了芯片**，链路和 UMAC 正常。

### 2.3 drop_inval 每秒 +141,000 —— 驱动空转扫描

hrtimer 每 1ms 扫整个 1024 槽环，其中约 140 个槽 `w2 bit31` 无效被计数。
**这个数字不代表丢包，代表驱动在扫一个空环的残留内容。**
之前把它当丢包证据是误读。

### 2.4 scp 失败（exit 255），eth0 只收 177 包

13MB 完全没传完。UMAC 收到 55,532 包但驱动只交付 147 个 ——
缺口在 Runner→CPU 投递环节。

---

## 三、修正后的完整图景

```
网线 → UMAC 收包（GRPKT=55,532）        ✅ 正常
        ↓
Runner 内部处理                          ？未知
        ↓
CPU RX ring（ri=wi=57，恒定空）          ❌ 没有包投递
        ↓
驱动 hrtimer 空扫（drop_inval 暴涨）     ❌ 拿不到包
        ↓
scp 卡死
```

问题锁定在 **Runner 到 CPU 的投递路径**。这与之前所有环格式假设无关。

---

## 四、对之前结论的影响

| 结论 | 状态 |
|---|---|
| 514 冻结 | 修正：不是冻结，是 ri 从初始化后就没动过（这次是 57） |
| drop_inval 代表丢包 | 撤回：代表空扫计数 |
| 改走 PD FIFO | 撤回（见 M1_V118_CORRECTION.md）|
| 微码不是我们的 | 成立（INST 0/8）|
| 问题在 Runner→CPU 投递 | **新增，实测支持** |

---

## 五、下一步

真正的未知：**Runner 收到 UMAC 的包后，为什么不往 CPU RX ring 投？**

候选：
1. CFE 微码（不是我们的）根本不实现 CPU RX ring 投递，只做别的（如直接转发）
2. Runner 需要配置某个寄存器才启用 CPU 投递
3. 包被 Runner 送到别处（不是 CPU RX ring 也不是我们误读的 PD FIFO 索引表）

验证方向：既然 VMDK 里的 CFE 微码在工作且能转发 27.8MB，
需要搞清楚 CFE 的 `GetPdFromRamFifo` 到底从哪个地址、用什么结构取包。
在拿到这个答案前，不再改驱动。

---

## 六、红线

全程未写 mtd0/mtd2，未 ubiformat、切槽、冷启；镜像在 RAM 运行。
