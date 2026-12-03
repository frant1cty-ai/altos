import struct,sys
f=open(sys.argv[1],'rb');o=open(sys.argv[2],'wb')
m,_,_,fh,ch,bs,tb,tc,_=struct.unpack('<IHHHHIIII',f.read(28));assert m==0xed26ff3a
f.seek(fh);pos=0
for _ in range(tc):
    t,_,n,tot=struct.unpack('<HHII',f.read(12));f.seek(ch-12,1);o.seek(pos*bs)
    if t==0xCAC1:
        left=n*bs;assert tot-ch==left
        while left:
            b=f.read(min(left,1<<22));assert b;o.write(b);left-=len(b)
        pos+=n
    elif t==0xCAC2: o.write(f.read(4)*(n*bs//4));pos+=n
    elif t==0xCAC3: pos+=n
    elif t==0xCAC4: f.read(4)
    else: raise SystemExit('bad chunk')
assert pos==tb;o.truncate(tb*bs)
