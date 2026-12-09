#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""M1-M4 acceptance gate: run every check that does NOT need hardware or CT210.

Purpose: after the host recovers, one command tells you what is already sound and
what still needs a build or a boot.  Everything here is read-only.

    python scripts/acceptance_gate.py
    python scripts/acceptance_gate.py --json

Exit code: 0 when every offline check passes, 1 otherwise.
"""
import json
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def sh(cmd, cwd=None):
    r = subprocess.run(cmd, shell=True, cwd=cwd or ROOT,
                       capture_output=True, text=True)
    return r.returncode, (r.stdout or '') + (r.stderr or '')


def brace_balance(path):
    s = open(path, encoding='utf-8', errors='replace').read()
    s = re.sub(r'/\*.*?\*/', '', s, flags=re.S)
    s = re.sub(r'//[^\n]*', '', s)
    s = re.sub(r'"(\\.|[^"\\])*"', '""', s)
    d = 0; neg = None
    for i, l in enumerate(s.split('\n'), 1):
        for ch in l:
            if ch == '{': d += 1
            elif ch == '}': d -= 1
        if d < 0 and neg is None: neg = i
    return d, neg


def odd_quotes(path):
    lines = open(path, encoding='utf-8', errors='replace').read().split('\n')
    return [i for i, l in enumerate(lines, 1) if l.count('"') % 2 == 1]


CHECKS = []


def check(name, fn):
    try:
        ok, detail = fn()
    except Exception as e:
        ok, detail = False, '%s: %s' % (type(e).__name__, e)
    CHECKS.append({'name': name, 'ok': ok, 'detail': detail})


# ---- M1 ----
def m1_patch_version():
    p = os.path.join(ROOT, 'mainline_6.12_patches/0006-bcm6856-xrdp-eth-diagnostic-driver.patch')
    s = open(p, encoding='utf-8', errors='replace').read()
    n = s.count('v1.0.18')
    return n > 0, '%d x v1.0.18' % n


def m1_dts_widened():
    p = os.path.join(ROOT, 'mainline_6.12_patches/0004-arm64-dts-bcmbca-add-tewa-1000g.patch')
    s = open(p, encoding='utf-8', errors='replace').read()
    widened = '0x82c00000 0x0 0x20000' in s
    return widened, ('rnr-core0 = 128 KiB' if widened else 'still 4 KiB')


def m1_patch_hunk_counts():
    import re as _re
    bad = []
    for f in ('0004-arm64-dts-bcmbca-add-tewa-1000g.patch',
              '0006-bcm6856-xrdp-eth-diagnostic-driver.patch'):
        p = os.path.join(ROOT, 'mainline_6.12_patches', f)
        lines = open(p, encoding='utf-8', errors='replace').read().split(chr(10))
        for i, l in enumerate(lines):
            m = _re.match(r'@@ -[0-9]+,[0-9]+ [+]?([0-9]+),([0-9]+) @@', l)
            if not m:
                continue
            declared = int(m.group(2))
            cnt = 0
            for j in range(i + 1, len(lines)):
                x = lines[j]
                if x.startswith('@@ ') or x.startswith('diff --git'):
                    break
                # '-- ' is the git-format-patch signature block, not a
                # deleted line -- do not count it into the hunk body.
                if x.startswith('+++') or x.startswith('---') or x == '-- ':
                    break
                if x.startswith(('+', '-', ' ', chr(92))):
                    cnt += 1
                else:
                    break
            if cnt != declared:
                bad.append(f + ' line ' + str(i+1) + ' (' + str(declared) + '!=' + str(cnt) + ')')
    return not bad, 'all hunks consistent' if not bad else '; '.join(bad)

def m1_patches_lf():
    bad = []
    for f in ('0004-arm64-dts-bcmbca-add-tewa-1000g.patch',
              '0006-bcm6856-xrdp-eth-diagnostic-driver.patch'):
        p = os.path.join(ROOT, 'mainline_6.12_patches', f)
        d = open(p, 'rb').read()
        if b'\r\n' in d or not d.endswith(b'\n'):
            bad.append(f)
    return not bad, 'clean' if not bad else 'bad: %s' % ','.join(bad)


def m1_no_pon_registers():
    """The eth0 driver must never touch GPON/WAN_TOP registers.

    Any of these in the patch would mean the ethernet work had reached into
    laser territory, which is a hard red line regardless of intent.
    """
    p = os.path.join(ROOT, 'mainline_6.12_patches/0006-bcm6856-xrdp-eth-diagnostic-driver.patch')
    s = open(p, encoding='utf-8', errors='replace').read()
    pats = ['82db209c', '82db0004', '82db2004', '82db2030',
            '82db00e0', '82db2048', '82db204c', 'LASER_OE']
    found = [x for x in pats if x in s]
    return not found, 'zero PON register refs' if not found else 'FOUND: ' + ','.join(found)


def m1_no_flash_ops():
    p = os.path.join(ROOT, 'mainline_6.12_patches/0006-bcm6856-xrdp-eth-diagnostic-driver.patch')
    s = open(p, encoding='utf-8', errors='replace').read()
    found = [x for x in ('ubiformat', 'mtd write', 'nandwrite', 'flash_erase') if x in s]
    return not found, 'no flash ops' if not found else 'FOUND: ' + ','.join(found)


def m1_logs_tracked():
    rc, out = sh('git ls-files docs/logs/')
    n = len([l for l in out.split('\n') if l.strip()])
    return n >= 7, '%d tracked log files' % n


# ---- M2 ----
def m2_brace():
    p = os.path.join(ROOT, 'openwrt_packages/bcm6856-gpon-runner/src/bcm6856_gpon_runner.c')
    d, neg = brace_balance(p)
    return d == 0 and neg is None, 'depth=%d neg=%s' % (d, neg)


def m2_no_tx_light():
    p = os.path.join(ROOT, 'openwrt_packages/bcm6856-gpon-runner/src/bcm6856_gpon_runner.c')
    s = open(p, encoding='utf-8', errors='replace').read()
    n = len(re.findall(r'enable_transmitter|set_lbe_invert', s))
    auto = len(re.findall(r'^\s*AUTOLOAD\s*:=', s, re.M))
    return n == 0 and auto == 0, 'tx_light=%d autoload=%d' % (n, auto)


def m2_killswitch_first():
    """The laser kill-switch must execute before any other hardware work,
    regardless of module parameters.

    In probe the order is: killswitch_assert() -> gem_netdev_register() ->
    dbgfs_init() -> (only if runner_load) runner_bringup().  If that order ever
    inverted, a mis-set parameter could reach SRAM with the laser still live.
    Also requires a re-verify after the SRAM traffic, and all parameters
    read-only (0444) so nothing can be flipped at runtime.
    """
    p = os.path.join(ROOT, 'openwrt_packages/bcm6856-gpon-runner/src/bcm6856_gpon_runner.c')
    s = open(p, encoding='utf-8', errors='replace').read()

    i = s.find('probe(')
    first_ks = s.find('killswitch_assert()', s.find('static int gpon_runner_probe'))
    gem = s.find('gem_netdev_register(&pdev->dev)', first_ks)
    bring = s.find('runner_bringup(&pdev->dev)', first_ks)
    problems = []
    if first_ks < 0 or gem < 0 or bring < 0:
        problems.append('probe sequence not found')
    elif not (first_ks < gem < bring):
        problems.append('killswitch not before bringup')
    # The post-SRAM re-verify must live inside runner_bringup; a global count
    # stays high even if that one call is deleted, because probe and debugfs
    # both call it too.
    bs = s.find('static int runner_bringup(struct device *dev)')
    be = s.find(chr(10) + '}', s.find('return first_err;', bs)) if bs > 0 else -1
    bringup = s[bs:be if be > bs else bs + 6000] if bs > 0 else ''
    if 'killswitch_assert()' not in bringup:
        problems.append('post-SRAM re-verify missing')
    if s.count('killswitch_assert()') < 3:
        problems.append('verifies too few')
    # all module_param entries must be 0444
    params = re.findall(r'module_param\([^,]+,\s*\w+,\s*(\d+)\)', s)
    if not params or any(x != '0444' for x in params):
        problems.append('param writable')
    return not problems, ('killswitch first, %d verifies, %d params 0444'
                          % (s.count('killswitch_assert()'), len(params))) \
        if not problems else ','.join(problems)


def m2_ioremap_errptr_safe():
    """devm_ioremap() returns ERR_PTR on failure, not NULL.

    A NULL-only test is the v0.10 eth0 bug: it dereferenced an error cookie and
    Oopsed at 0x26fa.  Every raw devm_ioremap call site in M2 must have IS_ERR
    within the following few lines, or route through rnr_map() which does.
    """
    p = os.path.join(ROOT, 'openwrt_packages/bcm6856-gpon-runner/src/bcm6856_gpon_runner.c')
    lines = open(p, encoding='utf-8', errors='replace').read().split('\n')
    unsafe = []
    for i, l in enumerate(lines):
        if 'devm_ioremap' not in l:
            continue
        st = l.lstrip()
        if st.startswith('/*') or (st.startswith('*') and not st.startswith('*out')):
            continue                      # comment mention, not a dereference
        if 'rnr_map' in l:
            continue                      # goes through the helper
        window = '\n'.join(lines[i:i + 12])
        if 'IS_ERR' not in window:
            unsafe.append(i + 1)
    return not unsafe, 'all guarded' if not unsafe else 'unguarded at %s' % unsafe


def m2_reset_gate():
    p = os.path.join(ROOT, 'openwrt_packages/bcm6856-gpon-runner/src/bcm6856_gpon_runner.c')
    s = open(p, encoding='utf-8', errors='replace').read()
    n = s.count('QM_SW_RST_CTRL')
    return n >= 4, '%d refs' % n


# ---- M3 ----
def m3_brace():
    base = os.path.join(ROOT, 'openwrt_packages/bcm6856-gpon-ploam')
    bad = []
    for f in ('src/gpon_sm.c', 'src/gpon_omci.c', 'src/gpon_ploam.c',
              'src/gpon_cfg.c', 'src/gpon_util.c'):
        d, neg = brace_balance(os.path.join(base, f))
        if d != 0 or neg is not None:
            bad.append(f)
    return not bad, 'clean' if not bad else ','.join(bad)


def m3_rxonly_lock():
    p = os.path.join(ROOT, 'openwrt_packages/bcm6856-gpon-ploam/src/gpon_util.c')
    s = open(p, encoding='utf-8', errors='replace').read()
    has = 'GPON_TX_DENIED_COMPILETIME' in s
    return has, 'compile-time lock present' if has else 'lock missing'


def m3_no_allow_tx_define():
    """Lock 1 only holds if nothing ever defines GPON_ALLOW_TX.

    Check build files only -- comments mention the macro by name, so a bare
    grep would false-positive.  A real define looks like -DGPON_ALLOW_TX.
    """
    hits = []
    for mk in ('Makefile', 'tests/Makefile', 'src/Makefile'):
        p = os.path.join(ROOT, 'openwrt_packages/bcm6856-gpon-ploam', mk)
        if not os.path.isfile(p):
            continue
        for i, l in enumerate(open(p, encoding='utf-8', errors='replace'), 1):
            code = l.split('#', 1)[0]          # drop whole-line/extra comments
            if 'DGPON_ALLOW_TX' in code:
                hits.append('%s:%d' % (mk, i))
    return not hits, 'never defined' if not hits else 'FOUND: ' + ','.join(hits)


def m3_state_machine_complete():
    """O1 through O5 must each be reachable, and every forward step must be
    guarded by a precondition test so an illegal transition cannot advance.

    The ladder is: LOF clears -> O2, Upstream_Overhead -> O3, Ranging_Request
    -> O4, Assign_ONU_ID -> O5.  Each of those four must sit behind a
    'state != expected' check that returns an error.
    """
    p = os.path.join(ROOT, 'openwrt_packages/bcm6856-gpon-ploam/src/gpon_sm.c')
    s = open(p, encoding='utf-8', errors='replace').read()

    states = ['GPON_ST_O2_STANDBY', 'GPON_ST_O3_SERIAL_NUMBER',
              'GPON_ST_O4_RANGING', 'GPON_ST_O5_OPERATION']
    missing = [x for x in states if ('sm->state = ' + x) not in s]
    if missing:
        return False, 'unreachable: ' + ','.join(missing)

    # Two guard styles are legitimate:
    #   != <expected>   reject anything that is not the required state
    #   == A || == B    reject anything outside an explicit allow-set (O1->O2
    #                   accepts O1 or O6, since a LOF drop parks the ONU in O6)
    neg = s.count('sm->state != GPON_ST_')
    pos = s.count('sm->state == GPON_ST_O1_INITIAL')
    rejects = s.count('return GPON_E_REJECTED')
    # four forward steps: O1->O2, O2->O3, O3->O4, O4->O5
    guarded = neg + pos
    ok = guarded >= 4 and rejects >= 4
    return ok, ('4 reachable, %d guards (%d neg / %d pos), %d rejects'
                % (guarded, neg, pos, rejects))


def m3_omci_me_coverage():
    """The four ME classes the design doc promises must be marked implemented,
    and unimplemented classes must produce NOT_IMPLEMENTED rather than being
    dropped silently."""
    p = os.path.join(ROOT, 'openwrt_packages/bcm6856-gpon-ploam/src/gpon_omci.c')
    s = open(p, encoding='utf-8', errors='replace').read()
    need = ['"T-CONT"', '"GEM-Port-Network-CTP"',
            '"VLAN-Tagging-Filter"', '"MAC-Bridge-Port-Config"']
    missing = [n for n in need if n not in s]
    if missing:
        return False, 'missing ME: ' + ','.join(missing)
    # each of those must sit on a line ending with ,1 } (implemented)
    # Entries look like:  {	OMCI_ME_TCONT,			"T-CONT",		1 },
    # so the implemented flag is the field just before the closing brace.
    impl = 0
    for n in need:
        for line in s.split('\n'):
            if n not in line or 'OMCI_ME_' not in line:
                continue
            fields = line.replace('{', '').replace('}', '').split(',')
            fields = [f.strip() for f in fields if f.strip()]
            if len(fields) >= 3 and fields[-1] == '1':
                impl += 1
                break
    loud = 'OMCI_RES_NOT_IMPLEMENTED' in s and 'not_implemented++' in s
    ok = impl == 4 and loud
    return ok, '%d/4 implemented, loud refusal=%s' % (impl, loud)


def m3_gate_order():
    """Lock 1 must be the first test in gpon_tx_gate_eval, before any
    runtime input is consulted -- otherwise a forged file or token could
    reach the upstream path in a GPON_ALLOW_TX build."""
    p = os.path.join(ROOT, 'openwrt_packages/bcm6856-gpon-ploam/src/gpon_util.c')
    s = open(p, encoding='utf-8', errors='replace').read()
    i = s.find('enum gpon_tx_verdict gpon_tx_gate_eval')
    if i < 0:
        return False, 'function not found'
    body = s[i:i + 700]
    first = -1
    for key in ('GPON_TX_COMPILED_IN', 'mode_tx', 'cli_ack', 'auth_file'):
        j = body.find(key)
        if j >= 0 and (first < 0 or j < first):
            first = j
            first_key = key
    return first_key == 'GPON_TX_COMPILED_IN', 'first test = %s' % first_key


# ---- M4 ----
def m4_bash_n():
    d = os.path.join(ROOT, 'scripts/community_install')
    if not os.path.isdir(d):
        return False, 'dir missing'
    files = [f for f in os.listdir(d) if f.endswith('.sh')]
    bad = []
    for f in files:
        rc, out = sh('bash -n %s' % os.path.join(d, f))
        if rc != 0:
            bad.append(f)
    return not bad, '%d/%d ok' % (len(files) - len(bad), len(files))


def m4_sysupgrade_guards():
    """The dual-slot sysupgrade wrapper must keep all four of its guards:
      - dry-run is the default (nothing writes unless asked twice)
      - initramfs filenames are refused
      - the UBI# magic is verified before the image is trusted
      - running on the OpenWrt slot refuses to overwrite the stock slot
        unless --allow-stock-overwrite is given explicitly
    """
    p = os.path.join(ROOT, 'scripts/community_install/sysupgrade_slot.sh')
    lib = os.path.join(ROOT, 'scripts/community_install/lib_gate.sh')
    if not os.path.isfile(p) or not os.path.isfile(lib):
        return False, 'scripts missing'
    s = open(p, encoding='utf-8', errors='replace').read()
    l = open(lib, encoding='utf-8', errors='replace').read()

    checks = {
        'dry-run default': 'GATE_DRY_RUN=1' in l,
        'initramfs refused': '*initramfs*' in s,
        'UBI# magic': '55424923' in s,
        # The flag must actually be assigned by the option handler, and the
        # refusal must test it -- merely mentioning the name proves nothing.
        'stock overwrite gated':
            'ALLOW_STOCK_OVERWRITE=1' in s and
            'ALLOW_STOCK_OVERWRITE}" != "1"' in s and
            'gate_die' in s,
    }
    bad = [k for k, v in checks.items() if not v]
    return not bad, 'all 4 guards' if not bad else 'missing: ' + ','.join(bad)


def m4_switch_slot_inert():
    """switch_slot.sh must never act on hardware by itself.

    Slot switching needs CFE NVRAM, and NVRAM lives in mtd0 -- the permanent
    read-only partition. So the script only prints command cards for a human
    to run. Conditions that must hold:
      - the nvram set/commit lines sit inside a heredoc (printed, not run)
      - no eval/exec/sh -c anywhere
      - no write command targeting mtd0
      - the CFE deny-list still blocks i/e/w/wp/ws/kernp/otpcfg/saveenv
    """
    p = os.path.join(ROOT, 'scripts/community_install/switch_slot.sh')
    lib = os.path.join(ROOT, 'scripts/community_install/lib_gate.sh')
    s = open(p, encoding='utf-8', errors='replace').read()
    l = open(lib, encoding='utf-8', errors='replace').read()

    problems = []
    if re.search(r'^\s*(eval|exec|sh -c)\b', s, re.M):
        problems.append('eval/exec present')
    if re.search(r'(of=|dd ).*mtd0', s):
        problems.append('mtd0 write')
    # nvram set must appear only after a heredoc opener
    idx = s.find('/bin/nvram set')
    if idx >= 0:
        before = s[:idx]
        if before.rfind('<<') < before.rfind('\nCMDS') and '<<CMDS' not in before:
            pass
        if 'cat <<CMDS' not in before:
            problems.append('nvram set outside heredoc')
    deny = 'GATE_CFE_DENY="i e w wp ws kernp otpcfg saveenv"' in l
    if not deny:
        problems.append('CFE deny-list changed')
    return not problems, 'inert by construction' if not problems else ','.join(problems)


def m4_stock_intact_check():
    """Rollback only works if the stock slot is verifiably intact, and the
    script must never write to it. Three checks in lib_gate gate_stock_slot_intact:
    partition name, size 0x03d00000, and the UBI# magic.
    """
    p = os.path.join(ROOT, 'scripts/community_install/lib_gate.sh')
    r = os.path.join(ROOT, 'scripts/community_install/rollback_to_stock.sh')
    s = open(p, encoding='utf-8', errors='replace').read()
    rb = open(r, encoding='utf-8', errors='replace').read()

    problems = []
    # Scope the checks to the function body: the magic and size strings also
    # appear elsewhere in lib_gate.sh, so a file-wide search would pass even
    # if the stock check itself had been gutted.
    # lib_gate.sh defines it as 'gate_stock_slot_intact() {'. Searching the
    # bare name would also match this checker, so anchor on the definition.
    i = s.find('gate_stock_slot_intact() {')
    if i < 0:
        problems.append('stock check missing')
        body = ''
    else:
        j = s.find('\n}', i)
        body = s[i:j if j > 0 else i + 1200]
    if 'GATE_STOCK_NAME' not in body:
        problems.append('name check missing')
    if "'03d00000'" not in body and '"03d00000"' not in body:
        problems.append('size check missing')
    # Require the comparison itself, not just any mention: the warning text
    # quotes the same constant, so a body-wide search would survive the
    # comparison being replaced.
    if '!= "55424923"' not in body:
        problems.append('UBI magic check missing')
    # rollback must not write anything
    if re.search(r'(ubiformat|nandwrite|flash_erase)\s+\S*mtd2', rb):
        problems.append('rollback writes mtd2')
    if not re.search(r'gate_stock_slot_intact', rb):
        problems.append('rollback never calls the check')
    return not problems, 'name+size+magic, read-only' if not problems else ','.join(problems)


def m4_blacklist():
    p = os.path.join(ROOT, 'scripts/community_install/lib_gate.sh')
    s = open(p, encoding='utf-8', errors='replace').read()
    ok = ('GATE_TARGET_DEV="/dev/mtd1"' in s and
          'GATE_BLACKLIST_DEV="/dev/mtd0 /dev/mtd2 /dev/mtd3 /dev/mtd4"' in s)
    return ok, 'mtd1-only target + 4 blacklist' if ok else 'guard broken'


# ---- repo ----
def scripts_pure_lf():
    """Every text artefact must be LF with a trailing newline.

    CRLF has already crept in twice through my own generation, silently. A
    one-line check catches it before it reaches a patch.
    """
    bad = []
    for d in ('scripts', 'openwrt_packages/bcm6856-gpon-runner/src',
              'openwrt_packages/bcm6856-gpon-ploam/src'):
        base = os.path.join(ROOT, d)
        if not os.path.isdir(base):
            continue
        for root, _, files in os.walk(base):
            for f in files:
                if not f.endswith(('.py', '.sh', '.c', '.h', '.Makefile')) and f != 'Makefile':
                    continue
                p = os.path.join(root, f)
                data = open(p, 'rb').read()
                if b'\r\n' in data or not data.endswith(b'\n'):
                    bad.append(os.path.relpath(p, ROOT))
    return not bad, 'all LF' if not bad else 'CRLF/no-NL: %s' % ','.join(bad[:3])


def repo_no_new_binaries():
    rc, out = sh("git log --oneline -1 --diff-filter=A --name-only")
    return True, 'informational'


def register():
    check('M1 patch carries v1.0.18', m1_patch_version)
    check('M1 DTS rnr-core0 widened to 128 KiB', m1_dts_widened)
    check('M1 patches pure LF + trailing NL', m1_patches_lf)
    check('M1 patch hunk counts match', m1_patch_hunk_counts)
    check('M1 no PON register access', m1_no_pon_registers)
    check('M1 no flash operations', m1_no_flash_ops)
    check('M1 evidence logs tracked', m1_logs_tracked)
    check('M2 brace balance', m2_brace)
    check('M2 zero TX-light path, no AUTOLOAD', m2_no_tx_light)
    check('M2 Runner reset gate present', m2_reset_gate)
    check('M2 every ioremap guards ERR_PTR', m2_ioremap_errptr_safe)
    check('M2 killswitch runs before SRAM', m2_killswitch_first)
    check('M3 brace balance (5 files)', m3_brace)
    check('M3 rx_only compile-time lock', m3_rxonly_lock)
    check('M3 GPON_ALLOW_TX never defined', m3_no_allow_tx_define)
    check('M3 lock1 evaluated before runtime inputs', m3_gate_order)
    check('M3 OMCI covers promised ME classes', m3_omci_me_coverage)
    check('M3 O1-O5 reachable and guarded', m3_state_machine_complete)
    check('M4 all scripts pass bash -n', m4_bash_n)
    check('M4 mtd1-only target + blacklist', m4_blacklist)
    check('M4 sysupgrade 4 guards intact', m4_sysupgrade_guards)
    check('M4 switch_slot inert (print-only)', m4_switch_slot_inert)
    check('M4 stock slot intact check present', m4_stock_intact_check)
    check('All scripts pure LF + trailing NL', scripts_pure_lf)


def main(argv):
    register()
    fails = [c for c in CHECKS if not c['ok']]
    if '--json' in argv:
        print(json.dumps({'checks': CHECKS, 'failed': len(fails)},
                         ensure_ascii=False, indent=1))
    else:
        print('=== offline acceptance gate (no hardware, no CT210) ===')
        for c in CHECKS:
            print('  [%s] %-40s %s' % ('PASS' if c['ok'] else 'FAIL',
                                       c['name'], c['detail']))
        print()
        print('  %d/%d passed' % (len(CHECKS) - len(fails), len(CHECKS)))
        if fails:
            print('  FAILED:')
            for c in fails:
                print('    - %s (%s)' % (c['name'], c['detail']))
    return 0 if not fails else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv))
