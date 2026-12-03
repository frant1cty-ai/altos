#!/usr/bin/python3
# dialtest.py PORT NUMBER [SECONDS] [STATEFILE] : place one outgoing test call over QMI VOICE, report its states,
# write the current state to STATEFILE, hang up after at most SECONDS (default 40, at most 120).
# No call audio is routed (the microphone is never opened). Refuses emergency and short numbers.
import socket, struct, sys, time

EMERGENCY = {'911', '112', '999', '000', '08', '110', '118', '119', '100', '101', '102', '103', '933', '988', '311', '211', '411', '611', '811'}
STATES = {1: 'origination', 2: 'incoming', 3: 'conversation', 4: 'cc in progress', 5: 'alerting (ringing the other phone)', 6: 'hold',
          7: 'waiting', 8: 'disconnecting', 9: 'ended', 10: 'setup'}
MODE = {1: 'CDMA', 2: 'GSM', 3: 'UMTS', 5: 'LTE (VoLTE)', 6: 'TD-SCDMA', 0xb: 'WLAN'}

def ok_number(n):
    d = n.lstrip('+')
    if not d.isdigit() or len(d) < 10 or len(d) > 15: return False
    for e in EMERGENCY:
        if d == e or d.endswith(e) and len(d) <= len(e) + 1: return False
    return True

def q(s, port, mid, tlvs=b'', tid=[1]):
    tid[0] += 1
    s.sendto(struct.pack('<BHHH', 0, tid[0], mid, len(tlvs)) + tlvs, (0, port))
    end = time.time() + 5
    while time.time() < end:
        try: d = s.recv(8192)
        except socket.timeout: break
        if d[0] == 2 and struct.unpack('<H', d[1:3])[0] == tid[0]:
            out, i = {}, 7
            while i + 3 <= len(d):
                t, l = struct.unpack('<BH', d[i:i + 3]); out[t] = d[i + 3:i + 3 + l]; i += 3 + l
            return out
    return None

def result(r): return 'no answer' if r is None else ('ok' if struct.unpack('<HH', r[2])[0] == 0 else 'error 0x%x' % struct.unpack('<HH', r[2])[1])

def calls(s, port):
    r = q(s, port, 0x2f)
    if not r or 0x10 not in r: return []
    v, n, out = r[0x10], r[0x10][0], []
    for k in range(n):
        cid, st, typ, direction, mode = v[1 + k * 7:1 + k * 7 + 5]; out.append((cid, st, mode))
    return out

port, number = int(sys.argv[1]), sys.argv[2]
limit = min(120, int(sys.argv[3])) if len(sys.argv) > 3 else 40; sf = sys.argv[4] if len(sys.argv) > 4 else None
def mark(t):
    if sf: open(sf + '.new', 'w').write(t + '\n'); __import__('os').replace(sf + '.new', sf)
if not ok_number(number): sys.exit('refused: not a full 10-15 digit number, or an emergency/service number')
s = socket.socket(42, socket.SOCK_DGRAM); s.settimeout(1)
r = q(s, port, 0x20, struct.pack('<BH', 1, len(number)) + number.encode())
print('dial:', result(r))
if not r or 0x10 not in r: sys.exit(1)
cid = r[0x10][0]; last = None; start = time.time()
try:
    while time.time() - start < limit:
        c = [x for x in calls(s, port) if x[0] == cid]
        if not c: print('%4.1fs call gone' % (time.time() - start)); break
        st = (STATES.get(c[0][1], c[0][1]), MODE.get(c[0][2], c[0][2]))
        if st != last: print('%4.1fs %s, over %s' % (time.time() - start, *st), flush=True); last = st; mark(st[0])
        if c[0][1] == 9: break
        time.sleep(0.5)
finally:
    if any(x[0] == cid and x[1] not in (9,) for x in calls(s, port)):
        print('hang up:', result(q(s, port, 0x21, struct.pack('<BHB', 1, 1, cid))))
    mark('ended'); time.sleep(1); print('calls left:', [x for x in calls(s, port) if x[1] != 9])
