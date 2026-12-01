import serial, sys, time, os, re
sys.stdout.reconfigure(encoding='utf-8', errors='replace')

OUT = r'D:\UserData\666\cfe_logs'
os.makedirs(OUT, exist_ok=True)

print("=== CFE 中断 v2（全程慢速发送 ty）===")
print("现在给光猫断电，5秒内上电")
print("="*60)

ser = serial.Serial('COM3', 115200, timeout=0.01)
ser.reset_input_buffer()
time.sleep(0.2)

end = time.time() + 60
total = bytearray()
cfe_prompt = False
sent = 0
last_send = 0
boot_started = False

while time.time() < end:
    try:
        d = ser.read(2048)
        if d:
            total.extend(d)
            txt = d.decode('utf-8','replace')
            sys.stdout.write(txt); sys.stdout.flush()

            if 'BTRM' in txt or 'Boot Strap' in txt:
                boot_started = True

            if 'CFE>' in txt or re.search(r'CFE\s*>', txt):
                cfe_prompt = True
                print("\n\n>>> !!! 成功进入 CFE !!! <<<\n")

    except Exception:
        pass

    # 从开机就持续发 ty，间隔 0.15 秒（不干扰 CFE 的输入检测）
    now = time.time()
    if boot_started and not cfe_prompt and now - last_send > 0.15:
        try:
            ser.write(b'ty')       # 两个字符连续发
            ser.flush()
            sent += 1
            last_send = now
        except:
            pass

ser.close()

print(f"\n\n共 {len(total):,} 字节, 发送 {sent} 次 ty")
print(f"进入CFE: {cfe_prompt}")
logf = os.path.join(OUT, time.strftime('cfe_ty2_%H%M%S.log'))
open(logf,'wb').write(bytes(total))
print(f"保存: {logf}")
