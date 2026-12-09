#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Negative self-test for acceptance_gate.py.

A gate that cannot fail proves nothing. This mutates a real file for each guard,
asserts the gate rejects it *by the specific check*, and restores in a finally
block. Every mutation targets a distinct safety property:

  1. ERR_PTR guard   strip IS_ERR around devm_ioremap -> laser write could fault
  2. M4 target       point ubiformat at mtd2         -> stock slot could be erased
  3. M4 blacklist    shrink it to mtd0 only          -> mtd2/3/4 unprotected
  4. M3 ALLOW_TX     inject -DGPON_ALLOW_TX          -> laser path compiled in

    python scripts/gate_selftest.py

Exit 0 only when all four mutations are caught and the tree is restored.
"""
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TMP = tempfile.gettempdir()


def gate():
    r = subprocess.run([sys.executable, 'scripts/acceptance_gate.py'],
                       cwd=ROOT, capture_output=True, text=True)
    return r.returncode == 0, r.stdout


def case(name, path, mutate, expect_token):
    """mutate(path) -> broken text; gate must fail and mention expect_token."""
    bak = os.path.join(TMP, 'selftest_' + os.path.basename(path))
    shutil.copy(path, bak)
    try:
        good = open(bak, encoding='utf-8').read()
        broken = mutate(good)
        if broken == good:
            print('  %-22s SKIP (anchor not found, source changed)' % name)
            return False
        open(path, 'w', encoding='utf-8').write(broken)
        ok, out = gate()
        if ok:
            print('  %-22s FAIL (gate accepted broken input)' % name)
            return False
        if expect_token not in out:
            print('  %-22s FAIL (rejected, but not by this check)' % name)
            return False
        print('  %-22s OK (caught by %s)' % (name, expect_token))
        return True
    finally:
        shutil.copy(bak, path)


def main():
    ok0, out0 = gate()
    if not ok0:
        print('baseline failing; cannot self-test')
        print(out0[-600:])
        return 1
    for line in out0.split('\n'):
        if 'passed' in line:
            print('baseline: ' + line.strip())
            break
    print()

    m1dts = os.path.join(ROOT, 'mainline_6.12_patches/0004-arm64-dts-bcmbca-add-tewa-1000g.patch')
    m2 = os.path.join(ROOT, 'openwrt_packages/bcm6856-gpon-runner/src/bcm6856_gpon_runner.c')
    m4 = os.path.join(ROOT, 'scripts/community_install/lib_gate.sh')
    m3 = os.path.join(ROOT, 'openwrt_packages/bcm6856-gpon-ploam/Makefile')
    m3omci = os.path.join(ROOT, 'openwrt_packages/bcm6856-gpon-ploam/src/gpon_omci.c')
    m3sm = os.path.join(ROOT, 'openwrt_packages/bcm6856-gpon-ploam/src/gpon_sm.c')
    m4su = os.path.join(ROOT, 'scripts/community_install/sysupgrade_slot.sh')
    m4sw = os.path.join(ROOT, 'scripts/community_install/switch_slot.sh')
    m4lib = os.path.join(ROOT, 'scripts/community_install/lib_gate.sh')

    results = [
        case('M1 hunk count', m1dts,
             lambda s: s.replace('@@ -0,0 +1,417 @@', '@@ -0,0 +1,418 @@'),
             'hunk counts'),
        case('ERR_PTR guard', m2,
             lambda s: s.replace(
                 'if (IS_ERR(g_gpon) || IS_ERR(g_wan) || !g_gpon || !g_wan) {',
                 'if (!g_gpon || !g_wan) {'
             ).replace(
                 'int eg = IS_ERR(g_gpon) ? PTR_ERR(g_gpon) : -ENOMEM;',
                 'int eg = -ENOMEM;'
             ).replace(
                 'int ew = IS_ERR(g_wan) ? PTR_ERR(g_wan) : -ENOMEM;',
                 'int ew = -ENOMEM;'),
             'ERR_PTR'),
        case('M4 target device', m4,
             lambda s: s.replace('readonly GATE_TARGET_DEV="/dev/mtd1"',
                                 'readonly GATE_TARGET_DEV="/dev/mtd2"'),
             'M4 mtd1-only'),
        case('M4 blacklist', m4,
             lambda s: s.replace(
                 'readonly GATE_BLACKLIST_DEV="/dev/mtd0 /dev/mtd2 /dev/mtd3 /dev/mtd4"',
                 'readonly GATE_BLACKLIST_DEV="/dev/mtd0"'),
             'M4 mtd1-only'),
        case('M2 param writable', m2,
             lambda s: s.replace('module_param(runner_load, int, 0444);',
                                 'module_param(runner_load, int, 0644);'),
             'killswitch'),
        case('M3 ALLOW_TX', m3,
             lambda s: s.replace('include $(TOPDIR)/rules.mk',
                                 'TARGET_CFLAGS += -DGPON_ALLOW_TX\n\ninclude $(TOPDIR)/rules.mk', 1),
             'ALLOW_TX'),
        case('M3 OMCI ME flag', m3omci,
             lambda s: s.replace('"T-CONT",\t\t1 },', '"T-CONT",\t\t0 },'),
             'OMCI'),
        case('M3 O5 unreachable', m3sm,
             lambda s: s.replace('sm->state = GPON_ST_O5_OPERATION;',
                                 'sm->state = GPON_ST_O4_RANGING;'),
             'O1-O5'),
        case('M3 guard removed', m3sm,
             lambda s: s.replace('if (sm->state != GPON_ST_O3_SERIAL_NUMBER) {',
                                 'if (0) {'),
             'O1-O5'),
        case('M4 stock-overwrite flag', m4su,
             lambda s: s.replace(
                 '--allow-stock-overwrite)  ALLOW_STOCK_OVERWRITE=1; shift ;;',
                 '--allow-stock-overwrite)  shift ;;'),
             'M4 sysupgrade'),
        case('M4 UBI magic', m4su,
             lambda s: s.replace('55424923', '00000000'),
             'M4 sysupgrade'),
        case('M4 switch_slot eval', m4sw,
             lambda s: s.replace('emit_noop_card() {',
                                 'eval "/bin/nvram set x 1" '
                                 'emit_noop_card() {', 1),
             'switch_slot'),
        case('M4 stock magic', m4lib,
             lambda s: s.replace('!= "55424923"', '!= "00000000"'),
             'stock slot'),
        case('M4 CFE deny-list', m4lib,
             lambda s: s.replace('GATE_CFE_DENY="i e w wp ws kernp otpcfg saveenv"',
                                 'GATE_CFE_DENY="saveenv"'),
             'switch_slot'),
    ]

    print()
    ok1, out1 = gate()
    if not ok1:
        print('FAIL: tree not restored to a passing state')
        return 1
    for line in out1.split('\n'):
        if 'passed' in line:
            print('restored: ' + line.strip())
            break

    caught = sum(1 for r in results if r)
    print()
    if caught == len(results):
        print('SELFTEST OK -- %d/%d mutations caught' % (caught, len(results)))
        return 0
    print('SELFTEST INCOMPLETE -- %d/%d caught' % (caught, len(results)))
    return 1


if __name__ == '__main__':
    sys.exit(main())
