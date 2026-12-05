# -*- coding: utf-8 -*-
"""Safely flash ONLY /dev/mtd5 from stock mtd4 and verify 100% read-back MD5 match."""
import argparse, hashlib, os, socket, struct, sys, threading, time
from extract_from_stock import StockSession

def serve_tftp_once(filepath, bind_ip='0.0.0.0'):
    blob = open(filepath, 'rb').read()
    target = os.path.basename(filepath)
    srv = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind((bind_ip, 69))
    srv.settimeout(1.0)
    deadline = time.time() + 180
    while time.time() < deadline:
        try:
            data, addr = srv.recvfrom(2048)
        except socket.timeout:
            continue
        except OSError:
            break
        if len(data) < 4 or data[:2] != b'\x00\x01':
            continue
        fn = data[2:].split(b'\x00')[0].decode('utf-8', 'replace')
        if os.path.basename(fn) != target:
            srv.sendto(b'\x00\x05\x00\x01NF\x00', addr)
            continue
        c = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        c.settimeout(3.0)
        blk, pos, ok = 0, 0, True
        while pos < len(blob):
            blk += 1
            pkt = b'\x00\x03' + struct.pack('>H', blk & 0xffff) + blob[pos:pos + 512]
            pos += 512
            sent = False
            for _ in range(8):
                c.sendto(pkt, addr)
                try:
                    ack, _ = c.recvfrom(1024)
                    if len(ack) >= 4 and ack[:2] == b'\x00\x04' and struct.unpack('>H', ack[2:4])[0] == (blk & 0xffff):
                        sent = True
                        break
                except socket.timeout:
                    continue
            if not sent:
                ok = False
                break
        c.close()
        if ok:
            print(f'[TFTP] Sent {len(blob)} bytes to {addr}')
        break
    srv.close()

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--image', required=True, help='Path to owrt_mtd5_image.bin (63,963,136 bytes)')
    ap.add_argument('--host', default='192.168.1.1')
    ap.add_argument('--pc-ip', default='192.168.1.2')
    args = ap.parse_args()

    expected_md5 = hashlib.md5(open(args.image, 'rb').read()).hexdigest()
    name = os.path.basename(args.image)
    t = threading.Thread(target=serve_tftp_once, args=(args.image,), daemon=True)
    t.start()

    s = StockSession(args.host)
    mtd_info = s.run('cat /proc/mtd | grep mtd5', 4)
    print(mtd_info)
    if '03d00000' not in mtd_info or 'image_update' not in mtd_info:
        raise RuntimeError('Refusing to flash: /dev/mtd5 is not 0x03d00000 image_update!')

    print(s.run(f'tftp -g -r {name} -l /var/{name} {args.pc_ip}', 90))
    dl_md5 = s.run(f'md5sum /var/{name}', 15)
    assert expected_md5 in dl_md5, f'TFTP MD5 mismatch: {dl_md5}'

    mtd_cmd = 'LD_LIBRARY_PATH=/opt/upt/framework/saf/rootfs/lib:/opt/upt/framework/saf/rootfs/usr/lib /opt/upt/framework/saf/rootfs/sbin/mtd'
    print(s.run(f'{mtd_cmd} -q erase /dev/mtd5 && echo ERASE_OK', 60))
    print(s.run(f'{mtd_cmd} -q -n -f write /var/{name} /dev/mtd5 && echo WRITE_OK', 150))

    rb = s.run('dd if=/dev/mtd5 bs=131072 count=488 2>/dev/null | md5sum', 60)
    print('Readback:', rb)
    if expected_md5 not in rb:
        raise RuntimeError(f'CRITICAL: /dev/mtd5 readback MD5 mismatch! Do NOT switch boot slot! ({rb})')
    print('FLASH_VERIFIED_100PCT_OK')
    s.close()

if __name__ == '__main__':
    main()
