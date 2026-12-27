#!/bin/bash
# Reproducible upstream U-Boot 2025.10 builder for TEWA-1000G (BCM6856)
# Chainload-only (TEXT_BASE=0x10000000, ENV_IS_NOWHERE): NEVER touches stock CFE/NVRAM.
set -euo pipefail

UBOOT_VER="${UBOOT_VER:-2025.10}"
CROSS_COMPILE="${CROSS_COMPILE:-aarch64-linux-gnu-}"
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
WORK="${WORK:-$SCRIPT_DIR/work}"
TARBALL="$WORK/u-boot-${UBOOT_VER}.tar.bz2"
SRC_DIR="$WORK/u-boot-${UBOOT_VER}"

mkdir -p "$WORK" "$SCRIPT_DIR/prebuilt"

if [ ! -s "$TARBALL" ]; then
  echo "[*] Downloading upstream u-boot-${UBOOT_VER}.tar.bz2..."
  wget -q --timeout=60 "https://ftp.denx.de/pub/u-boot/u-boot-${UBOOT_VER}.tar.bz2" -O "$TARBALL" \
    || wget -q --timeout=60 "https://mirrors.aliyun.com/openwrt/sources/u-boot-${UBOOT_VER}.tar.bz2" -O "$TARBALL"
fi

rm -rf "$SRC_DIR"
tar -xjf "$TARBALL" -C "$WORK"

cd "$SRC_DIR"
patch -p1 < "$SCRIPT_DIR/patches/0001-bcm96856-tewa1000g-512m-ram.patch"
cp -f "$SCRIPT_DIR/configs/bcm96856_tewa1000g_defconfig" configs/bcm96856_tewa1000g_defconfig

make ARCH=arm CROSS_COMPILE="$CROSS_COMPILE" bcm96856_tewa1000g_defconfig
make ARCH=arm CROSS_COMPILE="$CROSS_COMPILE" -j"$(nproc)"

OUT="$SCRIPT_DIR/prebuilt/u-boot-tewa1000g-512M-0x10000000.bin"
cp -f u-boot.bin "$OUT"
echo "[+] Built $OUT ($(stat -c%s "$OUT") bytes)"
sha256sum "$OUT"
