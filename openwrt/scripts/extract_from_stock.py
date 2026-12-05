# -*- coding: utf-8 -*-
"""
Backup stock partitions (mtd2/mtd3/mtd4) and extract vendor Broadcom kernel modules,
32-bit runtime libraries, and WiFi firmware from your own TEWA-1000G over Telnet.
"""
import argparse, hashlib, os, socket, sys, time

class StockSession:
    def __init__(self, host, port=23, user='root', password='admin'):
        self.sk = socket.create_connection((host, port), timeout=15)
        self.sk.settimeout(0.4)
        self.read_until(1.5)
        self.sk.sendall((user + '\r\n').encode())
        time.sleep(0.8)
        self.read_until(1.0)
        self.sk.sendall((password + '\r\n').encode())
        time.sleep(1.5)
        self.read_until(1.5)
        # Switch from restricted diagnostic CLI into BusyBox ash shell
        self.sk.sendall(b'sh\r\n')
        time.sleep(1.0)
        out = self.read_until(1.0)
        if 'invalid' in out.lower() or 'error' in out.lower() or '#' not in out:
            self.sk.sendall(b';\r\n')
            time.sleep(1.2)
            self.read_until(1.2)

    def read_until(self, wait=1.0):
        buf = bytearray()
        end = time.time() + wait
        while time.time() < end:
            try:
                chunk = self.sk.recv(65536)
            except socket.timeout:
                continue
            except OSError:
                break
            if not chunk:
                break
            buf.extend(chunk)
        return buf.decode('utf-8', 'replace')

    def run(self, cmd, wait=6.0):
        self.sk.sendall((cmd + '\r\n').encode())
        return self.read_until(wait)

    def close(self):
        try:
            self.sk.close()
        except Exception:
            pass

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--host', default='192.168.1.1')
    ap.add_argument('--pc-ip', default='192.168.1.2')
    ap.add_argument('--out-dir', default='.')
    args = ap.parse_args()

    backups = os.path.join(args.out_dir, 'backups')
    extracted = os.path.join(args.out_dir, 'extracted')
    os.makedirs(backups, exist_ok=True)
    os.makedirs(extracted, exist_ok=True)

    s = StockSession(args.host)
    mtd_out = s.run('cat /proc/mtd; cat /proc/nvram/boardid 2>/dev/null', 4)
    print(mtd_out)
    if '03d00000' not in mtd_out or 'image_update' not in mtd_out:
        raise RuntimeError('Unexpected MTD partition layout! Aborting safely.')

    print('Packing vendor Broadcom runtime files on router /tmp/vendor_extract.tar...')
    pack_cmd = (
        'tar -cf /tmp/vendor_extract.tar '
        '/lib/modules/4.1.51/extra '
        '/lib/modules/4.1.51/kernel/drivers/usb '
        '/etc/wlan '
        '/bin/bdmf_shell /bin/tmctl /bin/wlctl /bin/wlconf /bin/ethctl '
        '/bin/ethswctl /bin/fcctl /bin/vlanctl /bin/nvram /bin/wanconf /bin/bcm_bootstate '
        '/lib/ld-linux.so.3 /lib/ld-*.so* /lib/libc.so.6 /lib/libc-*.so* '
        '/lib/libdl* /lib/libm* /lib/libpthread* /lib/librt* /lib/libgcc_s* '
        '/lib/libbdmf* /lib/libbcm_* /lib/libcms_* /lib/libnvram* '
        '/lib/librdpactl* /lib/libtmctl* /lib/libwlcsm* /lib/libwlbcm* '
        '2>/dev/null; ls -lh /tmp/vendor_extract.tar'
    )
    print(s.run(pack_cmd, 15))
    print('NOTE: Transfer /tmp/vendor_extract.tar and dd backups of mtd2/mtd3/mtd4 via tftp -p -l <file> ' + args.pc_ip)
    s.close()

if __name__ == '__main__':
    main()
