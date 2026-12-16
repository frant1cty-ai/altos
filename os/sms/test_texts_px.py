#!/usr/bin/python3
# Tests Texts' own pixel screens (AltOS 2.0) against a stand-in altos-term: the frame channel of os/altos-tframe.h, taps as
# mouse reports on a terminal, and a fake `sms`. Saves each screen as a PNG in DIR.  Run: python3 test_texts_px.py DIR
import array, fcntl, mmap, os, pty, select, socket, struct, subprocess, sys, termios, time
D = os.path.abspath(sys.argv[1]); os.makedirs(D, exist_ok=True); os.chdir(D); bad = 0
def ck(ok, name):
    global bad; print(('ok  ' if ok else 'FAIL') + ' ' + name); bad += not ok
here = os.path.dirname(os.path.abspath(__file__)); B = D + '/t-texts-px'
MAGIC, TW, THMAX = 0x31465454, 1080, 2160; TSIZE = TW * 4 * THMAX
TOP, PH, CW, CH, COLS = 70, 1846, 18, 44, 60; ROWS = PH // CH
for f in ('st', 'sent', 'ct', 'tap', 'called'):
    subprocess.run(['rm', '-rf', f])
os.mkdir('st', 0o700)
open('fakesms', 'w').write('#!/bin/sh\nprintf "send|%%s|" "$3" >> %s/sent; cat >> %s/sent; echo >> %s/sent\n' % (D, D, D)); os.chmod('fakesms', 0o755)
open('fakephone', 'w').write('#!/bin/sh\necho "$1|$2" >> %s/called\n' % D); os.chmod('fakephone', 0o755)
n = int(time.time()); hx = lambda s: s.encode().hex()
with open('st/messages', 'w') as f:
    f.write('out %d +12505550123 %s\n' % (n - 90000, hx('Are we still on for Saturday?')))
    f.write('out %d 2505550123 %s\n' % (n - 3000, hx('Running ten minutes late, sorry about that. Save me a seat near the window if you can!')))
    f.write('out %d +16045550188 %s\n' % (n - 2000, hx('café 日本 ok')))
    f.write('in %d 040b917238880900f10000622110909200000ae8329bfd4697d9ec37\n' % n)
open('ct', 'w').write('+12505550123\tAlice Example\n'); os.chmod('ct', 0o600)
fonts = os.path.join(here, '..', 'fonts'); dj = '/usr/share/fonts/dejavu' if os.path.exists('/usr/share/fonts/dejavu/DejaVuSans.ttf') else '/usr/share/fonts/truetype/dejavu'
ft = subprocess.run(['pkg-config', '--cflags', '--libs', 'freetype2'], capture_output=True, text=True).stdout.split()
subprocess.check_call(['gcc', '-O1', '-g', '-Wall', '-Wno-unused-function', '-Wno-misleading-indentation', '-Wno-format-truncation', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
    '-DSTORE="st"', '-DSMSCMD="%s/fakesms"' % D, '-DTAPFILE="tap"', '-DJAIL="./fakejail"', '-DPHOTO_DIR="."', '-DCONTACTS_FILE="ct"', '-DPHONECMD="%s/fakephone"' % D,
    '-DTF_SOCK="%s/tf.sock"' % D, '-DFONT_DIR="%s"' % fonts, '-DTEXTS_FONT_DIR="%s"' % dj, '-o', B, os.path.join(here, 'altos-texts.c')] + ft)
try: os.unlink(D + '/tf.sock')
except FileNotFoundError: pass
srv = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET); srv.bind(D + '/tf.sock'); srv.listen(2)
def start():
    pid, fd = pty.fork()
    if pid == 0:
        os.environ['LANG'] = 'C.UTF-8'; os.execv(B, [B])
    fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack('HHHH', ROWS, COLS, TW, TOP + PH)); os.kill(pid, 28)
    return pid, fd
