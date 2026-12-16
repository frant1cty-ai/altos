#!/usr/bin/env python3
"""test_maptiles.py DIR : build altos-maptiles natively (ASan/UBSan) against a fake tile server (curl reading file:// URLs)
and check its answers: tiles, failures, cancelling, the cache, hostile input and bad files. Nothing touches the network.
Needs gcc, curl and Pillow. DIR is scratch space."""
import os, subprocess, sys, struct, select, time, random, shutil
from PIL import Image, ImageDraw
here = os.path.dirname(os.path.abspath(__file__)); D = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else '/tmp/mtest')
shutil.rmtree(D, ignore_errors=True); os.makedirs(D + '/src'); fails = 0
def ck(name, ok):
    global fails
    print(('ok   ' if ok else 'FAIL ') + name); fails += not ok
def tile(z, x, y, w=256, h=256):
    im = Image.new('RGB', (w, h), (242, 239, 233)); d = ImageDraw.Draw(im); d.line([(0, 128), (256, 128)], fill=(255, 255, 255), width=8)
    d.text((20, 40), '%d/%d/%d' % (z, x, y), fill=(40, 40, 40)); os.makedirs('%s/src/%d/%d' % (D, z, x), exist_ok=True)
    im.convert('P', palette=Image.ADAPTIVE).save('%s/src/%d/%d/%d.png' % (D, z, x, y))
for z, x, y in [(0, 0, 0), (1, 1, 0), (5, 3, 7), (12, 655, 1427), (19, 524287, 524287)] + [(6, i, 1) for i in range(10)]: tile(z, x, y)
tile(4, 1, 1, 300, 256)                                           # wrong size
os.makedirs(D + '/src/4/2', exist_ok=True); open(D + '/src/4/2/2.png', 'wb').write(b'\x89PNG\r\n\x1a\n' + os.urandom(3000))  # broken
os.makedirs(D + '/src/4/3', exist_ok=True); open(D + '/src/4/3/3.png', 'wb').write(os.urandom(2 << 20))  # too big
B = D + '/mt'
r = subprocess.run(['gcc', '-O1', '-g', '-Wall', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-DCACHE="%s/cache"' % D, '-DCURL="%s"' % shutil.which('curl'),
                    '-DTILE_URL="file://%s/src/%%d/%%u/%%u.png"' % D, '-DCACHE_MB=1', '-o', B, here + '/altos-maptiles.c'], capture_output=True, text=True)
ck('builds', r.returncode == 0)
if r.returncode: print(r.stderr); sys.exit(1)
class H:
    def __init__(s): s.p = subprocess.Popen([B], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=open(D + '/err.log', 'ab')); s.buf = b''
    def send(s, t): s.p.stdin.write(t.encode() if isinstance(t, str) else t); s.p.stdin.flush()
    def read(s, n, to=10):
        end = time.time() + to
        while len(s.buf) < n and time.time() < end:
            if select.select([s.p.stdout], [], [], 0.2)[0]:
                k = os.read(s.p.stdout.fileno(), 1 << 20)
                if not k: break
                s.buf += k
        if len(s.buf) < n: return None
        d, s.buf = s.buf[:n], s.buf[n:]; return d
    def ans(s, to=10):
        h = s.read(16, to)
        if not h: return None
        st, z = h[4], h[5]; x, y = struct.unpack('<II', h[8:16]); px = s.read(256 * 256 * 4, to) if st == 1 else None
        return (h[:4], st, z, x, y, px)
    def close(s): s.p.stdin.close(); return s.p.wait(10)
h = H()
h.send('T 5 3 7\n'); a = h.ans()
ck('a tile comes back with its coordinates', a and a[0] == b'MT01' and a[1:5] == (1, 5, 3, 7) and a[5] and len(a[5]) == 262144)
if a and a[5]:
    px = a[5]; lum = sum(px[i] * 0.3 + px[i + 1] * 0.59 + px[i + 2] * 0.11 for i in range(0, len(px), 4 * 97)) / (len(px) / (4 * 97))
    ck('the light tile is turned dark (mean lightness %.0f)' % lum, lum < 70)
    ck('it has a purple cast (blue above red above green)', sum(px[2::4]) > sum(px[0::4]) > sum(px[1::4]))
    ck('every pixel is opaque', all(v == 255 for v in px[3::4]))
    ck('the white road turns darker than the land around it', px[(128 * 256 + 200) * 4] < px[(200 * 256 + 200) * 4])
