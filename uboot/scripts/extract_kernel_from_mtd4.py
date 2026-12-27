# -*- coding: utf-8 -*-
"""Offline extractor: extract Linux 4.1.51 kernel (Image) and 96856.dtb from user's own mtd4_full.bin backup.

Zero Flash writes, zero CFE touches. Works 100% offline on PC/WSL/Linux.
Output:
  - <out-dir>/vmlinux.lz   (raw LZMA stream from stock UBI Vol 10)
  - <out-dir>/Image        (decompressed ARM64 kernel Image, verified by ARM64 magic)
  - <out-dir>/96856.dtb    (Device Tree Blob, verified by 0xd00dfeed magic)
"""
import argparse
import hashlib
import lzma
import os
import struct
import sys

PEB_SIZE = 0x20000
DATA_OFF = 4096
LEB_SIZE = PEB_SIZE - DATA_OFF


def extract_vol10(mtd4_bytes: bytes) -> bytes:
    """Reassemble UBI Volume 10 (bootfs / filestruct_full.bin) from raw mtd4 dump."""
    lebs = {}
    for off in range(0, len(mtd4_bytes), PEB_SIZE):
        peb = mtd4_bytes[off:off + PEB_SIZE]
        if len(peb) < PEB_SIZE or peb[:4] != b'UBI#':
            continue
        vid_off = struct.unpack('>I', peb[16:20])[0]
        data_off = struct.unpack('>I', peb[20:24])[0]
        vid = peb[vid_off:vid_off + 64]
        if vid[:4] != b'UBI!':
            continue
        vol_id, lnum = struct.unpack('>II', vid[8:16])
        if vol_id == 10:
            lebs[lnum] = peb[data_off:data_off + (PEB_SIZE - data_off)]
    if not lebs:
        sys.exit('[!] No UBI Volume 10 found in backup image.')
    out = bytearray()
    for i in range(max(lebs.keys()) + 1):
        if i not in lebs:
            sys.exit(f'[!] Missing LEB {i} in Volume 10.')
        out.extend(lebs[i])
    return bytes(out)


def find_dtb(blob: bytes) -> bytes:
    pos = blob.find(b'\xd0\x0d\xfe\xed')
    while pos >= 0:
        if pos + 8 <= len(blob):
            total_sz = struct.unpack('>I', blob[pos + 4:pos + 8])[0]
            if 1024 <= total_sz <= 262144 and pos + total_sz <= len(blob):
                return blob[pos:pos + total_sz]
        pos = blob.find(b'\xd0\x0d\xfe\xed', pos + 4)
    sys.exit('[!] Could not locate valid FDT (0xd00dfeed) in Volume 10.')


def find_and_decompress_kernel(blob: bytes):
    """Locate Broadcom LZMA-compressed vmlinux.lz (5d 00 00 xx xx) and decompress to ARM64 Image."""
    pos = 0
    while True:
        pos = blob.find(b'\x5d\x00\x00', pos)
        if pos < 0:
            break
        # Try decompressing candidate LZMA stream
        cand = blob[pos:pos + 8 * 1024 * 1024]
        try:
            decomp = lzma.LZMADecompressor(format=lzma.FORMAT_ALONE)
            raw = decomp.decompress(cand)
            # ARM64 Linux Image magic "ARM\x64" at offset 0x38
            if len(raw) > 0x100000 and raw[0x38:0x3c] == b'ARM\x64':
                # Trim LZMA stream length precisely
                consumed = len(cand) - len(decomp.unused_data)
                return cand[:consumed], raw
        except Exception:
            pass
        pos += 1
    sys.exit('[!] Could not locate/decompress ARM64 Linux 4.1.51 vmlinux.lz in Volume 10.')


def main():
    ap = argparse.ArgumentParser(description='Extract ARM64 Image & 96856.dtb from stock mtd4_full.bin (Offline)')
    ap.add_argument('--mtd4', required=True, help='Path to your backed-up stock mtd4_full.bin')
    ap.add_argument('--out-dir', default='work/uboot_boot', help='Output directory')
    args = ap.parse_args()

    if not os.path.isfile(args.mtd4):
        sys.exit(f'[!] File not found: {args.mtd4}')

    os.makedirs(args.out_dir, exist_ok=True)
    mtd4 = open(args.mtd4, 'rb').read()
    vol10 = extract_vol10(mtd4)
    print(f'[*] Reassembled UBI Vol 10: {len(vol10)} bytes')

    dtb = find_dtb(vol10)
    dtb_path = os.path.join(args.out_dir, '96856.dtb')
    open(dtb_path, 'wb').write(dtb)
    print(f'[+] Extracted DTB: {dtb_path} ({len(dtb)} bytes, sha256={hashlib.sha256(dtb).hexdigest()[:16]}...)')

    lz_bytes, img_bytes = find_and_decompress_kernel(vol10)
    lz_path = os.path.join(args.out_dir, 'vmlinux.lz')
    img_path = os.path.join(args.out_dir, 'Image')
    open(lz_path, 'wb').write(lz_bytes)
    open(img_path, 'wb').write(img_bytes)
    print(f'[+] Extracted LZMA kernel: {lz_path} ({len(lz_bytes)} bytes)')
    print(f'[+] Decompressed ARM64 Image: {img_path} ({len(img_bytes)} bytes, magic=ARMd, sha256={hashlib.sha256(img_bytes).hexdigest()[:16]}...)')


if __name__ == '__main__':
    main()
