# M1 第 100 轮：retok 机制确认 + CFE 微码描述符表线索

> 时间：2026-12-09
> 方法：静态（驱动代码 + cferam.dis 反汇编）
> 证据等级：retok=强（代码路径），CFE 表=弱（需交叉引用）

---

## 一、retok 增长机制（强证据，确认上轮判断）

bcm6856_xrdp_eth.c:3168 的 `priv->rx_retired_ok++` 在 if 块**外面**：
- 只要描述符通过 rested 检查 + paddr 校验就 +1
- 不管是不是真的新包
- PD FIFO 路径（xrdp_rx_pd_fifo）只 done++，不增 retok

结论：retok 从 100→164 的增长不代表真实收包，与 ri=wi=57 恒定一致。
"retok 增长是缓存重放"判断得到代码级确认。

## 二、CFE 微码描述符表线索（弱证据）

cferam.dis（1.47MB 二进制的反汇编）在 0x10a36d4~0x10a378c 有一张表：
```
0x82c00805, 0x82c00e08, 0x82c00800/01/02/03, 0x82c40744
每项元数据：0x100(256), 0x4, 0x10, 0x1 等
```
0x82c40744 与已知 CFE CPU-TX desc ring 0x82c40780 相邻。
这可能是 CFE 的 buffer/ring 配置表，但：
- 表项都是 undefined 常量，未直接对应 ring 索引读写指令
- 未交叉引用到代码里使用这些表项的位置
- 不能据此断定哪个是 CPU RX ring 头

方向保留，但**证据太弱，不据此下结论或写硬件**。

## 三、本轮结论

- retok 机制坐实：不是真收包计数
- CFE 反汇编路径证据薄弱，继续盲搜产出低
- M1 根因仍是 CFE/mainline 跨固件世界（见 M1_CFE_RDPA_DISCOVERY.md）

## 四、红线

纯静态，未写任何硬件、未加载 M2、未碰 Flash。
