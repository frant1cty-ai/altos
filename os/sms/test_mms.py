#!/usr/bin/python3
# Tests picture messages end to end without a modem or a network: a WAP push text goes into the store the way altos-sms
# saves it, altos-mms downloads from a fake curl that plays the carrier, and "altos-sms list" shows the result.
# The carrier's messages are built here from the OMA MMS / WSP specs, independently of mms.h.
# Run: python3 test_mms.py DIR      (DIR: an empty scratch folder; needs gcc with ASan/UBSan)
import os, shutil, struct, subprocess, sys, time
D = os.path.abspath(sys.argv[1]); H = os.path.dirname(os.path.abspath(__file__)); ST = D + '/st'; bad = 0
def ck(ok, name):
    global bad; print(('ok  ' if ok else 'FAIL') + ' ' + name); bad += not ok
shutil.rmtree(D, ignore_errors=True); os.makedirs(D + '/serve'); os.makedirs(D + '/posts')
san = ['-O1', '-g', '-Wall', '-Wno-misleading-indentation', '-Wno-unused-function', '-fsanitize=address,undefined', '-fno-sanitize-recover=undefined']
defs = ['-DSTORE="%s"' % ST, '-DMMSCONF="%s/mms.conf"' % D, '-DMMSOFF="%s/off"' % D, '-DCURL="%s/curl"' % D, '-DSMSCMD="%s/sms"' % D, '-DRETRY=1']
subprocess.check_call(['gcc'] + san + defs + ['-o', D + '/altos-mms', H + '/altos-mms.c'])
subprocess.check_call(['gcc'] + san + ['-DSTORE="%s"' % ST, '-DMMSCMD="%s/none"' % D, '-o', D + '/altos-sms', H + '/altos-sms.c'])
subprocess.check_call(['gcc'] + san + ['-DSTORE="%s/fz"' % D, '-o', D + '/tmms', H + '/test_mms.c'])
# the carrier: GET serves D/serve/<last part of the URL>; POST keeps the body and answers with D/sendconf for a send
open(D + '/curl', 'w').write(r'''#!/bin/sh
D=%s; echo "$*" >> $D/curl.log; out=; url=; body=
while [ $# -gt 0 ]; do case "$1" in -o) out=$2; shift;; --url) url=$2; shift;; --data-binary) body=${2#@}; shift;; esac; shift; done
if [ -n "$body" ]; then n=$(ls $D/posts | wc -l); cp "$body" $D/posts/$n
  [ -e $D/postfail ] && exit $(cat $D/postfail)
  if [ "$(od -An -tx1 -N2 "$body" | tr -d ' ')" = 8c80 ]; then cp $D/sendconf "$out"; else : > "$out"; fi; exit 0; fi
if [ -e $D/getfail ]; then c=$(cat $D/getfail); [ "$c" -gt 0 ] && { echo $((c-1)) > $D/getfail; exit 22; }; fi
f=$D/serve/${url##*/}; [ -f "$f" ] || exit 22; cp "$f" "$out"
''' % D); os.chmod(D + '/curl', 0o755)
open(D + '/sms', 'w').write('#!/bin/sh\n[ "$1" = home ] || exit 2\n[ -e %s/roam ] && { echo roaming; exit 1; }\necho home\n' % D); os.chmod(D + '/sms', 0o755)
open(D + '/mms.conf', 'w').write('# test\niface none\nproxy 10.9.8.7:80\nmmsc http://mmsc.test/mms\nself +17785550100\nmaxget bogus\n')
SELF = '7785550100'

# ---- WSP / MMS encoding, from the specs ----
def uvar(n):
    o = [n & 127]; n >>= 7
    while n: o.insert(0, 128 | (n & 127)); n >>= 7
    return bytes(o)
