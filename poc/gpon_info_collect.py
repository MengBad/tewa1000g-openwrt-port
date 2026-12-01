#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
GPON .ko 移植 —— 完整信息采集
==============================
采集 GPON 模块移植所需的全部前置条件：
  A. 内核 ABI（vermagic / 版本 / MODVERSIONS）
  B. 内核配置（CONFIG_*）
  C. 模块依赖树（GPON 全部依赖）
  D. 符号表（kallsyms / Module.symvers）
  E. GPON 硬件接口（设备节点 / sysfs / proc）
  F. 设备树完整导出

输出：D:\\UserData\\666\\gpon_port\\
"""
import socket, time, sys, os, re
from ftplib import FTP

sys.stdout.reconfigure(encoding='utf-8', errors='replace')

HOST = '192.168.1.1'
FTP_USER = 'useradmin'
FTP_PASS = 'pj3yx'
OUT = r'D:\UserData\666\gpon_port'
os.makedirs(OUT, exist_ok=True)

IAC=0xFF; DONT=0xFE; DO=0xFD; WONT=0xFC; WILL=0xFB; SB=0xFA; SE=0xF0


def open_telnet():
    s = socket.create_connection((HOST, 23), timeout=10)
    def drain(w=2.5):
        s.settimeout(w); b = bytearray()
        try:
            while True:
                d = s.recv(8192)
                if not d: break
                i = 0
                while i < len(d):
                    if d[i] == IAC and i+1 < len(d):
                        c = d[i+1]
                        if c in (WILL, DO):
                            o = d[i+2] if i+2 < len(d) else 0
                            try: s.sendall(bytes([IAC, DONT if c==WILL else WONT, o]))
                            except: pass
                            i += 3; continue
                        elif c == SB:
                            j = i+2
                            while j < len(d) and d[j] != SE: j += 1
                            i = j+1; continue
                        else:
                            i += 2; continue
                    b.append(d[i]); i += 1
        except socket.timeout:
            pass
        return b.decode('utf-8', 'replace')

    def cmd(x, w=3.0):
        s.sendall((x + '\r\n').encode()); time.sleep(0.8)
        return drain(w)

    drain(2.5)
    cmd('admin', 1.5); cmd('admin', 1.5); cmd(';', 1.5)
    return s, cmd, drain


def main():
    print("="*60)
    print("GPON 移植信息采集")
    print("="*60)

    try:
        s, cmd, drain = open_telnet()
    except Exception as e:
        print(f"[!] telnet 连接失败: {e}")
        print("    请确认光猫已上电且网口接通")
        return

    who = cmd('echo USER=$USER', 1.5).strip()
    print(f"[+] 登录: {who}")

    # 扩大 /mnt
    cmd('mount -o remount,size=400M /mnt', 2.5)

    ftp = FTP(timeout=60); ftp.connect(HOST, 21); ftp.login(FTP_USER, FTP_PASS)

    def grab(name, shell_cmd, wait=5.0):
        """执行命令，输出写文件，再 FTP 拉回"""
        cmd(f'{shell_cmd} > /mnt/_o 2>&1', wait)
        time.sleep(0.8)
        data = bytearray()
        try:
            ftp.cwd('/mnt')
            ftp.retrbinary('RETR _o', data.extend)
        except Exception as e:
            print(f"    [!] {name}: FTP {e}")
            cmd('rm -f /mnt/_o', 1)
            return None
        p = os.path.join(OUT, name)
        with open(p, 'wb') as f:
            f.write(data)
        print(f"    ✓ {name}  {len(data):,} B")
        cmd('rm -f /mnt/_o', 1)
        return data.decode('utf-8', 'replace')

    # ============ A. 内核 ABI ============
    print("\n[A] 内核 ABI 信息")
    grab('A1_version.txt',
         'cat /proc/version; echo "---OSRELEASE---"; cat /proc/sys/kernel/osrelease; '
         'echo "---OSTYPE---"; cat /proc/sys/kernel/ostype; '
         'echo "---MODVERSIONS---"; cat /proc/sys/kernel/modversions 2>/dev/null || echo "N/A"')

    grab('A2_vermagic.txt',
         'echo "=== vermagic of all modules ==="; '
         'for m in /lib/modules/4.1.51/*.ko; do echo "--- $m ---"; '
         'strings $m 2>/dev/null | sed -n "/^vermagic=/p" | head -1; done')

    grab('A3_module_info.txt',
         'echo "=== modinfo 全模块 ==="; '
         'for m in /lib/modules/4.1.51/*.ko; do '
         'echo "########## $m ##########"; '
         'modinfo $m 2>/dev/null; done')

    # ============ B. 内核配置 ============
    print("\n[B] 内核配置")
    grab('B1_config_gz.txt',
         'echo "=== /proc/config.gz ==="; '
         'if [ -f /proc/config.gz ]; then zcat /proc/config.gz; '
         'else echo "NOT FOUND /proc/config.gz"; fi')

    grab('B2_boot_config.txt',
         'echo "=== /boot ==="; ls -la /boot 2>/dev/null; '
         'echo "=== 找 config 文件 ==="; '
         'find / -maxdepth 3 -name "config-*" -o -name ".config" 2>/dev/null | sed -n "1,20p"')

    # ============ C. 模块依赖树 ============
    print("\n[C] GPON 模块依赖")
    grab('C1_lsmod.txt', 'cat /proc/modules')

    grab('C2_gpon_deps.txt',
         'echo "=== GPON 三模块 modinfo ==="; '
         'for m in bcmgpon ngponstack bcm_pondrv gponstack; do '
         'echo "########## $m ##########"; '
         'modinfo $m 2>/dev/null; done; '
         'echo "=== 依赖链 ==="; '
         'lsmod | grep -E "gp|pon|rdpa|bdmf"')

    grab('C3_module_sizes.txt',
         'ls -la /lib/modules/4.1.51/ | sed -n "1,60p"')

    # ============ D. 符号表 ============
    print("\n[D] 符号表")
    grab('D1_kallsyms.txt',
         'if [ -r /proc/kallsyms ]; then '
         'grep -iE "gpon|pon_|omci|ploam|rdpa|bdmf" /proc/kallsyms | sed -n "1,300p"; '
         'echo "TOTAL: $(wc -l < /proc/kallsyms)"; '
         'else echo "NOT READABLE"; fi')

    grab('D2_gpon_symbols.txt',
         'echo "=== bcmgpon 导出符号 ==="; '
         'nm -D /lib/modules/4.1.51/bcmgpon.ko 2>/dev/null | sed -n "1,100p" || '
         'echo "nm not available"; '
         'echo "=== strings 提取 ==="; '
         'strings /lib/modules/4.1.51/bcmgpon.ko 2>/dev/null | sed -n "1,150p"')

    # ============ E. GPON 硬件接口 ============
    print("\n[E] GPON 硬件接口")
    grab('E1_gpon_devnodes.txt',
         'echo "=== /dev gpon ==="; ls -la /dev | grep -iE "gpon|pon|omci"; '
         'echo "=== /proc gpon ==="; ls /proc | grep -iE "gpon|pon|omci"; '
         'echo "=== /sys gpon ==="; find /sys -maxdepth 4 -iname "*gpon*" 2>/dev/null | sed -n "1,40p"')

    grab('E2_gpon_status.txt',
         'echo "=== cqct_ponstat ==="; cqct_ponstat 2>/dev/null; '
         'echo "=== gponctl 状态 ==="; cat /proc/ploam/status 2>/dev/null; '
         'echo "=== omci ==="; cat /proc/omci/status 2>/dev/null; '
         'echo "=== 光功率 ==="; cqct_ponstat 2>/dev/null')

    grab('E3_iomem.txt', 'cat /proc/iomem')

    grab('E4_interrupts.txt', 'cat /proc/interrupts')

    grab('E5_net_devices.txt',
         'echo "=== 网络设备 ==="; ls /sys/class/net; '
         'echo "=== gpon0 详情 ==="; ls /sys/class/net/gpon0/ 2>/dev/null; '
         'echo "=== ifconfig ==="; ifconfig -a 2>/dev/null')

    # ============ F. 设备树 ============
    print("\n[F] 设备树")
    grab('F1_dt_tree.txt', 'ls -R /proc/device-tree 2>/dev/null | sed -n "1,300p"')

    grab('F2_dt_values.txt',
         'for f in model compatible; do echo "--- $f ---"; cat /proc/device-tree/$f 2>/dev/null; echo; done; '
         'echo "--- chosen/bootargs ---"; cat /proc/device-tree/chosen/bootargs 2>/dev/null; echo; '
         'echo "--- brcm_blparms ---"; for x in /proc/device-tree/brcm_blparms/*; do '
         'echo "$x:"; cat "$x" 2>/dev/null; echo; done')

    # ============ G. 打包所有 .ko ============
    print("\n[G] 打包原厂驱动模块")
    cmd('cd /lib/modules/4.1.51 && tar czf /mnt/mods.tgz *.ko 2>/dev/null; ls -la /mnt/mods.tgz', 15)
    time.sleep(1)
    data = bytearray()
    try:
        ftp.cwd('/mnt')
        ftp.retrbinary('RETR mods.tgz', data.extend)
        p = os.path.join(OUT, 'modules_all.tar.gz')
        with open(p, 'wb') as f:
            f.write(data)
        print(f"    ✓ modules_all.tar.gz  {len(data):,} B")
    except Exception as e:
        print(f"    [!] 打包失败: {e}")
    cmd('rm -f /mnt/mods.tgz', 1)

    ftp.quit()
    try: s.sendall(b'exit\r\n')
    except: pass
    s.close()

    print("\n" + "="*60)
    print(f"采集完成 → {OUT}")
    print("="*60)


if __name__ == '__main__':
    main()
