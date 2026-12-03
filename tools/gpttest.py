import sys,os,random,shutil,subprocess,zlib
sys.path.insert(0,'tools');from gptslot import *;from gptplan import plan
n=244285440;H=open('build/gpt/head.bin','rb').read();T=open('build/gpt/tail.bin','rb').read();I='build/gpt/disk.img'
def mk():
    if os.path.exists(I): os.truncate(I,0)
    f=open(I,'wb');f.truncate(n*512);f.seek(0);f.write(H);f.seek((n-33)*512);f.write(T);f.close()
def rd():
    f=open(I,'rb');h=f.read(17408);f.seek((n-33)*512);return h,f.read()
def valid(h,t):
    p=b=False
    try: P=hdr(h[512:1024]);p=P['ok'] and zlib.crc32(entries(h,1024,P))&0xffffffff==P['ec']
    except AssertionError: pass
    try: B=hdr(t[-512:]);b=B['ok'] and zlib.crc32(entries(t,0,B))&0xffffffff==B['ec']
    except AssertionError: pass
    return p,b
r,i=plan(H,T,n);fail=0
def ck(x,m):
    global fail
    print('ok  ' if x else 'FAIL',m);fail+=not x
sf=lambda: subprocess.run(['sfdisk','--dump',I],capture_output=True,text=True).stdout
mk();before=sf();v0=subprocess.run(['sfdisk','--verify',I],capture_output=True,text=True);print('baseline verify:',(v0.stdout+v0.stderr).strip().split('\n')[-2:])
for k in range(5): # power lost after k writes
    mk();f=open(I,'r+b')
    for lba,o,w in r[:k]: f.seek(lba*512);assert f.read(512)==o;f.seek(lba*512);f.write(w)
    f.close();h,t=rd();p,b=valid(h,t);ck(p or b,f'after {k} writes a valid copy remains (primary {p}, backup {b})')
    if k==4: ck(p and b,'both copies valid at the end')
E=lambda h: [h[1024+j*128:1152+j*128] for j in range(72)]
h,t=rd();a,bb=E(H),E(h);d=[(j,[q for q in range(128) if a[j][q]!=bb[j][q]]) for j in range(72) if a[j]!=bb[j]]
ck(d==[(i,[54])],f'exactly one entry and one byte changed: {d}')
ck(slot(b''.join(E(h)),hdr(h[512:1024]))['boot_b']=={'priority':3,'active':1,'tries':7,'successful':1,'unbootable':0},'boot_b now successful, still active')
ck(slot(b''.join(E(h)),hdr(h[512:1024]))['boot_a']==slot(H[1024:1024+72*128],hdr(H[512:1024]))['boot_a'],'boot_a unchanged')
ck([x[:56] if 0 else x[:32]+x[32:48] for x in a]==[x[:32]+x[32:48] for x in bb],'every partition keeps its type, id, start and end')
after=sf();ck(len(before.splitlines())>70 and [x for x in before.splitlines() if 'boot_b' not in x]==[x for x in after.splitlines() if 'boot_b' not in x],'sfdisk sees only boot_b differ')
print('   before:',[x for x in before.splitlines() if 'name="boot_b"' in x]);print('   after: ',[x for x in after.splitlines() if 'name="boot_b"' in x])
v1=subprocess.run(['sfdisk','--verify',I],capture_output=True,text=True);ck(v1.returncode==v0.returncode and v1.stdout==v0.stdout,'sfdisk verify result unchanged')
def refuses(m,fn):
    h,t=bytearray(H),bytearray(T);fn(h,t)
    try: plan(bytes(h),bytes(t),n);ck(False,'refuses '+m)
    except Exception as x: ck(True,f'refuses {m}')
def flip(buf,o): buf[o]^=1
refuses('corrupt primary header',lambda h,t:flip(h,512+40));refuses('corrupt backup header',lambda h,t:flip(t,-512+40));refuses('corrupt entries',lambda h,t:flip(h,1024+54));refuses('copies that differ',lambda h,t:flip(t,200))
refuses('wrong disk size',lambda h,t:None) if False else None
try: plan(H,T,n-1);ck(False,'refuses wrong disk size')
except Exception: ck(True,'refuses wrong disk size')
def reseal(h,t,fn):
    for buf,off in((h,1024),(t,0)): fn(buf,off)
    import struct
    for buf,off,ho in((h,1024,512),(t,0,len(t)-512)):
        ec=zlib.crc32(bytes(buf[off:off+72*128]))&0xffffffff;buf[ho+88:ho+92]=struct.pack('<I',ec);buf[ho+16:ho+20]=b'\0'*4;buf[ho+16:ho+20]=struct.pack('<I',zlib.crc32(bytes(buf[ho:ho+92]))&0xffffffff)
for m,v in(('already successful',0x7f),('slot B not active',0x3b),('slot B unbootable',0xbf)):
    refuses(m,lambda h,t,v=v:reseal(h,t,lambda b,o:b.__setitem__(o+i*128+54,v)))
random.seed(1);bad=0
for _ in range(20000):
    h,t=bytearray(H),bytearray(T);b=random.choice((h,t));o=random.randrange(len(b));b[o]^=1<<random.randrange(8)
    try:
        rr,_=plan(bytes(h),bytes(t),n)
        if any(x!=y for x,y in zip([q[0] for q in rr],[q[0] for q in r])) or rr[0][2]!=r[0][2] : bad+=1
        else:
            # accepted only if the flipped byte is outside headers/entries (protective MBR or padding)
            off=o if b is h else o;used=(512<=o<512+92 or 1024<=o<1024+72*128) if b is h else (o<72*128 or len(b)-512<=o<len(b)-512+92)
            bad+=used
    except Exception: pass
ck(bad==0,f'20,000 random single-bit corruptions: none in used fields accepted ({bad})')
print('failed',fail)
