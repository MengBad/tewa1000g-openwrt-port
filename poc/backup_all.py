#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
TEWA-1000G 完整备份工具
=========================
功能：
  1. 自动开启 telnet/FTP（光猫重启后这两个服务会关闭，必须先开）
  2. telnet 提权到 root（admin/admin + ';'）
  3. 读取 /proc/mtd 分区表
  4. 分块备份所有 flash 分区（绕过 /mnt 空间限制）
  5. 拉取完整配置（psi/psibackup/error_psi、/etc 配置、系统信息）
  6. MD5 校验

用法：
  python backup_all.py            # 全量备份（所有分区）
  python backup_all.py --config   # 只拉配置（快）
  python backup_all.py --small    # 只备份小分区(<8MB，安全)

运行条件：
  - 电脑网口接光猫 LAN 口
  - 电脑 IP 在 192.168.1.x 段（如 192.168.1.2）
  - 光猫已通电并正常启动

输出目录：D:\\UserData\\666\\backup_YYYYMMDD_HHMMSS\\
"""
import socket, time, sys, os, re, base64, hashlib, subprocess
from ftplib import FTP
from datetime import datetime

sys.stdout.reconfigure(encoding='utf-8', errors='replace')

HOST = '192.168.1.1'
TELNET_PORT = 23
FTP_PORT = 21
FTP_USER = 'useradmin'
FTP_PASS = 'pj3yx'

BASE_DIR = datetime.now().strftime(r'D:\UserData\666\backup_%Y%m%d_%H%M%S')

# ---------- 工具函数 ----------
def log(msg):
    print(msg, flush=True)

def sh(cmd):
    """本地执行命令"""
    r = subprocess.run(cmd, shell=True, capture_output=True, text=True)
    return r.stdout.strip()

# ---------- 1. 开启 telnet/FTP ----------
def enable_services():
    """通过 Web 装维口开启 telnet 和 FTP"""
    log("\n[1/6] 开启 telnet/FTP 服务...")
    import urllib.request, urllib.parse

    def http(url, data=None, timeout=10):
        try:
            req = urllib.request.Request(url, data=data,
                headers={'User-Agent':'Mozilla/5.0'})
            return urllib.request.urlopen(req, timeout=timeout).read()
        except Exception as e:
            log(f"    HTTP ERR: {e}")
            return b''

    B8 = f'http://{HOST}:8080'
    # 拿 login.html 的 9位 sessionKey
    html = http(f'{B8}/login.html').decode('utf-8','replace')
    sk = re.findall(r'\d{9}', html)
    sk = sk[-1] if sk else ''
    log(f"    login sessionKey = {sk}")

    # base64 密码登录
    enc = base64.b64encode(FTP_PASS.encode()).decode()
    body = urllib.parse.urlencode({
        'username': FTP_USER, 'password': enc, 'sessionKey': sk
    }).encode()
    r = http(f'{B8}/login.cgi', body)
    log(f"    login.cgi -> {len(r)} bytes")

    # 抓 set3_sessionKey
    md = http(f'{B8}/MD_Device_user.html').decode('utf-8','replace')
    m = re.search(r'set3_sessionKey_\d+', md)
    if not m:
        log("    ⚠ 未拿到 set3_sessionKey，telnet/FTP 可能已被禁用")
        log("      如果 telnet 能连，忽略此警告继续")
        return False
    sk3 = m.group(0)
    log(f"    set3_sessionKey = {sk3}")

    # 开启 telnet + FTP
    url = (f'{B8}/telandftpcfg.cmd?action=add'
           f'&telusername=admin&telpwd=admin&telport=23&telenable=1'
           f'&ftpusername={FTP_USER}&ftppwd={FTP_PASS}&ftpport=21&ftpenable=1'
           f'&set3_sessionKey={sk3}')
    r = http(url)
    log(f"    telandftpcfg.cmd -> {len(r)} bytes")
    time.sleep(2)
    return True

# ---------- 2. telnet 提权 ----------
class TelnetRoot:
    IAC=0xFF; DONT=0xFE; DO=0xFD; WONT=0xFC; WILL=0xFB; SB=0xFA; SE=0xF0

    def __init__(self, host, port=23, timeout=10):
        self.s = socket.create_connection((host, port), timeout=timeout)
        self.buf = b''

    def _drain(self, wait=1.5):
        self.s.settimeout(wait)
        data = bytearray()
        try:
            while True:
                d = self.s.recv(8192)
                if not d: break
                i = 0
                while i < len(d):
                    if d[i] == self.IAC and i+1 < len(d):
                        c = d[i+1]
                        if c in (self.WILL, self.DO):
                            o = d[i+2] if i+2 < len(d) else 0
                            try:
                                self.s.sendall(bytes([self.IAC,
                                    self.DONT if c==self.WILL else self.WONT, o]))
                            except: pass
                            i += 3; continue
                        elif c == self.SB:
                            j = i+2
                            while j < len(d) and d[j] != self.SE: j += 1
                            i = j+1; continue
                        else:
                            i += 2; continue
                    data.append(d[i]); i += 1
        except socket.timeout:
            pass
        return data.decode('utf-8','replace')

    def cmd(self, c, wait=2.0):
        self.s.sendall((c + '\r\n').encode())
        time.sleep(0.3)
        return self._drain(wait)

    def login(self, user='admin', pwd='admin'):
        self._drain(2.5)
        self.cmd(user, 1.2)
        self.cmd(pwd, 1.2)
        return self.cmd(';', 1.2)          # 提权关键：单独发 ';'

    def close(self):
        try: self.s.sendall(b'exit\r\n')
        except: pass
        time.sleep(0.2)
        try: self.s.close()
        except: pass

# ---------- 3. 读分区表 ----------
def get_mtd_table(tn):
    log("\n[2/6] 读取分区表...")
    out = tn.cmd('cat /proc/mtd', 3)
    parts = []
    for line in out.split('\n'):
        m = re.match(r'(mtd\d+):\s+([0-9a-fA-F]+)\s+([0-9a-fA-F]+)\s+"([^"]*)"', line)
        if m:
            name, size_hex, esize, label = m.groups()
            size = int(size_hex, 16)
            parts.append({'dev': name, 'size': size, 'label': label})
            log(f"    {name:8s} {size//1024:>7d} KB  {label}")
    total = sum(p['size'] for p in parts)
    log(f"    ---- 合计 {total/1024/1024:.1f} MB ----")
    return parts

# ---------- 4. 探测可写空间 ----------
def get_free_space(tn, path='/mnt'):
    out = tn.cmd(f'df -k {path} 2>/dev/null', 2)
    for line in out.split('\n'):
        f = line.split()
        if len(f) >= 4 and f[0] not in ('Filesystem',):
            try:
                return int(f[3]) * 1024      # available bytes
            except: pass
    # fallback
    out = tn.cmd(f'df {path} 2>/dev/null', 2)
    log(f"    df 原始输出: {out.strip()[:200]}")
    return 8 * 1024   # 保守 8KB

# ---------- 5. 分块备份一个分区 ----------
def backup_partition(tn, ftp, part, outdir, chunk_size):
    dev = f"/dev/{part['dev']}"
    total = part['size']
    label = re.sub(r'[^\w\-]', '_', part['label']) or part['dev']
    local = os.path.join(outdir, f"{part['dev']}_{label}.bin")

    log(f"\n    备份 {part['dev']} ({part['label']}) {total/1024/1024:.1f}MB")
    got = bytearray()
    offset = 0

    while offset < total:
        n = min(chunk_size, total - offset)
        tn.cmd(f'rm -f /mnt/_chunk.bin', 1)
        r = tn.cmd(f'dd if={dev} of=/mnt/_chunk.bin bs=1 skip={offset} count={n} 2>&1', 3)
        time.sleep(0.3)

        data = bytearray()
        try:
            ftp.cwd('/mnt')
            ftp.retrbinary('RETR _chunk.bin', data.extend)
        except Exception as e:
            log(f"      FTP 读取失败 @{offset}: {e}")
            break

        if len(data) == 0:
            log(f"      ⚠ 块为空 @{offset}，停止")
            break
        got.extend(data)
        offset += len(data)
        pct = offset * 100 // total
        log(f"      {offset}/{total} ({pct}%)", )

    with open(local, 'wb') as f:
        f.write(got)
    tn.cmd('rm -f /mnt/_chunk.bin', 1)
    log(f"    → {local}  ({len(got)} bytes)")
    return local

# ---------- 6. 拉配置 ----------
CONFIG_FILES = [
    '/data/psi', '/data/psibackup', '/data/error_psi', '/data/error_psibackup',
    '/data/initMdmInfo', '/data/ftpdefault_login.txt',
    '/etc/passwd', '/etc/gatewayinfo.conf', '/etc/version',
]

def pull_config(tn, outdir):
    log("\n[4/6] 拉取配置文件...")
    cfgdir = os.path.join(outdir, 'config')
    os.makedirs(cfgdir, exist_ok=True)

    for path in CONFIG_FILES:
        size_out = tn.cmd(f'ls -l {path} 2>/dev/null', 2)
        m = re.search(r'(\d+)\s+\w+\s+\d+\s+[\d:]+\s+', size_out)
        info = size_out.strip().split('\n')[-1] if size_out.strip() else ''
        # 尝试直接 dd 到 /mnt 再 FTP（小文件）
        tn.cmd('rm -f /mnt/_cfg.bin', 1)
        tn.cmd(f'cp {path} /mnt/_cfg.bin 2>/dev/null || dd if={path} of=/mnt/_cfg.bin 2>/dev/null', 3)
        data = bytearray()
        try:
            ftp = FTP(timeout=15); ftp.connect(HOST, FTP_PORT)
            ftp.login(FTP_USER, FTP_PASS); ftp.cwd('/mnt')
            ftp.retrbinary('RETR _cfg.bin', data.extend); ftp.quit()
        except Exception as e:
            log(f"    ✗ {path}: {e}")
            continue
        if data:
            fn = os.path.join(cfgdir, path.strip('/').replace('/','_'))
            with open(fn, 'wb') as f: f.write(data)
            log(f"    ✓ {path} → {fn} ({len(data)} B)")
        else:
            log(f"    - {path}: 空或不存在")

    # 系统信息
    log("\n[5/6] 采集系统信息...")
    sysdir = os.path.join(outdir, 'sysinfo')
    os.makedirs(sysdir, exist_ok=True)
    infos = {
        'mtd.txt': 'cat /proc/mtd',
        'cmdline.txt': 'cat /proc/cmdline',
        'cpuinfo.txt': 'cat /proc/cpuinfo',
        'meminfo.txt': 'cat /proc/meminfo',
        'dmesg.txt': 'dmesg',
        'partitions.txt': 'cat /proc/partitions',
        'version.txt': 'cat /etc/version 2>/dev/null; uname -a',
        'deviceinfo.txt': 'cqct_deviceinfo 2>/dev/null',
        'wanlist.txt': 'cqct_wanlist 2>/dev/null',
        'loid.txt': 'gdct_getloid 2>/dev/null',
        'nand.txt': 'dmesg | grep -i nand',
    }
    for fn, c in infos.items():
        out = tn.cmd(c, 3)
        # 去掉命令回显行
        lines = out.split('\n')
        if lines and c.split('|')[0].strip() in lines[0]:
            lines = lines[1:]
        txt = '\n'.join(lines).strip()
        p = os.path.join(sysdir, fn)
        with open(p, 'w', encoding='utf-8') as f:
            f.write(txt)
        log(f"    ✓ {fn} ({len(txt)} B)")

# ---------- 主流程 ----------
def main():
    mode = 'full'
    if '--config' in sys.argv: mode = 'config'
    elif '--small' in sys.argv: mode = 'small'

    log("=" * 60)
    log("TEWA-1000G 完整备份工具")
    log(f"模式: {mode}")
    log(f"输出: {BASE_DIR}")
    log("=" * 60)

    os.makedirs(BASE_DIR, exist_ok=True)

    # 1. 开服务
    enable_services()

    # 2. telnet 登录
    log("\n[3/6] telnet 登录提权...")
    tn = TelnetRoot(HOST, TELNET_PORT)
    tn.login()
    who = tn.cmd('echo USER=$USER', 1.5)
    uid = tn.cmd('cat /proc/self/status | grep Uid', 1.5)
    log(f"    {who.strip()}")
    log(f"    {uid.strip()}")
    if 'root' not in who:
        log("    ⚠ 提权可能失败，继续尝试")

    # 3. 分区表
    parts = get_mtd_table(tn)
    if not parts:
        log("✗ 读取分区表失败，退出")
        tn.close(); return

    # 4/5. 配置 + 系统信息（总是做）
    pull_config(tn, BASE_DIR)

    # 6. 备份分区
    if mode != 'config':
        log("\n[6/6] 备份 flash 分区...")
        free = get_free_space(tn)
        log(f"    /mnt 可用空间: {free} bytes")
        chunk = max(4096, min(free - 4096, 32000))
        log(f"    分块大小: {chunk} bytes")

        ftp = FTP(timeout=30)
        ftp.connect(HOST, FTP_PORT)
        ftp.login(FTP_USER, FTP_PASS)
        log("    FTP 已连接")

        for p in parts:
            if mode == 'small' and p['size'] > 8*1024*1024:
                log(f"\n    跳过 {p['dev']} ({p['label']}) {p['size']//1024//1024}MB > 8MB")
                continue
            backup_partition(tn, ftp, p, BASE_DIR, chunk)

        ftp.quit()

    # 校验
    log("\n" + "=" * 60)
    log("备份完成，校验 MD5：")
    for root, dirs, files in os.walk(BASE_DIR):
        for f in sorted(files):
            p = os.path.join(root, f)
            sz = os.path.getsize(p)
            h = hashlib.md5(open(p,'rb').read()).hexdigest() if sz < 50*1024*1024 else '(too big)'
            rel = os.path.relpath(p, BASE_DIR)
            log(f"  {rel:50s} {sz:>12,d} B  {h}")
    log(f"\n全部文件在: {BASE_DIR}")

    tn.close()

if __name__ == '__main__':
    main()
