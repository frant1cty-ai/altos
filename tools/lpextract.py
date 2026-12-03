"""lpextract.py super.img slot outdir : list logical partitions for a slot and extract non-empty ones"""
import struct,sys,os
f=open(sys.argv[1],'rb');slot=int(sys.argv[2]);out=sys.argv[3]
f.seek(4096+8192+65536*slot);h=f.read(65536);assert struct.unpack('<I',h[:4])[0]==0x414C5030
hs=struct.unpack('<I',h[8:12])[0];po,pn,ps,eo,en,es=struct.unpack('<6I',h[80:104])
for i in range(pn):
    r=h[hs+po+i*ps:][:ps];n=r[:36].rstrip(b'\0').decode();_,fi,ne,_=struct.unpack('<IIII',r[36:52]);tot=0
    p=os.path.join(out,n+'.img');o=None
    for j in range(fi,fi+ne):
        sec,t,td,_=struct.unpack('<QIQI',h[hs+eo+j*es:][:24]);o=o or open(p,'wb');tot+=sec
        if t==0:
            f.seek(td*512);left=sec*512
            while left: b=f.read(min(left,1<<22));assert b,"short read";o.write(b);left-=len(b)
        else: o.seek(sec*512,1)
    print(n,tot*512>>20,'MiB')
