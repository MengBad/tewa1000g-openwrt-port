# v1.0.21 RINGHDR 探针静态审计：解码方式与既有实测一致

> 时间：2026-12-09
> 方法：只读源码核对，无硬件
> 结论：探针逻辑正确，上机不会再因地址解码白跑

---

## 一、核对链

探针 `xrdp_ringhdr_readonly()` 做三件事：

1. 从 ring object（ring_id 0，偏移 ROBJ_ARR_OFF）读 `ROBJ_BASE_PHYS`（+0x28）
   得 base，用 `le32_to_cpup`。
2. 校验 base 在 cfe_pool 范围（0x01000000..0x02000000）。
3. 按 BE16 读 base[0..7]，与 retok 一起打印。

## 二、与既有实测/反汇编交叉核对

| 核对项 | 探针做法 | 既有证据 | 一致 |
|---|---|---|---|
| base 字段偏移 | ROBJ_BASE_PHYS=0x28 | v1.0.18 cpuring-obj 打印同偏移 | ✅ |
| base 解码 | le32_to_cpup | 打印出 base=0127e368（物理地址）| ✅ |
| base 落在 cfe_pool | 0x01000000..0x02000000 | 0127e368 在内 | ✅ |
| BE16 读取 | be16_to_cpup | 反汇编 7aec8 rev16 / 7aed4 rev16 | ✅ |
| 读 base[0] | hdr + 0 | 反汇编 7aec0 ldrh [x3] / 7aed8 strh [x3] | ✅ |

反汇编侧（本轮已用哈希匹配的 rdpa.ko 复核）：

```
7aeb8: ldr x3,[x4,#104]   ; ring->base
7aec0: ldrh w2,[x3]       ; base[0]
7aec8: rev16 x2,x2        ; BE16
7aed8: strh w1,[x3]       ; 写 base[0]
```

## 三、结论

探针读的地址、解码、字节序全部与既有实测和反汇编一致。
上机后若打印出 `base=0127e368 be16: xxxx ...`，读数可信；
若 base 读到 0 或越界被 return，则探针不会打印——那说明 ring object 结构有变，
属于新信息，也不是白跑。

## 四、仍未验证（诚实边界）

1. base[0] 是否真是 READ INDEX —— 需看它是否随 retok 变化（上机实验）
2. 写入 base[0] 能否解决冻结 —— 需 v1.0.22 实测
3. 串口不在，v1.0.21 仍未上机

## 五、红线

纯静态审计，未碰任何硬件。