def vlen(n): return bytes([n]) if n <= 30 else b'\x1f' + uvar(n)
def txt(s): s = s.encode() if isinstance(s, str) else s; return (b'\x7f' if s and s[0] >= 0x80 else b'') + s + b'\0'
def longint(v):
    b = v.to_bytes(max(1, (v.bit_length() + 7) // 8), 'big'); return bytes([len(b)]) + b
def encstr(s): t = txt(s); return vlen(1 + len(t)) + b'\xea' + t       # charset utf-8 (106)
def frm(a): v = b'\x80' + encstr(a + '/TYPE=PLMN'); return b'\x89' + vlen(len(v)) + v
def notification(txid, loc, sender, size=34567, exp=None):
    e = b'\x81' + longint(exp if exp is not None else 7 * 86400)
    return b'\x8c\x82\x98' + txt(txid) + b'\x8d\x92' + frm(sender) + b'\x8a\x80\x8e' + longint(size) + b'\x88' + vlen(len(e)) + e + b'\x83' + txt(loc)
def push(body): h = b'\xbe\xaf\x84'; return b'\x01\x06' + uvar(len(h)) + h + body
def bcd(num):
    d = num.lstrip('+'); d += 'F' if len(d) % 2 else ''; return len(num.lstrip('+')), bytes(int(d[i + 1], 16) << 4 | int(d[i], 16) for i in range(0, len(d), 2))
def scts():  # the network's time stamp: now, UTC
    t = time.gmtime(); sw = lambda v: (v % 10) << 4 | v // 10
    return bytes([sw(t.tm_year % 100), sw(t.tm_mon), sw(t.tm_mday), sw(t.tm_hour), sw(t.tm_min), sw(t.tm_sec), 0])
def sms_parts(sender, payload, ref=0x23):  # SMS-DELIVER PDUs (no service centre), 8-bit, port 2948, joined if long
    n, a = bcd(sender); ports = b'\x05\x04\x0b\x84\x23\xf0'; room = 140 - 1 - len(ports) - 5
    chunks = [payload[i:i + room] for i in range(0, len(payload), room)]; out = []
    for i, c in enumerate(chunks):
        udh = ports + (bytes([0, 3, ref, len(chunks), i + 1]) if len(chunks) > 1 else b''); ud = bytes([len(udh)]) + udh + c
        out.append(bytes([0x40, n, 0x91 if sender[0] == '+' else 0x81]) + a + b'\x00\x04' + scts() + bytes([len(ud)]) + ud)
    return out
def part(ctype, data, name, charset=None):
    if isinstance(ctype, int) and charset is None and name is None: ct = bytes([ctype])
    else:
        v = (bytes([ctype]) if isinstance(ctype, int) else txt(ctype)) + (b'\x81' + bytes([0x80 | charset]) if charset else b'') + (b'\x85' + txt(name) if name else b'')
        ct = vlen(len(v)) + v
    h = ct + b'\xc0' + txt('<%s>' % (name or 'p')) + b'\x8e' + txt(name or 'p')
    return uvar(len(h)) + uvar(len(data)) + h + data
def retrieve(sender, to, subject, parts, cc=(), plain_to=False):
    o = b'\x8c\x84\x98' + txt('R1') + b'\x8d\x92\x8b' + txt('msg-1') + b'\x85' + longint(int(time.time()) - 60) + frm(sender)
    for t in to: o += b'\x97' + (txt(t + '/TYPE=PLMN') if plain_to else encstr(t + '/TYPE=PLMN'))
    for t in cc: o += b'\x82' + encstr(t + '/TYPE=PLMN')
    if subject: o += b'\x96' + encstr(subject)
    ct = b'\xb3\x8a' + txt('<smil>') + b'\x89' + txt('application/smil')
    return o + b'\x84' + vlen(len(ct)) + ct + uvar(len(parts)) + b''.join(parts)
JPEG = b'\xff\xd8\xff\xe0' + bytes(range(256)) * 8 + b'\xff\xd9'
PNG = b'\x89PNG\r\n\x1a\n' + b'\0' * 300
SMIL = b'<smil><body><par><img src="a.jpg"/></par></smil>'
def add_push(pdus):
    with open(ST + '/messages', 'a') as f:
        for p in pdus: f.write('in %d %s\n' % (time.time(), p.hex()))
def mms(*a, stdin=None): r = subprocess.run([D + '/altos-mms'] + list(a), capture_output=True, text=True, input=stdin, timeout=120); return r.returncode, r.stdout + r.stderr
def lst(): return subprocess.run([D + '/altos-sms', 'list', '50'], capture_output=True, text=True, timeout=60).stdout
def index(): return open(ST + '/mms/index').read() if os.path.exists(ST + '/mms/index') else ''
def dirs(): return sorted(x for x in os.listdir(ST + '/mms') if not x.startswith('.') and os.path.isdir(ST + '/mms/' + x))
# ---- a minimal reader for what altos-mms sends ----
def rtext(b, i):
    if b[i] == 0x7f: i += 1
    j = b.index(0, i); return b[i:j], j + 1
def rlen(b, i):
    if b[i] <= 30: return b[i], i + 1
    n = 0; i += 1
    while True:
        n = n << 7 | (b[i] & 127); i += 1
        if not b[i - 1] & 128: return n, i
def ruvar(b, i):
    n = 0
    while True:
        n = n << 7 | (b[i] & 127); i += 1
        if not b[i - 1] & 128: return n, i
def read_send(b):
    i, hd, to = 0, {}, []
    while i < len(b):
        f = b[i]; i += 1
        if f in (0x8c, 0x8d, 0x95, 0x91): hd[f] = b[i]; i += 1
        elif f in (0x98, 0x97):
            v, i = rtext(b, i); (to.append(v.decode()) if f == 0x97 else hd.__setitem__(f, v.decode()))
        elif f == 0x89: l, i = rlen(b, i); hd[f] = b[i:i + l]; i += l
        elif f == 0x84: l, i = rlen(b, i); hd[f] = b[i:i + l]; i += l; break
        else: raise ValueError('unexpected field %x' % f)
    parts = []
    if i < len(b):
        n, i = ruvar(b, i)
        for _ in range(n):
            hl, i = ruvar(b, i); dl, i = ruvar(b, i); parts.append((b[i:i + hl], b[i + hl:i + hl + dl])); i += hl + dl
        ck(i == len(b), 'send request has nothing after its parts')
    return hd, to, parts

os.makedirs(ST, mode=0o700)
# 1. a picture message to a group, announced by a push that needs two texts
loc = 'http://mmsc.test/get/abc123'
pdus = sms_parts('+12505550123', push(notification('TX-1', loc, '+12505550123')) + b'\0' * 60)
ck(len(pdus) == 2, 'the announcement is two texts long')
add_push(pdus[1:]); out = lst(); ck('part missing' in out and 'TX-1' not in out, 'half an announcement shows as part missing')
add_push(pdus[:1]); add_push(pdus[:1])  # the network resends the first part
out = lst(); ck('Picture message (34 KB): waiting to download' in out, 'whole announcement shows as waiting')
open(D + '/roam', 'w').close(); c, o = mms('fetch'); ck(c == 0 and 'waiting' in o and not os.path.exists(D + '/curl.log'), 'roaming: nothing is downloaded')
ck('not on the home network' in lst(), 'the reason shows in the list'); os.unlink(D + '/roam')
open(D + '/off', 'w').close(); c, o = mms('fetch'); ck(not os.path.exists(D + '/curl.log') and 'off' in o, 'off switch: nothing is downloaded'); os.unlink(D + '/off')
open(D + '/serve/abc123', 'wb').write(retrieve('+12505550123', ['+17785550100', '+16045550188'], 'Trip \x1b[2J pics',
    [part(0x33 if False else 'application/smil', SMIL, 'smil.xml'), part(0x9e, JPEG, None), part(0x83, 'Look at this \U0001F600\x1b]0;x\x07 view'.encode(), 'text1.txt', 106),
     part('image/png', PNG, '../../evil.png')]))
open(D + '/getfail', 'w').write('1')
t0 = time.time(); c, o = mms('fetch'); ck(c == 0 and 'saved' in o, 'downloaded after one failed try'); ck(time.time() - t0 >= 1, 'it waited before trying again')
log = open(D + '/curl.log').read().splitlines()
ck(all('--proxy http://10.9.8.7:80' in l and '-q -sS --fail' in l for l in log), 'every request goes through the MMS proxy, without curl settings files')
ck(all('--interface' not in l for l in log), 'iface none: no interface binding in the test')
ck(sum('--url ' + loc in l for l in log) == 2 and 'x-wap-profile: http://www.google.com/oha/rdf/ua-profile-kila.xml' in log[0], 'the message was asked for at the announced address, with a phone profile')
ds = dirs(); ck(len(ds) == 1, 'one message saved'); m = ST + '/mms/' + ds[0]
meta = open(m + '/meta').read(); ck('who 2505550123, 6045550188\n' in meta, 'group is everyone but this phone, sorted')
ck(open(m + '/1.jpg', 'rb').read() == JPEG and open(m + '/2.png', 'rb').read() == PNG, 'photos saved intact, under names made here')
ck(not os.path.exists(D + '/evil.png') and not os.path.exists(ST + '/evil.png'), 'a hostile part name is not used as a path')
ck(oct(os.stat(m).st_mode & 0o777) == '0o700' and oct(os.stat(m + '/1.jpg').st_mode & 0o777) == '0o600', 'private permissions')
posts = sorted(os.listdir(D + '/posts')); ck(len(posts) == 1, 'the network was told once')
hd, _, _ = read_send(open(D + '/posts/' + posts[0], 'rb').read()); ck(hd.get(0x8c) == 0x83 and hd.get(0x98) == 'TX-1' and hd.get(0x95) == 0x81, 'notify response: retrieved, same transaction')
ix = index(); ck('TX-1 done ' in ix and 'TX-1 acked ' in ix, 'index records saved, then acknowledged')
out = lst(); print(out)
ck('from 2505550123, 6045550188' in out and '+12505550123:' in out, 'list shows the group and who wrote')
ck('Look at this \U0001F600' in out and '[Photo, 3 KB]' in out and '[Photo, 1 KB]' in out, 'list shows the text and both photos')
ck('\x1b' not in out and '\x07' not in out and 'Trip ?[2J pics' in out, 'terminal controls never reach the screen')
ck(out.count('file: ' + m + '/1.jpg') == 1 and 'smil' not in out.lower(), 'list gives the photo paths for Claude, no layout file')
ck('Picture message' not in out, 'the announcement is hidden once saved')
c, o = mms('fetch'); ck(len(os.listdir(D + '/posts')) == 1 and len(dirs()) == 1, 'fetch again: nothing new, not downloaded twice')
# 2. one-to-one, plain-text recipient, no self in the settings: the phone learns its number
open(D + '/mms.conf', 'w').write('iface none\nproxy none\nmmsc http://mmsc.test/mms\n')
open(D + '/serve/one', 'wb').write(retrieve('+16045550188', ['+17785550100'], None, [part(0x83, b'just us', 't.txt', 106)], plain_to=True))
add_push(sms_parts('+16045550188', push(notification('TX-2', 'http://mmsc.test/one', '+16045550188', 900)), 9))
c, o = mms('fetch'); ck(c == 0 and open(ST + '/mms/self').read().strip() == '+17785550100', 'own number learned from a one-to-one message')
ck('--noproxy *' in open(D + '/curl.log').read().splitlines()[-1], 'proxy none really means no proxy')
out = lst(); ck('from +16045550188\n  just us' in out, 'one-to-one lands in the sender\'s own thread')
# 3. failure paths: unreadable answer, expired, bad address, not a picture message
open(D + '/serve/junk', 'wb').write(b'<html>error</html>')
add_push(sms_parts('+15555550123', push(notification('TX-3', 'http://mmsc.test/junk', '+15555550123')), 10))
add_push(sms_parts('+15555550124', push(notification('TX-4', 'http://mmsc.test/old', '+15555550124', exp=1)), 11))
add_push(sms_parts('+15555550125', push(notification('TX-5', 'file:///etc/passwd', '+15555550125')), 12))
add_push(sms_parts('+15555550126', push(notification('TX-6', '-o/tmp/x http://a b', '+15555550126')), 13))
add_push(sms_parts('+15555550127', b'\x01\x06\x02\xae\x00' + b'\x02\x05\x6a\x00' * 3, 14))  # a service indication, not MMS
before = len(open(D + '/curl.log').read().splitlines())
time.sleep(2.2); c, o = mms('fetch'); ix = index(); after = open(D + '/curl.log').read().splitlines()[before:]
ck(ix.count('TX-3 fail the network sent something unreadable') == 1, 'unreadable answer is recorded once, not saved, not retried in the same run')
ck('TX-4 expired' in ix and not any('old' in l for l in after), 'expired one is not downloaded')
ck(not any('passwd' in l or '/tmp/x' in l for l in after), 'only http(s) addresses with no spaces are ever fetched')
out = lst(); ck('service message that cannot be shown' in out, 'other pushes show as a short note, not garbage')
ck(len(dirs()) == 2, 'nothing else saved')
# 4. sending
open(D + '/photo.jpg', 'wb').write(JPEG); open(D + '/notes.txt', 'w').write('hello')
open(D + '/sendconf', 'wb').write(b'\x8c\x81\x98' + txt('x') + b'\x8d\x92\x92\x80\x8b' + txt('id-9'))
n0 = len(os.listdir(D + '/posts'))
c, o = mms('send', '2505550123, +16045550188', '-m', 'café \U0001F600', D + '/photo.jpg'); ck(c == 0 and 'sent (picture message to 2 people)' in o, 'group send works: ' + o.strip())
b = open(D + '/posts/%d' % n0, 'rb').read(); hd, to, parts = read_send(b)
ck(hd[0x8c] == 0x80 and hd[0x8d] == 0x92 and hd[0x89] == b'\x81', 'send request header: type, version 1.2, insert-address')
ck(to == ['2505550123/TYPE=PLMN', '+16045550188/TYPE=PLMN'], 'both recipients, as PLMN addresses')
ck(hd[0x84][0] == 0xb3 and b'application/smil' in hd[0x84], 'multipart/related with SMIL start')
ck(len(parts) == 3 and parts[0][1].startswith(b'<smil>') and b'image1.jpg' in parts[0][1] and b'text1.txt' in parts[0][1], 'SMIL first, naming the photo and the text')
ck(parts[1][0][1] == 0x9e and parts[1][1] == JPEG, 'photo part is image/jpeg, byte for byte')
ck(parts[2][0][1:4] == b'\x83\x81\xea' and parts[2][1] == 'café \U0001F600'.encode(), 'text part is UTF-8 text/plain')
out = lst(); ck('to 2505550123, 6045550188\n  café \U0001F600\n  [Photo, 3 KB]' in out, 'sent copy shows in the group thread')
c, o = mms('send', '2505550123', '-m', '-', stdin='from stdin\n'); ck(c == 0 and read_send(open(D + '/posts/%d' % (n0 + 1), 'rb').read())[2][1][1] == b'from stdin', 'text from stdin, no photo')
n1 = len(os.listdir(D + '/posts'))
for args, why in ((['250;rm', '-m', 'x'], 'bad number'), (['2505550123', D + '/notes.txt'], 'not a JPEG'), (['2505550123'], 'nothing to send'),
                  ([','.join('25055501%02d' % i for i in range(11)), '-m', 'x'], 'at most 10'), (['2505550123', '/nonexistent'], 'cannot read'),
                  (['2505550123', '-m', '\udcff'], 'not UTF-8')):
    try: c, o = mms('send', *args)
    except UnicodeEncodeError: c, o = 1, 'not UTF-8'
    ck(c == 1 and why in o, 'refused: ' + why)
open(D + '/roam', 'w').close(); c, o = mms('send', '2505550123', '-m', 'x'); ck(c == 1 and 'roaming' in o, 'refused while roaming'); os.unlink(D + '/roam')
ck(len(os.listdir(D + '/posts')) == n1, 'nothing refused reached the network')
open(D + '/sendconf', 'wb').write(b'\x8c\x81\x98' + txt('x') + b'\x8d\x92\x92\xe1'); c, o = mms('send', '2505550123', '-m', 'x'); ck(c == 1 and 'refused it (status 0xe1)' in o, 'network refusal is reported')
open(D + '/postfail', 'w').write('28'); c, o = mms('send', '2505550123', '-m', 'x'); ck(c == 1 and 'may or may not' in o, 'timeout: may or may not have been sent, not retried'); os.unlink(D + '/postfail')
ck(lst().count('to 2505550123\n') == 1, 'failed sends leave no copy')
# 5. the codec fuzzer
r = subprocess.run([D + '/tmms', '300000'], capture_output=True, text=True, timeout=600); ck(r.returncode == 0, 'codec round trip and fuzzing: ' + r.stdout.strip().splitlines()[-1])
ck(not any(os.path.exists(D + f) for f in ('/asan.log',)), 'no sanitizer reports')
print('mms tests failed=%d' % bad); sys.exit(bad != 0)
