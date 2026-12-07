# TEWA-1000G (BCM6856) U-Boot 网络发包合入方案 + Reset 键 GPIO 方案

配套驱动：`drivers/net/ethernet/broadcom/bcm6856_xrdp_eth.c` **v0.7.0**
配套补丁：`target/linux/bcm4908/patches-6.12/906-bcm6856-xrdp-eth-diagnostic-driver.patch`（85719 B）

---

## 一、结论先行：CPU-TX 的真正门铃是 `0x82c00800`，不是 `0x82d00004`

三条互相独立的证据都指向同一个结论。

### 1.1 CFE 自己的机器码：**一条 MMIO 写都没有**

CFE 的静态镜像（`cferam.000`，加载基址 `0x01000000`，代码段 `0x01000000..0x0116e064`）逐条反汇编后：

* `cpu_tx_ring_init()` @ **VA `0x01046ac0`**
  只做两件事：循环 8 次调 `alloc(2048, 64)` 拿 8 个 2048 字节缓冲（存进全局数组 `0x116cb78[i]`），
  成功后 `printf("TX ring initialized. PD ring at %p\n", rdp_runner_core_addr[core] + ring_off[core])`。
  CFE 实机打印的 `0x82c40780` 就是这个值 → **环基址 `0x82c40780`，8 槽，每槽 16 字节**。
* `cpu_tx_send()` @ **VA `0x01046bb4`**（176 字节栈帧）

  | 步骤 | 机器码行为 |
  |---|---|
  | ① 长度检查 | `cmp w0,#0x7ff` → `len > 2047` 直接返回 −1，打印 `ERR: can't transmit buffer with length %u longer than %d` |
  | ② 选槽 | `idx = *(u32*)0x116cb70`（0..7），`frame = *(u64*)(0x116cb78 + idx*8)`，`pd = tx_buf_base + idx*16` |
  | ③ 等槽空 | 读 `pd[0]` bit7（OWN），忙则 `mdelay(1000)` 重试，最多 2 次，失败返回 **−4** |
  | ④ 拷帧 | `memcpy(frame, buf, len)` → `dsb sy` → `cache op 0x40`（clean） |
  | ⑤ 清 PD | `memset(pd, 0, 16)` |
  | ⑥ 填字段 | 见 1.2，逐字段经 `rev16/rev32` 转换 |
  | ⑦ 发布 | **最后**写 `pd[0] |= 0x80`（OWN） |
  | ⑧ 推进 | `idx == 7 ? 0 : idx+1`（8 槽环形，纯内存计数器） |

  整个函数**没有任何一条外设写**。它不敲门铃——发布动作就是 OWN 位本身。

### 1.2 CFE 的 16 字节 PD 字段布局（`b[n]` 为字节偏移，宿主内存小端，字段逐个 bswap）

```
b[12] |= 0x20                                     ABS
be16[b+6] = (保留 ~0x3fff) | (len & 0x3fff)        PACKET_LENGTH（14 位）
be16[b+0] = (保留 ~0x7fc0) | ((0x30+port) << 6)    BB / 端口选择器
b[8]  |= 0x10                                     TARGET_MEM_1
b[8]  |= 0x04                                     TARGET_MEM_0
be32[b+4] = (保留 ~0xffffc000) | (buf_phys << 14)  帧物理地址低 18 位
be32[b+0] = (保留 ~0x003fffff) | (buf_phys >> 18)  帧物理地址高 14 位
b[10] &= ~0x20 ; b[10] |= 0x10
b[0]  |= 0x80                                     OWN —— 必须是最后一次写
```

**这是 v0.5.x 一直发不出包的根本原因**：它把两个地址字段都留成了 0，
于是每个描述符都把 Runner 指向物理地址 `0x00000000`，芯片当然一个包也发不出去，
而 PD 的字面值看上去「和 CFE 留下的完全一样」——因为 CFE 留下的那份本来就是**已经发完的旧描述符**。

### 1.3 实机抓包：真正每帧变化的是 `0x82c00800`

U-Boot 侧 `drivers/net/bcmbca/xrdp/tx_cmd4.c` 的 `txsend4` 命令是从**活体 CFE 环的 before/after dump**
反推出来的，注释记录：