ck('it is kept in the cache', os.path.isfile(D + '/cache/5/3/7.png'))
st = os.stat(D + '/cache/5/3/7.png'); ck('cached files are private (0600)', st.st_mode & 0o777 == 0o600)
ck('cache folders are private (0700)', os.stat(D + '/cache/5').st_mode & 0o777 == 0o700)
os.rename(D + '/src/5/3/7.png', D + '/src/5/3/7.gone'); h.send('T 5 3 7\n'); a = h.ans(); ck('a cached tile needs no download', a and a[1] == 1)
h.send('T 9 1 1\n'); a = h.ans(); ck('a missing tile fails cleanly', a and a[1:5] == (0, 9, 1, 1) and a[5] is None)
ck('a failed download leaves nothing in the cache', not os.path.exists(D + '/cache/9/1/1.png') and not os.path.exists(D + '/cache/9/1/1.part'))
for t, w in [('T 3 8 0\n', (0, 3, 8, 0)), ('T 20 0 0\n', (0, 20, 0, 0)), ('T -1 0 0\n', None), ('T 2 1 4\n', (0, 2, 1, 4))]:
    h.send(t); a = h.ans(3); ck('out of range %r is refused' % t.strip(), (a and a[1] == 0 and (w is None or a[1:5] == w)) if w else (a is None or a[1] == 0))
h.buf = b''
for z, x, y, what in [(4, 1, 1, 'a PNG of the wrong size'), (4, 2, 2, 'a broken PNG'), (4, 3, 3, 'a 2 MB file')]:
    h.send('T %d %d %d\n' % (z, x, y)); a = h.ans(); ck('%s is refused, not decoded' % what, a and a[1] == 0 and not os.path.exists('%s/cache/%d/%d/%d.png' % (D, z, x, y)))
h.send('T 0 0 0\nT 1 1 0\nT 12 655 1427\nT 19 524287 524287\n'); got = [h.ans() for _ in range(4)]
ck('several requests are all answered', all(g and g[1] == 1 for g in got) and sorted((g[2], g[3], g[4]) for g in got) == sorted([(0, 0, 0), (1, 1, 0), (12, 655, 1427), (19, 524287, 524287)]))
h.send(''.join('T 6 %d 1\n' % i for i in range(10)) + 'C\n'); got = []
while True:
    a = h.ans(4)
    if not a: break
    got.append(a)
ck('every request gets one answer, even when cancelled (%d)' % len(got), len(got) == 10 and sorted(g[3] for g in got) == list(range(10)))
ck('cancelling answers "cancelled" for what had not started', any(g[1] == 2 for g in got) and all(g[1] in (1, 2) for g in got))
h.send('T 0 0 0\nT 0 0 0\nT 0 0 0\n'); got = [h.ans(2) for _ in range(3)]; ck('the same tile asked twice at once is fetched once or answered each time', got[0] and got[0][1] == 1)
h.buf = b''
random.seed(7); junk = [b'T 1 2\n', b'T a b c\n', b'X\n', b'\n', b'T 1 0 0 extra\n', b'T 99999999999 1 1\n', b'T 1 4294967296 0\n', b'A' * 5000 + b'\n',
                        bytes(random.randrange(256) for _ in range(4000)) + b'\n', b'T 2 1 1\x00\n', b'T 2 1 1 \n']
for j in junk: h.send(j)
time.sleep(1); h.send('T 0 0 0\n'); end = time.time() + 5; ok = False
while time.time() < end:
    a = h.ans(2)
    if not a: break
    if a[1:5] == (1, 0, 0, 0): ok = True; break
ck('junk input never crashes it; it still answers', ok and h.p.poll() is None)
ck('it ends when altos-term closes its input', h.close() == 0)
err = open(D + '/err.log').read(); ck('no sanitizer report', 'Sanitizer' not in err and 'runtime error' not in err)
# the cache cap (CACHE_MB=1 in this build): many old files are trimmed at start, oldest first
os.makedirs(D + '/cache/7/0', exist_ok=True)
for i in range(30):
    f = D + '/cache/7/0/%d.png' % i; open(f, 'wb').write(os.urandom(60000)); os.utime(f, (1000000 + i, 1000000 + i))
h = H(); h.send('T 0 0 0\n'); h.ans(); h.close()
left = [i for i in range(30) if os.path.exists(D + '/cache/7/0/%d.png' % i)]
tot = sum(os.path.getsize(os.path.join(a, f)) for a, _, fs in os.walk(D + '/cache') for f in fs)
ck('the cache is trimmed below its cap (%d bytes left)' % tot, tot <= 1 << 20)
ck('the oldest files go first', left and min(left) > 0 and left == list(range(min(left), 30)))
os.symlink('/etc/passwd', D + '/cache/7/0/99.png'); h = H(); h.send('T 7 0 99\n'); a = h.ans(); h.close()
ck('a symlink in the cache is never read', a and a[1] == 0)
print('maptiles checks failed=%d' % fails); sys.exit(fails != 0)
