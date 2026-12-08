# Minimal AArch64 decoder for the few forms needed to audit rdpa.ko.
# Not a general disassembler: it decodes STR/LDR halfword+word forms and
# ADRP/ADD/LDR literal, which is exactly what the ring code uses.
import struct, sys

PATH = r'D:\UserData\666\_patch\pon_p2\rdpa.ko'

data = open(PATH,'rb').read()

# ELF64 header -> section headers to find .text vaddr and file offset
assert data[:4] == b'\x7fELF'
e_shoff = struct.unpack_from('<Q', data, 0x28)[0]
e_shentsize = struct.unpack_from('<H', data, 0x3A)[0]
e_shnum = struct.unpack_from('<H', data, 0x3C)[0]
e_shstrndx = struct.unpack_from('<H', data, 0x3E)[0]
sections=[]
for i in range(e_shnum):
    off = e_shoff + i*e_shentsize
    name, typ, flags, addr, offset, size = struct.unpack_from('<IIQQQQ', data, off)
    sections.append((name,typ,flags,addr,offset,size))
# .shstrtab
sb = sections[e_shstrndx]
strtab = data[sb[4]:sb[4]+sb[5]]
def nm(n):
    e=strtab.find(b'\x00',n)
    return strtab[n:e].decode()
target=None
for s in sections:
    if nm(s[0])=='.text':
        target=s; break
print('TEXT vaddr=0x%x off=0x%x size=0x%x'%(target[3],target[4],target[5]))
text=target

def decode_at(vaddr):
    off = text[4] + (vaddr - text[3])
    if off+4 > len(data): return None
    return struct.unpack_from('<I', data, off)[0]

def dis(w, vaddr):
    # STRH (immediate, unsigned offset)  size=01 opc=00
    if (w & 0xFFC00000)==0x79000000:
        imm = ((w>>10)&0xFFF)*2; rn=(w>>5)&0x1F; rt=w&0x1F
        return 'strh w%d, [x%d, #%d]'%(rt,rn,imm)
    # LDRH (immediate, unsigned offset)
    if (w & 0xFFC00000)==0x79400000:
        imm = ((w>>10)&0xFFF)*2; rn=(w>>5)&0x1F; rt=w&0x1F
        return 'ldrh w%d, [x%d, #%d]'%(rt,rn,imm)
    # STR (immediate, unsigned offset, 32-bit)
    if (w & 0xFFC00000)==0xB9000000:
        imm=((w>>10)&0xFFF)*4; rn=(w>>5)&0x1F; rt=w&0x1F
        return 'str w%d, [x%d, #%d]'%(rt,rn,imm)
    # LDR (immediate, unsigned offset, 32-bit)
    if (w & 0xFFC00000)==0xB9400000:
        imm=((w>>10)&0xFFF)*4; rn=(w>>5)&0x1F; rt=w&0x1F
        return 'ldr w%d, [x%d, #%d]'%(rt,rn,imm)
    # ADD (immediate) 64-bit
    if (w & 0xFF800000)==0x91000000:
        imm=(w>>10)&0xFFF; sh=(w>>22)&1; rn=(w>>5)&0x1F; rd=w&0x1F
        if sh: imm<<=12
        return 'add x%d, x%d, #0x%x'%(rd,rn,imm)
    # ADRP
    if (w & 0x9F000000)==0x90000000:
        rd=w&0x1F; immlo=(w>>29)&3; immhi=(w>>5)&0x7FFFF
        imm=((immhi<<2)|immlo)<<12
        if imm & (1<<32): imm-=1<<33
        return 'adrp x%d, 0x%x'%(rd,(vaddr&~0xFFF)+imm)
    return None

# Scan for strh/ldrh to offset 12 (0xC) and offset 6, plus stores to +100 and +96
start=text[3]; end=text[3]+text[5]
hits12=[]; hits6=[]; hits100=[]; hits96=[]
v=start
while v < end:
    w = decode_at(v)
    if w is None: v+=4; continue
    s = dis(w, v)
    if s:
        if 'strh' in s and ', #12]' in s: hits12.append((v,s))
        if 'strh' in s and ', #6]' in s: hits6.append((v,s))
        if 'strh' in s and ', #100]' in s: hits100.append((v,s))
        if 'ldrh' in s and ', #96]' in s: hits96.append((v,s))
    v+=4

print('\n=== strh to +0x0C  (count %d) ==='%len(hits12))
for a,s in hits12[:12]: print('  %x: %s'%(a,s))
print('\n=== strh to +0x06  (count %d) ==='%len(hits6))
for a,s in hits6[:12]: print('  %x: %s'%(a,s))
print('\n=== strh to +100  (count %d) ==='%len(hits100))
for a,s in hits100[:8]: print('  %x: %s'%(a,s))
print('\n=== ldrh from +96 (count %d) ==='%len(hits96))
for a,s in hits96[:8]: print('  %x: %s'%(a,s))
