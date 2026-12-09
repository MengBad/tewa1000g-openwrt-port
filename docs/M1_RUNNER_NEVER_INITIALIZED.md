# 决定性发现：Runner 微码加载代码从未被调用

> 时间：2026-12-09
> 方法：纯静态分析仓库源码，未上机
> 结论：**这可能是 514 冻结的真正根源，且比我之前所有假设都更基础**

---

## 一、三条证据

### 1.1 `bcmbca_xrdp_rnr_bringup()` 只有定义，没有调用

```
$ grep -rn 'bcmbca_xrdp_rnr_bringup' uboot/
uboot/net_port/microcode_loader.c:48:int bcmbca_xrdp_rnr_bringup(void)
```

**全仓库只有这一处——就是函数定义本身。零个调用点。**

### 1.2 `microcode_loader.c` 不在构建中

```
$ grep -rn 'microcode_loader' uboot/net_port/*.mk uboot/net_port/Makefile
（无输出）
```

**没有任何 Makefile 引用它，说明它从未被编译进 U-Boot。**

### 1.3 `rnr_recover` 也只声明不调用

```
$ grep -rn 'rnr_recover' uboot/ --include='*.c' --include='*.h'
bcmbca_xrdp_api.c:23:  ... 注释 ...
bcmbca_xrdp_pmc_api.h:42:int bcmbca_xrdp_rnr_recovery_precheck(void);
bcmbca_xrdp_pmc_api.h:49:int bcmbca_xrdp_rnr_recover(void);
```

两个函数只在头文件里声明，**没有任何 .c 调用它们**。

---

## 二、`bcmbca_xrdp_rnr_bringup()` 本该做什么

`uboot/net_port/microcode_loader.c:48-99`：

```c
int bcmbca_xrdp_rnr_bringup(void)
{
    /* 1. assert reset */
    writel(0, QM_SW_RST_CTRL);          /* QM_ADDRS[0]+4 = 0x82100004 */
    udelay(1000);

    /* 2. load microcode —— 8192 words 到 0x82c10000 */
    for (i = 0; i < RNR_INST_WORDS; i++) {
        if (v == RNR_NOP) rnr_inst_put(i, RNR_NOP);
        else { rnr_inst_put(i, v); wr_ok++; }
    }

    /* 自检：STUCK 还是 VERIFIED */
    printf("XRDP: inst write %s\n",
           (w0 == rnr_fw_core0[0]) ? "STUCK" : "VERIFIED");

    /* 3. release reset */
    writel(0xffffffff, QM_SW_RST_CTRL);

    /* 4. wake the CPU-TX thread */
    writel(1, RNR_CPU_WAKEUP);
}
```

**这是让 Runner 真正跑起来的唯一路径。它没有被调用。**

---

## 三、这意味着什么

### 3.1 Runner 可能从未被我们的代码初始化过

那么 `0x82c10000` 处的指令来自哪里？两种可能：

| 来源 | 说明 |
|---|---|
| **CFE 在开机时加载过** | CFE 自己的 XRDP 驱动跑了 bring-up，残留状态被 Linux 继承 |
| **什么都没加载** | Runner 执行无效指令，行为随机 |

注意源码注释里引用的 CFE 原始日志：

```
Toggle reset of XRDP core...
failed Toggle reset of XRDP core to zero...
failed Toggle reset of XRDP core to 0xffffffff...
```

**CFE 自己尝试复位也失败了**（`failed ... to zero` / `failed ... to 0xffffffff`）。

这意味着连 CFE 都没能正常复位 Runner。

### 3.2 这能解释所有现象

| 现象 | 解释 |
|---|---|
| `retok` 精确冻在 514 | Runner 靠 CFE 遗留的残缺状态跑了恰好 512+2 个包就停 |
| `ri` 停在 51 | 微码不是我们的，计数器语义不明 |
| feed ring refill 无效 | Runner 不理解我们喂的格式 |
| 环格式怎么改都无效 | **因为问题不在格式** |
| `GRPKT` 持续增长 | UMAC 硬件在收，但 Runner 软件层没在投递 |

### 3.3 这推翻了我之前的整个方向

我花了 8 个版本（v1.0.8 ~ v1.0.17）在调环格式、找读索引、试归还方式。

**如果 Runner 从未被正确初始化，这些全部是无效功。**

---

## 四、验证方法（环境恢复后）

### 4.1 最小验证：在 U-Boot 里调用它

```c
/* 在 U-Boot 的 board_init 或 xrdp 初始化路径里加： */
extern int bcmbca_xrdp_rnr_bringup(void);
bcmbca_xrdp_rnr_bringup();
```

然后把 `microcode_loader.c` 加进 `Makefile`。

**观察 `inst write VERIFIED` 还是 `STUCK`。**

### 4.2 更简单的验证：只读检查当前微码

在 Linux 驱动里读 `0x82c10000` 的前 8 个字，与 `fw_binary_0.bin` 的首 8 字对比：

```c
/* fw_binary_0.bin 前 32 字节 = 8 个 32 位字 */
u32 expect[8] = { ... };
for (i = 0; i < 8; i++) {
    u32 got = readl(priv->global + RNR_INST_CORE0 + i*4);   /* 需先 map */
    if (got != expect[i]) mismatch++;
}
netdev_warn(ndev, "INST verify: %d/8 mismatch\n", mismatch);
```

**若 mismatch 很大，说明微码不是我们的 → 确认了本条结论。**

---

## 五、这条发现的价值

| 之前 | 现在 |
|---|---|
| 假设 Runner 正常运行，找环格式问题 | **怀疑 Runner 根本没跑我们的微码** |
| 8 个版本调环 | 可能全部无效 |
| 一直在 RX 侧找 | **应该先验证 Runner 侧** |

---

## 六、诚实说明

**这是静态发现，未实机验证。**

有可能：

- CFE 已经做了 bring-up，Linux 直接继承，所以不需要我们做
- 或者 `bcmbca_xrdp_rnr_bringup()` 是较新加的代码，还没接进构建

**但无论哪种情况，「从未验证过 Runner 微码是否正确」这个盲点都成立。**

环境恢复后，第一条要跑的就是 4.2 那个只读对比，成本极低。

---

## 七、状态

环境仍阻塞（PVE `/mnt/data` I/O 挂死，负载 34.5，CT210 无 banner）。

M1 未闭环。`mtd0`/`mtd2` 全程未碰。
