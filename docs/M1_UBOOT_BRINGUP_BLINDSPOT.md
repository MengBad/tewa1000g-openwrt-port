# 关键缺口：U-Boot 的 Runner bring-up 日志从未被捕获

> 时间：2026-12-09
> 方法：读 `uboot/net_port/microcode_loader.c` 源码 + 核对已有串口日志
> 性质：**发现了整个调查链条上的一个盲点**

---

## 一、源码显示 U-Boot 会完整初始化 Runner

`uboot/net_port/microcode_loader.c` 的 `bcmbca_xrdp_rnr_bringup()`：

```c
/* 1. assert reset */
writel(0, QM_SW_RST_CTRL);
udelay(1000);

/* 2. load microcode */
for (i = 0; i < RNR_INST_WORDS; i++) {
    rnr_inst_put(i, rnr_fw_core0[i]);   /* 写到 RNR_INST_CORE0 = 0x82c10000 */
}

/* 自检 */
w0 = rnr_inst_get(0);
printf("XRDP: inst write %s\n",
       (w0 == rnr_fw_core0[0]) ? "STUCK" : "VERIFIED");

/* 3. release reset */
writel(0xffffffff, QM_SW_RST_CTRL);
udelay(2000);

/* 4. wake the CPU-TX thread */
writel(1, RNR_CPU_WAKEUP);
```

**U-Boot 复位 XRDP core、加载微码、释放复位、唤醒线程，然后才 `booti` 进 Linux。**

---

## 二、它打印的诊断

```
XRDP: --- Runner bring-up (reset toggle + microcode) ---
XRDP: before: GLOBAL_CTRL=xxxxxxxx QM_RST=xxxxxxxx
XRDP: before: inst[0..1]=xxxxxxxx xxxxxxxx
XRDP: microcode written, N non-NOP words
XRDP: readback inst[0..1]=xxxxxxxx xxxxxxxx (fw xxxxxxxx xxxxxxxx)
XRDP: inst write STUCK | VERIFIED        <- 关键判据
XRDP: after release: QM_RST=xxxxxxxx GLOBAL_CTRL=xxxxxxxx
XRDP: wakeup=xxxxxxxx
XRDP: --- bring-up done ---
```

### 2.1 `inst write STUCK` vs `VERIFIED`

| 结果 | 含义 |
|---|---|
| `VERIFIED` | 微码确实写进了 `0x82c10000`，Runner 有正确代码 |
| `STUCK` | **微码没写进去**，Runner 跑的是残留或无效指令 |

**如果 U-Boot 报 `STUCK`，Runner 根本没有可用微码，那 514 冻结就有了全新解释。**

---

## 三、但这段日志从未被捕获

检查 `docs/logs/m1_v112_serial_full.md`（63 KB 完整抓取）：

```
$ grep -nE 'Runner bring-up|microcode written|inst write|after release|wakeup=' m1_v112_serial_full.md
（无输出）
```

**所有串口捕获都只从 `booti` 之后开始。**

原因：我的启动脚本流程是

```
CFE -> loadb Image/DTB/u-boot -> go 0x10000000 -> 等 '=>' -> booti
```

而 **bring-up 发生在进入 U-Boot 命令行之前**，
脚本等待 `=>` 提示符时，前面那段输出可能还没读完或被 buffer 清掉了。

---

## 四、这个盲点的影响

我此前所有的推理都建立在「Runner 正常运行但环不对」这个前提上。

**但从未验证过 Runner 是否加载了正确的微码。**

如果 `inst write STUCK`，那么：

- Runner 执行的是无效指令
- 它可能只是碰巧消耗了 512 个 feed 缓冲然后停止
- `ri=51` 可能是微码残留行为
- **所有关于环格式的推论都失去意义**

---

## 五、如何补上这个缺口

### 5.1 改启动脚本，捕获 U-Boot 全程

`vmwork/boot_v11x.py` 的流程需要在 `go 0x10000000` **之前**就开始记录串口，
并一直记录到 `=>`，而不是等 `=>` 出现后才开始分析。

当前脚本（`boot_v116` / `boot_v117` 沿用）的问题是：

```python
p0 = len(cur()); send(b'go 0x10000000\r\n')
# 只在这个循环里检测 '=>'，但 buf 是全程累积的
```

实际上 `buf` 是全程累积的，所以**日志里应该有**——除非
`ser.reset_input_buffer()` 在中间被调用过。

检查：`boot_v11x.py` 在 `cfe()` 之后有 `time.sleep(1.5)`，
而 `go` 之前没有 reset。所以理论上应该捕获到。

### 5.2 更可能的原因

`m1_v112_serial_full.md` 是从 `boot_v112b.py` 产生的，
而该脚本在 `booti` 之后**等了 150 秒**才保存。

**U-Boot 的 bring-up 输出在 `go 0x10000000` 之后立即发生，应该在同一 buffer 里。**

那么 grep 不到只有两种可能：

1. U-Boot **没有打印**这些（因为 `bcmbca_xrdp_rnr_bringup()` 没被调用）
2. 日志保存时 buffer 被截断

**如果是第 1 种，说明 U-Boot 根本没做 bring-up —— 这更严重。**

---

## 六、下一步

1. 确认 `bcmbca_xrdp_rnr_bringup()` 是否真的被 U-Boot 调用
   （查 `uboot/net_port/` 的调用点）
2. 在下次实机时，**专门抓 `go 0x10000000` 到 `=>` 之间的输出**
3. 若确认从未调用，则 Runner 从未被正确初始化 —— 这才是 514 的真正根源

---

## 七、状态

环境阻塞中（PVE `/mnt/data` 挂死，负载 34.5，CT210 无 banner）。

本条是**纯静态发现**，但可能是整个 M1 调查中最重要的一个盲点。
