"""mkimg.py stock_boot.img rootfs out.img : newc initramfs (root-owned, with device nodes) + stock kernel/dtb"""
import sys,os,stat,struct,gzip,io
src,root,out=sys.argv[1:4];b=io.BytesIO();ino=[0]
def add(name,mode,data=b'',rmaj=0,rmin=0):
    ino[0]+=1;n=name.encode()+b'\0'
    b.write(b'070701'+b''.join(b'%08X'%v for v in(ino[0],mode,0,0,1,0,len(data),0,0,rmaj,rmin,len(n),0))+n)
    b.write(b'\0'*(-b.tell()%4));b.write(data);b.write(b'\0'*(-b.tell()%4))
for dp,ds,fs in os.walk(root):
    for n in sorted(ds+fs):
        p=os.path.join(dp,n);r=os.path.relpath(p,root);m=os.lstat(p).st_mode
        if r.startswith('dev/'): continue
        if stat.S_ISLNK(m): add(r,m,os.readlink(p).encode())
        elif stat.S_ISDIR(m): add(r,m)
        elif stat.S_ISREG(m): add(r,m,open(p,'rb').read())
for n,M,m in(('console',5,1),('null',1,3),('zero',1,5),('random',1,8),('urandom',1,9),('tty',5,0),('ptmx',5,2),('kmsg',1,11)): add('dev/'+n,0o20666,b'',M,m)
add('TRAILER!!!',0);rd=gzip.compress(b.getvalue(),6)
d=open(src,'rb').read();P=4096;up=lambda x:(x+P-1)//P*P
ks,_,rs,_,ss=struct.unpack('<5I',d[8:28]);dl=struct.unpack('<I',d[1648:1652])[0];rdt=struct.unpack('<I',d[1632:1636])[0]
o=P+up(ks);k=d[P:P+ks];dtb=d[o+up(rs)+up(ss)+up(rdt):][:dl]
assert dtb[:4]==b'\xd0\r\xfe\xed' and k[:2]==b'\x1f\x8b' and ss==rdt==0
h=bytearray(d[:P]);h[16:20]=struct.pack('<I',len(rd));c=h[64:576].rstrip(b'\0')+b' altos=1';assert len(c)<512;h[64:576]=c.ljust(512,b'\0')
pad=lambda x:x+b'\0'*(-len(x)%P)
open(out,'wb').write(bytes(h)+pad(k)+pad(rd)+pad(dtb));print('ramdisk',len(rd),'unpacked',b.tell(),'image',os.path.getsize(out))
