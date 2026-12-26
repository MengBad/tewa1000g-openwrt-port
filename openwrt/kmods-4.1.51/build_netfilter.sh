#!/bin/bash
# Cross-compile Linux 4.1.51 aarch64 Netfilter / NAT modules for OpenWrt firewall3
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
for kv in \
  CONFIG_NETFILTER=y CONFIG_NETFILTER_XTABLES=y CONFIG_NF_CONNTRACK=m CONFIG_NF_NAT=m \
  CONFIG_NF_CONNTRACK_IPV4=m CONFIG_NF_DEFRAG_IPV4=m CONFIG_NF_NAT_IPV4=m \
  CONFIG_NF_NAT_MASQUERADE_IPV4=m CONFIG_NF_NAT_REDIRECT=m CONFIG_NF_REJECT_IPV4=m \
  CONFIG_NF_LOG_COMMON=m CONFIG_NF_CONNTRACK_FTP=m \
  CONFIG_IP_NF_IPTABLES=m CONFIG_IP_NF_FILTER=m CONFIG_IP_NF_NAT=m \
  CONFIG_IP_NF_MANGLE=m CONFIG_IP_NF_RAW=m CONFIG_IP_NF_TARGET_MASQUERADE=m \
  CONFIG_IP_NF_TARGET_REJECT=m CONFIG_IP_NF_TARGET_REDIRECT=m \
  CONFIG_NETFILTER_XT_NAT=m CONFIG_NETFILTER_XT_TARGET_LOG=m \
  CONFIG_NETFILTER_XT_MATCH_STATE=m CONFIG_NETFILTER_XT_MATCH_CONNTRACK=m \
  CONFIG_NETFILTER_XT_MATCH_COMMENT=m CONFIG_NETFILTER_XT_MATCH_LIMIT=m \
  CONFIG_NETFILTER_XT_MATCH_MAC=m CONFIG_NETFILTER_XT_MATCH_MULTIPORT=m \
  CONFIG_NETFILTER_XT_MATCH_MARK=m CONFIG_NETFILTER_XT_TARGET_TCPMSS=m; do
  key=${kv%%=*}; val=${kv##*=}
  sed -i "s|^# $key is not set|$key=$val|; s|^$key=y|$key=$val|; s|^$key=m|$key=$val|" .config
  grep -q "^$key=" .config || echo "$kv" >> .config
done

make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- olddefconfig
HOSTFIX="HOSTCFLAGS=-fcommon HOSTCXXFLAGS=-fcommon"
KC="-std=gnu89 -Wno-error -Wno-implicit-function-declaration"
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- $HOSTFIX scripts
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- $HOSTFIX modules_prepare
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- $HOSTFIX KCFLAGS="$KC" M=net/netfilter modules
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- $HOSTFIX KCFLAGS="$KC" M=net/ipv4/netfilter modules

for k in \
  nf_defrag_ipv4 nf_conntrack nf_conntrack_ipv4 nf_conntrack_ftp \
  nf_nat nf_nat_ipv4 nf_nat_masquerade_ipv4 nf_nat_redirect \
  nf_reject_ipv4 nf_log_common \
  ip_tables iptable_filter iptable_nat iptable_mangle iptable_raw \
  ipt_MASQUERADE ipt_REJECT \
  xt_state xt_conntrack xt_tcpudp xt_TCPMSS xt_comment \
  xt_limit xt_mac xt_multiport xt_mark xt_nat xt_LOG; do
  f=$(find net -name "$k.ko" | head -n 1)
  cp -f "$f" "$OUT/$k.ko"
  echo "OK $k.ko ($(stat -c%s "$OUT/$k.ko")B)"
done
