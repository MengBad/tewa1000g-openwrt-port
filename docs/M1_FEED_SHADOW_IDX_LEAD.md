# M1 路线 A 新线索：驱动漏写 vendor 的 shadow_write_idx ([x19+2018])

> 时间：2026-12-09
 > 方法：反汇编 rdp_recycle_buf_to_feed @ 0x76bd0 对比驱动 xrdp_feed_refill_one
> 证据等级：强（指令级）+ 假设（需上机验证）

---

## 一、vendor rdpa 的两次 write-index 写入

- 76c74: strh w4,[x19,#2018]   ; shadow_write_idx = next (host-endian, 无 rev16)
- 76c98: dmb oshst             ; barrier
- 76d3c: strh w3,[x2,x1]       ; feed[+0x06] = BE16(write_idx)

x19 = per-core feed 控制结构 (76bf4 从 [76e40] 载入)；x2/x1 = feed ring header + 6。

## 二、驱动现状

xrdp_feed_refill_one 只写 feed[+0x06] (BE16)，对应 76d3c。
没有写 [x19+2018] 的 shadow_write_idx。

## 三、假设（待验证）

feed ring 实测 wi=56 几乎不动、ri=57，驱动 feed_refilled=147 但 Runner 不投新包。
可能 Runner 用 shadow_write_idx([x19+2018]) 判断有无新 buffer，
我们只写 feed[+6]，Runner 看不到 shadow 更新 -> 认为无可收 buffer。

## 四、验证前提（红线内）

1. 用 objdump -r 查 76e40 重定位符号，定位 x19 per-core 结构地址
2. 只读探针确认 [x19+2018] 当前值是否 = 我们写的 next
3. 若滞后，v1.0.23 补写 shadow（RAM 镜像、不写 Flash、不写 TX）

在只读确认前不写任何东西。

## 五、红线

纯静态分析。不加载 M2、不写 TX、不碰 Flash。

## 六、第 96 轮追加：x19 与 READ INDEX 全局同源（重大）

objdump -r 查 76e40 重定位：
- 76e40 -> .bss+0xb0ac0     ; x19 per-core feed 控制结构
- 76e48 -> rdp_core_to_image_map
- 76e68 -> memstart_addr

而 READ INDEX 函数 7acc0/7aef0 的重定位也是 .bss+0xb0ac0。
即 feed shadow idx 与 CPU ring 描述符表挂在同一个 rdpa 全局结构上。

推论：只要只读定位 .bss+0xb0ac0（rdpa 模块基址 + 固定偏移），
就能一次读到 feed shadow_write_idx(+2018) 和 CPU ring 描述符表，
同时验证两条线索。

定位方法（红线内、只读）：
- find_module("rdpa") 取 module_core 基址
- .bss 偏移从 ELF section header 计算（rdpa.ko 本地就有）
- 只读 dump 该结构 +2018 偏移、以及描述符表指针

在拿到实测值前仍不写任何东西。
