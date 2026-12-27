# -*- coding: utf-8 -*-
"""Zero-Flash-Write U-Boot chainloader for TEWA-1000G (BCM6856).

Strictly respects the No-CFE-Touch safety rule:
  - NEVER writes mtd0/mtd3 (CFE-ROM / NVRAM) or Vol 10 (cferam.000).
  - Lets stock CFE initialize DDR3 (MemsysInit/Shmoo), interrupts into CFE>,
    loads u-boot-tewa1000g-512M-0x10000000.bin into RAM @ 0x10000000 over TFTP,
    and executes `go 0x10000000`.
  - Power-cycling always returns cleanly to stock CFE.
"""
import argparse
import os
import socket
import struct
import sys
import threading
import time

try:
    import serial
except ImportError:
    serial = None


def start_tftp_server(root_dir: str, bind_ip: str = '0.0.0.0', port: int = 69):
    stop_evt = threading.Event()
    srv = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind((bind_ip, port))
    srv.settimeout(0.5)

    def serve_file(addr, filename):
        path = os.path.join(root_dir, os.path.basename(filename))
        if not os.path.isfile(path):
            err = struct.pack('!HH', 5, 1) + b'File not found\x00'
            srv.sendto(err, addr)
            return
        data = open(path, 'rb').read()
        cli = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        cli.settimeout(2.0)
        blk = 1
        off = 0
        try:
            while True:
                chunk = data[off:off + 512]
                pkt = struct.pack('!HH', 3, blk & 0xffff) + chunk
                for _ in range(5):
                    cli.sendto(pkt, addr)
                    try:
                        ack, _ = cli.recvfrom(512)
                        if len(ack) >= 4 and struct.unpack('!HH', ack[:4]) == (4, blk & 0xffff):
                            break
                    except socket.timeout:
                        continue
                else:
                    return
                if len(chunk) < 512:
                    print(f'[TFTP] Sent {os.path.basename(path)} ({len(data)} bytes) to {addr[0]}')
                    return
                off += 512
                blk += 1
        finally:
            cli.close()

    def loop():
        while not stop_evt.is_set():
            try:
                req, addr = srv.recvfrom(1024)
            except socket.timeout:
                continue
            except OSError:
                break
            if len(req) >= 4 and struct.unpack('!H', req[:2])[0] == 1:
                fname = req[2:].split(b'\x00', 1)[0].decode('ascii', 'ignore')
                threading.Thread(target=serve_file, args=(addr, fname), daemon=True).start()

    th = threading.Thread(target=loop, daemon=True)
    th.start()
    return srv, stop_evt


def main():
    ap = argparse.ArgumentParser(description='Chainload U-Boot into RAM @ 0x10000000 via CFE TFTP (Zero Flash Write)')
    ap.add_argument('--port', required=True, help='Serial port (e.g. COM3 or /dev/ttyUSB0)')
    ap.add_argument('--pc-ip', required=True, help='Local PC TFTP IP (same subnet as CFE, e.g. 192.168.1.100)')
    ap.add_argument('--uboot', default='uboot/prebuilt/u-boot-tewa1000g-512M-0x10000000.bin', help='Path to U-Boot binary')
    ap.add_argument('--baud', type=int, default=115200)
    args = ap.parse_args()

    if serial is None:
        sys.exit('Missing pyserial: pip install pyserial')
    if not os.path.isfile(args.uboot):
        sys.exit(f'U-Boot binary not found: {args.uboot}')

    uboot_dir = os.path.dirname(os.path.abspath(args.uboot))
    uboot_name = os.path.basename(args.uboot)
    srv, stop_evt = start_tftp_server(uboot_dir)
    ser = serial.Serial(args.port, args.baud, timeout=0.1)

    print(f'[*] TFTP serving {uboot_name} from {uboot_dir}')
    print('[*] Power-cycle TEWA-1000G now; waiting to interrupt CFE with "ty"...')

    buf = b''
    in_cfe = False
    try:
        t0 = time.time()
        while time.time() - t0 < 45:
            ser.write(b'ty')
            data = ser.read(4096)
            if data:
                sys.stdout.write(data.decode('utf-8', 'replace'))
                sys.stdout.flush()
                buf += data
                if b'CFE>' in buf[-256:]:
                    in_cfe = True
                    break
            time.sleep(0.05)

        if not in_cfe:
            sys.exit('\n[!] Timed out waiting for CFE> prompt.')

        time.sleep(0.3)
        cmd = f'loadb n 0x10000000 {args.pc_ip}:{uboot_name}\r\n'.encode()
        print(f'\n[*] Running: {cmd.decode().strip()}')
        ser.write(cmd)

        t1 = time.time()
        loaded = False
        while time.time() - t1 < 30:
            data = ser.read(4096)
            if data:
                sys.stdout.write(data.decode('utf-8', 'replace'))
                sys.stdout.flush()
                buf += data
                if b'CFE>' in data and (b'bytes' in buf[-512:] or b'done' in buf[-512:].lower()):
                    loaded = True
                    break

        if not loaded:
            sys.exit('\n[!] TFTP load did not complete cleanly; check PC IP/firewall.')

        print('\n[*] Jumping to U-Boot @ 0x10000000 (RAM-only, CFE untouched)...')
        ser.write(b'go 0x10000000\r\n')

        t2 = time.time()
        while time.time() - t2 < 10:
            data = ser.read(4096)
            if data:
                sys.stdout.write(data.decode('utf-8', 'replace'))
                sys.stdout.flush()
                if b'=>' in data:
                    print('\n[+] U-Boot prompt reached cleanly!')
                    break
    finally:
        stop_evt.set()
        srv.close()
        ser.close()


if __name__ == '__main__':
    main()
