# -*- coding: utf-8 -*-
"""Boot the current image and capture ALL four M1 probes in one run.

v1.0.18 folds every probe that preceded it, so a single boot answers:
  v1.0.15 SCAN mem       where the ring header is
  v1.0.16 PDFIFO         does the Runner deliver into PD FIFO
  v1.0.17 drop counters  how many descriptors are silently discarded
  v1.0.18 INST@82c10000  is the Runner running our microcode

Then it runs the 13 MB transfer and prints the HWSNAP line.
Writes nothing to flash.
"""
import serial, time, sys, threading, os, socket, struct, subprocess, re
sys.stdout.reconfigure(encoding='utf-8', errors='replace')

ROOT = r'D:\UserData\666\mainline_6.12\openwrt_initramfs'
IMAGE = 'Image.v121'
DTB = 'bcm6856-tewa-1000g.dtb'
UBOOT = 'u-boot-512M-0x10000000.bin'
UBI = os.path.join(ROOT, 'squashfs.ubi.bin.v121')
HOST = '192.168.1.2'
LOG = r'D:\UserData\666\m1_v118_all_probes.log'

out = []
def P(s):
    print(s, flush=True); out.append(str(s))

active = {}; lk = threading.Lock()

def serve(ip, port, fn, blob, state):
    key = (ip, fn)
    try:
        c = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        c.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        c.bind(('0.0.0.0', 0)); c.settimeout(2)
        addr = (ip, port); blk = 0; pos = 0
        while pos < len(blob) and not state['stop']:
            blk += 1; chunk = blob[pos:pos+512]; pos += 512
            pkt = b'\x00\x03' + struct.pack('>H', blk & 0xffff) + chunk
            ok = False
            for _ in range(60):
                c.sendto(pkt, addr)
                try:
                    r, _ = c.recvfrom(1024)
                    if len(r) >= 4 and r[:2] == b'\x00\x04' and \
                       struct.unpack('>H', r[2:4])[0] == (blk & 0xffff):
                        ok = True; break
                except socket.timeout: continue
            if not ok:
                P('[TFTP] ABORT %s blk %d' % (fn, blk)); return
            if len(chunk) < 512: break
        P('[TFTP] DONE %s %d blocks' % (fn, blk))
    finally:
        with lk: active.pop(key, None)

def listener(state):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(('0.0.0.0', 69)); s.settimeout(0.5)
    while not state['stop']:
        try: d, a = s.recvfrom(2048)
        except socket.timeout: continue
        except OSError: break
        if len(d) < 4 or d[:2] != b'\x00\x01': continue
        ip, port = a
        fn = d[2:].split(b'\x00')[0].decode('utf-8', 'replace')
        key = (ip, fn)
        with lk:
            t = active.get(key)
            if t is not None and time.time() - t < 20:
                P('[TFTP] dup %s ignored' % fn); continue
            active[key] = time.time()
        fp = os.path.join(ROOT, fn.replace('/', os.sep))
        if not os.path.isfile(fp):
            s.sendto(b'\x00\x05\x00\x01NF\x00', a)
            with lk: active.pop(key, None); continue
        blob = open(fp, 'rb').read()
        P('[TFTP] RRQ %s %d B' % (fn, len(blob)))
        threading.Thread(target=serve, args=(ip, port, fn, blob, state), daemon=True).start()

state = {'stop': False}
threading.Thread(target=listener, args=(state,), daemon=True).start()
time.sleep(1)

# v1.0.21: discover the ONT serial instead of hardcoding COM3.  COM3 has
# been an ESP32-S3 (VID 303A) JTAG bridge; using it silently misses CFE.
import serial.tools.list_ports
ESP32_VID = '303A'
def find_ont_port():
    for cand in serial.tools.list_ports.comports():
        m = re.search(r'VID[_:]([0-9A-Fa-f]{4})|VID:PID=([0-9A-Fa-f]{4})', cand.hwid or '')
        vid = ((m.group(1) or m.group(2)) if m else '').upper()
        if not vid:
            P('  skip %s: no USB VID (onboard serial)' % cand.device)
            continue
        if not cand.hwid.upper().startswith('USB'):
            P('  skip %s: not a USB adapter' % cand.device)
            continue
        if vid == ESP32_VID:
            P('  skip %s: ESP32 JTAG bridge' % cand.device)
            continue
        return cand.device
    return None
_port = find_ont_port()
if not _port:
    raise RuntimeError('no ONT serial found (only ESP32/no USB-serial) -- plug the USB-TTL adapter')
P('  serial port: %s' % _port)
ser = serial.Serial(_port, 115200, timeout=0.01); ser.dtr = False; ser.rts = False
time.sleep(2); ser.reset_input_buffer()
buf = bytearray(); stop = [False]; slk = threading.Lock()
def rd():
    while not stop[0]:
        try:
            d = ser.read(16384)
            if d:
                with slk: buf.extend(d)
        except Exception: pass
