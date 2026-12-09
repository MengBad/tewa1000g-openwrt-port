#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Check whether the expected serial port is really the ONT CFE console.

The ONT USB-TTL adapter must be identified by VID/PID before running the boot
script. COM3 has twice turned out to be an ESP32-S3 (VID_303A:1001) acting as
a JTAG bridge -- running the boot script on it just captures its WiFi log and
silently misses the CFE window.

Usage:  python scripts/check_serial_identity.py [PORT]
        (default PORT=COM3)

Exit 0: port exists, is NOT an ESP32, and produced no JTAG banner
Exit 1: port missing / is ESP32 / emitted JTAG banner -- do not use it
"""
import sys, time, re, subprocess

PORT = sys.argv[1] if len(sys.argv) > 1 else 'COM3'
ESP32_VID = '303A'
JTAG_MARK = 'remote_bitbang'

def powershell(script):
    r = subprocess.run(['powershell', '-ExecutionPolicy', 'Bypass',
                        '-Command', script],
                       capture_output=True, text=True, timeout=30)
    return r.stdout

def main():
    print('Checking', PORT)
    # 1) enumerate ports to get the hardware id
    ps = "Get-PnpDevice -Class Ports | Select-Object Status,FriendlyName,InstanceId | Format-List | Out-String -Width 200"
    info = powershell(ps)
    print(info.strip() or '(no device entry)')
    if 'VID_' not in info:
        print('FAIL: no USB VID/PID (onboard or missing adapter)')
        return 1
    m = re.search(r'VID_([0-9A-Fa-f]{4})', info)
    vid = m.group(1).upper() if m else ''
    print('VID =', vid)
    if vid == ESP32_VID:
        print('FAIL: this is an Espressif device (ESP32 JTAG bridge), not the ONT serial')
        return 1
    # 2) listen briefly for a JTAG banner
    try:
        import serial
    except ImportError:
        print('WARN: pyserial missing, skipping banner check')
        return 0
    try:
        s = serial.Serial(PORT, 115200, timeout=0.2)
        s.dtr = False; s.rts = False
        time.sleep(0.3); s.reset_input_buffer()
        buf = bytearray(); t0 = time.time()
        while time.time() - t0 < 5:
            d = s.read(4096)
            if d: buf.extend(d)
        s.close()
    except Exception as e:
        print('FAIL: cannot open port:', type(e).__name__)
        return 1
    text = bytes(buf).decode('utf-8', 'replace')
    print('bytes in 5s:', len(buf))
    if JTAG_MARK in text:
        print('FAIL: JTAG remote_bitbang banner seen -- this is the ESP32 bridge')
        return 1
    print('OK: no ESP32/JTAG signature; likely the ONT console')
    print('    (still confirm the CFE prompt when you run the boot script)')
    return 0


if __name__ == '__main__':
    sys.exit(main())
