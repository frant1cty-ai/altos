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
open(fake, 'w').write('#!/bin/sh\necho "$*" >> %s/audio.log\n[ "$1" = mute ] && exit 0\ncase "$*" in *speaker*) [ -e %s/spkfail ] && exit 1;; esac\ntrap \'echo stopped >> %s/audio.log; exit 0\' TERM\nwhile :; do sleep 0.1; done\n' % (D, D, D)); os.chmod(fake, 0o755)
for f in ('audio.log', 'calls', 'missed', 'ring.log', 'spkfail'):
    try: os.unlink(D + '/' + f)
    except FileNotFoundError: pass
subprocess.check_call(['gcc', '-O1', '-g', '-Wall', '-Wno-misleading-indentation', '-fsanitize=address,undefined', '-DTEST_FD=3', '-DTEST_NAS_FD=4', '-DSIG_EVERY=1', '-DTEST_PORT=1',
    '-DSOCK_PATH="%s/sock"' % D, '-DLOG_FILE="%s/calls"' % D, '-DMISSED_FILE="%s/missed"' % D, '-DAUDIO_CMD="%s"' % fake, '-DRING_CMD="%s"' % ringfake, '-DUI_FILE="%s/ui.conf"' % D, '-o', B, src])
m, theirs = socket.socketpair(socket.AF_UNIX, socket.SOCK_DGRAM)
nas, nastheirs = socket.socketpair(socket.AF_UNIX, socket.SOCK_DGRAM)  # the modem's network service (signal)
# the service sees the voice socket as fd 3 and the network one as fd 4 (dup'd high first so neither clobbers the other)
os.dup2(theirs.fileno(), 103); os.dup2(nastheirs.fileno(), 104)
def kidfds(): os.dup2(103, 3); os.dup2(104, 4)
p = subprocess.Popen([B], pass_fds=(3, 4, 103, 104), preexec_fn=kidfds, stderr=open(D + '/phoned.err', 'w'))
os.close(103); os.close(104)
# a stand-in network service: answers each GET_SIG_INFO (0x4f) from nasmode, in its own thread
import threading
nasmode = {'reply': None, 'asks': 0}
def nasloop():
    nas.settimeout(0.2)
    while True:
        try: d = nas.recv(4096)
        except socket.timeout: continue
        except OSError: return
        if len(d) < 7 or d[0] != 0: continue
        txn, mid = struct.unpack('<HH', d[1:5]); nasmode['asks'] += 1
        r = nasmode['reply']
        if r is None or mid != 0x4f: continue
        err, extra = r
        body = struct.pack('<BHHH', 2, 4, 1 if err else 0, err) + extra
        try: nas.send(struct.pack('<BHHH', 2, txn, 0x4f, len(body)) + body)
        except OSError: return
threading.Thread(target=nasloop, daemon=True).start()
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
drain(); cmd('DTMF 5'); got = serve(0.6); e = snap(1)
while e and e.startswith('P '): e = snap(1)
ck(not any(g[1] == 0x29 for g in got) and e and 'No connected call' in e, 'key tone while still dialling is refused'); serve(0.3); drain()
cmd('DIAL 6045559999'); e = snap(1); serve(0.5)
ck(e and 'already a call' in e, 'second call refused while one is active')
ind([(1, 5, 1, 3)], [(1, b'6045551234')]); serve(0.5); ind([(1, 3, 1, 3)], [(1, b'6045551234')]); serve(1.5)
log = open(D + '/audio.log').read() if os.path.exists(D + '/audio.log') else ''
ck('mic' in log, 'connected: call audio switched on')
cmd('MUTE on'); serve(0.5); log = open(D + '/audio.log').read(); ck('mute on' in log, 'mute switches the microphone off')
def starts(): return [l for l in open(D + '/audio.log').read().splitlines() if l.startswith('mic')]
def lastp():  # the newest P line the service sent
    drain(); cmd('LIST'); s = snap(); return s.split('\n')[0] if s else ''
