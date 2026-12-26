# -*- coding: utf-8 -*-
"""Catch BCM6856 CFE ('ty') over serial UART and switch Boot image slot (0=stock mtd4, 1=OpenWrt mtd5)."""
import argparse, serial, sys, threading, time

KEYS = [
    'Board IP address', 'Host IP address', 'Gateway IP address',
    'Run from flash', 'Default host run file', 'Default host flash file',
    'Boot delay', 'Boot image', 'Default host ramdisk',
    'Default ramdisk store', 'Default DTB', 'Board Id'
]

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--port', default='COM3')
    ap.add_argument('--baud', type=int, default=115200)
    ap.add_argument('--slot', choices=['0', '1'], required=True, help='0=stock mtd4, 1=OpenWrt mtd5')
    args = ap.parse_args()

    ser = serial.Serial(args.port, args.baud, timeout=0.01)
    ser.dtr = False
    ser.rts = False
    time.sleep(2)
    ser.reset_input_buffer()

    buf = bytearray()
    stop = [False]
    def rd():
        while not stop[0]:
            try:
                d = ser.read(16384)
                if d:
                    buf.extend(d)
            except Exception:
                pass
    threading.Thread(target=rd, daemon=True).start()
    cur = lambda: bytes(buf).decode('utf-8', 'replace')

    print('Power-cycle or reboot the TEWA-1000G now; catching CFE...')
    t0, marked, got = time.time(), 0, False
    while time.time() - t0 < 120:
        c = cur()
        cnt = c.count("Press 'ty'") + c.count('Press ty')
        if cnt > marked:
            marked = cnt
            ser.write(b'ty')
            ser.flush()
        if 'CFE>' in c and "Press 'ty'" not in c[-600:]:
            got = True
            print('CFE prompt captured!')
            break
        time.sleep(0.01)
    if not got:
        stop[0] = True
        ser.close()
        raise RuntimeError('Timeout waiting for CFE prompt.')

    time.sleep(0.5)
    ser.write(b'\x15\r\n')
    ser.flush()
    time.sleep(1.2)
    buf.clear()
    ser.write(b'c\r\n')
    ser.flush()
    time.sleep(2.2)

    def lastp():
        t = cur().replace('\r', '')
        for l in reversed(t.split('\n')):
            s = l.strip()
            if any(s.startswith(k) for k in KEYS):
                return s
        return None

    for _ in range(28):
        p = lastp() or (time.sleep(0.3) or lastp())
        if p is None:
            break
        if p.startswith('Boot image'):
            ser.write(args.slot.encode())
            ser.flush()
            time.sleep(0.1)
            print(f'Set Boot image = {args.slot}')
        ser.write(b'\r')
        ser.flush()
        time.sleep(1.0)
        if 'CFE>' in cur()[-150:] and 'Press:' not in cur()[-300:]:
            break

    ser.write(b'r\r\n')
    ser.flush()
    print('Booting selected slot...')
    stop[0] = True
    ser.close()

if __name__ == '__main__':
    main()
