#!/usr/bin/python3
# Tests the photo decoder (altos-photo) with pictures made here by Pillow: sizes, turning by EXIF orientation, transparency,
# limits, and mutated files under ASan/UBSan. Run: python3 test_photo.py DIR   (needs gcc and python3-pil)
import io, os, random, shutil, struct, subprocess, sys
from PIL import Image
D = os.path.abspath(sys.argv[1]); H = os.path.dirname(os.path.abspath(__file__)); bad = 0
def ck(ok, name):
    global bad; print(('ok  ' if ok else 'FAIL') + ' ' + name); bad += not ok
shutil.rmtree(D, ignore_errors=True); os.makedirs(D)
B = D + '/altos-photo'
subprocess.check_call(['gcc', '-O1', '-g', '-Wall', '-Wno-misleading-indentation', '-fsanitize=address,undefined', '-fno-sanitize-recover=undefined', '-o', B, H + '/altos-photo.c'], stderr=subprocess.DEVNULL)
def run(data, mw=1080, mh=2026):
    r = subprocess.run([B, str(mw), str(mh)], input=data, capture_output=True, timeout=60, env=dict(os.environ, ASAN_OPTIONS='detect_leaks=0'))  # a one-shot program: memory goes back at exit
    if r.returncode or r.stdout[:4] != b'AP01': return r.returncode, None, r.stderr
    w, h = struct.unpack('<II', r.stdout[4:12]); px = r.stdout[12:]
    return 0, (w, h, px), r.stderr
