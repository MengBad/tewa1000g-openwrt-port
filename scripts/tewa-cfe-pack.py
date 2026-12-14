#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
tewa-cfe-pack.py - assemble a factory-CFE-bootable UBI image for
Tianyi TEWA-1000G (BCM6856).

Container layout mirrors the vendor mtd4 image byte-for-byte in structure:

  PEB 0            vol_id 1   METADATA        dynamic  (cferom directory)
  PEB 1            vol_id 2   METADATACOPY    dynamic  (copy of the above)
  PEB 2..3         free eraseblocks (EC header only, 0xff elsewhere)
  PEB 4..          vol_id 0xa filestruct_full.bin  STATIC
  PEB ..           vol_id 0   rootfs          dynamic (squashfs)
  PEB ..           vol_id 3   rootfs_data     dynamic, autoresize
  last 2 PEBs      vol_id 0x7fffefff layout volume (2 copies)
  remaining        erased (0xff)

filestruct record format (verified byte-exact against factory):

  u32 total_len | u32 flags | u32 data_len | u32 tag_crc |
  name NUL | data | u32 data_crc

  tag_crc  = crc32_le(0xFFFFFFFF, pack(">III", total, flags, data_len), xorout=0)
  data_crc = crc32_le(0xFFFFFFFF, name+NUL+data, xorout=0)
  next record starts at pos + total_len + 4
