#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
串口守护进程 —— 持久持有 COM3，支持文件命令队列
================================================
运行后：
  - 串口输出持续追加到 D:\\UserData\\666\\serial\\out.log
  - 监控 cmd.txt 变化，有新命令就发到串口
  - 不需要重启光猫也能反复发命令

用法（后台启动）：
    python serial_daemon.py COM3

管理员用法：
    echo p > cmd.txt          发命令 p
    cat out.log               看输出
"""
import serial
import sys
import time
import os
import threading
import hashlib

BASE = r'D:\UserData\666\serial'
os.makedirs(BASE, exist_ok=True)

OUT_LOG = os.path.join(BASE, 'out.log')
CMD_FILE = os.path.join(BASE, 'cmd.txt')
MARK_FILE = os.path.join(BASE, 'mark.txt')
PID_FILE = os.path.join(BASE, 'daemon.pid')

BAUD = 115200


def main():
    port = sys.argv[1] if len(sys.argv) > 1 else 'COM3'

    # 写 PID
    with open(PID_FILE, 'w') as f:
        f.write(str(os.getpid()))

    # 初始化文件
    if not os.path.exists(CMD_FILE):
        open(CMD_FILE, 'w').close()
    if not os.path.exists(OUT_LOG):
        open(OUT_LOG, 'w').close()

    # 记录初始 cmd 文件状态
    last_hash = ''
    if os.path.exists(CMD_FILE):
        last_hash = hashlib.md5(open(CMD_FILE, 'rb').read()).hexdigest()

    ser = serial.Serial(port, BAUD, timeout=0.05)
    ser.reset_input_buffer()

    log_f = open(OUT_LOG, 'ab', buffering=0)

    banner = f"\n\n=== DAEMON START {time.strftime('%H:%M:%S')} on {port} ===\n"
    log_f.write(banner.encode())

    stop = threading.Event()

    # 读线程：串口 → 日志
    def reader():
        while not stop.is_set():
            try:
                d = ser.read(4096)
                if d:
                    log_f.write(d)
            except Exception as e:
                log_f.write(f"\n[READ ERR] {e}\n".encode())
                break

    t = threading.Thread(target=reader, daemon=True)
    t.start()

    # 主循环：监控 cmd.txt
    try:
        while True:
            time.sleep(0.15)

            if not os.path.exists(CMD_FILE):
                continue

            try:
                content = open(CMD_FILE, 'rb').read()
            except Exception:
                continue

            h = hashlib.md5(content).hexdigest()
            if h == last_hash:
                continue
            last_hash = h

            # 新命令
            text = content.decode('utf-8', 'replace').strip()
            if not text:
                continue

            # 写mark，方便定位输出
            mark = f"\n<<<CMD>>> {text}\n"
            log_f.write(mark.encode())

            # 清理输入缓冲（发 Ctrl-U 清行）
            ser.write(b'\x15\r\n')
            ser.flush()
            time.sleep(0.25)
            try:
                junk = ser.read(4096)
                if junk:
                    log_f.write(b'[CLEANUP] ' + junk + b'\n')
            except Exception:
                pass

            # 发命令
            ser.write((text + '\r\n').encode())
            ser.flush()

    except KeyboardInterrupt:
        pass
    finally:
        stop.set()
        time.sleep(0.1)
        try:
            ser.close()
        except Exception:
            pass
        log_f.write(f"\n=== DAEMON STOP {time.strftime('%H:%M:%S')} ===\n".encode())
        log_f.close()
        try:
            os.remove(PID_FILE)
        except Exception:
            pass


if __name__ == '__main__':
    main()