* `0x82d00004`（`RNR_CFG_CPU_WAKEUP`）—— **CFE 自己发送时它始终读回 0**，所以它不是 CPU-TX 路径的必需品。
* `0x82c00180` —— **CFE 发了几千帧它还是 0**，不是 egress counter，**绝不能用它做发包成败判据**。
* `0x82c00800` —— **每帧在 `0x01000010` ↔ `0x01000030` 之间翻转**，这才是握手/门铃字。
  （这也解释了驱动一直打印的 `fifo@82c00800=01000030`：那是 CFE 最后一帧留下的值。）

### 1.4 描述符字节序仍有一个未决点 —— v0.7 用实测裁决

两份资料对字节序的说法互相矛盾：

| 来源 | `+4` 的写法 |
|---|---|
| `tx_cmd4.c`（实机抓包，`readl()` 小端视角） | `(len << 22) \| 0x8041`，`+8 = 0x00100014`，`+12 = 0x00000020` |
| CFE `cpu_tx_send()` 反汇编（大端逐字段） | `b[6]` 14 位长度 + `b[4]` 地址低 18 位，两者共享同一个 32 位字 |

`boot30.log` 里 8 个槽的实测值是 `00000000 2e008041 00100014 00000020`，
而 `0x2e008041 >> 22 = 0xB8 = 184`……**注意这是残值，不是最后一帧长度**，
所以光看静态 dump 无法定案。**v0.7 因此同时实现两种格式，用 GTPKT 计数器裁决**（见第三节）。

---

## 二、U-Boot 侧要改的那一个函数

### 2.1 现状

`net_port/drivers/net/bcmbca/bcmbca_xrdp_eth.c` 已经正确挂好了标准网卡入口：

```c
static int bcmbca_xrdp_eth_send(struct udevice *dev, void *packet, int length)
{
        return bcmbca_xrdp_send(packet, length, priv->tx_port);   /* ← 问题在这里 */
}
...
.send = bcmbca_xrdp_eth_send,
```

底层 `bcmbca_xrdp_send()` 走的是厂家的 **SBPM 路径**
（`SBPM 0x82d99000` 申请 buffer number → 32 字节 GEN45 BBH PD 写到 `core0+0x50` → 敲 `0x82d00004`），
而这条路径在 U-Boot 里是**注定不通的**——`net_port/TX根因分析.md` 已经证明：

* `0x82c00050`（GEN45 PD 环）始终读回 0，`0x82c000dc`（BB dest）也是 0；
* **core0 的指令存储器写不进去**（写 8192 个字仍然读回 `000000fc`，core1/core2 可写）；
* 所以 core0 跑的是 NOP 微码，`0x82c00180` 的 egress 永远是 0。

**结论：U-Boot 里不要试图走厂家 SBPM 路径，直接复用 CFE 已经拉起来的 core2 CPU-TX 环。**

### 2.2 精确修改（可直接照抄）

在 `bcmbca_xrdp_eth.c` 顶部加常量：

```c
/* ---- CFE CPU-TX ring (core2), reused verbatim ---- */
#define XRDP_CORE2_BASE   0x82c40000UL
#define XRDP_TX_FRAME     0x000UL        /* 帧缓冲 */
#define XRDP_TX_PD        0x780UL        /* -> 0x82c40780 */
#define XRDP_PD_SLOTS     8
#define XRDP_HS_REG       0x82c00800UL   /* 握手/门铃字 */
#define XRDP_HS_A         0x01000010U
#define XRDP_HS_B         0x01000030U
#define XRDP_PD4_W2       0x00100014U
#define XRDP_PD4_BB       0x00000020U    /* BB_ID_TX_LAN */
#define XRDP_PD4_BN       0x8041U
#define XRDP_TX_LEN_MAX   0x3ffu         /* (len << 22) 只用 10 位 */
```

状态（文件级静态变量即可，U-Boot 单线程）：

```c
static u32 xrdp_hs_state = XRDP_HS_A;
static u32 xrdp_slot;
```

替换 `bcmbca_xrdp_eth_send()` 的实现：

