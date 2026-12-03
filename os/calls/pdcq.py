#!/usr/bin/python3
# pdcq.py PDC_PORT : read-only. Which carrier profile (MBN) is active and pending, and its description.
import socket, struct, sys, time
port = int(sys.argv[1]); s = socket.socket(42, socket.SOCK_DGRAM); s.settimeout(1); tid = [10]
def send(mid, tlvs=b''):
    tid[0] += 1; s.sendto(struct.pack('<BHHH', 0, tid[0], mid, len(tlvs)) + tlvs, (0, port)); return tid[0]
def tl(d):
    out, i = {}, 7
    while i + 3 <= len(d):
        t, l = struct.unpack('<BH', d[i:i + 3]); out[t] = d[i + 3:i + 3 + l]; i += 3 + l
    return out
def wait(mid, kinds=(2, 4), secs=5):
    end = time.time() + secs
    while time.time() < end:
        try: d = s.recv(65536)
        except socket.timeout: continue
        if d[0] in kinds and struct.unpack('<H', d[3:5])[0] == mid: return d[0], tl(d)
    return None, None
send(0x20, struct.pack('<BHB', 0x10, 1, 1)); print('register:', wait(0x20)[1].get(2, b'').hex())
for typ, name in ((1, 'software (carrier)'), (0, 'platform (hardware)')):
    send(0x22, struct.pack('<BHI', 1, 4, typ)); _, r = wait(0x22, (2,)); k, ind = wait(0x22, (4,))
    print(name, 'response', r.get(2, b'').hex() if r else None, 'indication', {hex(t): v.hex() for t, v in (ind or {}).items()})
    for tag, label in ((0x11, 'active'), (0x12, 'pending')):
        if ind and tag in ind:
            cid = ind[tag][1:1 + ind[tag][0]]
            send(0x28, struct.pack('<BHIB', 1, 5 + len(cid), typ, len(cid)) + cid); _, r2 = wait(0x28, (2,)); k2, i2 = wait(0x28, (4,))
            desc = i2.get(0x12, b'') if i2 else b''
            print('  %s id %s: %s' % (label, cid.hex(), desc[1:].decode(errors='replace') if desc else '(no description)'))
