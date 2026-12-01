import subprocess, os, sys, json
sys.stdout.reconfigure(encoding='utf-8', errors='replace')

BASE = "repos/Asuswrt-Merlin/asuswrt-merlin.ng/contents/release/src-rt-5.04axhnd.675x/bootloaders/u-boot-2019.07/drivers/net/bcmbca"

def gh(path):
    r = subprocess.run(['gh','api',BASE+(path or '')], capture_output=True, text=True, encoding='utf-8')
    try: return json.loads(r.stdout)
    except: return []

def dl(path, local):
    os.makedirs(os.path.dirname(local), exist_ok=True)
    r = subprocess.run(['gh','api','-H','Accept: application/vnd.github.raw+json', BASE+path],
                       capture_output=True)
    if r.returncode==0 and len(r.stdout)>50:
        open(local,'wb').write(r.stdout)
        return len(r.stdout)
    return 0

def walk(path='', local='.'):
    items = gh(path)
    if not isinstance(items, list): return
    for it in items:
        n = it.get('name'); t = it.get('type'); sz = it.get('size',0)
        sub = path+'/'+n
        loc = os.path.join(local, n)
        if t == 'dir':
            print(f'  [DIR] {sub}')
            walk(sub, loc)
        elif sz > 0:
            got = dl(sub, loc)
            print(f'  {"✓" if got else "✗"} {n}  {got} B')
        else:
            # size 0 = submodule 或空目录，跳过
            print(f'  [空] {n}')

print("=== 下载 bcmbca 完整目录 ===")
walk()
print("\n=== 完成 ===")
