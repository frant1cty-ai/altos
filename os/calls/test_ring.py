#!/usr/bin/env python3
# test_ring.py [DIR] : altos-ring built natively with ASan/UBSan, its sound going to ALSA's file plugin (raw, over the null
# device) instead of the speaker, so nothing is heard. Checks the user's ringtone and text sound (os/sounds) play bit-exact
# at the volume level, loop without a click, pad the last period with silence, fall back to the built-in chime for a missing
# or bad file, and survive hostile WAV files. Needs gcc and the ALSA headers (libasound2-dev / alsa-lib-dev).
import os, random, struct, subprocess, sys, tempfile
D = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else tempfile.mkdtemp(prefix='ringtest.')
os.makedirs(D, exist_ok=True)
H = os.path.dirname(os.path.abspath(__file__)); SRC = H + '/altos-ring.c'; SND = os.path.join(H, '..', 'sounds')
OUT = D + '/out.raw'; SD = D + '/snd'; os.makedirs(SD, exist_ok=True)
RATE = 48000; LOOP = 3 * RATE  # frames a ring test plays before stopping
def build(name, extra):
    b = D + '/' + name
    subprocess.check_call(['gcc', '-O1', '-g', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
        '-DSOUND_DIR="%s"' % SD, '-DRING_PCM="file:FILE=%s,FORMAT=raw"' % OUT] + extra + ['-o', b, SRC, '-lasound', '-lm'])
    return b
ONCE = build('ring', []); RING = build('ring-loop', ['-DTEST_FRAMES=%d' % LOOP])
fails = 0; checks = 0
def ck(ok, what):
    global fails, checks; checks += 1
    if not ok: fails += 1
    print('ok  ' if ok else 'FAIL', what)
