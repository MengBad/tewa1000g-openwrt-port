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

## 七、第 97 轮：探针可行性前提已核实

实测（实机 6.12.120，无 KASLR）：
- find_module @ ffffffc0800b5d00（T，kallsyms 可见，两次读数一致）
- kallsyms_lookup_name @ ffffffc0800d4560
- module_address_lookup / __module_address 均可见
- cmdline 无 kaslr -> 地址稳定，可用函数指针直接调用
- rdpa.ko .bss: VMA=0 size=0x2b6878，.bss+0xb0ac0 在范围内（合法）

实现 v1.0.23 只读探针的剩余前提：
1. 需要内核真正的 struct module 定义（含 core_layout.base/size），
   用户态 tools 头是截断版，必须取内核源码 include/linux/module.h 的完整定义。
2. .bss+0xb0ac0 处结构的内部布局需从反汇编交叉确认：
   - feed shadow_write_idx 在 +2018 (0x7e2)
   - CPU ring 描述符表指针字段名/偏移待定
3. 该探针只读、RAM 镜像、不写 TX/Flash -> 红线内，但尚未实现。

在结构布局未精确确认前，不写可能读错偏移的探针（避免假数据误导）。

## 八、第 97 轮续：struct module 布局已确认（6.12 新模型）

内核 6.12 的 struct module 用 module_memory 数组（不再是 core_layout）：
- enum mod_mem_type { MOD_TEXT=0, MOD_DATA, MOD_RODATA, ... }
- struct module_memory { void *base; unsigned int size; ... }
- struct module { ... struct module_memory mem[MOD_MEM_NUM_TYPES]; }

探针可用标准头包含后：
  struct module *m = find_module("rdpa");   /* 指针从 kallsyms 取 */
  void *base = m->mem[MOD_DATA].base;        /* .data+.bss 合并段 */

唯一剩余缺口：.bss+0xb0ac0 是相对 .bss section 起点，
而 MOD_DATA.base 是 .data 段起点；两者之间可能有 padding，
静态无法 100% 确定 .data->bss 偏移，需上机只读实测校准。

探针第一版应只打印：
  find_module("rdpa") 指针、mem[MOD_DATA].base/size、
  ELF .data size、.bss size，用于校准 .data->bss 偏移。
不读/写具体 ring 字段，先校准地址。

红线内：只读、RAM 镜像、无 TX/Flash 写。


## 八、第 109 轮：发现驱动漏写 vendor 的 shadow write index（可证伪 bug）

精读 rdp_recycle_buf_to_feed（rdpa.ko @ 0x76c60-0x76ca8）：
- 76c64: str x2,[x6,w5,uxtw #3]    ; 描述符写入环 — 每次归还
- 76c74: strh w4,[x19,#2018]       ; shadow write_idx 写入 — 每次归还，无条件
- 76c78: cmp w3,#0x80              ; 计数到128
- 76c98: dmb oshst                 ; 屏障
- 之后: feed[+6] = BE16(write_idx) ; 每128次

驱动 xrdp_feed_refill_one 只做了 feed[+6] 的每128次写（对应后半段），
**完全漏掉了 76c74 的 [x19+2018] 每次写**（x19=.bss+0xb0ac0）。

假设：Runner 用 [x19+2018] 的 shadow write idx 判断 feed ring 有无新 buffer。
驱动不写它 -> 虽然描述符写进了 DRAM、feed[+6] 也每128次更新，
但 Runner 看的 shadow 没动 -> 认为没有可收 buffer -> 冻结。

这与实测吻合：feed_refilled=279 但 wi 几乎不动、retok 停滞。

待验证（红线内）：
1. 确认 [x19+2018] 与 cfe_pool ring object 的关系
2. 若是独立 shadow，v1.0.24 补写它（驱动侧、RAM 镜像、不碰 TX）
3. 判据：13MB scp 是否通关、wi 是否推进

红线：本轮纯静态反汇编，未写任何硬件。