```c
static int xrdp_cfe_send(const void *packet, int length)
{
        void *fb = (void *)(XRDP_CORE2_BASE + XRDP_TX_FRAME);
        u32 *pd  = (u32 *)(XRDP_CORE2_BASE + XRDP_TX_PD + xrdp_slot * 16);
        u32 len  = (length < 60) ? 60 : (u32)length;
        int guard;

        if (length <= 0 || length > 2047)
                return -EINVAL;
        if (len > XRDP_TX_LEN_MAX)
                return -EINVAL;

        /* 1) 帧落到 core2+0x000，不足 60 字节补零（以太网最小帧） */
        memset(fb, 0, len);
        memcpy(fb, packet, length);
        flush_dcache_range((ulong)fb, (ulong)fb + len);

        /* 2) 选槽并等上一帧被 Runner 取走（OWN 位） */
        for (guard = 0; guard < 2; guard++) {
                u32 w0 = readl(pd);

                if (!(w0 & 0x80))
                        break;
                udelay(1000);
        }

        /* 3) 16 字节 PD：四个小端字，长度在 bits[31:22] */
        writel(0,                                  pd + 0);
        writel((len << 22) | (XRDP_PD4_BN & 0x3ffff), pd + 1);   /* +4 */
        writel(XRDP_PD4_W2,                        pd + 2);      /* +8 */
        writel(XRDP_PD4_BB,                        pd + 3);      /* +12 */
        flush_dcache_range((ulong)pd, (ulong)pd + 16);
        mb();

        /* 4) 敲门铃：0x82c00800 每帧翻转 */
        xrdp_hs_state = (xrdp_hs_state == XRDP_HS_A) ? XRDP_HS_B : XRDP_HS_A;
        writel(xrdp_hs_state, (void *)XRDP_HS_REG);
        mb();

        /* 5) 推进 8 槽环形游标 */
        xrdp_slot = (xrdp_slot + 1) & (XRDP_PD_SLOTS - 1);
        return 0;
}

static int bcmbca_xrdp_eth_send(struct udevice *dev, void *packet, int length)
{
        return xrdp_cfe_send(packet, length);
}
```

要点：

1. **`flush_dcache_range()` 必须调**。U-Boot 在 aarch64 上默认开 D-cache，
   不 clean 的话 Runner 通过 DMA 读到的是 DRAM 里的旧数据（CFE 自己也是先 `dsb sy` 再 clean）。
2. **`pd + 1` 是 `+4` 字节**（`u32 *` 指针算术），不是 `pd + 4`。
3. **`0x82d00004` 一次都不要写**。CFE 自己都不写它，写了只会干扰 SBPM。
4. **`0x82c00180` 不要读来做判据**，它在这个镜像下恒为 0。
5. 如果实测发现长度位置不对（GTPKT 不动），把第 3 步换成 CFE 大端布局：

   ```c
   u8 b[16];
   u32 phys = (u32)(uintptr_t)fb;
   memset(b, 0, sizeof(b));
   b[12] |= 0x20;
   b[6] = len & 0xff; b[7] = (len >> 8) & 0x3f;      /* 14 位长度，大端 */
   b[0] |= ((0x30 + 0) << 6) & 0xff;                  /* BB = 0x30 */
   b[1] |= (((0x30 + 0) << 6) >> 8) & 0x3f;
   b[8] |= 0x10 | 0x04;
   /* 地址低 18 位 -> b[4..7] bits[31:14]；高 14 位 -> b[0..3] bits[21:0] */
   ...
   b[10] &= ~0x20; b[10] |= 0x10;
   memcpy(pd, b, 16);
   flush_dcache_range((ulong)pd, (ulong)pd + 16);
   b[0] |= 0x80;                       /* OWN 最后单独写一次 */
   writeb(b[0] | 0x80, (u8 *)pd);
   flush_dcache_range((ulong)pd, (ulong)pd + 1);
   ```

6. 想留现场诊断，直接加一个命令（照 `tx_cmd4.c` 的 `do_txbdt` 抄即可）：

   ```
   => md.l 0x82c40780 20        # 看 8 槽 PD
   => md.l 0x82c00800 1         # 看握手字
   => md.l 0x82da80a8 1         # UNIMAC GTPKT，发包前后各读一次
   ```

   GTPKT 递增 = 发包成功；不动就换格式再试一次。