def run(b, *args):
    if os.path.exists(OUT): os.rename(OUT, OUT + '.old')
    p = subprocess.run([b] + [str(a) for a in args], capture_output=True, text=True, timeout=60)
    raw = open(OUT, 'rb').read() if os.path.exists(OUT) else None
    s = struct.unpack('<%dh' % (len(raw) // 2), raw) if raw else ()
    return p.returncode, p.stderr, raw, s
def wav(frames, ch=2, rate=RATE, bits=16, tag=1, extra=b''):
    data = struct.pack('<%dh' % len(frames), *frames)
    fmt = struct.pack('<HHIIHH', tag, ch, rate, rate * ch * bits // 8, ch * bits // 8, bits) + extra
    return b'RIFF' + struct.pack('<I', 4 + 8 + len(fmt) + 8 + len(data)) + b'WAVE' + b'fmt ' + struct.pack('<I', len(fmt)) + fmt + b'data' + struct.pack('<I', len(data)) + data
def put(name, blob):
    p = SD + '/' + name
    if os.path.lexists(p): os.rename(p, p + '.old.%d' % random.randrange(1 << 30))
    open(p, 'wb').write(blob)
def gain(level): return 0.55 * 10 ** ((level - 15) * 3 / 20.0) if level else 0
def scaled(v, g):  # what altos-ring computes for one sample (lrint rounds half to even, like Python's round)
    return int(round(32767 * g * (v / 32768.0)))
def samples(path):
    d = open(path, 'rb').read(); i = d.index(b'data'); n = struct.unpack('<I', d[i + 4:i + 8])[0]
    return struct.unpack('<%dh' % (n // 2), d[i + 8:i + 8 + n])
SANS = lambda e: 'runtime error' not in e and 'AddressSanitizer' not in e and 'LeakSanitizer' not in e

# the real files in os/sounds: what tools/mksounds.sh makes, what gets installed
for n in ('ringtone.wav', 'notification.wav'):
    d = open(os.path.join(SND, n), 'rb').read()
    ck(d[:4] == b'RIFF' and d[8:12] == b'WAVE' and struct.unpack('<HHIIHH', d[20:36]) == (1, 2, RATE, RATE * 4, 4, 16), n + ' is 16-bit stereo PCM at 48 kHz')
    put(n, d)
note = samples(SD + '/notification.wav'); ring = samples(SD + '/ringtone.wav'); nf = len(note) // 2; rf = len(ring) // 2
ck(1 * RATE < nf < 5 * RATE and 10 * RATE < rf < 60 * RATE, 'notification %.2f s, ringtone %.2f s' % (nf / RATE, rf / RATE))

# text alert: the notification once, bit-exact at the level, then silence to the end of the period
rc, e, raw, s = run(ONCE, 15, 'once')
ck(rc == 0 and SANS(e) and e == '', 'once at level 15 runs clean')
g = gain(15)
ck(len(s) >= len(note) and len(s) - len(note) < 2 * 48000, 'once: the whole notification and at most one period of padding')
ck(all(s[i] == scaled(note[i], g) for i in range(len(note))), 'once: every sample is the file at the level-15 gain')
ck(not any(s[len(note):]), 'once: the padding is silence')
ck(s[0::2] != s[1::2], 'stereo kept (left differs from right)') if note[0::2] != note[1::2] else ck(True, 'file is dual mono')
rc, e, raw, s12 = run(ONCE, 12, 'once')
ck(all(s12[i] == scaled(note[i], gain(12)) for i in range(0, len(note), 97)), 'level 12 is 3 steps (9 dB) quieter')
ck(max(map(abs, s12)) < max(map(abs, s)) * 0.4, 'and its peak is lower')
rc, e, raw, s = run(ONCE, 0, 'once')
ck(rc == 0 and raw is None, 'level 0 (Vibrate) opens no sound at all')
rc, e, raw, s = run(ONCE, 99, 'once'); ck(rc == 0 and len(s) >= len(note) and s[100] == scaled(note[100], gain(15)), 'a level over 15 plays at 15')

# call: the ringtone loops seamlessly with a 5 ms fade at each end of the loop
rc, e, raw, s = run(RING, 15)
ck(rc == 0 and SANS(e) and e == '', 'ringing runs clean')
F = RATE // 200; g = gain(15)
ck(len(s) // 2 >= min(LOOP, rf) if rf < LOOP else len(s) // 2 >= LOOP, 'ringing plays until stopped')
mid = rf // 2
ck(all(s[2 * q + c] == scaled(ring[2 * q + c], g) for q in range(F, min(rf - F, LOOP), 211) for c in (0, 1)), 'ringtone samples are the file at the gain (away from the loop ends)')
ck(s[0] == 0 and s[1] == 0, 'the first sample is faded from zero (no click on start)')
ck(abs(s[2 * (F // 2)]) <= abs(scaled(ring[2 * (F // 2)], g)) * 0.6 + 1, 'and is still fading in at 2.5 ms')
if LOOP > rf + F + 10:
    ck(s[2 * (rf - 1)] == 0 and s[2 * rf] == 0, 'loop point: last frame and the next first frame are both zero')
    ck(s[2 * (rf + F + 10)] == s[2 * (F + 10)], 'second time round is the same as the first')
else:
    # the real ringtone is longer than the test run: loop it with a short file instead
    tone = [int(8000 * ((i // 2) % 100 < 50 and 1 or -1)) for i in range(2 * RATE // 2)]  # 0.5 s square wave
    put('ringtone.wav', wav(tone)); rc, e, raw, t = run(RING, 15); L = len(tone) // 2
    ck(rc == 0 and SANS(e), 'short ringtone runs clean')
    ck(t[2 * (L - 1)] == 0 and t[2 * L] == 0, 'loop point: last frame and the next first frame are both zero')
    ck(all(t[2 * (k * L + q)] == t[2 * q] for k in (1, 2, 4) for q in range(0, L, 37)), 'it loops: rounds 2, 3 and 5 equal the first')
    ck(t[2 * (L - F - 1)] == scaled(-8000, g) and t[2 * F] == scaled(8000, g), 'no fade outside the first and last 5 ms')
    put('ringtone.wav', open(os.path.join(SND, 'ringtone.wav'), 'rb').read())

# missing file: the built-in chime, quietly
os.rename(SD + '/notification.wav', SD + '/n.aside')
rc, e, raw, chime = run(ONCE, 15, 'once')
ck(rc == 0 and e == '' and SANS(e), 'no notification file: built-in chime, nothing on stderr')
ck(RATE * 17 // 10 <= len(chime) // 2 < RATE * 17 // 10 + RATE and max(map(abs, chime)) > 3000, 'the chime is 1.7 s of sound')
os.rename(SD + '/n.aside', SD + '/notification.wav')
def chime_like(s): return len(s) == len(chime) and s == chime

# bad files: the built-in chime, with the reason on stderr, never a crash
mono = [int(9000 * ((i % 60) < 30 and 1 or -1)) for i in range(RATE)]
bad = {
    '44.1 kHz': wav(mono, ch=1, rate=44100), '8-bit': wav(mono, ch=1, bits=8), '24-bit': wav(mono + mono, ch=2, bits=24),
    'float': wav(mono, ch=1, tag=3, bits=32), '6 channels': wav(mono * 6, ch=6), 'garbage': os.urandom(5000),
    'empty': b'', 'header only': wav([])[:44], 'too short (10 ms)': wav([1] * 960),
    'no fmt': b'RIFF\x00\x00\x00\x00WAVEdata\x10\x00\x00\x00' + b'\x01' * 16,
    'data before fmt': b'RIFF\x00\x00\x00\x00WAVEdata\x04\x00\x00\x00abcdfmt \x10\x00\x00\x00' + struct.pack('<HHIIHH', 1, 2, RATE, RATE * 4, 4, 16),
    'chunk length past the end': b'RIFF\x00\x00\x00\x00WAVEfmt \xff\xff\xff\x7f' + b'\x00' * 40,
    'tiny fmt': b'RIFF\x00\x00\x00\x00WAVEfmt \x04\x00\x00\x00\x01\x00\x02\x00data\x00\x00\x00\x00',
}
for what, blob in bad.items():
    put('notification.wav', blob); rc, e, raw, s = run(ONCE, 15, 'once')
    ck(rc == 0 and SANS(e) and chime_like(s) and (e.startswith('altos-ring: ') and 'built-in chime' in e), 'bad file (%s): built-in chime, reason given' % what)
os.symlink(SND + '/notification.wav', SD + '/link.wav'); put('notification.wav', b''); os.rename(SD + '/link.wav', SD + '/notification.wav')
rc, e, raw, s = run(ONCE, 15, 'once'); ck(rc == 0 and chime_like(s), 'a symlink is not followed')
put('notification.wav', b''); os.rename(SD + '/notification.wav', SD + '/n.f'); os.mkdir(SD + '/notification.wav')
rc, e, raw, s = run(ONCE, 15, 'once'); ck(rc == 0 and chime_like(s) and SANS(e), 'a directory in its place: built-in chime')
os.rename(SD + '/notification.wav', SD + '/d.aside')

# good variants: mono is played on both sides; a data chunk cut short plays what is there; extra chunks are skipped;
# WAVE_FORMAT_EXTENSIBLE PCM works; an odd-length chunk is padded; a long file stops after 5 s for a text
put('notification.wav', wav(mono, ch=1)); rc, e, raw, s = run(ONCE, 15, 'once')
ck(rc == 0 and e == '' and s[0::2][:RATE] == s[1::2][:RATE] and s[2 * 100] == scaled(mono[100], gain(15)), 'mono file: same sound on both sides')
blob = wav(mono, ch=1); put('notification.wav', blob[:44 + RATE]); rc, e, raw, s = run(ONCE, 15, 'once')
ck(rc == 0 and SANS(e) and len(s) // 2 >= RATE // 2 and s[2 * (RATE // 2 - 1)] == scaled(mono[RATE // 2 - 1], gain(15)), 'cut-short data chunk: plays the half that is there')
b2 = wav(mono, ch=1); b2 = b2[:12] + b'LIST\x03\x00\x00\x00abc\x00' + b2[12:]; put('notification.wav', b2); rc, e, raw, s = run(ONCE, 15, 'once')
ck(rc == 0 and e == '' and s[2 * 10] == scaled(mono[10], gain(15)), 'odd-length LIST chunk before fmt is skipped')
ext = struct.pack('<HHI', 22, 16, 3) + struct.pack('<H', 1) + b'\x00\x00\x00\x00\x10\x00\x80\x00\x00\xaa\x00\x38\x9b\x71'
put('notification.wav', wav(mono, ch=1, tag=0xFFFE, extra=ext)); rc, e, raw, s = run(ONCE, 15, 'once')
ck(rc == 0 and e == '' and s[2 * 10] == scaled(mono[10], gain(15)), 'WAVE_FORMAT_EXTENSIBLE PCM plays')
put('notification.wav', wav(mono * 8, ch=1)); rc, e, raw, s = run(ONCE, 15, 'once')
ck(rc == 0 and 5 * RATE <= len(s) // 2 < 5 * RATE + RATE and not any(s[2 * 5 * RATE:]), 'an 8 s text sound stops at 5 s')
put('ringtone.wav', wav(mono * 8, ch=1)); rc, e, raw, s = run(RING, 0)
ck(rc == 0 and raw is None, 'ringing at level 0 (Vibrate) opens no sound')

# fuzz: mutated headers and lengths of a good file never crash or trip ASan/UBSan
random.seed(62); good = wav(mono[:4800] * 2, ch=2); crashes = 0
for i in range(300):
    b = bytearray(good)
    for _ in range(random.randint(1, 6)):
        j = random.randrange(0, 60); b[j] = random.randrange(256)
    if random.random() < 0.3: b = b[:random.randrange(len(b))]
    put('notification.wav', bytes(b)); rc, e, raw, s = run(ONCE, 15, 'once')
    if rc != 0 or not SANS(e): crashes += 1; print(e[:400])
ck(crashes == 0, '300 mutated WAV files: no crash, no sanitizer report')
put('notification.wav', open(os.path.join(SND, 'notification.wav'), 'rb').read())
print('altos-ring: %d checks, failed checks=%d' % (checks, fails))
sys.exit(1 if fails else 0)