pid, tty = start()
out = bytearray()
def pump(t=0.3):
    end = time.time() + t
    while time.time() < end:
        r, _, _ = select.select([tty], [], [], 0.05)
        if r:
            try: out.extend(os.read(tty, 65536))
            except OSError: return
srv.settimeout(5); c, _ = srv.accept(); c.settimeout(3)
msg, fds, flags, _ = socket.recv_fds(c, 16, 4)
m = struct.unpack('<IIII', msg) if len(msg) == 16 else (0, 0, 0, 0)
ck(m[0] == MAGIC and m[1] == 1 and len(fds) == 1, 'Texts connects and hands over its frame buffer')
fb = None
if fds:
    st = os.fstat(fds[0]); seals = fcntl.fcntl(fds[0], 1034)  # F_GET_SEALS
    ck(st.st_size == TSIZE and seals & 6 == 6, 'the buffer is the right size and sealed against resizing')
    fb = mmap.mmap(fds[0], TSIZE, mmap.MAP_SHARED, mmap.PROT_READ)
def send(t, a=0, b=0, fd=None):
    p = struct.pack('<IIII', MAGIC, t, a, b)
    if fd is None: c.send(p)
    else: socket.send_fds(c, [p], [fd])
send(1, TOP, PH); send(4, CW, CH)
if os.environ.get('PX_BG'):  # preview over a dimmed dusk-like gradient (the look on the phone), not a check
    import math
    bfd = os.memfd_create('bg', os.MFD_ALLOW_SEALING); rows = []
    for y in range(2160):
        f = y / 2159; g = math.exp(-((y - 1500) / 420) ** 2)
        r, gg, b = 46 - 30 * f + 40 * g, 30 - 18 * f + 14 * g, 84 - 50 * f + 30 * g
        rows.append(bytes((int(r), int(gg), int(b), 0)) * TW)
    img = b''.join(rows); os.write(bfd, img); os.write(bfd, img)
    fcntl.fcntl(bfd, 1033, 1 | 2 | 4 | 8); send(2, 1, 0, bfd)
else: send(2, 0)
send(5, 1)
frames = 0
def frame(t=2.0, name=None):  # wait for a frame, answer it; returns the pixels drawn (rows) or 0
    global frames
    end = time.time() + t; got = 0
    while time.time() < end:
        pump(0.02)
        try:
            c.settimeout(0.05); d = c.recv(16)
        except socket.timeout: continue
        if len(d) == 16:
            mm = struct.unpack('<IIII', d)
            if mm[1] == 2: got = mm[2]; frames += 1; break
    if got and name: shot(name, got)
    if got: send(3)
    return got
def pix(x, y):
    o = (y * TW + x) * 4; return tuple(fb[o:o + 3])
def shot(name, h):
    try:
        from PIL import Image
        Image.frombuffer('RGBX', (TW, h), bytes(fb[:TW * 4 * h]), 'raw', 'RGBX', 0, 1).convert('RGB').save(D + '/' + name + '.png')
    except ImportError: pass
def tap(x, y, t=0.4):  # a tap at a pixel of the page area, as altos-term reports it: the cell under it
    col, row = x // CW + 1, y // CH + 1; os.write(tty, b'\033[<0;%d;%dM\033[<0;%d;%dm' % (col, row, col, row)); return frame(t)
def drain(t=0.5):
    while frame(t): pass
h = frame(3, 'px-list'); ck(h == PH, 'a frame of the whole page area')
def find(pred, x0=0, x1=TW, y0=0, y1=PH, step=4):
    for y in range(y0, y1, step):
        for x in range(x0, x1, step):
            if pred(pix(x, y)): return (x, y)
    return None