### 2.3 验证顺序

```
1) md.l 0x82da80a8 1                  # 记下基线 GTPKT
2) ping 192.168.1.2（或 tftp 一次）     # 触发 U-Boot 发包
3) md.l 0x82da80a8 1                  # 必须比基线大
4) md.l 0x82c00800 1                  # 必须变成 0x01000010 或 0x01000030
5) md.l 0x82c40780 20                 # 8 槽，能看到刚写的那一槽
```

若 GTPKT 不动而 PD 确实写进去了 → 换成 CFE 大端布局；若 PD 都写不进去 → 检查 D-cache 清理。

---

## 三、Linux 侧 v0.7 的 autoprobe 与此方案的关系

v0.7 驱动已经把上面这套逻辑做成运行时自决：

* `tx_fmt=0`（默认）：首包时 `xrdp_tx_autoprobe()` 先按 **格式 A（小端 `(len<<22)|0x8041`）** 发一帧，
  读 `GTPKT@0x82da80a8`；不动就切 **格式 B（CFE 大端逐字段 + 帧物理地址）** 再发一帧再读；
  哪个动了就锁定哪个，并打印 `XRDP v0.7 PROBE: LOCKED format A/B`。
  两个都不动会明确打印
  `neither format moved GTPKT (stuck at %08x); the descriptor, the doorbell or the CPU-TX thread polling this ring is still wrong`。
* `tx_fmt=1` / `tx_fmt=2` 可跳过探测直接钉死格式。
* `->open()` 时无条件 dump 8 槽 × 4 个 32 位**原样字（`readl()` 不做 bswap）** + `0x82c00800` + GTPKT，
  这个 dump 是从硬件本身裁决字节序的证据，比任何反汇编都硬。

**所以 U-Boot 侧不必再猜**：先在 Linux 下跑一次 v0.7，dmesg 里 `LOCKED format A` 还是 `B` 直接告诉答案，
再把对应格式抄进 `xrdp_cfe_send()`。

---

## 四、TEWA-1000G Reset 键 GPIO

### 4.1 现状（必须如实说明）

现有 `mainline_6.12/bcm6856-tewa-1000g.dts` 里**没有** `gpio-keys` / `keys` / `button` 节点，
`grep -iE "gpio|keys|button"` 只命中三行注释。**Reset 键的 GPIO 号尚未确证**，不能凭空写死一个数字。

dts 里已经确认可用的复位通道有两个，这是「快速回 CFE」的可靠手段：

| 通道 | 地址 | 语义 |
|---|---|---|
| `misc: syscon@ff802600` 的 `miscSoftResetB` | `0xff802634` | 写 0 = 全片软复位，实测回到 CFE |
| `wdt0: syscon@ff800480` 的 `+0x0c` | `0xff80048c` | 写 1 = 立即复位 |
| dts 已声明 `reboot { compatible = "syscon-reboot"; regmap = <&wdt0>; offset = <0x0c>; value = <0x1>; }` | — | 内核 `reboot` 走这条 |

### 4.2 确认 GPIO 号的三步实测

1. **查 vendor dts / 反编译**：向 `tewa1000g-openwrt-port/hardware/` 里的原厂 dts（或从 `cferam` 里
   grep `button`/`reset` 字符串）找 `gpio-keys` 节点；BCM6856 的按键通常挂在
   `gpio@ff800560`（`brcm,bcm6345-gpio`）或 `gpio@ff800600` 一族的 bank 上。
2. **运行时扫**：Linux 起来后对每个 bank 的 `GPIO_STROBE`/`GPIO_DATA` 读一遍，按住 Reset 键观察哪一位翻转：
   ```sh
   for b in /sys/class/gpio/gpiochip*; do echo $b; cat $b/label $b/base $b/ngpio; done
   # 或直接 dump 寄存器
   devmem 0xff800560 32 ; devmem 0xff800564 32   # 按住 vs 松开，比对
   ```
