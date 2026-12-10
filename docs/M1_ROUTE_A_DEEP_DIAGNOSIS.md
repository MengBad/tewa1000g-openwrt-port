# M1 路线A 深入诊断（v2.1.3–v2.1.7）— 决定性证据与止损

> 时间：2026-12-10 21:00 CST
> 结论：**内核从"panic 无法启动"修复到"正常启动 + eth0 LOWER_UP + 微码加载成功"；但 INST SRAM 写入仍未生效，13MB 门禁未通关。按硬熔断停机。**

---

## 一、本轮最大成果：从 panic 到正常启动

| 版本 | 结果 |
|---|---|
| v2.1.0–v2.1.3 | 内核能启动，但 INST 写入无效（swap_match=0/8），SSH 不通 |
| v2.1.4 | **panic** `synchronous external abort` @ `bcm6856_xrdp_probe+0x870`（裸 ioremap 与 resource 映射重叠） |
| v2.1.5c | **panic** `__memset_io+0x4c` 越界（DTS 已改 1MB，但 TFTP 目录里的 DTB 还是旧的 128KB） |
| v2.1.6 | 同样 panic（DTB 仍旧） |
| **v2.1.7** | ✅ **内核正常启动到 OpenWrt 25.12 shell，eth0 `LOWER_UP` carrier=1，`XR2: Runner microcode loaded for 8 cores` 成功，`datapath rebuilt from 1132 tuples`** |

**关键陷阱（本轮最有价值的发现）**：`D:\UserData\666\mainline_6.12\openwrt_initramfs\bcm6856-tewa-1000g.dtb` 是 TFTP 实际加载的 DTB，它与内核镜像**分开维护**。改了 DTS 补丁并重编后，若不手动把新 DTB 拷到 TFTP 目录，上机跑的还是旧 DTB —— 前面 3 次 panic 全部由此造成。

---

## 二、三个探针的确定性结论

### U2 — Runner reset 生效 ✅
```
XR2 U2 QM_SW_RST_CTRL@0x82100004 after assert: 00000000
XR2 U2b QM_SW_RST_CTRL after release: 00003fff
```

### U1b — 决定性：写入被硬件丢弃 ❌
```
XR2 U1b 64b marker -> read64 000000fc000000fc read32 000000fc
```
写 `0xa5a5c3c311223344` 到 `0x82c10000`，读回仍是旧值。

### U1/U3 — 非覆盖，是"从未写入" ✅
写前、写完立即读、release 后再读，三者完全一致。

---

## 三、v2.1.7 的 swap_match=4/8 是假象

```
got   : 000000fc 000000fc 000000fc 000000fc 000000fc 000000fc 000000fc 000000fc
expect: 16008006 000000fc 000000fc 24008006 000000fc 000000fc 06f80b0a 00c03bad
```

`expect` 的第 2/3/5/6 个字本身就是 `000000fc`，与 got 相同 → 这 4 个"匹配"是巧合。真正应写入的 `16008006`/`24008006`/`06f80b0a`/`00c03bad` 全部没进去。

**所以 INST 写入仍然失败**，`swap_match=4/8` 不能作为通过判据。

---

## 四、已证伪假设（不要再试）

1. ❌ 字节序错误 —— bswap32 逐字匹配 expect 8/8
2. ❌ 存储位宽 —— 32-bit 与 64-bit 结果相同
3. ❌ 加载顺序 —— tuple 前/后结果相同
4. ❌ Runner 未 reset —— U2 回读确认生效
5. ❌ 写入被覆盖 —— 写完立即读就已失败
6. ❌ 固件未打包 —— 14 文件就位，request_firmware 成功
7. ❌ DTS 窗口太小 —— 已扩到 0x100000 + 0x8000，DTB 反编译确认生效
8. ❌ 映射重叠 —— 已改为单一 resource 映射，panic 消失
9. ❌ WC 映射 —— v2.1.6 已加 `MEMREMAP_WC` 分支，行为无变化

---

## 五、剩余唯一方向

**`0x82c00000` 段的硬件写保护或需要特殊序列**。

`docs/GPON_P2_Runner_Findings.md` §10 已标注该段内存属性静态无法确认。现在排除到只剩：
- 该 SRAM 需要先解除某个写保护（可能有未公开的 lock/unlock 寄存器）
- 或需要 QM 之外的另一个 reset 域同时 assert

**建议下一步**：在设备上（原厂 21.02.7 下）用 `devmem` 或写个小模块，直接试写 `0x82c10000` 并回读，确认"裸机 Linux 下这段是否可写"。如果原厂内核下也写不进，说明是硬件写保护；如果能写进，说明我们的映射/时序还差一层。

---

## 六、状态

- **设备**：已恢复原厂 OpenWrt 21.02.7，串口 login 正常，零 flash 写入，零变砖
- **13MB 门禁**：未启动（SSH 不通），按红线未写 mtd1
- **补丁**：0006 = v2.1.7（微码加载 + 地址路由 + WC 映射 + 单 resource），0004 = reg 窗口 0x100000/0x8000；均纯 LF、hunk 通过
- **DTB 已同步**：TFTP 目录里现在是 429f8b54（含正确窗口）
