# PocketRecast import census: python3 tools/census/census.py <decrypted eboot.elf> [full] [path to shadPS4 aerolib.inl]
# Run from the repo root. Lists the game's imports by library and which the runtime has.
import struct, sys, re, collections, glob
elf=open(sys.argv[1],'rb').read()
u=lambda f,o: struct.unpack_from(f,elf,o)
phoff,=u('<Q',0x20); phnum,=u('<H',0x38)
ph=[dict(zip(('type','flags','offset','vaddr','paddr','filesz','memsz','align'),u('<IIQQQQQQ',phoff+i*56))) for i in range(phnum)]
dp=next(p for p in ph if p['type']==2); lib=next(p for p in ph if p['type']==0x61000000)
dyn=[]
for pos in range(dp['offset'],dp['offset']+dp['filesz'],16):
    t,v=u('<QQ',pos)
    if t==0: break
    dyn.append((t,v))
tags=dict(dyn); blob=elf[lib['offset']:lib['offset']+lib['filesz']]
strs=blob[tags[0x61000035]:tags[0x61000035]+tags[0x61000037]]
S=lambda o: strs[o:strs.index(0,o)].decode()
def b64id(v):
    a='ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+-'
    s=''
    while True:
        s=a[v&63]+s if False else s; break
libs={}
# import libraries: DT_SCE_IMPORT_LIB 0x61000015 value: name offset low32, id in high 16 bits
for t,v in dyn:
    if t in (0x61000015,0x61000049):
        libs[v>>48]=S(v&0xffffffff)
mods={}
for t,v in dyn:
    if t in (0x6100000d,0x6100001b): mods[v>>48]=S(v&0xffffffff)
alpha='ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+-'
def dec(sid):
    n=0
    for c in sid: n=n*64+alpha.index(c)
    return n
syms=blob[tags[0x61000039]:tags[0x61000039]+tags[0x6100003f]]
names=set()
for pos in range(0,len(syms),24):
    nm,info,other,shndx,val,sz=struct.unpack_from('<IBBHQQ',syms,pos)
    if shndx==0 and nm: names.add(S(nm))
aero={}
for line in open('sys.argv[3] if len(sys.argv)>3 else 'aerolib.inl''):
    m=re.search(r'"([A-Za-z0-9+_-]{11})"\s*,\s*"?([^")]+)',line)
    if m: aero[m.group(1)]=m.group(2)
rt=set(); 
for line in open('native/src/import_names.inc'):
    m=re.search(r'"([A-Za-z0-9+_-]{11})#',line)
    if m: rt.add(m.group(1))
gpu=set()
for f in glob.glob('native/gpu/shadps4/core/libraries/**/*.cpp',recursive=True):
    for m in re.finditer(r'LIB_FUNCTION\("([A-Za-z0-9+_-]{11})"',open(f,errors='ignore').read()): gpu.add(m.group(1))
bylib=collections.defaultdict(list)
for n in names:
    parts=n.split('#')
    if len(parts)!=3: continue
    l=libs.get(dec(parts[1]),'?'+parts[1])
    bylib[l].append(parts[0])
print('imports',len(names),'libraries',len(bylib))
tot_miss=0
for l in sorted(bylib, key=lambda k:-len(bylib[k])):
    ns=bylib[l]
    linked = l in ('libc','libSceFios2')
    miss=[n for n in ns if n not in rt and n not in gpu]
    if not linked: tot_miss+=len(miss)
    print(f"{l:28s} {len(ns):4d} imports, {'linked module (native)' if linked else f'{len(ns)-len(miss)} known, {len(miss)} missing'}")
    if not linked and miss and len(sys.argv)>2:
        for n in miss: print('     ', n, aero.get(n,'?'))
print('missing outside libc/Fios2:',tot_miss)
