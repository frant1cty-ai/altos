"""gptplan.py head.bin tail.bin sectors outdir : write the 4 sector images that set boot_b successful, refusing anything unexpected."""
import sys,os,struct,zlib,hashlib
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from gptslot import *
def plan(head,tail,n):
    P=hdr(head[512:1024]);B=hdr(tail[-512:]);assert P['ok'] and B['ok'],'header crc'
    assert (P['hs'],P['es'],P['n'],P['my'],P['el'])==(92,128,72,1,2) and (B['my'],B['el'],B['n'],B['es'])==(n-1,n-33,72,128) and P['alt']==n-1 and B['alt']==1,'layout'
    e1=entries(head,1024,P);e2=entries(tail,0,B);assert e1==e2 and zlib.crc32(e1)&0xffffffff==P['ec']==B['ec'],'entries'
    idx=[i for i in range(72) if name(e1[i*128:i*128+128])=='boot_b'];assert len(idx)==1,'boot_b count';i=idx[0]
    b=bits(e1[i*128+54]);assert b['active']==1 and b['unbootable']==0 and b['successful']==0 and b['priority']==3,('state',b)
    ne=bytearray(e1);ne[i*128+54]|=0x40
    def nh(h):
        h=bytearray(h);h[88:92]=struct.pack('<I',zlib.crc32(ne)&0xffffffff);h[16:20]=b'\0'*4;h[16:20]=struct.pack('<I',zlib.crc32(h[:92])&0xffffffff);return bytes(h)
    s=i*128//512;pad=lambda x:x
    # sector lba -> (old,new). Order matters: the backup copy first, entries then header, then the primary copy.
    r=[];e=s*512
    r.append((n-33+s,tail[e:e+512],bytes(ne[e:e+512])));r.append((n-1,tail[-512:],nh(tail[-512:])))
    r.append((2+s,head[1024+e:1024+e+512],bytes(ne[e:e+512])));r.append((1,head[512:1024],nh(head[512:1024])))
    return r,i
if __name__=='__main__':
    head=open(sys.argv[1],'rb').read();tail=open(sys.argv[2],'rb').read();n=int(sys.argv[3]);out=sys.argv[4];os.makedirs(out,exist_ok=True)
    r,i=plan(head,tail,n)
    with open(out+'/plan.txt','w') as f:
        for k,(lba,o,w) in enumerate(r):
            open(f'{out}/{k}.old','wb').write(o);open(f'{out}/{k}.new','wb').write(w)
            f.write(f'{k} {lba} {hashlib.sha256(o).hexdigest()} {hashlib.sha256(w).hexdigest()}\n')
            print(f'write {k}: sector {lba}, bytes changed:',[(j,f'{a:02x}->{b:02x}') for j,(a,b) in enumerate(zip(o,w)) if a!=b])
