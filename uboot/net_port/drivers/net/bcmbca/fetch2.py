import subprocess, os, sys, json
from concurrent.futures import ThreadPoolExecutor
sys.stdout.reconfigure(encoding='utf-8', errors='replace')
BASE="repos/Asuswrt-Merlin/asuswrt-merlin.ng/contents/release/src-rt-5.04axhnd.675x/bootloaders/u-boot-2019.07/drivers/net/bcmbca"

def dl_one(args):
    sub, loc = args
    r = subprocess.run(['gh','api','-H','Accept: application/vnd.github.raw+json', BASE+sub],
                       capture_output=True)
    if r.returncode==0 and len(r.stdout)>50:
        os.makedirs(os.path.dirname(loc) or '.', exist_ok=True)
        open(loc,'wb').write(r.stdout)
        return (sub, len(r.stdout))
    return (sub, 0)

def list_dir(path):
    r = subprocess.run(['gh','api',BASE+path], capture_output=True, text=True, encoding='utf-8')
    try: return json.loads(r.stdout)
    except: return []

tasks=[]
for d in ['/xrdp','/phy','/xport']:
    items = list_dir(d)
    for it in items:
        if isinstance(it, dict) and it.get('size',0)>0 and it.get('type')=='file':
            n=it['name']
            tasks.append((d+'/'+n, os.path.join(d.strip('/'),n)))

print(f"待下载 {len(tasks)} 个文件")
with ThreadPoolExecutor(max_workers=8) as ex:
    for sub,sz in ex.map(dl_one, tasks):
        print(f'  {"✓" if sz else "✗"} {sub}  {sz} B')
