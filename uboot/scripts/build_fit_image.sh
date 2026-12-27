#!/bin/bash
# Build a verified U-Boot FIT image (tewa1000g-4.1.51-openwrt.itb) from extracted Image + 96856.dtb.
# Requires: mkimage (u-boot-tools), dtc (device-tree-compiler), lzma (xz-utils).
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
BOOT_DIR="${1:-work/uboot_boot}"
OUT_ITB="${2:-$BOOT_DIR/tewa1000g-4.1.51-openwrt.itb}"

[ -f "$BOOT_DIR/Image" ] || { echo "[!] Missing $BOOT_DIR/Image (run extract_kernel_from_mtd4.py first)"; exit 1; }
[ -f "$BOOT_DIR/96856.dtb" ] || { echo "[!] Missing $BOOT_DIR/96856.dtb (run extract_kernel_from_mtd4.py first)"; exit 1; }
command -v mkimage >/dev/null 2>&1 || { echo "[!] Missing mkimage (apt install u-boot-tools)"; exit 1; }
command -v dtc >/dev/null 2>&1 || { echo "[!] Missing dtc (apt install device-tree-compiler)"; exit 1; }

if [ -f "$BOOT_DIR/vmlinux.lz" ]; then
  cp -f "$BOOT_DIR/vmlinux.lz" "$BOOT_DIR/Image.lzma"
else
  lzma -z -k -f -9 -c "$BOOT_DIR/Image" > "$BOOT_DIR/Image.lzma"
fi

cp -f "$SCRIPT_DIR/tewa1000g-4.1.51.its" "$BOOT_DIR/tewa1000g-4.1.51.its"
(cd "$BOOT_DIR" && mkimage -f tewa1000g-4.1.51.its "$(basename "$OUT_ITB")")

if [ "$(realpath "$BOOT_DIR/$(basename "$OUT_ITB")")" != "$(realpath "$OUT_ITB")" ]; then
  mv -f "$BOOT_DIR/$(basename "$OUT_ITB")" "$OUT_ITB"
fi

echo "[+] Built FIT image: $OUT_ITB ($(stat -c%s "$OUT_ITB") bytes)"
mkimage -l "$OUT_ITB"
sha256sum "$OUT_ITB"
