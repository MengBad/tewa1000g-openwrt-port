#!/bin/sh
# Dual-band WiFi startup (wl0=5G BCM4352/4360, wl1=2.4G BCM43217/a8d1)
E=/lib/modules/4.1.51/extra
echo "[wifi] load wlemf"; insmod $E/wlemf.ko 2>/dev/null
echo "[wifi] load wl (wl0/wl1)"; insmod $E/wl.ko intf_name=wl%d instance_base=0 2>/dev/null
echo "[wifi] load wlct"; insmod $E/wlct.ko 2>/dev/null
sleep 2
ifconfig wl0 up 2>/dev/null; ifconfig wl1 up 2>/dev/null

wlctl -i wl0 wsec 0 2>/dev/null; wlctl -i wl0 wpa_auth 0 2>/dev/null
wlctl -i wl0 ssid TEWA-5G 2>/dev/null
wlctl -i wl0 channel 36 2>/dev/null
wlctl -i wl0 ap 1 2>/dev/null
wlctl -i wl0 up 2>/dev/null

wlctl -i wl1 wsec 0 2>/dev/null; wlctl -i wl1 wpa_auth 0 2>/dev/null
wlctl -i wl1 ssid TEWA-2.4G 2>/dev/null
wlctl -i wl1 channel 6 2>/dev/null
wlctl -i wl1 ap 1 2>/dev/null
wlctl -i wl1 up 2>/dev/null

brctl addif br0 wl0 2>/dev/null
brctl addif br0 wl1 2>/dev/null
echo "[wifi] wl0/wl1 up + bridged to br0"
ip link show | grep -i wl
