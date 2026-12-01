#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
串口交互终端 —— 像 SSH 一样实时输入输出
=========================================
用法：
    python cfe_console.py            # 自动找端口
    python cfe_console.py COM3       # 指定端口

操作：
    - 直接打字，实时发送到光猫
    - 回车 = 发送命令
    - Ctrl+] = 退出（像 telnet 一样）
    - Ctrl+C = 强制退出

场景：
    1) 光猫正常运行时：看到 Linux 启动日志，等登录提示
    2) 想进 CFE：先启动本终端，再给光猫断电重启
       看到 "Press 'ty' to stop auto run" 时，手动打 ty + 回车
"""
import serial
import serial.tools.list_ports
import sys
import time
import threading
import os

BAUD = 115200

def pick_port():
    """自动找串口"""
    ports = list(serial.tools.list_ports.comports())
    if not ports:
        print("[!] 没找到任何串口")
        sys.exit(1)

    print("可用串口:")
    for i, p in enumerate(ports):
        print(f"  {i}: {p.device}  {p.description}")
    if len(ports) == 1:
        print(f"\n自动选择: {ports[0].device}")
        return ports[0].device

    idx = input("\n选择序号 (默认0): ").strip() or '0'
    try:
        return ports[int(idx)].device
    except (ValueError, IndexError):
        return ports[0].device

def main():
    # 端口
    port = sys.argv[1] if len(sys.argv) > 1 else pick_port()

    print(f"\n{'='*58}")
    print(f"  串口控制台  {port} @ {BAUD}")
    print(f"{'='*58}")
    print("  直接打字输入，回车发送")
    print("  Ctrl+]  退出")
    print("  Ctrl+C  强制退出")
    print(f"{'='*58}")
    print("  想进 CFE: 现在给光猫断电重启，")
    print("  看到 Press 'ty' 时，手动打 ty 回车")
    print(f"{'='*58}\n")

    try:
        ser = serial.Serial(port, BAUD, timeout=0.03)
    except Exception as e:
        print(f"[!] 打开 {port} 失败: {e}")
        sys.exit(1)

    ser.reset_input_buffer()

    stop = threading.Event()

    # ---- 读线程：串口 → 屏幕 ----
    def reader():
        while not stop.is_set():
            try:
                d = ser.read(4096)
                if d:
                    # 用 replace 避免编码错误
                    txt = d.decode('utf-8', 'replace')
                    sys.stdout.write(txt)
                    sys.stdout.flush()
            except Exception:
                break

    t = threading.Thread(target=reader, daemon=True)
    t.start()

    # ---- 主线程：键盘 → 串口 ----
    try:
        if os.name == 'nt':
            import msvcrt
            while True:
                if msvcrt.kbhit():
                    ch = msvcrt.getwch()
                    if ch == '\x1d':          # Ctrl+]
                        break
                    elif ch == '\x03':        # Ctrl+C
                        break
                    elif ch == '\r':          # Enter
                        ser.write(b'\r\n')
                        ser.flush()
                    elif ch == '\x08':        # Backspace
                        ser.write(b'\x08')
                        ser.flush()
                    else:
                        ser.write(ch.encode('utf-8', 'replace'))
                        ser.flush()
                else:
                    time.sleep(0.005)
        else:
            # Linux/Mac
            import termios, tty, select
            fd = sys.stdin.fileno()
            old = termios.tcgetattr(fd)
            try:
                tty.setraw(fd)
                while True:
                    if select.select([sys.stdin], [], [], 0.05)[0]:
                        ch = sys.stdin.read(1)
                        if ch == '\x1d':
                            break
                        ser.write(ch.encode())
                        ser.flush()
            finally:
                termios.tcsetattr(fd, termios.TCSADRAIN, old)

    except KeyboardInterrupt:
        pass
    finally:
        stop.set()
        time.sleep(0.1)
        try:
            ser.close()
        except Exception:
            pass
        print("\n\n[已断开]")

if __name__ == '__main__':
    main()
