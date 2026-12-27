# -*- coding: utf-8 -*-
"""End-to-End U-Boot Boot Runner for TEWA-1000G (BCM6856) — Zero CFE/Flash Modification.

Complete automated workflow:
  1. Starts built-in TFTP server hosting U-Boot + FIT image (.itb) [or raw Image + 96856.dtb].
  2. Interrupts stock CFE via serial ("ty") -> CFE> prompt.
  3. Preloads payload(s) into 512MB RAM using stock CFE's Gigabit TFTP:
       - FIT mode (recommended):
           0x04000000 <- tewa1000g-4.1.51-openwrt.itb
           0x10000000 <- u-boot-tewa1000g-512M-0x10000000.bin
       - Raw mode (--image + --dtb):
           0x04000000 <- Image
           0x08000000 <- 96856.dtb
           0x10000000 <- u-boot-tewa1000g-512M-0x10000000.bin
  4. Executes `go 0x10000000` -> enters upstream U-Boot 2025.10 (`=>`).
  5. Sets clean Linux bootargs targeting secondary OpenWrt slot (ubi.mtd=5 by default)
     and executes `bootm 0x04000000` (FIT) or `booti 0x04000000 - 0x08000000` (Raw)
     until Linux 4.1.51 + OpenWrt 21.02.7 finishes booting.

Safety guarantee: NEVER writes mtd0/mtd3 (CFE/NVRAM) or Vol 10 (cferam.000).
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


def start_tftp_server(file_map: dict, bind_ip: str = '0.0.0.0', port: int = 69):
    stop_evt = threading.Event()
    srv = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind((bind_ip, port))
    srv.settimeout(0.5)

    def serve_file(addr, filename):
        base = os.path.basename(filename)
        path = file_map.get(base)
        if not path or not os.path.isfile(path):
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
                for _ in range(6):
                    cli.sendto(pkt, addr)
                    try:
                        ack, _ = cli.recvfrom(512)
                        if len(ack) >= 4 and struct.unpack('!HH', ack[:4]) == (4, blk & 0xffff):
                            break
                    except socket.timeout:
                        continue
                else:
                    print(f'\n[TFTP] Timeout sending {base} at block {blk}')
                    return
                if len(chunk) < 512:
                    print(f'\n[TFTP] Sent {base} ({len(data)} bytes) to {addr[0]}')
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

    threading.Thread(target=loop, daemon=True).start()
    return srv, stop_evt


def wait_for(ser, marker: bytes, timeout: float, buf: bytearray) -> bool:
    t0 = time.time()
    while time.time() - t0 < timeout:
        data = ser.read(4096)
        if data:
            sys.stdout.write(data.decode('utf-8', 'replace'))
            sys.stdout.flush()
            buf.extend(data)
            if marker in buf[-1024:]:
                return True
        else:
            time.sleep(0.02)
    return False


def cfe_load(ser, pc_ip: str, addr_hex: str, fname: str, buf: bytearray, timeout: float = 45.0):
    cmd = f'loadb n {addr_hex} {pc_ip}:{fname}\r\n'.encode()
    print(f'\n[*] CFE> {cmd.decode().strip()}')
    ser.write(cmd)
    start_len = len(buf)
    t0 = time.time()
    while time.time() - t0 < timeout:
        data = ser.read(4096)
        if data:
            sys.stdout.write(data.decode('utf-8', 'replace'))
            sys.stdout.flush()
            buf.extend(data)
            recent = bytes(buf[start_len:])
            if b'CFE>' in recent and (b'bytes' in recent or b'done' in recent.lower()):
                return True
        else:
            time.sleep(0.02)
    return False


def main():
    ap = argparse.ArgumentParser(description='End-to-end U-Boot chainload + OpenWrt 21.02.7 boot runner (No-CFE-Touch)')
    ap.add_argument('--port', required=True, help='Serial port (e.g. COM3 or /dev/ttyUSB0)')
    ap.add_argument('--pc-ip', required=True, help='PC IP on CFE subnet (e.g. 192.168.1.100)')
    ap.add_argument('--uboot', default='uboot/prebuilt/u-boot-tewa1000g-512M-0x10000000.bin', help='U-Boot binary')
    ap.add_argument('--fit', default='', help='U-Boot FIT image (.itb) built by build_fit_image.sh')
    ap.add_argument('--image', default='', help='Raw ARM64 Image (alternative to --fit)')
    ap.add_argument('--dtb', default='', help='Raw 96856.dtb (required with --image)')
    ap.add_argument('--rootfs-mtd', type=int, default=5, help='MTD partition index for OpenWrt UBI rootfs (default: 5)')
    ap.add_argument('--bootargs', default='', help='Custom Linux bootargs (overrides default)')
    ap.add_argument('--baud', type=int, default=115200)
    args = ap.parse_args()

    if serial is None:
        sys.exit('Missing pyserial: pip install pyserial')
    if not os.path.isfile(args.uboot):
        sys.exit(f'[!] U-Boot binary not found: {args.uboot}')

    use_fit = bool(args.fit)
    file_map = {os.path.basename(args.uboot): os.path.abspath(args.uboot)}
    if use_fit:
        if not os.path.isfile(args.fit):
            sys.exit(f'[!] FIT image not found: {args.fit}')
        file_map[os.path.basename(args.fit)] = os.path.abspath(args.fit)
    else:
        if not (args.image and args.dtb and os.path.isfile(args.image) and os.path.isfile(args.dtb)):
            sys.exit('[!] Provide either --fit <file.itb> OR both --image <Image> --dtb <96856.dtb>.')
        file_map[os.path.basename(args.image)] = os.path.abspath(args.image)
        file_map[os.path.basename(args.dtb)] = os.path.abspath(args.dtb)

    bootargs = args.bootargs or (
        f'console=ttyS0,115200 earlycon=bcm63xx_uart,0xff800640 '
        f'ubi.mtd={args.rootfs_mtd} root=/dev/ubiblock0_0 rootfstype=squashfs ro'
    )

    srv, stop_evt = start_tftp_server(file_map)
    ser = serial.Serial(args.port, args.baud, timeout=0.1)
    buf = bytearray()

    print(f'[*] TFTP serving: {list(file_map.keys())}')
    print('[*] Power-cycle TEWA-1000G now; interrupting CFE with "ty"...')
    try:
        t0 = time.time()
        in_cfe = False
        while time.time() - t0 < 45:
            ser.write(b'ty')
            data = ser.read(4096)
            if data:
                sys.stdout.write(data.decode('utf-8', 'replace'))
                sys.stdout.flush()
                buf.extend(data)
                if b'CFE>' in buf[-256:]:
                    in_cfe = True
                    break
            time.sleep(0.05)
        if not in_cfe:
            sys.exit('\n[!] Timed out waiting for CFE>.')

        time.sleep(0.3)
        if use_fit:
            if not cfe_load(ser, args.pc_ip, '0x04000000', os.path.basename(args.fit), buf):
                sys.exit('\n[!] Failed to load FIT image via CFE TFTP.')
        else:
            if not cfe_load(ser, args.pc_ip, '0x04000000', os.path.basename(args.image), buf, timeout=90.0):
                sys.exit('\n[!] Failed to load Image via CFE TFTP.')
            if not cfe_load(ser, args.pc_ip, '0x08000000', os.path.basename(args.dtb), buf):
                sys.exit('\n[!] Failed to load DTB via CFE TFTP.')

        if not cfe_load(ser, args.pc_ip, '0x10000000', os.path.basename(args.uboot), buf):
            sys.exit('\n[!] Failed to load U-Boot via CFE TFTP.')

        print('\n[*] Jumping to U-Boot @ 0x10000000...')
        ser.write(b'go 0x10000000\r\n')
        if not wait_for(ser, b'=>', 12.0, buf):
            sys.exit('\n[!] Timed out waiting for U-Boot prompt (=>).')

        time.sleep(0.3)
        print('\n[*] Running U-Boot hardware check (bdinfo) and setting bootargs...')
        ser.write(b'bdinfo\r\n')
        wait_for(ser, b'=>', 5.0, buf)

        ser.write(f'setenv bootargs "{bootargs}"\r\n'.encode())
        wait_for(ser, b'=>', 3.0, buf)

        if use_fit:
            print('\n[*] Booting FIT image via `bootm 0x04000000` (with SHA256 verification)...')
            ser.write(b'bootm 0x04000000\r\n')
        else:
            print('\n[*] Booting ARM64 kernel via `booti 0x04000000 - 0x08000000`...')
            ser.write(b'booti 0x04000000 - 0x08000000\r\n')

        print('[*] Streaming Linux 4.1.51 + OpenWrt 21.02.7 boot log (60s)...')
        t_boot = time.time()
        while time.time() - t_boot < 60:
            data = ser.read(4096)
            if data:
                sys.stdout.write(data.decode('utf-8', 'replace'))
                sys.stdout.flush()
                buf.extend(data)
                if b'Please press Enter to activate this console' in buf[-1024:] or b'OpenWrt' in buf[-512:]:
                    print('\n[+] OpenWrt 21.02.7 booted cleanly via U-Boot!')
                    break
            else:
                time.sleep(0.05)
    finally:
        stop_evt.set()
        srv.close()
        ser.close()


if __name__ == '__main__':
    main()