threading.Thread(target=rd, daemon=True).start()
def cur():
    with slk: return bytes(buf).decode('utf-8', 'replace')
def send(b): ser.write(b); ser.flush()
def wait(sub, t, frm=0):
    t0 = time.time()
    while time.time() - t0 < t:
        if sub in cur()[frm:]: return True
        time.sleep(0.03)
    return False

try:
    P('[POWER] cycle')
    # v1.0.21: CFE's interrupt window is only 1 s after power-on
    # ("Press 'ty' to stop auto run (1 seconds)"). Running cycle() as a
    # blocking call means we only start sending ty AFTER that window closes.
    # Run the power cycle in a thread and spam ty from the main loop so the
    # interrupt lands while CFE is still counting down.
    def _cycle():
        subprocess.run([sys.executable, r'D:\UserData\666\vmwork\mijia_plug.py',
                        'cycle', '--delay', '6'], capture_output=True, timeout=90)
    threading.Thread(target=_cycle, daemon=True).start()
    # v1.0.21: original working logic -- send ty ONCE as soon as the
    # 'Press ty' line appears (the successful v1.0.18/19/20 boots did
    # exactly this: ty#1 @2.4 -> CFE @3.9). The 0.15s spam confused CFE.
    t0 = time.time(); marked = 0; got = False
    while time.time() - t0 < 180:
        now = time.time()
        c = cur(); cnt = c.count("Press 'ty'") + c.count('Press ty')
        if cnt > marked:
            marked = cnt; send(b'ty')
            P('  ty#%d @%.1f' % (marked, now-t0))
        if 'CFE>' in c and "Press 'ty'" not in c[-500:]:
            got = True; P('  CFE @%.1f' % (now-t0)); break
        time.sleep(0.02)
    if not got: raise RuntimeError('no CFE')
    time.sleep(0.4); send(b'\r\n'); time.sleep(0.6)
    with slk: buf.clear()

    def cfe(cmd, t=420):
        p0 = len(cur()); send((cmd + '\r\n').encode())
        ok = wait('CFE>', t, p0)
        P('[CFE] %s -> %s' % (cmd.split()[0], 'OK' if ok else 'BAD'))
        if not ok: raise RuntimeError('cfe ' + cmd)
        time.sleep(1.5)
    cfe('loadb n 0x04000000 %s:%s' % (HOST, IMAGE), 420)
    cfe('loadb n 0x08000000 %s:%s' % (HOST, DTB), 150)
    cfe('loadb n 0x10000000 %s:%s' % (HOST, UBOOT), 150)

    p0 = len(cur()); send(b'go 0x10000000\r\n')
    t0 = time.time(); intr = False
    while time.time() - t0 < 40:
        t = cur()[p0:]
        if ('U-Boot' in t or 'Hit any key' in t) and not intr:
            send(b'\x03\r\n'); intr = True; time.sleep(0.3)
        if '=>' in t[-140:] or 'BCM96856>' in t[-140:]: break
        time.sleep(0.03)
    tail = cur()[p0:]
    if '=>' not in tail and 'BCM96856>' not in tail:
        raise RuntimeError('U-Boot did not start')
    P('=== U-BOOT READY ===')

    p1 = len(cur())
    send(b'booti 0x04000000 - 0x08000000\r\n')
    P('[booti] sent, capturing probes')

    want = ('v1.0.18 INST@82c10000', 'PDFIFO done', 'SCAN done')
    seen = set()
    t0 = time.time()
    while time.time() - t0 < 180:
        time.sleep(3)
        c = cur()[p1:]
        for w in want:
            if w not in seen and w in c:
                seen.add(w); P('*** %s @%.0fs' % (w, time.time()-t0))
        if len(seen) == len(want): break
        if 'Kernel panic' in c: P('*** PANIC'); break
    time.sleep(5)

    def ssh(cmd, t=120):
        r = subprocess.run(['ssh','-o','StrictHostKeyChecking=no',
                            '-o','UserKnownHostsFile=/dev/null','-o','BatchMode=yes',
                            '-o','ConnectTimeout=10','root@192.168.1.1',cmd],
                           capture_output=True, timeout=t)
        return r.returncode, (r.stdout+r.stderr).decode('utf-8','replace')

    P('=== PROBE OUTPUT ===')
    for line in cur()[p1:].split('\n'):
        if 'INST@82c10000' in line or 'PDFIFO done' in line or 'SCAN done' in line \
           or 'INST verdict' in line:
            P(line.strip())

    rc, o = ssh('dmesg | grep -E "HWSNAP POLL" | tail -1')
    P('=== HWSNAP ===')
    P(o.strip())

except Exception as e:
    P('[EXC] %r' % e)
finally:
    stop[0] = True; state['stop'] = True
    try: ser.close()
    except Exception: pass
    open(LOG, 'w', encoding='utf-8', errors='replace').write(cur())
    P('[SAVED %s %d B]' % (LOG, len(buf)))
