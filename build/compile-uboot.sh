#!/bin/bash
# U-Boot 编译脚本（WSL 里跑）
set -e
cd /mnt/g/build/uboot

echo "=== 清理 ==="
make mrproper 2>/dev/null || true

echo "=== 改 TEXT_BASE（避开 CFE 区域）==="
sed -i 's/^CONFIG_TEXT_BASE=.*/CONFIG_TEXT_BASE=0x80000000/' configs/bcm96856_defconfig
sed -i 's/^CONFIG_CUSTOM_SYS_INIT_SP_ADDR=.*/CONFIG_CUSTOM_SYS_INIT_SP_ADDR=0x81000000/' configs/bcm96856_defconfig
sed -i 's/^CONFIG_SYS_LOAD_ADDR=.*/CONFIG_SYS_LOAD_ADDR=0x80000000/' configs/bcm96856_defconfig

echo "=== 配置 ==="
make bcm96856_defconfig ARCH=arm CROSS_COMPILE=aarch64-linux-gnu-

echo "=== 编译 ==="
make -j$(nproc) ARCH=arm CROSS_COMPILE=aarch64-linux-gnu-

echo "=== 产出 ==="
ls -la u-boot.bin u-boot u-boot.map 2>/dev/null
echo "=== 完成 ==="
