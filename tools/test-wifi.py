import pty,os,time,select,subprocess
pid,fd=pty.fork()
if pid==0: os.execvp('sh',['sh','tools/wifi.sh'])
out=b'';sent=0;t=time.time()
while time.time()-t<70:
    r,_,_=select.select([fd],[],[],1)
    if r:
        try: d=os.read(fd,4096)
        except OSError: break
        if not d: break
        out+=d
    if sent==0 and b'Network name:' in out: time.sleep(.5);os.write(fd,b'altos-no-such-net\n');sent=1
    elif sent==1 and b'then Enter:' in out: time.sleep(2);os.write(fd,b'dummy-pass-123\n');sent=2
o=out.decode(errors='replace');k=o.find('Network name:');print(o[k:]);print('password echoed:','dummy-pass-123' in o)