3. **写回 dts**（拿到 `GPIO_BANK`/`GPIO_PIN`/`ACTIVE_LOW` 后）：

   ```dts
   keys {
           compatible = "gpio-keys-polled";
           poll-interval = <100>;

           reset {
                   label = "reset";
                   gpios = <&gpio0 GPIO_PIN GPIO_ACTIVE_LOW>;
                   linux,code = <KEY_RESTART>;
           };
   };
   ```

### 4.3 早期检测框架（U-Boot / 内核都适用）

拿到 GPIO 后，「按住 Reset 键 → 立即回 CFE 刷机模式」的实现就是一个电平轮询 + 软复位：

```c
/* 占位：GPIO_BANK / GPIO_PIN / ACTIVE_LOW 待实测填入 */
#define RST_GPIO_BANK   0xff800560UL
#define RST_GPIO_PIN    0            /* <-- 待实测 */
#define RST_ACTIVE_LOW  1            /* <-- 待实测 */

static bool reset_key_pressed(void)
{
        u32 v = readl((void *)RST_GPIO_BANK + 0x04);   /* data 寄存器 */

        return RST_ACTIVE_LOW ? !(v & BIT(RST_GPIO_PIN))
                              : !!(v & BIT(RST_GPIO_PIN));
}

/* U-Boot: board_init() 末尾 / Linux: 早期 initcall */
if (reset_key_pressed()) {
        /* 回到 CFE：写 miscSoftResetB = 0 */
        writel(0, (void *)0xff802634);
}
```

注意：

* **U-Boot 里做要在 `board_init_f()` 之前或最早期**，一旦 SD/eMMC 或网络初始化跑起来再检测就晚了。
* `0xff802634` 写 0 是**全片软复位**（不是 Flash 擦写），符合本任务「ZERO Flash 写入」的硬约束。
* 内核侧更稳的做法是把它做成 `gpio-keys` + 用户态监听 `KEY_RESTART`，
  再 `reboot` 走 `syscon-reboot`；这样不会在启动早期和 PMIC/看门狗抢时序。

### 4.4 刷机链路（供参考，本任务不执行任何 Flash 写入）

```
Reset 键按住上电 → CFE> 提示符
  → loadb n 0x04000000 <IP>:Image                    (纯 RAM)
  → loadb n 0x08000000 <IP>:bcm6856-tewa-1000g.dtb
  → loadb n 0x10000000 <IP>:u-boot-512M-0x10000000.bin
  → go 0x10000000 → booti 0x04000000 - 0x08000000
```

真要写 Flash 时（**本任务范围外，需单独授权**）走
`openwrt-bcm4908-generic-tianyi_tewa-1000g-squashfs.ubi.bin`，
流程见 `tewa1000g-openwrt-port/FLASH_GUIDE.md`。

---

## 五、本次交付清单

| 文件 | 位置 | 大小 | md5 |
|---|---|---|---|
| `Image-v0.7-openwrt` | `_patch/v07_out/` | 11696136 | `5c68b684fe7f4f3fcfb6adebace896eb` |
| `bcm6856-tewa-1000g.dtb` | `_patch/v07_out/` | 7162 | `3ee68dd0dc5a265990b850d86cea2be8` |
| `...-initramfs.bin` | `_patch/v07_out/` | 27817992 | `2a691b4b6f8af376bcea6cb0348f450a` |
| `...-squashfs.ubi.bin` | `_patch/v07_out/` | 13107200 | `7b8b0b3218fa15c98b1ba3f7caecda21` |
| `906.v07.patch` | `_patch/v07_out/` | 85719 | `7885599dfe6349ee2122d30866c6c162` |
| `bcm6856_xrdp_eth_v0.7.c` | `_patch/v07_out/` | 67884 | `019331817618347477d49d428ec3a48d` |

CT 210 上的补丁已同步：`/root/work/openwrt-25.12/target/linux/bcm4908/patches-6.12/906-bcm6856-xrdp-eth-diagnostic-driver.patch`（85719 B，同一 md5）。

> `squashfs.ubi.bin` 内 `v0.7.0` 字符串 grep 不到是正常的——内核在 UBI 卷内 LZMA 压缩存放。
> 要验版本请用 `initramfs.bin`（含明文 `v0.7.0` 两处）或 `Image-v0.7-openwrt`（一处）。
