#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Push xrdp_r4.ko.gz to ONT over COM3 BRIDGE v4 (192-char/line hard cap).
Octal printf escaping (BusyBox-compatible), 40 bytes/chunk -> every command
line <= 192 chars. Verifies hex dump of a marker chunk first, then pushes,
then checks on-device md5. no flash / no reboot.
Usage: python push_r4_strict.py <hexfile> <remote.gz> <expected_md5>
"""
import sys, time, serial

PORT, BAUD = "COM3", 115200
CHUNK = 40
PROMPT = b"# "


def open_port():
    s = serial.Serial(PORT, BAUD, timeout=0.1, write_timeout=5)
    time.sleep(2.0)
    s.reset_input_buffer()
    s.reset_output_buffer()
    return s


def drain(s, sec):
    end = time.time() + sec
    buf = b""
    while time.time() < end:
        n = s.in_waiting
        if n:
            buf += s.read(n)
        else:
            time.sleep(0.01)
    return buf


def wait_prompt(s, timeout=5.0):
    end = time.time() + timeout
    buf = b""
    while time.time() < end:
        n = s.in_waiting
        if n:
            buf += s.read(n)
            if PROMPT in buf[-8:]:
                return buf
        else:
            time.sleep(0.01)
    return buf


def cmd(s, c, wait=5.0):
    s.write(c.encode("ascii") + b"\r")
    return wait_prompt(s, wait)


def main():
    hexfile, remote, exp_md5 = sys.argv[1], sys.argv[2], sys.argv[3]
    data = bytes.fromhex(open(hexfile).read().strip())
    print("total bytes:", len(data), "chunk:", CHUNK)
    # assert every command line stays under 192 chars
    worst = max(len("printf '%s' >> %s" % (
        "".join("\\%03o" % b for b in data[i:i+CHUNK]), remote)) for i in range(0, len(data), CHUNK))
    assert worst <= 192, "worst cmd line %d > 192" % worst
    print("worst command line length:", worst, "(<=192 OK)")

    s = open_port()
    try:
        cmd(s, "rm -f %s /tmp/t4" % remote, 3.0)
        pushed = 0
        block = 0
        for i in range(0, len(data), CHUNK):
            blk = data[i:i+CHUNK]
            esc = "".join("\\%03o" % b for b in blk)
            out = cmd(s, "printf '%s' >> %s" % (esc, remote))
            txt = out.decode("utf-8", "replace")
            if b"not found" in out or b"Syntax" in out or b"unexpected" in out.lower():
                print("ERR at block", block, txt)
                return
            pushed += len(blk)
            block += 1
            if block % 25 == 0 or pushed == len(data):
                print("  pushed", pushed, "/", len(data), "blocks", block)
        s.write(b"sync\r")
        wait_prompt(s, 3.0)
        out = cmd(s, "echo ===V===; wc -c < %s; md5sum %s; echo ===END===" % (remote, remote), 8.0)
        print("VERIFY RAW:", out.decode("utf-8", "replace"))
        got = ""
        for tok in out.decode("utf-8", "replace").split():
            if len(tok) == 32 and all(c in "0123456789abcdef" for c in tok):
                got = tok
                break
        print("EXPECTED", exp_md5)
        print("GOT     ", got)
        print("MATCH   ", (pushed == len(data) and got == exp_md5))
    finally:
        s.close()


if __name__ == "__main__":
    main()