"""
import argparse
import os
import struct
import sys

PEB = 0x20000
VID_OFF = 2048
DATA_OFF = 4096
LEB = PEB - DATA_OFF          # 126976
UBI_MAX_VOLUMES = 128
VTBL_REC_SIZE = 172
LAYOUT_VOL_ID = 0x7FFFEFFF
IMAGE_SEQ = 0x04DCFB26

_TBL = []
for _i in range(256):
    _c = _i
    for _ in range(8):
        _c = (_c >> 1) ^ (0xEDB88320 if _c & 1 else 0)
    _TBL.append(_c)


def crc32r(data, init=0xFFFFFFFF, xorout=0):
    c = init
    for b in data:
        c = (c >> 8) ^ _TBL[(c ^ b) & 0xFF]
    return c ^ xorout


# ---------------------------------------------------------------- filestruct

def fs_record(name, data, flags):
    nb = name.encode() + b"\x00"
    total = 16 + len(nb) + len(data)
    head = struct.pack(">III", total, flags, len(data))
    tag = struct.pack(">I", crc32r(head))
    body = nb + data
    return head + tag + body + struct.pack(">I", crc32r(body))


def fs_stream(items):
    out = b""
    for name, data, flags in items:
        out += fs_record(name, data, flags)
    return out


# ------------------------------------------------------------------ UBI bits

def ec_header(seq=IMAGE_SEQ, ec=0):
    e = struct.pack(">I", 0x55424923)
    e += struct.pack(">B", 1) + b"\x00" * 3
    e += struct.pack(">Q", ec)
    e += struct.pack(">I", VID_OFF)
    e += struct.pack(">I", DATA_OFF)
    e += struct.pack(">I", seq)
    e += b"\x00" * 32
    return e + struct.pack(">I", crc32r(e))


def vid_header(vol_id, lnum, vol_type, data_size=0, used_ebs=0,
               data_crc=0, sqnum=0, copy_flag=0, compat=0):
    v = struct.pack(">I", 0x55424921)
    v += struct.pack(">BBBB", 1, vol_type, copy_flag, compat)
    v += struct.pack(">II", vol_id & 0xFFFFFFFF, lnum)
    v += b"\x00" * 4
    v += struct.pack(">IIII", data_size, used_ebs, 0, data_crc)
    v += b"\x00" * 4
    v += struct.pack(">Q", sqnum)
    v += b"\x00" * 12
    return v + struct.pack(">I", crc32r(v))


def vtbl_record(name, reserved_pebs, vol_type, flags=0):
    # The kernel's empty_vtbl_record is a zero-initialized struct (all bytes
    # zero, including crc).  For reserved_pebs==0 we MUST emit that exact
    # all-zero record; emitting alignment=1 + a computed CRC makes the kernel
    # vtbl_check() reject it with "record N, error 2" on attach.
    if reserved_pebs == 0:
        # Kernel's empty_vtbl_record is a zero-initialized struct, but
        # init_vtbl_rec() still computes its CRC over the zeroed prefix.
        # vtbl_check() recomputes that CRC and compares, so an all-zero CRC
        # fails with "bad CRC at record N: ..., not 0".  Emit 168 zero bytes
        # + crc32r(zeros) (= 0xf116c36b for this geometry).
        z = b"\x00" * (VTBL_REC_SIZE - 4)
        return z + struct.pack(">I", crc32r(z))
    r = struct.pack(">III", reserved_pebs, 1, 0)
    r += struct.pack(">BBH", vol_type, 0, len(name))
    r += name.encode().ljust(128, b"\x00")
    r += struct.pack(">B", flags)
    r += b"\x00" * 23
    return r + struct.pack(">I", crc32r(r))


def peb_with(ec, vid, data):
    buf = bytearray(b"\xff" * PEB)
    buf[0:len(ec)] = ec
    if vid is not None:
        buf[VID_OFF:VID_OFF + len(vid)] = vid
        if data:
            buf[DATA_OFF:DATA_OFF + len(data)] = data
    return bytes(buf)


def build_image(kernel, rootfs, dtb, cferam, image_ident, image_version,
                out_path, meta_committed=b"1", meta_cferam=b"000",
                meta_squash=b"1", verbose=True):
    # ---- 1. bootfs payload stream -------------------------------------
    items = [
        ("96856.dtb", dtb, 0x12),
        ("cferam.000", cferam, 0x13),
        ("vmlinux.lz", kernel, 0x13),
        ("image_ident", image_ident, 0x14),
        ("image_version", image_version, 0x16),
    ]
    stream = fs_stream(items)

    # ---- 2. METADATA directory stream ---------------------------------
    meta = b""
    meta += fs_record("committed", meta_committed, 0x12)
    meta += fs_record("cferam.000", meta_cferam, 0x13)
    meta += fs_record("squash", meta_squash, 0x0f)

    if len(meta) > LEB:
        raise SystemExit("metadata stream too large")

    # ---- 3. PEB accounting -------------------------------------------
    fs_pebs = (len(stream) + LEB - 1) // LEB
    sq_pebs = (len(rootfs) + LEB - 1) // LEB
    fixed = 2 + 2 + fs_pebs + sq_pebs + 1  # meta x2, free x2, fs, sq, rootfs_data
    free_pebs = 2
    total_pebs = fixed + free_pebs
    # keep at least 8 PEBs free for rootfs_data to auto-grow into
    total_pebs = max(total_pebs, fixed + 16)

    pebs = []

    # PEB0 / PEB1 : METADATA + METADATACOPY
    pebs.append(peb_with(ec_header(), vid_header(1, 0, 1), meta))
    pebs.append(peb_with(ec_header(), vid_header(2, 0, 1), meta))

    # PEB2 / PEB3 : free
    pebs.append(peb_with(ec_header(), None, b""))
    pebs.append(peb_with(ec_header(), None, b""))

    # filestruct static volume
    for i in range(fs_pebs):
        chunk = stream[i * LEB:(i + 1) * LEB]
        pebs.append(peb_with(
            ec_header(),
            vid_header(0xA, i, 2, data_size=len(chunk), used_ebs=fs_pebs,
                       data_crc=crc32r(chunk), sqnum=i),
            chunk))

    # rootfs squashfs, dynamic
    for i in range(sq_pebs):
        chunk = rootfs[i * LEB:(i + 1) * LEB]
        pebs.append(peb_with(ec_header(), vid_header(0, i, 1), chunk))

    # rootfs_data, dynamic + autoresize.
    # v2 fix: DO NOT write a mapped LEB with a VID header and 0xFF data here.
    # A mapped-but-all-0xFF LEB makes UBIFS treat the volume as formatted and
    # fail with "bad node type (255 but expected 6)" on first mount, so
    # /overlay never comes up and /etc/config/network is never generated.
    # Leave rootfs_data as a purely unmapped volume: only free PEBs (EC header
    # + 0xFF, no VID header). UBIFS then auto-formats it on first boot.
    # The volume is declared in the layout table (vol_id 3) with size 1, but
    # no PEB is mapped to it here.

    # pad with free PEBs for rootfs_data growth
    while len(pebs) < total_pebs - 2:
        pebs.append(peb_with(ec_header(), None, b""))

    # ---- 4. layout volume (2 copies) ----------------------------------
    # empty records still carry the CRC of their zeroed body
    empty = vtbl_record("", 0, 0, 0)
    vtbl = b"".join([
        vtbl_record("rootfs", sq_pebs, 1, 0),
        vtbl_record("METADATA", 1, 1, 0),
        vtbl_record("METADATACOPY", 1, 1, 0),
        vtbl_record("rootfs_data", 1, 1, 0x01),      # autoresize
        empty * 6,
        vtbl_record("filestruct_full.bin", fs_pebs, 2, 0),
        empty * (UBI_MAX_VOLUMES - 11),
    ])

    for lnum in (0, 1):
        pebs.append(peb_with(
            ec_header(),
            vid_header(LAYOUT_VOL_ID, lnum, 1, data_size=len(vtbl),
                       data_crc=crc32r(vtbl), sqnum=lnum + 1,
                       copy_flag=1, compat=5),
            vtbl))

    # Contract guard: rootfs_data (vol 3) must stay UNMAPPED.  A single mapped
    # LEB filled with 0xFF makes UBIFS see a formatted-but-invalid node and
    # fail with "bad node type (255 but expected 6)" on first mount, so
    # /overlay never comes up.  Only the vtbl entry (autoresize) is allowed.
    for _p in pebs:
        if _p[VID_OFF:VID_OFF + 4] == b"UBI!":
            _vol = struct.unpack_from(">I", _p, VID_OFF + 8)[0]
            if _vol == 3:
                raise SystemExit(
                    "rootfs_data (vol 3) must have NO mapped data PEB "
                    "(UBIFS auto-format requires unmapped LEB 0)")

    img = b"".join(pebs)

    with open(out_path, "wb") as f:
        f.write(img)

    if verbose:
        sys.stderr.write(
            "kernel=%d rootfs=%d dtb=%d cferam=%d\n"
            "stream=%d (%d LEB, %d PEB)  squashfs=%d PEB  total=%d PEB (%d B)\n"
            % (len(kernel), len(rootfs), len(dtb), len(cferam),
               len(stream), (len(stream) + LEB - 1) // LEB, fs_pebs,
               sq_pebs, len(pebs), len(img)))
    return img


def selftest(img):
    """re-parse what we just wrote"""
    assert img[:4] == b"UBI#"
    n = len(img) // PEB
    stats = {}
    for p in range(n):
        o = p * PEB
        v = img[o + VID_OFF:o + VID_OFF + 64]
        if v[:4] != b"UBI!":
            continue
        vol_id, lnum = struct.unpack_from(">II", v, 8)
        dsz, uebs = struct.unpack_from(">II", v, 20)
        dcrc = struct.unpack_from(">I", v, 32)[0]
        stats.setdefault(vol_id, []).append(lnum)
    return stats


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--vmlinux", required=True, help="vmlinux.lz (kernel payload)")
    ap.add_argument("--rootfs", required=True, help="squashfs image")
    ap.add_argument("--dtb", required=True)
    ap.add_argument("--cferam", required=True)
    ap.add_argument("--image-ident", required=True)
    ap.add_argument("--image-version", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()

    rd = lambda p: open(p, "rb").read()
    img = build_image(rd(a.vmlinux), rd(a.rootfs), rd(a.dtb), rd(a.cferam),
                      rd(a.image_ident), rd(a.image_version), a.out)
    st = selftest(img)
    for k in sorted(st):
        print("vol 0x%x : %d PEB (lnum %d..%d)"
              % (k, len(st[k]), min(st[k]), max(st[k])))


if __name__ == "__main__":
    main()
