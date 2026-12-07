#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
extract_pon_fw.py -- BCM6856 TEWA-1000G Runner PON microcode extractor.

Extracts 14 firmware blobs from the stock kernel module `rdpa.ko`
(4.1.51 SMP preempt mod_unload aarch64, 5,271,304 bytes):

  * bcm6856_pon_fw_0..6.bin      -- 7 x Runner PON binary images (32,768 B each)
  * bcm6856_pon_predict_0..6.bin -- 7 x paired predict tables  (1,024 B each)

Every blob is MD5-checked against the values recorded in
  docs/BCM6856_GPON_Blackbox_Recon.md  section 2.1
which were derived from the .ko symbol table + .data section measurements.

The offsets below are ABSOLUTE file offsets into rdpa.ko (verified: the
reported values are not .data-relative).

Usage:
  python3 extract_pon_fw.py [--ko PATH] [--out DIR] [--strict]

Default KO : tewa1000g-openwrt-port/modules/rdpa.ko
Default out: <script dir>/firmware

IMPORTANT -- LEGAL / COPYRIGHT BOUNDARY:
  The extracted *.bin files are derived from Broadcom's closed-source
  rdpa.ko.  They are for local, offline RESEARCH on hardware the operator
  owns.  DO NOT commit the *.bin files to git.  Only this script and
  FIRMWARE_MANIFEST.txt are committed; the manifest records the MD5s so
  anyone with the original stock firmware can reproduce the blobs.
"""
import os, sys, hashlib, argparse

# (name, absolute file offset, size, md5) -- verbatim from recon report section 2.1
FW = [
    ('bcm6856_pon_fw_0.bin',      0x203f48, 32768, 'f1e89b68dbe12f73fe258483c565f9c7'),
    ('bcm6856_pon_fw_1.bin',      0x20bf50, 32768, '353288227c6a3280838796f62f417588'),
    ('bcm6856_pon_fw_2.bin',      0x213f58, 32768, '64e0945ad1cf9f7855fcda4a676afcad'),
    ('bcm6856_pon_fw_3.bin',      0x21bf60, 32768, '07b0783ca1fea31cfc040038d1c9e748'),
    ('bcm6856_pon_fw_4.bin',      0x223f68, 32768, 'b4931b6baae04abbcbef38a896aeca68'),
    ('bcm6856_pon_fw_5.bin',      0x22bf70, 32768, 'ebef84ab9b926e9d7d9f5571fc8b43a8'),
    ('bcm6856_pon_fw_6.bin',      0x233f78, 32768, '67b23fb89a352deaf3adfff813539de8'),
    ('bcm6856_pon_predict_0.bin', 0x1fc990,  1024, '8cbca2bcf8e6c12e9b192376fcf7b59e'),
    ('bcm6856_pon_predict_1.bin', 0x1fcd90,  1024, '40b05bd174f33304e39637a50cdd102d'),
    ('bcm6856_pon_predict_2.bin', 0x1fd190,  1024, 'd8ed89ed60770eb7dd09f1bc08df5290'),
    ('bcm6856_pon_predict_3.bin', 0x1fd590,  1024, 'd44ab2bf0f71c7544ce4d04d00f63eb7'),
    ('bcm6856_pon_predict_4.bin', 0x1fd990,  1024, 'c882fcc8a1962abda121adac31646836'),
    ('bcm6856_pon_predict_5.bin', 0x1fdd90,  1024, '1f1bbcd693eb7b97cfc7bf5e5e8d557d'),
    ('bcm6856_pon_predict_6.bin', 0x1fe190,  1024, '9fadee80b8c981e1859c472f6b6febb1'),
]

EXPECTED_KO_SIZE = 5271304
EXPECTED_KO_MD5 = None  # filled by caller if known; size check is enough here

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_KO = os.path.normpath(os.path.join(HERE, '..', 'modules', 'rdpa.ko'))
DEFAULT_OUT = os.path.join(HERE, 'firmware')


def md5(b):
    return hashlib.md5(b).hexdigest()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--ko', default=DEFAULT_KO, help='path to stock rdpa.ko')
    ap.add_argument('--out', default=DEFAULT_OUT, help='output directory')
    ap.add_argument('--strict', action='store_true',
                    help='exit non-zero on any MD5 mismatch')
    args = ap.parse_args()

    if not os.path.isfile(args.ko):
        print('FATAL: rdpa.ko not found: %s' % args.ko, file=sys.stderr)
        return 2

    ko = open(args.ko, 'rb').read()
    if len(ko) != EXPECTED_KO_SIZE:
        print('FATAL: rdpa.ko size %d != expected %d' %
              (len(ko), EXPECTED_KO_SIZE), file=sys.stderr)
        return 2

    os.makedirs(args.out, exist_ok=True)

    lines = []
    lines.append('# BCM6856 Runner PON firmware manifest')
    lines.append('#')
    lines.append('# Source: stock rdpa.ko (4.1.51 SMP preempt mod_unload aarch64)')
    lines.append('# Source size: %d bytes' % len(ko))
    lines.append('# Extraction: python3 extract_pon_fw.py')
    lines.append('#')
    lines.append('# COPYRIGHT BOUNDARY: the *.bin blobs are derived from Broadcom closed-source')
    lines.append('# rdpa.ko and are for local offline research only. DO NOT commit *.bin to git.')
    lines.append('# This manifest + the extractor script are the only committed artifacts.')
    lines.append('#')
    lines.append('%-28s %10s %12s %34s %8s' %
                 ('FILE', 'SIZE', 'OFFSET', 'MD5', 'STATUS'))
    lines.append('-' * 100)

    all_ok = True
    for name, off, size, want in FW:
        blob = ko[off:off+size]
        if len(blob) != size:
            print('FATAL: short read for %s' % name, file=sys.stderr)
            return 2
        got = md5(blob)
        ok = (got == want)
        all_ok &= ok
        outp = os.path.join(args.out, name)
        with open(outp, 'wb') as f:
            f.write(blob)
        # also write a .gitignore in firmware/ (below)
        lines.append('%-28s %10d 0x%08x %34s %8s' %
                     (name, size, off, got, 'OK' if ok else 'MISMATCH'))
        print('%-28s %10d 0x%08x %s' % (name, size, off,
              'OK' if ok else 'MISMATCH exp=' + want))

    lines.append('-' * 100)
    lines.append('TOTAL: 14 blobs (7 fw_binary x 32768B + 7 fw_predict x 1024B)')
    lines.append('OVERALL: %s' % ('ALL MD5 MATCH' if all_ok else 'MISMATCH DETECTED'))
    lines.append('')
    lines.append('Loading note: fw_binary_N must be paired with fw_predict_N (same index).')
    lines.append('Runtime path for request_firmware():')
    lines.append('  /lib/firmware/brcm/bcm6856_pon_fw_0.bin  ... _6.bin')
    lines.append('  /lib/firmware/brcm/bcm6856_pon_predict_0.bin ... _6.bin')

    mf = os.path.join(HERE, 'FIRMWARE_MANIFEST.txt')
    open(mf, 'w', encoding='utf-8').write('\n'.join(lines) + '\n')
    print('\nmanifest -> %s' % mf)
    print('firmware dir -> %s' % args.out)

    gi = os.path.join(args.out, '.gitignore')
    open(gi, 'w').write('# Derived from Broadcom closed-source rdpa.ko -- do NOT commit\n*.bin\n')

    if args.strict and not all_ok:
        return 3
    return 0


if __name__ == '__main__':
    sys.exit(main())
