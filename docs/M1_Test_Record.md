# M1 实测记录 — eth0 满 MTU 13MB 压测（v1.0.8 / v1.0.9 / v1.0.10 三连 FAIL）

> 记录时间：2026-12-09
> 执行者：DSH Lead（兼任 Agent-HW；原硬件会话进程退出、COM3 空闲后接管）
> 铁律：**未写 Flash、未碰 mtd1/mtd2/mtd0**；只向设备 `/tmp` 传文件

---

## 一、三次实测结果对照

| 版本 | 关键改动 | scp 结果 | 断流时刻 | 判据 |
|---|---|---|---|---|
| v1.0.8 | 修 SBPM BN 泄漏 | ❌ Broken pipe | 19.2 s | FAIL |
| v1.0.9 | 新增 feed-ring refill + probe | ❌ Broken pipe | 20.3 s | FAIL |
| v1.0.10 | 修 D1 大小端 / D2 读指针误用 / D3 REV32 | ❌ Broken pipe | **19.3 s** | FAIL |

**三版断流时刻高度一致（19.2 / 20.3 / 19.3 s）**，说明改动的代码路径没有触及真正的瓶颈。

日志路径：
- `docs/logs/m1_v109_scp13mb.log`（v1.0.9）
- `docs/logs/m1_v109_wedge_serial.log`（v1.0.9 冻结后串口仍活）
- `docs/logs/m1_v110_scp13mb.log`（v1.0.10）

---

## 二、v1.0.10 的决定性证据（dmesg HWSNAP）

冻结后通过**串口**（非网络）读取，v1.0.10 完整计数器：

```
XRDP HWSNAP POLL rx_idx=76 retok=514 retbad=0 recycled=514 have_rest=1
                    badphys=0 feed_ok=1 feed_refilled=514 feed_pushes=4 feed_wr=2
XRDP HWSNAP GRPKT=0000daac GRBYT=01e541ca GRPOK=0000daac GTPKT=0000d8d1
XRDP HWSNAP SBPM alloc=000fc000 arply=00000000 gnrply=00004000 frply=00000000
```

### 2.1 这些数字说明了什么

| 计数器 | 值 | 含义 |
|---|---|---|
| `feed_ok` | **1** | `xrdp_cfe_ring_probe()` 成功从 CFE ring-object 数组解析出 feed ring |
| `feed_refilled` | **514** | **refill 路径确实被调用了 514 次**，不是没生效 |
| `feed_pushes` | **4** | 写索引推送了 4 次（每 128 次 refill 推一次，514/128=4） |
| `feed_wr` | **2** | 514 & 511 = 2，与 refilled 自洽 |
| `retok` | **514** | CPU RX 收到并交付的包数，**冻结不动** |
| `rx_idx` | **76** | 驱动侧 RX 读索引，**冻结不动** |
| `GRPKT` | 持续增长 | **UMAC 仍在收包**（daa6 → daad 逐秒上涨） |
| `SBPM frply` | **00000000** | SBPM 空闲池仍为 0（v1.0.8 症状复现） |

### 2.2 结论：不是"refill 没跑"，是"环语义错"

v1.0.9 之前可以辩称"refill 没生效"。**v1.0.10 把这个辩解排除了** —— `feed_refilled=514` 是硬证据。

但这 514 次 refill 暴露了更深的问题：

- feed ring 只有 **512** 个槽位（`cferam.000 @0x1003218: mov w3, #0x200`）
- 驱动 refill 了 **514** 次 → `slot = feed_wr_idx & 511`
- 即：**写满 512 槽后又绕回写了 slot 0、1**

而驱动**没有 Runner 的读指针**，无法判断哪些槽还被 Runner 持有。v1.0.10 用"未推送窗口 ≤256"做保守限流，但这个判据在写满一圈后失效：`feed_pushes=4` 意味着第 4 次推送时 `next=0`，`inflight` 重新从 0 起算，限流形同虚设。

**因此 v1.0.10 很可能覆盖了 Runner 尚未消费的 feed 槽，把有效缓冲换成了垃圾 —— Runner 于是彻底停止向 CPU RX 投递，`rx_idx` 冻在 76。**

而 `GRPKT` 持续增长证明 UMAC 侧收包正常，问题纯粹在 Runner→CPU RX 的投递环节。

---

## 三、真正的缺口：feed ring 硬件读指针未定位

对比原厂 `rdpa.ko` 的满环判定（`76c1c: cmp w1, w6`）：

```
76c08: ldr  w2, [x19, #1928]   ; num_of_entries
76c10: ldrh w6, [x19, #2016]   ; shadow_read_idx   ← 关键
76c14: udiv w1, w4, w2
76c18: msub w1, w1, w2, w4     ; slot = wr % entries
76c1c: cmp  w1, w6             ; slot == shadow_read_idx ?
76c20: b.eq 76d68              ; 满 -> 放弃 refill
```

`shadow_read_idx` 由 recycle 线程从**硬件 read_idx 指针**同步（`76ee0: strh w0, [x25, #98]`），该指针在 ring 结构体 `+112`。

**这个 ring 结构体是 Linux `rdpa.ko` 私有的，CFE 的 ring-object（`0x0116c0b8`）里没有等价的读指针字段**（`docs/XRDP_514_Freeze_Disasm_Findings.md` §12 表：CFE 的 `read_idx` 在 `+112`，是 u32 计数器，语义与 rdpa 的 u16 硬件指针不同）。

所以要从 CFE 遗留结构里推出 Runner 的 feed 消费进度，**必须先在 feed ring 的 MMIO 头部定位读指针字段** —— 这一步尚未完成。

---

## 四、当前状态判定

| 里程碑 | 状态 |
|---|---|
| **M1** | ❌ **未闭环**。三个版本全部 FAIL；feed ring 读指针缺口已定位但未解决 |
| M2 | ✅ 离线交付（Runner 微码加载 + GEM 骨架，零 TX 发光） |
| M3 | ✅ 离线交付（166 单测全绿，rx_only 三重锁） |
| M4 | ✅ 离线交付（6 脚本 bash -n 通过，黑名单/危险 CFE 命令自证清白） |

**M1 未通过前，绝不执行 `ubiformat /dev/mtd1`、绝不切槽、绝不做冷启验机。**

---

## 五、下一步（按 playbook §5.3「单次实验证伪即停」）

已连续 3 轮实机失败（v1.0.8 / v1.0.9 / v1.0.10），**触发停止规则**。再改代码前必须拿到静态证据：

1. **反汇编定位 feed ring 读指针**：从 `cferam.000` 的 `GetPdFromRamFifo` / `ring_create` 周边，找出 Runner 消费后回写进度的字段偏移。
2. **确认 `feed[+0x06]` 实际语义**：是写索引（驱动推给 Runner），还是有双向语义。
3. 拿到偏移后再实现真正的满环判定，替换 v1.0.10 的保守限流。

**在此之前不再盲改驱动。**
