# -*- coding: utf-8 -*-
"""Inject clean SquashFS rootfs into user's stock mtd4 backup starting at PEB 38..224."""
import argparse, hashlib, struct, sys

PEB = 0x20000
DATA_OFF = 4096
DATA_SZ = 126976
SQ_START = 38
MAX_PEBS = 225

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--base', required=True, help='Path to your backed-up stock mtd4_full.bin')
    ap.add_argument('--squashfs', required=True, help='Path to built owrt_v13.squashfs')
    ap.add_argument('--out', required=True, help='Output image path (e.g. work/owrt_mtd5_image.bin)')
    args = ap.parse_args()

    base = bytearray(open(args.base, 'rb').read())
    sq = open(args.squashfs, 'rb').read()
    npeb = (len(sq) + DATA_SZ - 1) // DATA_SZ
    assert npeb <= MAX_PEBS, f'SquashFS too large: {npeb} PEBs (max {MAX_PEBS})'

    for i in range(npeb):
        chunk = sq[i * DATA_SZ:(i + 1) * DATA_SZ]
        peb = SQ_START + i
        off = peb * PEB + DATA_OFF
        assert struct.unpack_from('>I', base, peb * PEB)[0] == 0x55424923, f'Missing UBI# at PEB {peb}'
        base[off:off + len(chunk)] = chunk
        if len(chunk) < DATA_SZ:
            base[off + len(chunk):off + DATA_SZ] = b'\xff' * (DATA_SZ - len(chunk))

    for lnum in range(npeb, MAX_PEBS):
        peb = SQ_START + lnum
        off = peb * PEB + DATA_OFF
        base[off:off + DATA_SZ] = b'\xff' * DATA_SZ

    with open(args.out, 'wb') as f:
        f.write(base)
    md5 = hashlib.md5(base).hexdigest()
    magic = base[SQ_START * PEB + DATA_OFF:SQ_START * PEB + DATA_OFF + 4].hex()
    assert magic == '68737173', f'Unexpected PEB38 magic: {magic}'
    print(f'OK wrote {args.out} ({len(base)} bytes, md5={md5}, magic={magic}, npeb={npeb})')

if __name__ == '__main__':
    main()
