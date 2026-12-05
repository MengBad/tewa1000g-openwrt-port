#!/bin/bash
# Cross-compile Linux 4.1.51 aarch64 USB network/tethering modules (vermagic=4.1.51 SMP preempt mod_unload aarch64)
set -e
REPO_DIR="$(cd "$(dirname "$0")/../.." && pwd)"
WORK_DIR="${WORK_DIR:-$REPO_DIR/work/kbuild}"
KCONFIG="$REPO_DIR/hardware/kernel_config.txt"
OUT="$REPO_DIR/openwrt/kmods-4.1.51/prebuilt"
mkdir -p "$WORK_DIR" "$OUT"

cd "$WORK_DIR"
if [ ! -d linux-4.1.51 ]; then
  [ -f linux-4.1.51.tar.xz ] || wget -q --timeout=90 https://cdn.kernel.org/pub/linux/kernel/v4.x/linux-4.1.51.tar.xz -O linux-4.1.51.tar.xz
  tar xf linux-4.1.51.tar.xz
fi

cd linux-4.1.51
cp "$KCONFIG" .config
sed -i 's/^CONFIG_MODVERSIONS=y/# CONFIG_MODVERSIONS is not set/' .config
for kv in CONFIG_MII=m CONFIG_USB_NET_DRIVERS=y CONFIG_USB_USBNET=m CONFIG_USB_NET_CDCETHER=m CONFIG_USB_NET_RNDIS_HOST=m CONFIG_USB_NET_CDC_NCM=m; do
  key=${kv%%=*}; val=${kv##*=}
  sed -i "s|^# $key is not set|$key=$val|; s|^$key=y|$key=$val|; s|^$key=m|$key=$val|" .config
  grep -q "^$key=" .config || echo "$kv" >> .config
done

make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- olddefconfig
HOSTFIX="HOSTCFLAGS=-fcommon HOSTCXXFLAGS=-fcommon"
KC="-std=gnu89 -Wno-error -Wno-implicit-function-declaration"
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- $HOSTFIX scripts
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- $HOSTFIX modules_prepare
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- $HOSTFIX KCFLAGS="$KC" M=drivers/net/usb modules
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- $HOSTFIX KCFLAGS="$KC" M=drivers/net modules

for k in mii usbnet cdc_ether rndis_host cdc_ncm; do
  f=$(find drivers/net -name "$k.ko" | head -n 1)
  cp -f "$f" "$OUT/$k.ko"
  echo "OK $k.ko ($(stat -c%s "$OUT/$k.ko")B)"
done
