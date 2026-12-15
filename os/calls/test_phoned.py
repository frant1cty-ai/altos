#!/usr/bin/python3
# Tests altos-phoned against a simulated modem (QMI VOICE). Run: python3 test_phoned.py BINARY_DIR
import os, random, socket, struct, subprocess, sys, time
D = sys.argv[1]; B = D + '/phoned-test'; bad = 0
def ck(ok, name):
    global bad; print(('ok  ' if ok else 'FAIL') + ' ' + name); bad += not ok
src = os.path.dirname(os.path.abspath(__file__)) + '/altos-phoned.c'
fake = D + '/fakeaudio'
ringfake = D + '/fakering'
open(ringfake, 'w').write('#!/bin/sh\necho "ring $1" >> %s/ring.log\ntrap \'echo "ring stopped" >> %s/ring.log; exit 0\' TERM\nwhile :; do sleep 0.1; done\n' % (D, D)); os.chmod(ringfake, 0o755)
open(D + '/ui.conf', 'w').write('200 2 0 1 9\n')
open(fake, 'w').write('#!/bin/sh\necho "$*" >> %s/audio.log\n[ "$1" = mute ] && exit 0\ntrap \'echo stopped >> %s/audio.log; exit 0\' TERM\nwhile :; do sleep 0.1; done\n' % (D, D)); os.chmod(fake, 0o755)
for f in ('audio.log', 'calls', 'missed', 'ring.log'):
    try: os.unlink(D + '/' + f)
    except FileNotFoundError: pass
subprocess.check_call(['gcc', '-O1', '-g', '-Wall', '-Wno-misleading-indentation', '-fsanitize=address,undefined', '-DTEST_FD=3', '-DTEST_PORT=1',
    '-DSOCK_PATH="%s/sock"' % D, '-DLOG_FILE="%s/calls"' % D, '-DMISSED_FILE="%s/missed"' % D, '-DAUDIO_CMD="%s"' % fake, '-DRING_CMD="%s"' % ringfake, '-DUI_FILE="%s/ui.conf"' % D, '-o', B, src])
m, theirs = socket.socketpair(socket.AF_UNIX, socket.SOCK_DGRAM)
fd = theirs.fileno()
p = subprocess.Popen([B], pass_fds=sorted({fd, 3}), preexec_fn=(lambda: os.dup2(fd, 3)) if fd != 3 else None, stderr=open(D + '/phoned.err', 'w'))
m.settimeout(0.2)
import atexit; atexit.register(lambda: (p.poll() is None and p.kill(), subprocess.run(['pkill', '-x', 'fakeaudio']), subprocess.run(['pkill', '-x', 'fakering'])))

def tl(d):
    out, i = {}, 7
    while i + 3 <= len(d):
        t, l = struct.unpack('<BH', d[i:i + 3]); out[t] = d[i + 3:i + 3 + l]; i += 3 + l
    return out
def recv_req(secs=3):  # one request from the service: (txn, msgid, tlvs)
    end = time.time() + secs
    while time.time() < end:
        try: d = m.recv(4096)
        except socket.timeout: continue
        if d[0] == 0: return struct.unpack('<H', d[1:3])[0], struct.unpack('<H', d[3:5])[0], tl(d)
    return None
def resp(txn, mid, err=0, extra=b''):
    body = struct.pack('<BHHH', 2, 4, 1 if err else 0, err) + extra
    m.send(struct.pack('<BHHH', 2, txn, mid, len(body)) + body)
def calltlv(t, calls):  # calls: (id, state, dir, mode)
    v = bytes([len(calls)]) + b''.join(bytes([i, s, 0, d, md, 0, 0]) for i, s, d, md in calls)
    return struct.pack('<BH', t, len(v)) + v
def numtlv(t, nums):
    v = bytes([len(nums)]) + b''.join(bytes([i, 0, len(n)]) + n for i, n in nums)
    return struct.pack('<BH', t, len(v)) + v
state = {'calls': [], 'nums': []}
def ind(calls, nums=()):
    state['calls'], state['nums'] = list(calls), list(nums)
    body = calltlv(1, calls) + (numtlv(0x10, nums) if nums else b'')
    m.send(struct.pack('<BHHH', 4, 0, 0x2e, len(body)) + body)
