# U-Boot 网卡移植（BCM6856 / BCM96856）

> 目标：给 U-Boot 加上 BCM6856 的以太网驱动（XRDP）
> 状态：**驱动跑通、1132条寄存器配置成功、接收通路工作，发送通路待修**
> 日期：2026-12-02

## 成果

```
✅ Net: eth0: ethernet@0            网卡识别成功
✅ access_log_restore: 1132 entries processed   硬件初始化完成
✅ bcmbca_xrdp_init: ... done. rc=0
✅ non empty at bbh full(ingress=N, egress=0)   接收通路工作
❌ ARP Retry count exceeded                     发送通路未通
```

## 硬件配置

| 项目 | 值 |
|---|---|
| SoC | BCM6856 (BCM96856) |
| 以太网 | XRDP (Runner 数据面) |
| UNIMAC 基址 | 0x82DA0000 |
| XRDP 基址 | 0x82000000 |
| DMA0 | 0x83064000 |
| RQ0 | 0x83080000 |
| 寄存器配置 | 1132 条 (data_path_6856.c) |

## 源文件

```
drivers/net/bcmbca/            158 个文件，10.6 MB
├── bcmbca_xrdp_eth.c          ← 自己写的 U-Boot 驱动包装（100行）
├── Kconfig / Makefile
├── xrdp/                       XRDP 实现
│   ├── bcmbca_xrdp_api.c       核心 API (init/send/recv)
│   ├── data_path_6856.c        ★ 1132 条寄存器配置
│   ├── access_logging.c        寄存器回放引擎
│   ├── rdd_data_structures.h   数据结构定义
│   └── rdp_drv_sbpm.c          缓冲池管理
├── phy/                        PHY 层（69 文件）
│   ├── phy_drv_6856_sgmii.c    ★ BCM6856 SGMII
│   ├── phy_drv_6846_egphy.c    EGPHY
│   ├── unimac_drv_impl1.c      UNIMAC 驱动
│   ├── hwapi_mac.h             UNIMAC API
│   └── mac_drv.c / dt_access.c
├── xport/                      端口驱动
└── lport/                      逻辑端口
```

## 关键修改（见 u-boot-net-port.patch）

### 1. MMU 映射（决定性修复）
```c
// arch/arm/mach-bcmbca/bcm6856/mmu_table.c
{
    .virt = 0x82000000UL,      // XRDP / Runner 数据面
    .phys = 0x82000000UL,
    .size = 0x02000000,
    .attrs = PTE_BLOCK_MEMTYPE(MT_DEVICE_NGNRNE) | ...
}
```
**不加这个 → Synchronous Abort at 0x82d98300**

### 2. DTS 节点
```dts
// dts/upstream/src/arm64/broadcom/bcmbca/bcm96856.dts
ethernet@0 {
    compatible = "brcm,bca-enet";
    status = "okay";
};
```

### 3. Runner core 地址
```c
// drivers/net/bcmbca/xrdp/access_logging.c
uintptr_t rdp_runner_core_addr[1] = { 0x82d80000 };  // 推测值，待验证
```

### 4. defconfig
```
CONFIG_DM_ETH=y
CONFIG_BCMBCA_XRDP=y
CONFIG_BCMBCA_XRDP_ETH=y
CONFIG_BCMBCA_XRDP_PON=y
CONFIG_BCMBCA_PHY=y
```

### 5. API 兼容层（include/bcm_compat.h）
U-Boot 2019 → 2027 差异：
- `common.h` 已移除 → 兼容垫片
- `dev_err(&dev->dev,...)` → `dev_err(dev,...)`
- `IS_ERR`/`PTR_ERR` → `BCM_IS_ERR`/`BCM_PTR_ERR`
- `void*` → `uintptr_t` 显式 cast
- `bca_leds_info_t` / `LED_SPEED_*` 补充定义

## 已知问题：TX 不通

```
non empty at bbh full(ingress=2, egress=0, diff=2)
```

**诊断**：
- 接收通路工作（ingress 有数据）
- 发送通路阻塞（egress 始终 0）

**可能原因**：
1. `rdp_runner_core_addr[0] = 0x82d80000` 是推测值，需实测
2. GEN45 宏的 TX 描述符偏移不匹配 BCM6856
3. PHY 链路未协商（需要 `mii info` 检查）

**下一步**：
- 从硬件寄存器读 Runner core 真实地址
- 或对比 `data_path_6856.c` 里的 0x82d80080 / 0x82d83000 配置反推

## 编译

```bash
git clone --depth 1 https://github.com/u-boot/u-boot.git
cd u-boot
# 应用 patch + 复制 bcmbca 目录
git apply u-boot-net-port.patch
cp -r bcmbca drivers/net/

make bcm96856_defconfig ARCH=arm CROSS_COMPILE=aarch64-linux-gnu-
make -j$(nproc) ARCH=arm CROSS_COMPILE=aarch64-linux-gnu-
```

产出：`u-boot.bin`（508,168 字节）

## 测试方法（零风险）

```bash
# 1. TFTP 服务器（本机 192.168.1.100）
# 2. 串口进 CFE（开机按 ty）
CFE> loadb n 0x10000000 192.168.1.100:u-boot.bin
CFE> go 0x10000000
# 3. 看是否出现 "Net: eth0: ethernet@0"
```

## 源码来源

全部来自 Asuswrt-Merlin GPL 仓库（GPL-2.0）：
```
Asuswrt-Merlin/asuswrt-merlin.ng/
release/src-rt-5.04axhnd.675x/
├── bootloaders/u-boot-2019.07/drivers/net/bcmbca/
└── bcmdrivers/opensource/misc/pmc/impl1/6856/
```

## 相关文档

- [CFE完整信息档案](../docs/CFE完整信息档案.md)
- [逆向完整成果](../hardware/bcm6856_src/逆向完整成果.md)
