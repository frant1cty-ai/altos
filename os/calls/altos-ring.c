/* altos-ring LEVEL [once] : ring for an incoming call until SIGTERM; "once": the text alert, one sound and a short buzz.
   The sound is the user's own: SOUND_DIR/ringtone.wav (looped while the call rings) and SOUND_DIR/notification.wav (played once),
   16-bit PCM WAV at 48 kHz, mono or stereo (tools/mksounds.sh makes them). A missing or unreadable file falls back to the
   built-in two-note chime. Plays through the speaker on the second playback stream (hw:0,1, "MultiMedia2", so it never clashes
   with YouTube on hw:0,0) at the user's volume level 0..15, plus the vibration motor (qti-haptics), which buzzes every 4 s while
   ringing whatever the sound. Level 0 only vibrates. Started and stopped by altos-phoned (calls) and altos-term (texts), which
   apply the sound mode: Vibrate passes level 0, Silent starts nothing. */
#define _GNU_SOURCE
#include <alsa/asoundlib.h>
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <math.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>
#ifndef SOUND_DIR
#define SOUND_DIR "/usr/share/altos/sounds"
#endif
#ifndef RING_PCM
#define RING_PCM "hw:0,1"
#endif
#define RATE 48000
#define CYCLE (RATE * 4) /* one buzz (and built-in chime) cycle: 4 s */
#define MAX_FRAMES ((long)RATE * 60) /* a sound file is at most 60 s (11.5 MB) */
#define ONCE_MAX ((long)RATE * 5) /* the text alert stops after 5 s however long its file is */
#define FADE (RATE / 200) /* 5 ms fade at each end of a looped ringtone, so the loop does not click */
static volatile sig_atomic_t quit;
static void stop(int s) { (void)s; quit = 1; }
static int haptics(void) { /* the motor's event device, found by name */
  char p[64], n[64];
  for (int i = 0; i < 16; i++) { snprintf(p, 64, "/dev/input/event%d", i); int d = open(p, O_RDWR | O_CLOEXEC); if (d < 0) continue;
    n[0] = 0; ioctl(d, EVIOCGNAME(63), n); if (!strcmp(n, "qti-haptics")) return d; close(d); }
  return -1;
}
static void buzz(int d, int id, int on) { struct input_event e; memset(&e, 0, sizeof e); e.type = EV_FF; e.code = id; e.value = on; if (write(d, &e, sizeof e) < 0) {} }
/* sample k of a ring cycle: two soft bell notes (E6 then C6) at 0 s and 0.5 s, then quiet */
static double tone(long k) {
  double t = (double)k / RATE, v = 0;
  for (int n = 0; n < 2; n++) { double s = t - n * 0.5, f = n ? 1046.5 : 1318.5; if (s >= 0 && s < 1.6) v += sin(2 * M_PI * f * s) * exp(-3.2 * s) * (s < 0.005 ? s / 0.005 : 1) + 0.25 * sin(4 * M_PI * f * s) * exp(-6 * s); }
  return v * 0.5;
}
static uint32_t le32(const unsigned char *b) { return b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24; }
static unsigned le16(const unsigned char *b) { return b[0] | b[1] << 8; }
/* the file's samples as interleaved stereo, or 0 (with the reason on stderr) when it is missing or not 16-bit PCM at 48 kHz */
static int16_t *load_wav(const char *path, long *frames) {
  int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW); struct stat st; unsigned char *d = 0; int16_t *out = 0; const char *why = 0;
  if (fd < 0) return 0; /* no file: the built-in chime, quietly */
  if (fstat(fd, &st) < 0 || !S_ISREG(st.st_mode) || st.st_size < 44 || st.st_size > 44 + MAX_FRAMES * 4 + 65536) { why = "not a file of a usable size"; goto done; }
  if (!(d = malloc(st.st_size))) { why = "out of memory"; goto done; }
  for (off_t got = 0; got < st.st_size;) { ssize_t r = read(fd, d + got, st.st_size - got); if (r <= 0) { why = "read failed"; goto done; } got += r; }
  if (memcmp(d, "RIFF", 4) || memcmp(d + 8, "WAVE", 4)) { why = "not a WAV file"; goto done; }
  size_t n = st.st_size, at = 12, data = 0, dlen = 0; unsigned ch = 0, fmt_ok = 0;
  while (at + 8 <= n) { /* chunks: fmt must come before data; others (LIST, fact...) are skipped */
    uint32_t len = le32(d + at + 4); size_t body = at + 8;
    if (len > n - body) { if (!memcmp(d + at, "data", 4)) len = n - body; else break; } /* a data chunk cut short: play what is there */
    if (!memcmp(d + at, "fmt ", 4) && len >= 16) {
      unsigned tag = le16(d + body); ch = le16(d + body + 2);
      if (tag == 0xFFFE && len >= 40) tag = le16(d + body + 24); /* WAVE_FORMAT_EXTENSIBLE: the real format is in its GUID */
      fmt_ok = tag == 1 && (ch == 1 || ch == 2) && le32(d + body + 4) == RATE && le16(d + body + 14) == 16;
      if (!fmt_ok) { why = "not 16-bit PCM, mono or stereo, at 48 kHz (convert it with tools/mksounds.sh)"; goto done; }
    } else if (!memcmp(d + at, "data", 4)) { if (!fmt_ok) { why = "data before its format"; goto done; } data = body; dlen = len; break; }
    at = body + len + (len & 1);
  }
  if (!data) { why = "no sound data"; goto done; }
  long f = dlen / (2 * ch); if (f > MAX_FRAMES) f = MAX_FRAMES;
  if (f < RATE / 20) { why = "shorter than 50 ms"; goto done; }
  if (!(out = malloc(f * 4))) { why = "out of memory"; goto done; }
  for (long i = 0; i < f; i++) for (unsigned c = 0; c < 2; c++) out[2 * i + c] = (int16_t)le16(d + data + 2 * (i * ch + (ch == 2 ? c : 0)));
  *frames = f;
