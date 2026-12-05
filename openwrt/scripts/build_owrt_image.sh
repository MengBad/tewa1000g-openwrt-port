#!/bin/bash
# Reproducible OpenWrt 21.02.7 rootfs builder for TEWA-1000G (BCM6856)
# Combines upstream OpenWrt 21.02.7 armvirt/64 + Chinese LuCI + GPL kmods + user's own extracted Broadcom files.
set -e

REPO_DIR="$(cd "$(dirname "$0")/../.." && pwd)"
WORK="${WORK:-$REPO_DIR/work}"
EXT="${EXT:-$REPO_DIR/extracted}"
OVERLAY="$REPO_DIR/openwrt/rootfs-overlay"
KMODS="$REPO_DIR/openwrt/kmods-4.1.51/prebuilt"
TASKSET_SRC="$REPO_DIR/openwrt/src/taskset/taskset.c"

mkdir -p "$WORK/zh_ipks" "$WORK/root"

[ -f "$EXT/vendor_extract.tar" ] || { echo "Missing $EXT/vendor_extract.tar (run extract_from_stock.py first)"; exit 1; }

TAR_2102="$WORK/openwrt-21.02.7-armvirt-64-default-rootfs.tar.gz"
if [ ! -s "$TAR_2102" ]; then
  wget -q --timeout=60 "https://mirrors.aliyun.com/openwrt/releases/21.02.7/targets/armvirt/64/openwrt-21.02.7-armvirt-64-default-rootfs.tar.gz" -O "$TAR_2102" \
    || wget -q --timeout=60 "https://archive.openwrt.org/releases/21.02.7/targets/armvirt/64/openwrt-21.02.7-armvirt-64-default-rootfs.tar.gz" -O "$TAR_2102"
fi

BASE_URL="https://mirrors.aliyun.com/openwrt/releases/21.02.7/packages/aarch64_cortex-a53/luci"
ALT_URL="https://archive.openwrt.org/releases/21.02.7/packages/aarch64_cortex-a53/luci"
for f in \
  luci-i18n-base-zh-cn_git-23.090.62029-650e6d2_all.ipk \
  luci-i18n-firewall-zh-cn_git-23.090.62029-650e6d2_all.ipk \
  luci-i18n-opkg-zh-cn_git-23.090.62029-650e6d2_all.ipk; do
  [ -s "$WORK/zh_ipks/$f" ] || wget -q --timeout=30 "$BASE_URL/$f" -O "$WORK/zh_ipks/$f" || wget -q --timeout=30 "$ALT_URL/$f" -O "$WORK/zh_ipks/$f"
done

VROOT="$WORK/root"
rm -rf "$VROOT" "$WORK/vendor_tmp"
mkdir -p "$VROOT" "$WORK/vendor_tmp"
tar -xzf "$TAR_2102" -C "$VROOT"
tar -xf "$EXT/vendor_extract.tar" -C "$WORK/vendor_tmp"

for ipk in "$WORK/zh_ipks"/luci-i18n-*-zh-cn_*.ipk; do
  (tar -xzf "$ipk" -O ./data.tar.gz 2>/dev/null || tar -xzf "$ipk" -O data.tar.gz 2>/dev/null || ar p "$ipk" data.tar.gz) | tar -xz -C "$VROOT"
done

rm -rf "$VROOT/lib/modules/5.4.238"
rm -f "$VROOT/etc/modules.d/"*

# 4.1.51 modules (vendor + GPL out-of-tree usbnet & netfilter)
mkdir -p "$VROOT/lib/modules/4.1.51/extra" "$VROOT/lib/modules/4.1.51/netfilter" "$VROOT/lib/modules/4.1.51/kernel"
cp -a "$WORK/vendor_tmp/lib/modules/4.1.51/extra/." "$VROOT/lib/modules/4.1.51/extra/"
cp -a "$WORK/vendor_tmp/lib/modules/4.1.51/kernel/." "$VROOT/lib/modules/4.1.51/kernel/"
for k in mii usbnet cdc_ether rndis_host cdc_ncm; do
  cp -f "$KMODS/$k.ko" "$VROOT/lib/modules/4.1.51/extra/"
done
for k in "$KMODS"/*.ko; do
  bn="$(basename "$k")"
  case "$bn" in
    mii.ko|usbnet.ko|cdc_ether.ko|rndis_host.ko|cdc_ncm.ko) ;;
    *) cp -f "$k" "$VROOT/lib/modules/4.1.51/netfilter/" ;;
  esac
done

# 32-bit armhf Broadcom tools & libraries
mkdir -p "$VROOT/lib32" "$VROOT/usr/bin/bcm32" "$VROOT/etc/wlan"
cp -a "$WORK/vendor_tmp/lib/." "$VROOT/lib32/"
cp -a "$WORK/vendor_tmp/etc/wlan/." "$VROOT/etc/wlan/"
for t in bdmf_shell tmctl wlctl wlconf ethctl ethswctl fcctl vlanctl nvram wanconf bcm_bootstate; do
  if [ -f "$WORK/vendor_tmp/bin/$t" ]; then
    cp -f "$WORK/vendor_tmp/bin/$t" "$VROOT/usr/bin/bcm32/$t"
    chmod 755 "$VROOT/usr/bin/bcm32/$t"
    cat > "$VROOT/usr/sbin/$t" <<EOF
#!/bin/sh
exec /lib32/ld-linux.so.3 --library-path /lib32 /usr/bin/bcm32/$t "\$@"
EOF
    chmod 755 "$VROOT/usr/sbin/$t"
  fi
done

# Static 64-bit taskset (required by wl.ko call_usermodehelper)
aarch64-linux-gnu-gcc -static -O2 "$TASKSET_SRC" -o "$VROOT/usr/bin/taskset"
chmod 755 "$VROOT/usr/bin/taskset"

# Overlay OpenWrt configs, persistence, init scripts, and uhttpd/dropbear JFFS2 links
cp -a "$OVERLAY/." "$VROOT/"
chmod 755 "$VROOT/etc/init.d/bcm-data-mount" "$VROOT/etc/init.d/bcm-drivers" "$VROOT/etc/board.d/00_model" \
  "$VROOT/usr/sbin/start-wifi.sh" "$VROOT/usr/sbin/set-eth-wan.sh"
ln -sf ../init.d/bcm-data-mount "$VROOT/etc/rc.d/S05bcm-data-mount"
ln -sf ../init.d/bcm-drivers "$VROOT/etc/rc.d/S45bcm-drivers"

mkdir -p "$VROOT/data"
rm -rf "$VROOT/etc/dropbear"
ln -sf /data/owrt/dropbear "$VROOT/etc/dropbear"
ln -sf /data/owrt/uhttpd.crt "$VROOT/etc/uhttpd.crt"
ln -sf /data/owrt/uhttpd.key "$VROOT/etc/uhttpd.key"
sed -i 's|^root:[^:]*:|root::|' "$VROOT/etc/shadow"
[ -e "$VROOT/usr/sbin/brctl" ] || ln -sf ../../bin/busybox "$VROOT/usr/sbin/brctl"

OUT_SQ="$WORK/owrt_v13.squashfs"
rm -f "$OUT_SQ"
mksquashfs "$VROOT" "$OUT_SQ" -comp xz -b 131072 -no-xattrs -all-root -noappend
SQ_SZ=$(stat -c%s "$OUT_SQ")
echo "Built $OUT_SQ ($SQ_SZ bytes, max 23617536)"
[ "$SQ_SZ" -le 23617536 ] || { echo "SquashFS exceeds UBI volume limit!"; exit 1; }
