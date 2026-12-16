#!/usr/bin/env python3
"""test_gps.py DIR : build altos-gps natively with a fake modem (a local socket instead of QRTR; ASan/UBSan) and check
what it asks the location service and what it tells altos-term: fixes, satellites, the engine lock, refusals, hostile
messages, and that the session is always stopped. Nothing touches a real modem."""
import os, socket, struct, subprocess, sys, time, select, signal, shutil, random
here = os.path.dirname(os.path.abspath(__file__)); D = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else '/tmp/gtest')
shutil.rmtree(D, ignore_errors=True); os.makedirs(D); fails = 0; B = D + '/gps'; SOCK = D + '/gps.sock'
def ck(n, ok):
    global fails
    print(('ok   ' if ok else 'FAIL ') + n); fails += not ok
r = subprocess.run(['gcc', '-O1', '-g', '-Wall', '-Wextra', '-Wno-misleading-indentation', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-DTEST_SOCK', '-o', B, here + '/altos-gps.c'], capture_output=True, text=True)
ck('builds without warnings', r.returncode == 0 and 'warning' not in r.stderr)
if r.returncode: print(r.stderr); sys.exit(1)
def tl(t, v): return struct.pack('<BH', t, len(v)) + v
def msg(kind, txn, mid, body=b''): return struct.pack('<BHHH', kind, txn, mid, len(body)) + body
def resp(txn, mid, res=0, err=0): return msg(2, txn, mid, tl(2, struct.pack('<HH', res, err)))
def pos(st, la=None, lo=None, hu=None):
    b = tl(1, struct.pack('<I', st)) + tl(2, b'\x01')
    if la is not None: b += tl(0x10, struct.pack('<d', la))
    if lo is not None: b += tl(0x11, struct.pack('<d', lo))
    if hu is not None: b += tl(0x12, struct.pack('<f', hu))
    return msg(4, 0, 0x24, b)
def nm(s): return msg(4, 0, 0x26, tl(1, s.encode()))
class Run:
    def __init__(s, lock=1, start_res=0, reg_res=0):
        if os.path.exists(SOCK): os.unlink(SOCK)
        s.l = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET); s.l.bind(SOCK); s.l.listen(1)
        s.p = subprocess.Popen([B], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=open(D + '/err.log', 'ab'), env=dict(os.environ, GPS_SOCK=SOCK))
        s.l.settimeout(5); s.c, _ = s.l.accept(); s.c.settimeout(0.2); s.seen = []; s.out = b''; s.lock, s.start_res, s.reg_res = lock, start_res, reg_res
    def pump(s, secs=0.5):
        end = time.time() + secs
        while time.time() < end:
            try: m = s.c.recv(4096)
            except socket.timeout: m = None
            except OSError: m = None
            if m:
                k, txn, mid, n = struct.unpack('<BHHH', m[:7]); s.seen.append((mid, m[7:]))
                if mid == 0x3B: s.c.send(resp(txn, mid)); s.c.send(msg(4, 0, 0x3B, tl(1, struct.pack('<I', 0)) + tl(0x10, struct.pack('<I', s.lock))))
                elif mid == 0x21: s.c.send(resp(txn, mid, s.reg_res, 0 if not s.reg_res else 0x47))
                elif mid == 0x22: s.c.send(resp(txn, mid, s.start_res, 0 if not s.start_res else 0x46))
                elif mid == 0x23: s.c.send(resp(txn, mid))
            while select.select([s.p.stdout], [], [], 0)[0]:
                k = os.read(s.p.stdout.fileno(), 4096)
                if not k: break
                s.out += k
            if s.p.poll() is not None and not m: break
    def send(s, m): s.c.send(m)
    def lines(s): return s.out.decode(errors='replace').splitlines()
    def end(s, how='term'):
        if how == 'term': s.p.send_signal(signal.SIGTERM)
        elif how == 'eof': s.p.stdin.close()
        s.pump(3); rc = s.p.wait(5); s.c.close(); s.l.close(); return rc
    def ids(s): return [m for m, _ in s.seen]
g = Run(); g.pump(1)
ck('it reads the engine lock first and never sets it', g.ids()[:1] == [0x3B] and 0x3A not in g.ids())
st = [b for m, b in g.seen if m == 0x22]
ck('it registers for positions and NMEA, then starts one periodic session', 0x21 in g.ids() and st and st[0][:4] == b'\x01\x01\x00\x01' and b'\x10\x04\x00\x01\x00\x00\x00' in st[0])
g.send(nm('$GPGSV,3,1,11,02,45,123,30*7A')); g.send(nm('$GPGSV,3,2,11,05,20,050,22*70')); g.send(nm('$GPGGA,000001.00,,,,,0,00,,,M,,M,,*00')); g.pump(0.5)
ck('satellites in view are reported', 'S 11 0' in g.lines())
g.send(pos(1)); g.pump(6); ck('no fix yet: it says it is waiting', 'W' in g.lines() and not any(l.startswith('F') for l in g.lines()))
g.send(nm('$GPGGA,000002.00,4916.4,N,12307.1,W,1,07,1.0,10.0,M,,M,,*00')); g.send(pos(0, 49.273457, -123.118, 8.5)); g.pump(0.5)
f = [l for l in g.lines() if l.startswith('F ')]
ck('a fix is passed on with full precision', f and f[-1] == 'F 49.2734570 -123.1180000 8' and 'S 11 7' in g.lines())
n0 = len([l for l in g.lines() if l.startswith('F')])
for bad in [pos(0, float('nan'), 1.0, 5.0), pos(0, 91.0, 0.0, 5.0), pos(0, 0.0, 181.0, 5.0), pos(0, 1.0, 1.0, -1.0), pos(0, 1.0, 1.0, float('inf')), pos(2, 1.0, 1.0, 5.0), pos(0, 1.0), msg(4, 0, 0x24, b'\x10\x08\x00' + b'\x00' * 4)]:
    g.send(bad)
random.seed(3)
for i in range(300): g.send(bytes(random.randrange(256) for _ in range(random.randrange(1, 200))))
for i in range(50): g.send(msg(4, 0, random.choice([0x24, 0x26, 0x3B]), bytes(random.randrange(256) for _ in range(random.randrange(0, 120)))))
g.send(nm('$GPGSV,1,1,' + '9' * 300)); g.pump(1)
ck('impossible or broken positions and junk never become a fix', len([l for l in g.lines() if l.startswith('F')]) == n0 and g.p.poll() is None)
rc = g.end('term'); ids = g.ids()
ck('on SIGTERM it stops the session and unregisters', 0x23 in ids and ids[-1] == 0x21 and [b for m, b in g.seen if m == 0x21][-1][3:] == b'\x00' * 8 and rc == 0)
g = Run(); g.pump(1); rc = g.end('eof'); ck('when altos-term goes away it stops the session too', 0x23 in g.ids() and rc == 0)
g = Run(lock=2); g.pump(2); rc = g.end('none'); ck('an engine locked for phone-started fixes: it says so and stops, lock untouched', 'X locked' in g.lines() and 0x3A not in g.ids() and rc == 1)
g = Run(start_res=1); g.pump(2); rc = g.end('none'); ck('a refused start is reported and it ends', 'X refused' in g.lines() and rc == 1 and 0x23 not in g.ids())
g = Run(); g.pump(1); g.send(pos(7)); g.pump(2); rc = g.end('none'); ck('"engine locked" during a session ends it with a stop', 'X locked' in g.lines() and 0x23 in g.ids())
err = open(D + '/err.log').read(); ck('no sanitizer report', 'Sanitizer' not in err and 'runtime error' not in err)
print('gps checks failed=%d' % fails); sys.exit(fails != 0)