def serve(secs=1.0, expect=None):  # answer polls with the current calls; return requests of type expect
    got, end = [], time.time() + secs
    while time.time() < end:
        r = recv_req(0.1)
        if not r: continue
        txn, mid, t = r
        if mid == 0x2f: resp(txn, mid, 0, calltlv(0x10, state['calls']) + (numtlv(0x11, state['nums']) if state['nums'] else b''))
        elif mid == 0x03: resp(txn, mid)
        else: got.append(r)
        if expect is not None and any(g[1] == expect for g in got): break
    return got

# start: registers for call events, then asks for the call list
r = recv_req(); ck(r and r[1] == 0x03 and r[2].get(0x13) == b'\x01', 'registers for call notifications'); resp(r[0], 0x03)
serve(1)
c = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET); c.settimeout(2)
for _ in range(30):
    try: c.connect(D + '/sock'); break
    except OSError: time.sleep(0.1)
def snap(secs=2):
    end, last = time.time() + secs, None
    while time.time() < end:
        serve(0.05)
        try: last = c.recv(2048).decode()
        except socket.timeout: pass
        except BlockingIOError: pass
        if last: return last
    return last
def cmd(s): c.send(s.encode())
def drain():
    c.settimeout(0.05)
    try:
        while True: c.recv(2048)
    except (socket.timeout, BlockingIOError): pass
    c.settimeout(2)
s = snap(); ck(s and s.startswith('P 0 0'), 'client gets the state on connect')
ck(oct(os.stat(D + '/sock').st_mode & 0o777) == '0o600', 'socket is root-only (0600)')

# emergency and invalid numbers never reach the modem
for n in ('911', '112', '988', '+1911', '6041', '604555123456789012', '60455512a4', '*67604555'):
    drain(); cmd('DIAL ' + n); got = serve(0.6); e = snap(1)
    ck(not any(g[1] == 0x20 for g in got) and e and e.startswith('E '), 'refused, nothing dialled: ' + n)

# outgoing call
drain(); cmd('DIAL 6045551234'); got = serve(2, 0x20)
d = [g for g in got if g[1] == 0x20]; ck(d and d[0][2].get(1) == b'6045551234', 'dial sends the number')
if d: resp(d[0][0], 0x20, 0, struct.pack('<BHB', 0x10, 1, 1))
state['calls'] = [(1, 1, 1, 3)]; state['nums'] = [(1, b'6045551234')]
s = snap(); ck(s and 'C 1 1 1 3 -1 6045551234' in s, 'outgoing call reported')
cmd('DIAL 6045559999'); e = snap(1); serve(0.5)
ck(e and 'already a call' in e, 'second call refused while one is active')
ind([(1, 5, 1, 3)], [(1, b'6045551234')]); serve(0.5); ind([(1, 3, 1, 3)], [(1, b'6045551234')]); serve(1.5)
log = open(D + '/audio.log').read() if os.path.exists(D + '/audio.log') else ''
ck('mic' in log, 'connected: call audio switched on')
cmd('MUTE on'); serve(0.5); log = open(D + '/audio.log').read(); ck('mute on' in log, 'mute switches the microphone off')
drain(); cmd('END'); got = serve(2, 0x21); e = [g for g in got if g[1] == 0x21]
ck(e and e[0][2].get(1) == b'\x01', 'end sends the call id')
if e: resp(e[0][0], 0x21)
ind([(1, 9, 1, 3)], [(1, b'6045551234')]); state['calls'] = []; state['nums'] = []; serve(1.5)
log = open(D + '/audio.log').read(); ck(log.strip().endswith('stopped'), 'ended: call audio switched off')
cl = open(D + '/calls').read() if os.path.exists(D + '/calls') else ''; ck(' out 1 ' in cl and '6045551234' in cl, 'call logged')

# incoming, declined -> missed; number from the network is cleaned
drain(); ind([(2, 2, 2, 3)], [(2, b'+1604\x1b[31m555\n0000;rm')]); s = snap()
ck(s and 'C 2 2 2 3 -1 +1604315550000\n' in s, 'incoming call reported, number cleaned of anything but digits, + * #')
time.sleep(0.5); rl = open(D + '/ring.log').read() if os.path.exists(D + '/ring.log') else ''
ck(rl.strip() == 'ring 9', 'incoming call rings, at the saved volume level')
drain(); cmd('ANSWER 7'); e = snap(1)
while e and e.startswith('P '): e = snap(1)
ck(e and 'No such call' in e, 'answering a call that does not exist is refused')
drain(); cmd('END 2'); got = serve(2, 0x21); e = [g for g in got if g[1] == 0x21]
if e: resp(e[0][0], 0x21)
ind([]); state['calls'] = []; serve(1); s = snap()
ck(open(D + '/missed').read().strip() == '1', 'unanswered incoming call counts as missed')
ck(open(D + '/ring.log').read().strip().endswith('ring stopped'), 'declined: ringing stops')
cmd('SEEN'); serve(0.5); s = snap(); ck(open(D + '/missed').read().strip() == '0', 'seen clears missed')

