#!/bin/sh
# Optional helper: split eth3 out of br0 as Gigabit Ethernet WAN, or restore 4-port LAN
case "$1" in
  enable|dhcp)
    brctl delif br0 eth3 2>/dev/null || true
    uci set network.wan=interface
    uci set network.wan.device='eth3'
    uci set network.wan.proto='dhcp'
    uci commit network
    sync
    ubus call network reload 2>/dev/null || true
    /etc/init.d/firewall restart 2>/dev/null || true
    echo "OK: eth3 is now WAN (DHCP); eth0..eth2 + WiFi remain on LAN br0."
    ;;
  pppoe)
    [ -n "$2" ] && [ -n "$3" ] || { echo "Usage: $0 pppoe <username> <password>"; exit 1; }
    brctl delif br0 eth3 2>/dev/null || true
    uci set network.wan=interface
    uci set network.wan.device='eth3'
    uci set network.wan.proto='pppoe'
    uci set network.wan.username="$2"
    uci set network.wan.password="$3"
    uci commit network
    sync
    ubus call network reload 2>/dev/null || true
    /etc/init.d/firewall restart 2>/dev/null || true
    echo "OK: eth3 is now WAN (PPPoE)."
    ;;
  disable|lan)
    uci delete network.wan 2>/dev/null || true
    uci commit network
    sync
    brctl addif br0 eth3 2>/dev/null || true
    ip link set eth3 up 2>/dev/null || true
    ubus call network reload 2>/dev/null || true
    echo "OK: eth3 restored to LAN br0 (4-port LAN)."
    ;;
  *)
    echo "Usage: $0 {enable|dhcp | pppoe <user> <pass> | disable|lan}"
    exit 1
    ;;
esac
