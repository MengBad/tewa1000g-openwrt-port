#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""M1 Gate 3 只读审计器 —— 只解析日志文件，绝不打开 COM3、绝不访问 192.168.1.1。

用法:
    python scripts/m1_gate3_audit.py <logfile> [--json]

判定 M1 第一道硬标准（13 MB 满 MTU 单次 scp 100% 通关）:
  1. 单次 scp -O 传完 13,107,200 B（不是分片、不是重试拼出来的）
  2. 设备端 sha256 与本地完全一致
  3. retok > 9000
  4. rx_bad_phys == 0
  5. 零 Oops / 零 Kernel panic / 零 BUG:
  6. 驱动版本确为 v1.0.9（含 feed ring 修复）
退出码: 0 = 全通关；1 = 未通关；2 = 日志不可读/缺关键字段
"""
import re
import sys
import json
import os

UBI_SIZE = 13107200          # cfe.ubi.bin 固定 13 MB
RETOK_MIN = 9000
VER_MIN = "v1.0.9"

# 日志里可能出现的三种来源: v105_verify.py 风格、boot_v109 风格、手工粘贴
RE_SCP_DONE = re.compile(r"\[SCP\]\s+rc=(-?\d+)\s+elapsed=([\d.]+)s")
RE_SCP_BYTES = re.compile(r"([\d,]{7,})\s*100%\s+([\d.]+)\s*(?:KB|MB)/s")
RE_SHA_LOCAL = re.compile(r"local UBI=([0-9a-f]{64})\s+size=(\d+)")
# newer harness format: "[LOCAL] <path> size=13107200 sha=<64 hex>"
RE_SHA_LOCAL2 = re.compile(r"\[LOCAL\].*?size=(\d+)\s+sha=([0-9a-f]{64})")
RE_SHA_REMOTE = re.compile(r"\b([0-9a-f]{64})\b")
RE_RETOK = re.compile(r"retok=(\d+)")
RE_BADPHYS = re.compile(r"badphys=(\d+)")
RE_VER = re.compile(r"XRDP eth0 opened \((v[\d.]+)")
RE_OOPS = re.compile(r"Oops|Kernel panic|BUG:|Fatal exception", re.I)
RE_BROKEN = re.compile(r"Broken pipe|Connection reset|lost connection", re.I)


def read_log(path):
    with open(path, "rb") as f:
        raw = f.read()
    for enc in ("utf-8", "utf-8-sig", "gbk", "latin-1"):
        try:
            return raw.decode(enc)
        except UnicodeDecodeError:
            continue
    return raw.decode("utf-8", "replace")


def audit(text):
    r = {
        "driver_version": None,
        "scp_rc": None,
        "scp_elapsed_s": None,
        "bytes_seen": None,
        "local_sha": None,
        "local_size": None,
        "remote_sha_match": None,
        "retok_max": None,
        "badphys_max": None,
        "oops_count": 0,
        "broken_pipe": False,
        "failures": [],
        "log_lines": len(text.splitlines()),
    }

    m = RE_SHA_LOCAL.search(text)
    if m:
        r["local_sha"] = m.group(1)
        r["local_size"] = int(m.group(2))
    else:
        m = RE_SHA_LOCAL2.search(text)
        if m:
            r["local_size"] = int(m.group(1))
            r["local_sha"] = m.group(2)

    m = RE_SCP_DONE.search(text)
    if m:
        r["scp_rc"] = int(m.group(1))
        r["scp_elapsed_s"] = float(m.group(2))

    for m in RE_SCP_BYTES.finditer(text):
        n = int(m.group(1).replace(",", ""))
        r["bytes_seen"] = max(r["bytes_seen"] or 0, n)

    # 远端 sha 取"本地 sha 出现两次以上"或显式 remote_sha_ok
    m = re.search(r"remote_sha_ok=(True|False)", text)
    if m:
        r["remote_sha_match"] = (m.group(1) == "True")
    elif r["local_sha"]:
        r["remote_sha_match"] = text.count(r["local_sha"]) >= 2

    retoks = [int(x) for x in RE_RETOK.findall(text)]
    if retoks:
        r["retok_max"] = max(retoks)
    bads = [int(x) for x in RE_BADPHYS.findall(text)]
    if bads:
        r["badphys_max"] = max(bads)

    r["oops_count"] = len(RE_OOPS.findall(text))
    r["broken_pipe"] = bool(RE_BROKEN.search(text))

    m = RE_VER.search(text)
    if m:
        r["driver_version"] = m.group(1)

    # ---- 逐条判据 ----
    if r["scp_rc"] != 0:
        r["failures"].append("scp_rc=%s（非 0，传输未干净结束）" % r["scp_rc"])
    if r["bytes_seen"] is not None and r["bytes_seen"] < UBI_SIZE:
        r["failures"].append("bytes_seen=%d < %d" % (r["bytes_seen"], UBI_SIZE))
    if r["bytes_seen"] is None:
        r["failures"].append("日志中未出现 100% 完成行")
    if r["local_size"] is not None and r["local_size"] != UBI_SIZE:
        r["failures"].append("本地 UBI size=%d != %d" % (r["local_size"], UBI_SIZE))
    if r["remote_sha_match"] is not True:
        r["failures"].append("设备端 sha256 未确认一致")
    if r["retok_max"] is None:
        r["failures"].append("未采集到 retok 计数")
    elif r["retok_max"] <= RETOK_MIN:
        r["failures"].append("retok=%d <= %d（514 冻结未根治）" % (r["retok_max"], RETOK_MIN))
    if r["badphys_max"] is None:
        r["failures"].append("未采集到 rx_bad_phys 计数")
    elif r["badphys_max"] != 0:
        r["failures"].append("rx_bad_phys=%d != 0" % r["badphys_max"])
    if r["oops_count"]:
        r["failures"].append("检测到 %d 处 Oops/panic/BUG" % r["oops_count"])
    if r["broken_pipe"]:
        r["failures"].append("日志含 Broken pipe / Connection reset / lost connection")
    if r["driver_version"] is None:
        r["failures"].append("未找到驱动版本行")
    elif r["driver_version"] != VER_MIN:
        r["failures"].append("驱动版本 %s != %s" % (r["driver_version"], VER_MIN))

    r["verdict"] = "PASS" if not r["failures"] else "FAIL"
    return r


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    path = argv[1]
    if not os.path.isfile(path):
        print("日志不存在: %s" % path)
        return 2
    r = audit(read_log(path))
    if "--json" in argv:
        print(json.dumps(r, ensure_ascii=False, indent=2))
    else:
        print("=== M1 Gate 3 只读审计: %s ===" % path)
        for k in ("driver_version", "scp_rc", "scp_elapsed_s", "bytes_seen",
                  "local_sha", "local_size", "remote_sha_match",
                  "retok_max", "badphys_max", "oops_count", "broken_pipe"):
            print("  %-18s %s" % (k, r[k]))
        print("  verdict            %s" % r["verdict"])
        if r["failures"]:
            print("  未通关原因:")
            for f in r["failures"]:
                print("    - %s" % f)
    return 0 if r["verdict"] == "PASS" else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