n0 = len(starts()); cmd('SPEAKER on'); serve(1)
st = starts(); ck(len(st) == n0 + 1 and st[-1] == 'mic speaker muted', 'speaker on: call audio restarted on the speaker, still muted')
ck(open(D + '/audio.log').read().count('stopped') >= 1, 'speaker on: the earpiece audio was stopped first')
ck(lastp() == 'P 0 1 1', 'speaker on is reported (P missed muted speaker)')
cmd('SPEAKER on'); serve(0.5); ck(len(starts()) == n0 + 1, 'speaker on twice: no second restart')
cmd('MUTE off'); serve(0.5); cmd('SPEAKER off'); serve(1)
st = starts(); ck(st[-1] == 'mic', 'speaker off: back on the earpiece, unmuted as set')
ck(lastp() == 'P 0 0 0', 'speaker off is reported')
open(D + '/spkfail', 'w').close(); cmd('SPEAKER on'); serve(2.5)
st = starts(); ck(st[-1] == 'mic', 'speaker route fails: falls back to the earpiece')
ck(lastp() == 'P 0 0 0', 'and reports the earpiece')
os.unlink(D + '/spkfail'); cmd('SPEAKER on'); serve(1); ck(starts()[-1] == 'mic speaker', 'speaker on again after a failure')
# key tones (DTMF) in the connected call: start, then stop 160 ms later, for the right call
def dtmf(k):
    drain(); cmd('DTMF ' + k); got = serve(2, 0x29); st = [g for g in got if g[1] == 0x29]
    if not st: return None, None, 0
    t0 = time.time(); resp(st[0][0], 0x29); got = serve(2, 0x2a); sp = [g for g in got if g[1] == 0x2a]
    if sp: resp(sp[0][0], 0x2a)
    return st[0], sp[0] if sp else None, time.time() - t0
for k in ('5', '#', '*', '0'):
    a, b, dt = dtmf(k)
    ck(a and a[2].get(1) == b'\x01' + k.encode() and b and b[2].get(1) == b'\x01' and 0.1 < dt < 1.5, 'key tone ' + k + ': started for call 1, stopped after a short press')
for bk in ('A', '55', ';', 'x'):
    drain(); cmd('DTMF ' + bk); got = serve(0.6); e = snap(1)
    while e and e.startswith('P '): e = snap(1)
    ck(not any(g[1] in (0x29, 0x2a) for g in got) and e and e.startswith('E '), 'not a key, nothing sent: ' + bk)
drain(); cmd('DTMF 7'); got = serve(2, 0x29); st = [g for g in got if g[1] == 0x29]
if st: resp(st[0][0], 0x29, 0x46)
got = serve(0.6); e = snap(1)
while e and e.startswith('P '): e = snap(1)
ck(st and e and 'Key tone failed' in e and not any(g[1] == 0x2a for g in got), 'modem refuses a key tone: reported, no stop sent')
drain(); cmd('END'); got = serve(2, 0x21); e = [g for g in got if g[1] == 0x21]
ck(e and e[0][2].get(1) == b'\x01', 'end sends the call id')
if e: resp(e[0][0], 0x21)
ind([(1, 9, 1, 3)], [(1, b'6045551234')]); state['calls'] = []; state['nums'] = []; serve(1.5)
log = open(D + '/audio.log').read(); ck(log.strip().endswith('stopped'), 'ended: call audio switched off')
ck(lastp().startswith('P 0 ') and lastp().endswith(' 0'), 'ended: speaker resets, the next call starts on the earpiece')
drain(); cmd('SPEAKER on'); e = snap(1); ck(e and e.startswith('E ') and 'No call' in e, 'speaker without a call is refused')
drain(); cmd('DTMF 5'); got = serve(0.6); e = snap(1)
while e and e.startswith('P '): e = snap(1)
ck(not any(g[1] == 0x29 for g in got) and e and 'No connected call' in e, 'key tone without a connected call is refused')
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

