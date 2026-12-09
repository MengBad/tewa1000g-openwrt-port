#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Negative self-test for acceptance_gate.py.

A gate that can never fail is worthless. This proves the ERR_PTR check
actually detects an unguarded devm_ioremap: it copies the M2 source, strips the
IS_ERR guard, runs the gate, asserts a failure is reported, then restores.

    python scripts/gate_selftest.py

Exit 0 when the gate correctly rejects the broken source and accepts the good one.
"""
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'openwrt_packages/bcm6856-gpon-runner/src/bcm6856_gpon_runner.c')

ANCHOR = 'if (IS_ERR(g_gpon) || IS_ERR(g_wan) || !g_gpon || !g_wan) {'
BROKEN = 'if (!g_gpon || !g_wan) {'


def gate_ok():
    r = subprocess.run([sys.executable, 'scripts/acceptance_gate.py'],
                       cwd=ROOT, capture_output=True, text=True)
    return r.returncode == 0, r.stdout


def main():
    ok, out = gate_ok()
    if not ok:
        print('baseline already failing; cannot self-test')
        print(out[-800:])
        return 1
    print('baseline: gate passes')

    bak = os.path.join(tempfile.gettempdir(), 'm2_gate_selftest.c')
    shutil.copy(SRC, bak)
    try:
        s = open(bak, encoding='utf-8').read()
        if ANCHOR not in s:
            print('anchor not found; M2 source changed, update this self-test')
            return 1
        broken = s.replace(ANCHOR, BROKEN)
        broken = broken.replace(
            'int eg = IS_ERR(g_gpon) ? PTR_ERR(g_gpon) : -ENOMEM;', 'int eg = -ENOMEM;')
        broken = broken.replace(
            'int ew = IS_ERR(g_wan) ? PTR_ERR(g_wan) : -ENOMEM;', 'int ew = -ENOMEM;')
        open(SRC, 'w', encoding='utf-8').write(broken)

        ok2, out2 = gate_ok()
        if ok2:
            print('FAIL: gate accepted an unguarded ioremap -- the check is broken')
            return 1
        hit = 'ERR_PTR' in out2 and 'unguarded' in out2
        print('negative: gate rejected the stripped source (%s)' %
              ('correctly' if hit else 'but not via the ERR_PTR check'))
        if not hit:
            return 1
    finally:
        shutil.copy(bak, SRC)

    ok3, _ = gate_ok()
    if not ok3:
        print('FAIL: source not restored to a passing state')
        return 1
    print('restored: gate passes')
    print()
    print('SELFTEST OK -- the ERR_PTR check detects a real regression')
    return 0


if __name__ == '__main__':
    sys.exit(main())