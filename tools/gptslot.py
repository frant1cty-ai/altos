"""gptslot.py: decode and (on copies) set the Qualcomm A/B 'successful' bit of boot_b. Never opens a device."""
import struct,zlib
def hdr(h):
    assert h[:8]==b'EFI PART';hs=struct.unpack('<I',h[12:16])[0];c=struct.unpack('<I',h[16:20])[0]
    ok=zlib.crc32(h[:16]+b'\0'*4+h[20:hs])&0xffffffff==c
    my,alt=struct.unpack('<QQ',h[24:40]);el,=struct.unpack('<Q',h[72:80]);n,es,ec=struct.unpack('<III',h[80:92])
    return dict(ok=ok,hs=hs,my=my,alt=alt,el=el,n=n,es=es,ec=ec)
def entries(buf,off,H): return buf[off:off+H['n']*H['es']]
def name(e): return e[56:128].decode('utf-16le').rstrip('\0')
def bits(b): return dict(priority=b&3,active=b>>2&1,tries=b>>3&7,successful=b>>6&1,unbootable=b>>7)
def slot(ents,H):
    return {name(ents[i*H['es']:(i+1)*H['es']]):bits(ents[i*H['es']+54]) for i in range(H['n']) if name(ents[i*H['es']:(i+1)*H['es']]) in('boot_a','boot_b')}
