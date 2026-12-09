# v1.0.21 RINGHDR 实测：base[0] READ INDEX 假设被证伪

> 时间：2026-12-09
> 方法：v1.0.21 RINGHDR 只读探针 + 13MB scp，实机
> 证据等级：强（实机 dmesg）

---

## 一、实测数据

空闲态：
```
RINGHDR base=0127e368 mem=0127e4c0 retok=100 be16: 0000 x8
RINGHDR base=0127e368 mem=0127e4c0 retok=111 be16: 0000 x8
```

13MB scp 期间：
```
retok 133 -> 164 (+31)
base[0..7] 恒定 0000（8 个 BE16 都不变）
scp rc=255, eth0 RX 190 包
```

## 二、结论

反汇编 rdp_cpu_ring_read_idx_ddr_sync @ 0x7acc8 的 strh w1,[x3] (x3=ring->base)
确实写 base[0]，但这条 CPU RX ring 的 base[0] 恒为 0 且 retok 在涨。
因此 base[0] 不是这条 CPU RX ring 的有效 READ INDEX，
或该反汇编段属于另一种 ring type（feed/TX），不适用于 CPU RX ring。
**v1.0.22 不应写 base[0]——死路。**

## 三、本轮同时确认的好消息

1. 串口桥完全正常：用 CFE-reuse 脚本复用已等待的 CFE 提示符、发 CR 唤醒、
   直接 loadb，成功加载 Image.v121，探针全部打印。之前 no CFE 是启动脚本时序问题，
   不是硬件问题。
2. RINGHDR 探针本身正确：base=0127e368 与反汇编/实测一致，读数可信。
3. scripts/boot_from_cfe_ready.py 是可靠的镜像加载路径。

## 四、M1 剩余方向

12+ 版本排除了：环格式、refill、字节序、读索引位置、归还格式、CPU RX ring 投递、
PD FIFO 投递、消费者接线、ack、base[0] READ INDEX。
事实仍是：UMAC 收包、Runner 执行、但 CPU 两条环都拿不到持续投递。
剩余：加载自己的 Runner 微码（M2，需用户批准写 TX），或反汇编 CFE 微码找真正收包出口。

## 五、红线

未写 mtd0/mtd2，未 ubiformat、切槽、冷启，未写 TX 寄存器。镜像在 RAM。