# incoming, silenced with a volume button, then answered
open(D + '/ring.log', 'w').close()
ind([(3, 2, 2, 3)], [(3, b'6045550001')]); state['calls'] = [(3, 2, 2, 3)]; serve(0.8)
cmd('SILENCE'); serve(0.8); ck(open(D + '/ring.log').read().strip().endswith('ring stopped'), 'silence stops the ringing')
ind([(3, 2, 2, 3)], [(3, b'6045550001')]); serve(0.8); ck(open(D + '/ring.log').read().count('ring 9') == 1, 'and it stays silent for that call')
drain(); cmd('ANSWER'); got = serve(2, 0x22); a = [g for g in got if g[1] == 0x22]
ck(a and a[0][2].get(1) == b'\x03', 'answer sends the call id')
if a: resp(a[0][0], 0x22)
ind([(3, 3, 2, 3)], [(3, b'6045550001')]); state['calls'] = [(3, 3, 2, 3)]; serve(1.5)
open(D + '/ring.log', 'w').close(); ind([(3, 3, 2, 3), (4, 7, 2, 3)], [(3, b'6045550001'), (4, b'6045550002')]); serve(0.8)
ck('ring' not in open(D + '/ring.log').read(), 'a second call waiting does not ring over a call')
ind([(3, 3, 2, 3)], [(3, b'6045550001')]); serve(0.5)
ind([]); state['calls'] = []; serve(1.5)
ck(open(D + '/missed').read().strip() == '1', 'answered call is not missed (only the unanswered waiting call is)')

# the sound mode from Settings (ui.conf, 7th field): vibrate rings at level 0 (only buzzes), silent does not ring at all
for mode, want, what in ((1, 'ring 0', 'vibrate: the ringer only buzzes'), (2, None, 'silent: no ringer at all'), (0, 'ring 9', 'ring: back to the saved level')):
    open(D + '/ui.conf', 'w').write('200 2 0 1 9 1 %d\n' % mode); open(D + '/ring.log', 'w').close()
    ind([(5, 2, 2, 3)], [(5, b'6045550003')]); state['calls'] = [(5, 2, 2, 3)]; serve(0.8); rl = open(D + '/ring.log').read()
    ck(rl.startswith(want + '\n') if want else 'ring' not in rl, what)
    ind([]); state['calls'] = []; serve(1)
open(D + '/ui.conf', 'w').write('200 2 0 1 9\n')

# hostile modem data: truncated and oversized TLVs, garbage indications
rnd = random.Random(3); m.settimeout(10)
ST = [0, 1, 4, 5, 7, 8, 9, 10, 11, 200]
t0 = time.time()
for i in range(1000):
    kind = rnd.randrange(4)
    if kind == 0: body = bytes(rnd.randrange(256) for _ in range(rnd.randrange(40)))
    elif kind == 1: body = struct.pack('<BH', 1, 200) + bytes([9, 1, 2])
    elif kind == 2: body = calltlv(1, [(rnd.randrange(256), rnd.choice(ST) if i % 100 else 3, 2, 3)]) + struct.pack('<BH', 0x10, 10) + bytes([1, 5, 0, 250, 0, 0])
    else: body = calltlv(1, [(k, rnd.choice(ST), 2, 3) for k in range(rnd.randrange(12))])
    m.send(struct.pack('<BHHH', 4, 0, 0x2e, len(body)) + body)
    if i % 50 == 0: serve(0.02)
    if i % 250 == 0: print('   fuzz %d, %.0f s' % (i, time.time() - t0), flush=True)
m.settimeout(0.2); ind([]); state['calls'] = []; serve(2)
ck(p.poll() is None, '1000 malformed modem messages: still running')
drain(); cmd('LIST'); s = snap(); ck(s and s.startswith('P '), 'and still answering')
p.terminate(); p.wait(5)
err = open(D + '/phoned.err').read(); ck('ERROR' not in err and 'runtime error' not in err, 'no memory or undefined-behaviour errors')
print('phoned tests failed=%d' % bad); sys.exit(bad != 0)
