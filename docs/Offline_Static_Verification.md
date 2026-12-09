# 离线静态验证记录（网络中断期间）

> 时间：2026-12-09
> 背景：CT210 与整个 10.0.0.x 网段不可达，改用不依赖网络与硬件的验证手段
> 性质：**补充验证，不替代编译与实机**

---

## 一、M4 sha256 门禁：函数级独立测试通过

从 `install_to_slot_b.sh:114-150` 提取判据逻辑，构造 4 个用例：

```
=== case 1: local != dev (should DIE) ===
[DIE] dual check failed: local bbbb... != dev aaaa...
RESULT: rejected (correct)

=== case 2: dev != expected (should DIE) ===
[DIE] dev sha aaaa... != expected bbbb...
RESULT: rejected (correct)

=== case 3: real write with no reference (should DIE) ===
[DIE] real write needs at least one reference sha256
RESULT: rejected (correct)

=== case 4: all match (should PASS) ===
[ok ] dev sha matches manifest
[ok ] sha256 check passed
RESULT: passed (correct)
```

**三条拒绝路径全部生效，唯一放行路径正确。**

### 脚本里的三重校验（原文）

```bash
# 1) 本地 vs 设备端
if [ -n "${LOCAL_SHA}" ] && [ "${LOCAL_SHA}" != "${DEV_SHA}" ]; then
  gate_die "双校验失败：本地 ${LOCAL_SHA} != 设备端 ${DEV_SHA}，传输不完整，立即中止"
fi

# 2) 设备端 vs MANIFEST
if [ -n "${EXPECT_SHA}" ]; then
  if [ "${DEV_SHA}" != "${EXPECT_LOWER}" ]; then
    gate_die "设备端 sha256 ${DEV_SHA} != 期望 ${EXPECT_LOWER}，立即中止"
  fi
fi

# 3) 真写必须至少有一个对照值
if [ -z "${LOCAL_SHA}" ] && [ -z "${EXPECT_SHA}" ]; then
  if [ "${GATE_DRY_RUN}" = "0" ]; then
    gate_die "真实写入至少需要 --local-image / --local-sha256 / --expect-sha256 之一"
  fi
fi
```

另外确认写后回验会检查 UBI# 魔数，失败时明确拒绝切槽：

```bash
if [ "${POST_MAGIC}" = "55424923" ]; then
  gate_ok "写后回验：mtd1 头 4 字节 = ${POST_MAGIC} (UBI#)"
else
  gate_die "写后回验失败：... 不是 UBI#。请勿切槽，先按文档故障恢复处理。"
fi
```

---

## 二、C 源码括号平衡检查：9 个文件全通过

剔除注释与字符串字面量后统计 `(){}[]`：

```
bcm6856-gpon-ploam/src/gpon_cfg.c         OK  {'(':0,'{':0,'[':0}
bcm6856-gpon-ploam/src/gpon_omci.c        OK  {'(':0,'{':0,'[':0}
bcm6856-gpon-ploam/src/gpon_ploam.c       OK  {'(':0,'{':0,'[':0}
bcm6856-gpon-ploam/src/gpon_ploamd.c      OK  {'(':0,'{':0,'[':0}
bcm6856-gpon-ploam/src/gpon_sm.c          OK  {'(':0,'{':0,'[':0}
bcm6856-gpon-ploam/src/gpon_util.c        OK  {'(':0,'{':0,'[':0}
bcm6856-gpon-ploam/tests/test_gpon.c      OK  {'(':0,'{':0,'[':0}
bcm6856-gpon-runner/src/bcm6856_gpon_runner.c  OK  {'(':0,'{':0,'[':0}
bcm6856-gpon-rx/src/bcm6856_gpon_rx.c     OK  {'(':0,'{':0,'[':0}
```

---

## 三、v1.0.15 源码完整性自检

```
行数        3196
DRV_VERSION v1.0.15
GAP 探针    1 处（已修好跨行断裂）
奇数引号行  2 处 —— 均为原有英文注释里的双引号，非代码字符串，不影响编译
```

---

## 四、这些验证**不能**证明什么

明确区分：

| 已验证 | 未验证 |
|---|---|
| M4 sha 判据逻辑正确 | 脚本在真机上能跑通 |
| C 源码括号平衡 | 源码能编译 |
| v1.0.15 无字符串断裂 | v1.0.15 能启动 |
| v1.0.15 版本号正确 | 环头假设成立 |

**编译与实机验证仍是唯一判据。本轮所有结论都必须等 CT210 恢复后重验。**

---

## 五、阻塞

```
本机 10.0.0.x 地址数：0
ping 10.0.0.221 (CT210)  ：不通
ping 10.0.0.1   (网关)   ：不通
ping 10.0.0.223 (智能插座)：不通
```

**整个 10.0.0.x 网络不通**，非单机故障。需人工检查网口/交换机/网线。
