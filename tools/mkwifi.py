"""Collect stock Wi-Fi helper binaries + library closure from vendor_b/system_b images into a new dir (run from build/stockfs)."""
import subprocess as sp,os,re,sys
out=sys.argv[1]
def dbg(img,c): return sp.run(['debugfs','-R',c,img],capture_output=True).stdout
def ls(img,d): return {l.split('/')[5] for l in dbg(img,f'ls -p {d}').decode(errors='ignore').splitlines() if l.startswith('/') and len(l.split('/'))>6}
S,V='system_b.img','vendor_b.img'
dirs=[(S,'/system/lib64/bootstrap','/system/lib64'),(V,'/lib64','/vendor/lib64'),(S,'/system/lib64','/system/lib64'),(S,'/system/lib64/vndk-30','/system/lib64'),(S,'/system/lib64/vndk-sp-30','/system/lib64')]
for a in ls(S,'/system/apex'):
    if a.startswith('com.android.vndk'): dirs.append((S,f'/system/apex/{a}/lib64','/system/lib64'))
have=[(i,d,o,ls(i,d)) for i,d,o in dirs]
def dump(img,src,dst):
    p=out+dst;os.makedirs(os.path.dirname(p),exist_ok=True);sp.run(['debugfs','-R',f'dump {src} {p}',img],capture_output=True)
    if not(os.path.exists(p) and os.path.getsize(p)): print('EMPTY',src);return []
    os.chmod(p,0o755);return re.findall(r'NEEDED.*\[(.+?)\]',sp.run(['readelf','-d',p],capture_output=True,text=True).stdout)
todo=[]
dump(S,'/system/bin/bootstrap/linker64','/system/bin/linker64')
for b in ('qrtr-ns','qrtr-lookup','pd-mapper','tftp_server','cnss-daemon','rmt_storage'):
    if b!='rmt_storage': todo+=dump(V,'/bin/'+b,'/vendor/bin/'+b)
seen=set()
while todo:
    n=todo.pop()
    if n in seen: continue
    seen.add(n)
    for i,d,o,s in have:
        if n in s: todo+=dump(i,d+'/'+n,o+'/'+n);break
    else: print('MISSING',n)
sp.run(['debugfs','-R',f'rdump /rfs {out}/vendor',V],capture_output=True)
print(len(seen),'libs')
