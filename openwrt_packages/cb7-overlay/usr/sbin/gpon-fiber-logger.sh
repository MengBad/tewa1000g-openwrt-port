#!/bin/sh
LOG=/root/fiber_test.log
PON=/sys/class/leds/tewa:green:pon/brightness
LOS=/sys/class/leds/tewa:red:los/brightness
echo "=== BOOT $(date '+%Y-%m-%d %H:%M:%S') ===" >> "$LOG"
sync
LSEC=0; SW=0; BLK=0
while true; do
  SZ=$(wc -c < "$LOG" 2>/dev/null || echo 0)
  [ "$SZ" -gt 204800 ] && tail -c 102400 "$LOG" > "$LOG.t" && mv "$LOG.t" "$LOG"
  TS=$(date '+%Y-%m-%d %H:%M:%S')
  OUT=$(gpon-watch 2>&1)
  OV=$(printf '%s\n' "$OUT" | grep -m1 overall | sed 's/^ *//')
  TB=$(printf '%s\n' "$OUT" | grep -m1 TX_Bias | sed 's/^ *//')
  RP=$(printf '%s\n' "$OUT" | grep -m1 RX_Power | sed 's/^ *//')
  PL=$(printf '%s\n' "$OUT" | grep -m1 PLL_LOCK | sed 's/^ *//')
  ST=$(printf '%s\n' "$OUT" | grep -m1 "state   :" | sed 's/^ *//')
  RC=$(printf '%s\n' "$OUT" | grep -m1 RCVR_STATUS | sed 's/^ *//')
  PR=$(cat /sys/kernel/debug/bcm6856_gpon_rx/ploam_rx_raw 2>/dev/null | tr '\n' ' ' | cut -c1-160)
  echo "[$TS] $OV | $TB | $RP | $PL | $ST | $RC | RAW=$PR" >> "$LOG"
  sync
  HL=1; echo "$RP" | grep -q '0\.0 uW' && HL=0
  O2=0; echo "$RC" | grep -q 'LOF=0' && O2=1
  if [ "$O2" = "1" ]; then
    echo 0 > "$LOS" 2>/dev/null; echo 1 > "$PON" 2>/dev/null
  elif [ "$HL" = "1" ]; then
    echo 0 > "$LOS" 2>/dev/null; BLK=$((1-BLK)); echo "$BLK" > "$PON" 2>/dev/null
    LSEC=$((LSEC + 5))
    if [ "$SW" = "0" ] && [ "$LSEC" -ge 30 ]; then
      P45=$(cat /sys/module/bcm6856_gpon_rx/parameters/serdes_rx_45 2>/dev/null)
      case "$PL" in *bit8=1*) PLK=1 ;; *) PLK=0 ;; esac
      if [ "$P45" = "1" ] && [ "$PLK" = "1" ]; then
        SW=1; echo "=== AUTO-SWITCH SKIPPED serdes_rx_45=1 PLL_LOCK bit8=1 ===" >> "$LOG"
      else
        SW=1; echo "=== AUTO-SWITCH serdes_rx_45=1 ===" >> "$LOG"
        rmmod bcm6856_gpon_rx 2>/dev/null
        insmod /lib/modules/$(uname -r)/bcm6856_gpon_rx.ko serdes_rx_45=1 2>>"$LOG"
        sync
      fi
    fi
  else
    echo 1 > "$LOS" 2>/dev/null; echo 0 > "$PON" 2>/dev/null; LSEC=0
  fi
  sleep 5
done
