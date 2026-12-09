# 关键发现：DTS 的 core0 映射只有 4 KiB，够不到 0x82c10000

> 时间：2026-12-09
> 方法：读 DTS 补丁 + 驱动映射逻辑
> 结论：驱动当前根本无法访问 Runner 微码区

---

## 一、DTS 定义

mainline_6.12_patches/0004-arm64-dts-bcmbca-add-tewa-1000g.patch:335-342：

```dts
xrdp: ethernet@82000000 {
    compatible = "brcm,bcm6856-xrdp-eth";
    reg = <0x0 0x82c00000 0x0 0x1000>,      /* rnr-core0, 仅 4 KiB */
          <0x0 0x82d00000 0x0 0x1000>,      /* rnr-global */
          <0x0 0x82d99000 0x0 0x1000>,      /* sbpm */
          <0x0 0x82da0000 0x0 0x1000>;      /* unimac */
    reg-names = "rnr-core0", "rnr-global", "sbpm", "unimac";
};
```

## 二、地址距离

```
rnr-core0 起始 : 0x82c00000
rnr-core0 结束 : 0x82c00000 + 0x1000 = 0x82c01000
RNR_INST 起始  : 0x82c10000

差距 : 0x82c10000 - 0x82c01000 = 0xF000 = 61440 字节 = 60 KiB
```

**0x82c10000 在映射范围之外 60 KiB。**

## 三、这意味着什么

驱动里凡是 priv->core0 + offset 的访问，最大只能到 0x82c00FFF。

| 访问 | 偏移 | 是否在范围内 |
|---|---|---|
| RNR_CFE_RX_RING | 0x800 | 是 |
| 0xdfc (LASTIDX) | 0xdfc | 是 |
| RNR_PC_STS | 约 0x5c | 是 |
| 0x82c10000 (微码) | 0x10000 | **否，超出 60 KiB** |

## 四、这解释了两件事

### 4.1 为什么从没人验证过微码

驱动代码里从来没有读取 0x82c10000 的尝试 —— 因为映射不到，一读就 Oops。

v1.0.12 那批探针只覆盖 0x0116xxxx（DRAM）和 0x82c00800 / 0x82d00000（都在范围内），
不是设计选择，是被映射边界逼出来的。

### 4.2 v1.0.11 那次 Oops 的另一种解释

bcm6856_xrdp_open+0xa4 的 Oops 地址 ffffffc081b36000。
我当时归因于 rnr_ringhdr_probe 用 global 读 0x82c00000。

更根本的原因是：那个函数想读 0x82c00000 + 0x1000，正好在映射边界上。

## 五、修复方案

### 5.1 扩大 DTS 映射

```dts
reg = <0x0 0x82c00000 0x0 0x20000>,   /* 128 KiB 覆盖 core0 + INST */
```

或单独加一项：

```dts
reg = <0x0 0x82c00000 0x0 0x1000>,
      <0x0 0x82c10000 0x0 0x8000>,     /* RNR_INST, 32 KiB */
      ...;
reg-names = "rnr-core0", "rnr-inst", "rnr-global", "sbpm", "unimac";
```

### 5.2 驱动侧

```c
priv->rnr_inst = devm_platform_ioremap_resource(pdev, 1);  /* 新的第 1 项 */
```

然后 v1.0.18 的 xrdp_inst_verify() 才能读。

## 六、这对 M1 的意义

这是一个真实的、可修复的缺陷，且直接阻断了微码验证。

在此之前我一直在 DRAM 和已映射的 MMIO 里找答案，
而真正需要看的地方（Runner 指令区）从来没被映射过。

## 七、附带确认

0x82c00000..0x82c01000 这 4 KiB 里有什么？

已知：0x82c00800（PD FIFO）、0xdfc（LASTIDX）都在内。

这是 CPU 与 Runner 通信的控制区，不是指令区。

指令区在 0x82c10000，控制区在 0x82c00000，两者相隔 64 KiB。

## 八、状态

环境阻塞（PVE 负载 35.5，CT210 无 banner）。

本轮发现的是一个代码缺陷，不是假设 —— DTS 的 4 KiB 与实际需要的 96 KiB 不匹配。
