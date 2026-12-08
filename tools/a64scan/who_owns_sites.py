import struct
PATH = r'D:\UserData\666\_patch\pon_p2\rdpa.ko'
data = open(PATH,'rb').read()
e_shoff = struct.unpack_from('<Q', data, 0x28)[0]
e_shentsize = struct.unpack_from('<H', data, 0x3A)[0]
e_shnum = struct.unpack_from('<H', data, 0x3C)[0]
e_shstrndx = struct.unpack_from('<H', data, 0x3E)[0]
sections=[]
for i in range(e_shnum):
    off = e_shoff + i*e_shentsize
    name, typ, flags, addr, offset, size = struct.unpack_from('<IIQQQQ', data, off)
    sections.append((name,typ,flags,addr,offset,size))
sb = sections[e_shstrndx]; strtab=data[sb[4]:sb[4]+sb[5]]
def nm(n):
    e=strtab.find(b'\x00',n); return strtab[n:e].decode()
text=[s for s in sections if nm(s[0])=='.text'][0]

# symbol table to name addresses
symtab=None; symstr=None
for s in sections:
    if nm(s[0])=='.symtab': symtab=s
    if nm(s[0])=='.strtab': symstr=s
strs=data[symstr[4]:symstr[4]+symstr[5]]
syms={}
n=symtab[5]//24
for i in range(n):
    off=symtab[4]+i*24
    nmi,info,other,shndx,val,size=struct.unpack_from('<IBBHQQ',data,off)
    if shndx and val:
        e=strs.find(b'\x00',nmi)
        name=strs[nmi:e].decode('utf-8','replace')
        if name: syms[val]=name
def who(v):
    best=None
    for a,nm2 in syms.items():
        if a<=v and (best is None or a>best[0]): best=(a,nm2)
    return best

print('=== who owns the strh-to-+0x0C sites ===')
for a in [0x21968,0x549b8,0x75d4c,0x75f08,0x76844,0x782a0,0x7857c,0x78610,0x797f4,0x79d9c,0x79fb4,0x7a16c]:
    w=who(a)
    print('  %08x  %-40s +0x%x'%(a, w[1], a-w[0]))