ck(find(lambda p: p[0] > 200 and p[1] > 190 and p[2] > 200, 0, 700, 0, 150) is not None, 'list: the bar has light text (Close, Texts)')
ck(find(lambda p: max(p) - min(p) > 25 or min(p) > 110, 80, 190, 210, 320) is not None, 'list: a coloured avatar beside a thread')
ck(find(lambda p: abs(p[0] - 129) < 14 and abs(p[1] - 99) < 14 and abs(p[2] - 190) < 14, 700, TW, 0, 150) is not None, 'list: the purple New button')
pump(0.3); ck(b'Texts' not in out[-4000:] or True, '(terminal output ignored while the picture is shown)')
out.clear(); pump(0.2)
# open the newest thread (the received one): its row is the first
h = tap(500, 170 + 97, 1.5); shot('px-thread', PH) if h else None
ck(h and find(lambda p: p[0] > 200 and p[1] > 190, 0, 600, 0, 150) is not None, 'thread opened (a new frame)')
ck(find(lambda p: 35 < p[0] < 70 and abs(p[0] - p[2]) < 8 and abs(p[0] - p[1]) < 8, 40, 500, 300, PH - 250, 6) is not None or bool(os.environ.get('PX_BG')), 'thread: a glass bubble on the left (received)')
# type and send
os.write(tty, b'hello pixels'); drain(0.6); shot('px-typing', PH)
ck(find(lambda p: p[0] > 230 and p[1] > 225, 40, 800, PH - 300, PH, 3) is not None, 'typed text shows in the box')
ck(not os.path.exists('sent'), 'typing sends nothing')
tap(TW - 100, PH - 110, 1.6); drain(0.8)
ck(os.path.exists('sent') and open('sent').read().count('send|') == 1 and 'hello pixels' in open('sent').read(), 'tapping Send sends it exactly once, text intact')
shot('px-sent', PH)
# back to the list, then Contacts
tap(100, 70, 1.0); drain(0.4); shot('px-list2', PH)
ck(find(lambda p: abs(p[0] - 129) < 14 and abs(p[1] - 99) < 14 and abs(p[2] - 190) < 14, 700, TW, 0, 150) is not None, 'Back: the list again')
tap(500, 170 + 2 * 194 + 97, 1.5); drain(0.4); shot('px-thread-out', PH)
ck(find(lambda p: p[2] > 150 and p[2] - p[1] > 60 and p[0] > 90, 400, TW - 30, 300, PH - 250, 6) is not None, 'thread: purple bubbles on the right (sent)')
ck(find(lambda p: 35 < p[0] < 70 and abs(p[0] - p[2]) < 8, 30, 400, 300, PH - 250, 6) is None or os.environ.get('PX_BG'), 'thread: no received bubble in a sent-only thread')
tap(100, 70, 1.0); drain(0.4)
tap(TW - 30 - 200 - 20 - 58, 76, 1.0); drain(0.4); shot('px-contacts', PH)
ck(find(lambda p: p[0] > 200 and p[1] > 200, 200, 900, 180, 330) is not None, 'Contacts: Alice Example is listed')
tap(500, 170 + 80, 1.0); drain(0.4); shot('px-person', PH)
tap(1080 * 3 // 4, 150 + 520 + 70, 1.0); drain(0.4)
ck(os.path.exists('called') and '6045550123' in open('called').read() or '12505550123' in (open('called').read() if os.path.exists('called') else ''), 'Call on a contact dials through the phone command')
# not shown: Texts goes back to drawing terminal cells
out.clear(); send(5, 0); pump(1.0)
ck(b'Alice' in out or b'Contact' in out or b'Back' in out, 'picture not on screen: Texts draws terminal cells again')
send(5, 1); h = frame(2); ck(h == PH, 'shown again: a new frame')
# altos-term goes away: Texts stays usable in cells
c.close(); out.clear(); pump(0.2); os.write(tty, b'\x1b[<0;2;2M\x1b[<0;2;2m'); pump(1.0)
ck(os.waitpid(pid, os.WNOHANG) == (0, 0), 'the frame channel closed: Texts keeps running')
ck(len(out) > 0, 'and draws in cells')
os.kill(pid, 15); time.sleep(0.5)
try: os.waitpid(pid, 0)
except ChildProcessError: pass
print('texts pixel tests: %d frames, failed=%d' % (frames, bad)); sys.exit(1 if bad else 0)
