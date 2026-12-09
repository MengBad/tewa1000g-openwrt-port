# 证据链闭合：U-Boot 从未把微码写入 Runner

> 时间：2026-12-09
> 方法：纯静态，逐步追踪 U-Boot 的 XRDP 初始化路径
> 结论：**上一轮的发现被证实并加强**

---

## 一、完整调用链

```
bcmbca_xrdp_eth.c:26   ret = bcmbca_xrdp_init();
       ↓
bcmbca_xrdp_api.c:34   int bcmbca_xrdp_init(void)
       ↓
bcmbca_rdp_eth.c:22    #define DATA_PATH_INIT(PARAMS) data_path_init(PARAMS)
       ↓
rdd_layer/data_path_init.c:1747   uint32_t data_path_init(S_DPI_CFG *pCfg)
       ↓
data_path_6856.c       (BCM6856 分支，1142 行)
```

**这条链是完整的，U-Boot 确实调用了 `data_path_init()`。**

---

## 二、但 `data_path_6856.c` 不写微码

全文搜索与微码相关的关键字：

```
$ grep -n '82c10000|RNR_INST|microcode|fw_binary|rnr_fw' data_path_6856.c
32:    { 0x82c10000 , 0xfc000000 },
```

**只有一行，而且是页表项。**

上下文（`data_path_6856.c:25-33`）：

```c
{ 0x40140018 , 0xc0000 },
{ 0x5c00000 , 0x0 },
{ 0x2000000 , 0x4000 },
{ 0x82c00000 , 0x0 },        <- RNR core0 映射
{ 0x2000000 , 0x800 },
{ 0x82c18000 , 0x0 },
{ 0x3000000 , 0x2000 },
{ 0x82c10000 , 0xfc000000 }, <- RNR_INST 映射
```

这是 **MMU 页表配置表**（`{物理地址, 属性}`），
`0xfc000000` 是页属性位，不是微码内容。

**它只是让 CPU 能访问 `0x82c10000`，并不往那里写任何指令。**

---

## 三、全仓库只有两处涉及 `0x82c10000` 的写入，且都无调用

```
$ grep -rn '82c10000' uboot/ --include='*.c' | grep -v 'map|table'
bcmbca_xrdp_rnr_recover.c:43:  0x82c10000, 0x82c30000, ...   <- 数组常量
microcode_loader.c:28:         #define RNR_INST_CORE0 0x82c10000UL
```

- `rnr_recover.c`：`0x82c10000` 在 `core_base[]` 数组里，但 `bcmbca_xrdp_rnr_recover()`
  **从未被调用**（上一轮已证实）
- `microcode_loader.c`：`rnr_inst_put()` 会写这个地址，但 `bcmbca_xrdp_rnr_bringup()`
  **从未被调用**，且该文件**未加入 Makefile**

---

## 四、结论

| 环节 | 状态 |
|---|---|
| U-Boot 调用 `data_path_init()` | ✅ 确认 |
| 6856 分支执行 | ✅ 有 1142 行代码 |
| 该分支写微码到 `0x82c10000` | ❌ **没有** |
| `microcode_loader.c` 可用 | ❌ 未编译、未调用 |
| `rnr_recover.c` 可用 | ❌ 未调用 |

**U-Boot 从不往 `0x82c10000` 写微码。**

---

## 五、那 `0x82c10000` 里的指令来自哪里

只剩一种可能：**CFE 在开机时加载的**。

依据：

1. CFE 有自己的 XRDP 驱动（`cferam.000` 里有 `cpu_tx_send`、`GetPdFromRamFifo` 等）
2. CFE 实证能跑 27.8 MB 收包（说明它的 Runner 是工作的）
3. 源码注释引用的 CFE 日志显示复位失败：
   ```
   Toggle reset of XRDP core...
   failed Toggle reset of XRDP core to zero...
   failed Toggle reset of XRDP core to 0xffffffff...
   ```
   **但「复位失败」不等于「没加载微码」** —— 可能 CFE 用另一条路径加载了

---

## 六、这对 M1 意味着什么

### 6.1 好消息

如果 CFE 已经加载了正确微码，Runner 是在正常工作的，
那么环格式方向（v1.0.8 ~ v1.0.17）仍然有意义，只是需要找到正确的环。

### 6.2 坏消息

如果 CFE 加载的微码与 Linux 驱动的期望不匹配（比如 CFE 版本只支持 PD FIFO 模式），
那么：

- 驱动怎么调 CPU RX ring 都没用
- 必须改走 PD FIFO（这正是 v1.0.16 探针要回答的）

### 6.3 目前的判断

**v1.0.16 的 PD FIFO dump 现在是最高优先级的实验。**

因为：

- 如果 PD FIFO 有有效描述符 → 证实「CFE 加载的微码只走 PD FIFO」→ 方向明确
- 如果 PD FIFO 也空 → 说明 Runner 根本没在工作 → 需要自己加载微码

---

## 七、环境恢复后的执行顺序（修正后）

| 顺序 | 实验 | 判据 |
|---|---|---|
| 1 | v1.0.16 PD FIFO dump | 有有效描述符 → 走 PD FIFO |
| 2 | 读 `0x82c10000` 前 8 字 vs `fw_binary_0.bin` | mismatch 大 → 微码不是我们的 |
| 3 | v1.0.17 drop 计数 | 区分静默丢弃 |
| 4 | v1.0.15 环头扫描 | 找环头位置 |

**第 1、2 项都是只读，可以一次做完。**

---

## 八、状态

环境仍阻塞（PVE `/mnt/data` I/O 挂死，负载 35.0，CT210 无 banner）。

M1 未闭环。`mtd0`/`mtd2` 全程未碰。