done:
  if (why) fprintf(stderr, "altos-ring: %s: %s, using the built-in chime\n", path, why);
  free(d); close(fd); return out;
}
int main(int c, char **v) {
  int level = c > 1 ? atoi(v[1]) : 6; if (level < 0) level = 0; if (level > 15) level = 15;
  int once = c > 2 && !strcmp(v[2], "once"); long done = 0;
  signal(SIGTERM, stop); signal(SIGINT, stop); signal(SIGHUP, stop);
  double gain = level ? 0.55 * pow(10, (level - 15) * 3 / 20.0) : 0; /* 3 dB a step, like the YouTube volume */
  long nf = 0; int16_t *snd = gain > 0 ? load_wav(once ? SOUND_DIR "/notification.wav" : SOUND_DIR "/ringtone.wav", &nf) : 0;
  long end = once ? (snd ? (nf < ONCE_MAX ? nf : ONCE_MAX) : RATE * 17 / 10) : -1; /* once: the whole file, or the chime's 1.7 s */
  int hd = haptics(), hid = -1;
  if (hd >= 0) { struct ff_effect e; memset(&e, 0, sizeof e); e.type = FF_CONSTANT; e.id = -1; e.u.constant.level = 0x5fff; e.replay.length = once ? 250 : 700; if (!ioctl(hd, EVIOCSFF, &e)) hid = e.id; }
  snd_pcm_t *p = 0; static int16_t buf[48000 * 2]; snd_pcm_uframes_t per = 1024, bsz;
  if (gain > 0) {
    if (snd_pcm_open(&p, RING_PCM, SND_PCM_STREAM_PLAYBACK, 0) < 0 || snd_pcm_set_params(p, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2, RATE, 1, 500000) < 0) { if (p) snd_pcm_close(p); p = 0; fprintf(stderr, "altos-ring: no speaker, vibrating only\n"); }
    /* this driver takes exactly one period per write: a partial one stalls the stream */
    else if (snd_pcm_get_params(p, &bsz, &per) < 0 || per < 64 || per > 48000) { snd_pcm_close(p); p = 0; fprintf(stderr, "altos-ring: odd period, vibrating only\n"); }
  }
  long k = 0, pos = 0; /* k: place in the 4 s buzz cycle; pos: place in the sound */
  while (!quit) {
    if (once && done >= end) break;
    if (k == 0 && hid >= 0 && !(once && done)) buzz(hd, hid, 1);
    if (p) {
      for (snd_pcm_uframes_t i = 0; i < per; i++) {
        double l, r;
        if (once && done + (long)i >= end) l = r = 0; /* the last period is padded with silence */
        else if (snd) { long q = pos % nf; double fade = once ? 1 : q < FADE ? (double)q / FADE : nf - q <= FADE ? (double)(nf - 1 - q) / FADE : 1;
          l = snd[2 * q] / 32768.0 * fade; r = snd[2 * q + 1] / 32768.0 * fade; pos++; }
        else l = r = tone((k + i) % CYCLE);
        buf[2 * i] = (int16_t)lrint(32767 * gain * l); buf[2 * i + 1] = (int16_t)lrint(32767 * gain * r);
      }
      snd_pcm_sframes_t w = snd_pcm_writei(p, buf, per); if (w < 0 && snd_pcm_recover(p, w, 1) < 0) { snd_pcm_close(p); p = 0; }
      k = (k + per) % CYCLE; done += per;
    } else { usleep(100000); k = (k + RATE / 10) % CYCLE; if (k < RATE / 10) k = 0; done += RATE / 10; }
#ifdef TEST_FRAMES
    if (done >= TEST_FRAMES) break; /* tests only: stop a ring after this many frames */
#endif
  }
  if (p) { if (once && !quit) snd_pcm_drain(p); else snd_pcm_drop(p); snd_pcm_close(p); } /* a text alert plays to its end */
  if (hid >= 0) { buzz(hd, hid, 0); ioctl(hd, EVIOCRMFF, hid); }
  free(snd); return 0;
}
