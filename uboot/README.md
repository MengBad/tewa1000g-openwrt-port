# U-Boot for BCM96856 (TEWA-1000G)

## 产物

| 文件 | 大小 | MD5 | 说明 |
|---|---|---|---|
| `u-boot-0x80000000.bin` | 483,032 B (472 KB) | `ea5146d81a6bb4dc16859cb71ebee1a3` | TEXT_BASE=0x80000000（避开CFE） |

## 编译环境

- 源码: u-boot/u-boot master
- defconfig: `bcm96856_defconfig`
- 工具链: aarch64-linux-gnu-gcc (Debian 14.2.0-19)
- 编译机: PVE VM (Debian 13, 4核8GB)

## 编译步骤

```bash
git clone --depth 1 https://github.com/u-boot/u-boot.git
cd u-boot

# 改 TEXT_BASE 避开 CFE 占用的 0x0-0x1000000
sed -i 's/^CONFIG_TEXT_BASE=.*/CONFIG_TEXT_BASE=0x80000000/' configs/bcm96856_defconfig
sed -i 's/^CONFIG_CUSTOM_SYS_INIT_SP_ADDR=.*/CONFIG_CUSTOM_SYS_INIT_SP_ADDR=0x81000000/' configs/bcm96856_defconfig
sed -i 's/^CONFIG_SYS_LOAD_ADDR=.*/CONFIG_SYS_LOAD_ADDR=0x80000000/' configs/bcm96856_defconfig

make bcm96856_defconfig ARCH=arm CROSS_COMPILE=aarch64-linux-gnu-
make -j$(nproc) ARCH=arm CROSS_COMPILE=aarch64-linux-gnu-
```

## 关键配置

```
CONFIG_ARCH_BCMBCA=y
CONFIG_BCM6856=y
CONFIG_TARGET_BCM96856=y
CONFIG_TEXT_BASE=0x80000000          ← 改过（原版 0x01000000 与CFE冲突）
CONFIG_CUSTOM_SYS_INIT_SP_ADDR=0x81000000
CONFIG_SYS_LOAD_ADDR=0x80000000
CONFIG_NAND_BRCMNAND_BCMBCA=y
CONFIG_OF_EMBED=y
```

## 重要限制：U-Boot 不做 DDR 初始化

`board/broadcom/bcmbca/board.c`:
```c
int dram_init(void)
{
    fdtdec_setup_mem_size_base();   // 只从 DTB 读内存大小
    return 0;                        // 不初始化 DDR 硬件
}
```

**DDR 初始化必须由 CFE 完成。** 所以：

```
方案 A（不可行）：U-Boot 替换 CFE → DDR 未初始化 → 变砖
方案 B（可行）：CFE 保留做第一级 + U-Boot 做第二级
```

## 测试方法（零风险，不写 flash）

```bash
# 1. u-boot.bin 放到 TFTP 服务器（电脑 IP 设 192.168.1.100）
# 2. 串口进 CFE（开机时输入 ty）
# 3. 加载到内存
CFE> loadb n 0x80000000 192.168.1.100:u-boot-0x80000000.bin
# 4. 跳转执行
CFE> go 0x80000000
# 5. 观察串口输出
```

**判读**：
- 出现 U-Boot 版本号 → DDR 已初始化（可能 CFE 已做好），可继续
- 无输出 / 崩溃 → 断电重启，CFE 无损，确认方案 A 不可行

## 文件头验证

```
0a 00 00 14  1f 20 03 d5  ← ARM64 指令（NOP）
00 00 00 80               ← 0x80000000 (TEXT_BASE)
```

## 引用

- U-Boot 主线: https://github.com/u-boot/u-boot
- defconfig: `configs/bcm96856_defconfig`
- SoC 支持: `arch/arm/mach-bcmbca/bcm6856/`
- 板级: `board/broadcom/bcmbca/board.c`
