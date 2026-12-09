# v1.0.12 日志中的两条此前未记录的观测

> 时间：2026-12-09
> 来源：`docs/logs/m1_v112_serial_full.md`（63 KB 完整抓取，已入库）
> 性质：重读已有数据，未上机

---

## 一、TX 侧：`cfe_window=unavailable`

日志第 212 行：

```
[    0.676289] bcm6856-xrdp-eth 82c00000.ethernet:
    XRDP CPU-TX frame buffer: phys=0x00000000007c4000 slot=0 cfe_window=unavailable
```

### 1.1 含义

| 字段 | 值 | 说明 |
|---|---|---|
| `phys` | `0x007c4000` | DMA-coherent 缓冲的物理地址 |
| `slot` | 0 | 当前槽位 |
| `cfe_window` | **`unavailable`** | CFE 低窗（`0x00010000`）映射失败 |

### 1.2 这不是故障

驱动 TX 路径有三重保护（源码 `:1714-1738`）：

```c
if (priv->tx_phys_override && priv->tx_low_ok &&
    priv->cfe_tx && !IS_ERR(priv->cfe_tx)) {
    /* 走 CFE 低窗 */
}
/* 否则回落到 per-slot DMA-coherent 缓冲（8 x 2048 B） */
phys = (u32)(priv->tx_buf_phys + slot * CFE_TX_BUF_SZ);
```

`cfe_window=unavailable` → `priv->cfe_tx` 是 NULL 或 ERR_PTR
→ 自动走相干缓冲 → **安全降级**。

历史背景：v0.10 曾因 `cfe_tx` 是 ERR_PTR 却只判断 `if (!cfe_tx)`，
导致 `memcpy_toio(ERR_PTR + 0x1006, ...)`，在虚拟地址 `0x26fa` 触发 Oops。
v0.11 起加入 `tx_low_ok` 与 `IS_ERR()` 检查，此问题已修。

### 1.3 对本项目的意义

**与 M1 的 RX 冻结无关**。TX 路径不在 13 MB `scp` 的上传方向上
（scp 是往设备写，走 TX 方向的是 ACK，不是数据）。

记录它是因为：

- 这是唯一一处能证明「CFE 低窗不可用但系统仍工作」的实测
- 若将来 TX 侧出问题，这是第一手基线

---

## 二、U-Boot 阶段：`Toggle reset of XRDP core...` ×2

日志第 1026-1027 行：

```
Toggle reset of XRDP core...
Toggle reset of XRDP core...
```

出现两次，来自 U-Boot 的 XRDP 初始化。

### 2.1 说明

- U-Boot 会复位 XRDP core 两次（可能是 init 后又一次）
- 这是 **U-Boot 阶段**的日志，不是 Linux 驱动
- 意味着：U-Boot 已经把 XRDP core 复位并重新初始化过，
  然后 Linux 驱动才接手

### 2.2 与 M1 的关系（推断，未验证）

**这可能是「驱动接管时环状态已非初始」的原因之一。**

如果 U-Boot 复位了 XRDP core：

```
U-Boot 复位 core
   -> Runner 重新初始化，环可能被重置
   -> U-Boot 自己的 XRDP 驱动跑完（它是能收发的）
   -> booti 进 Linux
   -> Linux 驱动以为环是空的，实际可能残留状态
```

**这是一个新的候选假设**：驱动在 open 时读到的 `ri=51`，
可能是 U-Boot 遗留值，而非 Runner 初始状态。

---

## 三、两条观测对 M1 的价值

| 观测 | 价值 |
|---|---|
| `cfe_window=unavailable` | 排除 TX 侧为 13 MB 失败原因 |
| `Toggle reset` ×2 | **新增候选假设**：U-Boot 遗留环状态 |

---

## 四、仍未验证的部分

`Toggle reset` 那条是**推断**。要验证需要：

1. 确认 U-Boot 是否真的重置了 CPU RX ring（需看 U-Boot 源码或串口详细输出）
2. 确认 Linux 驱动 open 时 `ri=51` 是 U-Boot 写的还是 Runner 运行时写的

**方法**：查 `uboot/net_port/` 下的 XRDP 初始化源码。

---

## 五、状态

环境仍阻塞（PVE `/mnt/data` I/O 挂死，负载 34.5，CT210 无 banner）。

本轮产出是**从已有日志中发现新候选假设**，未消耗任何实机资源。