def at(img, x, y): w, h, px = img; i = (y * w + x) * 4; return tuple(px[i:i + 3])
def near(a, b, t=40): return all(abs(p - q) <= t for p, q in zip(a, b))
# a picture with a red top-left, green top-right, blue bottom-left, white bottom-right
def quad(w, h):
    im = Image.new('RGB', (w, h))
    for (x0, y0, c) in ((0, 0, (255, 0, 0)), (w // 2, 0, (0, 255, 0)), (0, h // 2, (0, 0, 255)), (w // 2, h // 2, (255, 255, 255))):
        im.paste(c, (x0, y0, x0 + w // 2, y0 + h // 2))
    return im
def enc(im, fmt, **k): b = io.BytesIO(); im.save(b, fmt, **k); return b.getvalue()
def jpeg_exif(im, o): ex = Image.Exif(); ex[0x0112] = o; return enc(im, 'JPEG', quality=92, exif=ex.tobytes())
r, img, _ = run(enc(quad(400, 300), 'PNG')); ck(r == 0 and img[:2] == (400, 300), 'small PNG keeps its size')
ck(near(at(img, 10, 10), (255, 0, 0)) and near(at(img, 390, 10), (0, 255, 0)) and near(at(img, 10, 290), (0, 0, 255)), 'PNG colours in place')
r, img, _ = run(enc(quad(4000, 3000), 'JPEG', quality=90)); ck(r == 0 and img[:2] == (1080, 810), 'big JPEG shrinks to the width, keeping its shape')
r, img, _ = run(enc(quad(1000, 6000), 'PNG')); ck(r == 0 and img[1] == 2026 and img[0] == 337, 'tall picture shrinks to the height')
# EXIF: the stored picture is landscape; orientation 6 means turn it 90 degrees clockwise to show it
r, img, _ = run(jpeg_exif(quad(400, 300), 6)); ck(r == 0 and img[:2] == (300, 400), 'orientation 6: shown upright (portrait)')
ck(near(at(img, 290, 10), (255, 0, 0)) and near(at(img, 10, 10), (0, 0, 255)) and near(at(img, 290, 390), (0, 255, 0)), 'orientation 6: red top-right, blue top-left')
r, img, _ = run(jpeg_exif(quad(400, 300), 3)); ck(r == 0 and img[:2] == (400, 300) and near(at(img, 390, 290), (255, 0, 0)), 'orientation 3: upside down fixed')
r, img, _ = run(jpeg_exif(quad(400, 300), 8)); ck(r == 0 and img[:2] == (300, 400) and near(at(img, 10, 390), (255, 0, 0)), 'orientation 8: turned the other way')
r, img, _ = run(jpeg_exif(quad(400, 300), 2)); ck(r == 0 and near(at(img, 390, 10), (255, 0, 0)), 'orientation 2: mirrored')
for o in (4, 5, 7): r, img, _ = run(jpeg_exif(quad(400, 300), o)); ck(r == 0, 'orientation %d decodes' % o)
ex = Image.Exif(); ex[0x0112] = 99; r, img, _ = run(enc(quad(400, 300), 'JPEG', exif=ex.tobytes())); ck(r == 0 and img[:2] == (400, 300), 'nonsense orientation is ignored')
im = Image.new('RGBA', (100, 100), (255, 0, 0, 0)); im.paste((0, 255, 0, 255), (50, 0, 100, 100)); r, img, _ = run(enc(im, 'PNG'))
ck(r == 0 and near(at(img, 10, 10), (0, 0, 0)) and near(at(img, 90, 10), (0, 255, 0)), 'transparent parts show black')
r, img, _ = run(enc(quad(200, 100).convert('P'), 'GIF')); ck(r == 0 and img[:2] == (200, 100), 'GIF (first frame)')
r, img, _ = run(enc(quad(200, 100), 'BMP')); ck(r == 0 and img[:2] == (200, 100), 'BMP')
r, _, e = run(b'GIF89a' + b'\0' * 50); ck(r != 0, 'broken GIF refused')
r, _, e = run(b'<html>not a picture</html>'); ck(r != 0 and b'not a picture' in e, 'not a picture refused')
r, _, e = run(b''); ck(r != 0, 'empty input refused')
big = struct.pack('>I', 13) + b'IHDR' + struct.pack('>IIBBBBB', 20000, 20000, 8, 6, 0, 0, 0)
r, _, e = run(b'\x89PNG\r\n\x1a\n' + big + b'\0' * 4 + b'\0' * 100); ck(r != 0, '20000 x 20000 header refused before decoding')
r, _, e = run(b'\xff\xd8' + b'\0' * (21 << 20)); ck(r != 0 and b'too big' in e, 'more than 20 MB refused')
ck(subprocess.run([B, '5', '5'], input=b'', capture_output=True).returncode == 2, 'silly sizes refused')
r, img, _ = run(enc(quad(400, 300), 'JPEG'), 64, 64); ck(r == 0 and max(img[:2]) == 64, 'fits any box it is given')
# hostile EXIF: offsets and counts pointing outside the segment
base = jpeg_exif(quad(64, 48), 6); i = base.index(b'Exif\0\0')
for k in range(400):
    b = bytearray(base); rnd = random.Random(k)
    for _ in range(rnd.randint(1, 6)): b[i + rnd.randint(0, 60)] = rnd.randint(0, 255)
    r, _, e = run(bytes(b)); 
    if b'runtime error' in e or b'AddressSanitizer' in e: ck(False, 'mutated EXIF %d: %s' % (k, e[:200])); break
else: ck(True, '400 mutated EXIF headers: no memory or undefined-behaviour errors')
seeds = [enc(quad(64, 48), 'PNG'), enc(quad(64, 48), 'JPEG'), enc(quad(64, 48).convert('P'), 'GIF'), enc(quad(32, 16), 'BMP')]
errs = 0
for k in range(1500):
    rnd = random.Random(1000 + k); b = bytearray(seeds[k % 4])
    for _ in range(rnd.randint(1, 10)): b[rnd.randrange(len(b))] = rnd.randint(0, 255)
    if rnd.random() < 0.2: b = b[:rnd.randrange(len(b))]
    r, img, e = run(bytes(b))
    if b'runtime error' in e or b'AddressSanitizer' in e: errs += 1; print(e[:300]); break
    if r == 0 and len(img[2]) != img[0] * img[1] * 4: errs += 1; break
ck(not errs, '1,500 mutated pictures: no memory errors, output always whole')
print('photo tests failed=%d' % bad); sys.exit(bad != 0)
