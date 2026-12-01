# 原厂驱动模块（36 个）

从 TEWA-1000G 原厂系统 `/lib/modules/4.1.51/extra/` 提取。

## vermagic（全部一致）
```
4.1.51 SMP preempt mod_unload aarch64
```

## GPON 核心模块
| 模块 | 大小 | 依赖 |
|---|---|---|
| `bcmgpon.ko` | 295KB | bdmf,rdpa_gpl,bcm_enet,pmd,gponstack,rdpa,rdpa_gpl_ext,bcm_pondrv |
| `ngponstack.ko` | 845KB | bcm_pondrv,bdmf,pmd |
| `gponstack.ko` | 1036KB | bcm_pondrv,bdmf,pmd |
| `bcm_pondrv.ko` | 393KB | bdmf |
| `laser_dev.ko` | 10KB | (无) |
| `chipinfo.ko` | 5KB | (无) |

## 数据面框架（闭源，无开源替代）
| 模块 | 大小 | 说明 |
|---|---|---|
| `rdpa.ko` | 5.27MB | Runner 数据面加速引擎 |
| `bdmf.ko` | 337KB | 设备管理框架 |
| `pktrunner.ko` | 57KB | Runner 包处理 |
| `pktflow.ko` | 251KB | 包流加速 |

## 用途
保留这些模块是 GPON 光口能工作的唯一途径。OpenWrt 无法提供替代品。