# signal: the network service is asked every SIG_EVERY s and the bars reach clients as "S BARS RAT"
def sigwait(want, secs=8):
    end, last = time.time() + secs, None
    while time.time() < end:
        drain(); cmd('LIST'); s = snap(0.6)
        if s and s.startswith('P '):
            last = [l for l in s.split('\n') if l.startswith('S ')]
            if last and last[0] == want: return True
    print('   last signal line:', last); return False
def lte(rsrp, rssi=-60): return struct.pack('<BHbbhh', 0x14, 6, rssi, -10, rsrp, 50)
ck(nasmode['asks'] > 0, 'asks the network service for the signal')
nasmode['reply'] = (0, lte(-100)); ck(sigwait('S 2 LTE'), 'LTE at -100 dBm RSRP: 2 bars')
nasmode['reply'] = (0, lte(-80)); ck(sigwait('S 4 LTE'), 'LTE at -80 dBm: 4 bars')
nasmode['reply'] = (0, lte(-118)); ck(sigwait('S 0 LTE'), 'LTE at -118 dBm: 0 bars, still LTE')
nasmode['reply'] = (0, struct.pack('<BHbh', 0x13, 3, -95, -8)); ck(sigwait('S 3 3G'), '3G (WCDMA) at -95 dBm RSSI: 3 bars')
nasmode['reply'] = (0, struct.pack('<BHb', 0x12, 1, -105)); ck(sigwait('S 1 2G'), '2G (GSM) at -105 dBm: 1 bar')
nasmode['reply'] = (0, lte(-100) + struct.pack('<BHbh', 0x13, 3, -60, -2)); ck(sigwait('S 2 LTE'), 'LTE is preferred over 3G when both are given')
nasmode['reply'] = (0, lte(0x7fff)); ck(sigwait('S 0 -'), 'impossible values: no service, not a full meter')
nasmode['reply'] = (0x4a, b''); ck(sigwait('S 0 -'), 'no signal information (error): no service')
nasmode['reply'] = (0, lte(-90)); ck(sigwait('S 3 LTE'), 'and back')
nasmode['reply'] = (0, struct.pack('<BH', 0x14, 60) + b'\x01'); ck(sigwait('S 0 -'), 'truncated TLV: no service')
nasmode['reply'] = None; ck(sigwait('S -1 -', 25), 'network service stops answering: unknown')
nasmode['reply'] = (0, lte(-100)); ck(sigwait('S 2 LTE', 10), 'answers again: back')
# a call still works while the signal is polled
drain(); ind([(6, 2, 2, 3)], [(6, b'6045550004')]); state['calls'] = [(6, 2, 2, 3)]; s = snap()
ck(s and 'C 6 2 2 3 -1 6045550004' in s and '\nS 2 LTE\n' in s, 'call and signal in one report')
ind([]); state['calls'] = []; serve(1)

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
rnd = random.Random(5)
for i in range(25):  # hostile signal answers
    ex = bytes(rnd.randrange(256) for _ in range(rnd.randrange(30)))
    if i % 2: ex = struct.pack('<BH', rnd.choice([0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x17]), rnd.randrange(8)) + ex
    nasmode['reply'] = (rnd.choice([0, 0, 0x4a]), ex); drain(); cmd('LIST'); serve(1.2)
nasmode['reply'] = (0, lte(-100))
ck(p.poll() is None, '1000 malformed modem messages: still running')
drain(); cmd('LIST'); s = snap(); ck(s and s.startswith('P '), 'and still answering')
p.terminate(); p.wait(5)
err = open(D + '/phoned.err').read(); ck('ERROR' not in err and 'runtime error' not in err, 'no memory or undefined-behaviour errors')
print('phoned tests failed=%d' % bad); sys.exit(bad != 0)
