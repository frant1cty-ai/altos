/* altos-ring LEVEL [once] : ring for an incoming call until SIGTERM; "once": one short chime and buzz for a new text. A two-note chime through the speaker on the second playback
   stream (hw:0,1, "MultiMedia2", so it never clashes with YouTube on hw:0,0) at the user's volume level 0..15, plus the
   vibration motor (qti-haptics). Level 0 only vibrates. Started and stopped by altos-phoned. */
#define _GNU_SOURCE
#include <alsa/asoundlib.h>
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#define RATE 48000
#define CYCLE (RATE * 4) /* one ring cycle: 4 s */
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
static double tone(int k) {
  double t = (double)k / RATE, v = 0;
  for (int n = 0; n < 2; n++) { double s = t - n * 0.5, f = n ? 1046.5 : 1318.5; if (s >= 0 && s < 1.6) v += sin(2 * M_PI * f * s) * exp(-3.2 * s) * (s < 0.005 ? s / 0.005 : 1) + 0.25 * sin(4 * M_PI * f * s) * exp(-6 * s); }
  return v * 0.5;
}
int main(int c, char **v) {
  int level = c > 1 ? atoi(v[1]) : 6; if (level < 0) level = 0; if (level > 15) level = 15;
  int once = c > 2 && !strcmp(v[2], "once"); long done = 0; /* once: about 1.7 s, the two notes and one short buzz */
  signal(SIGTERM, stop); signal(SIGINT, stop); signal(SIGHUP, stop);
  double gain = level ? 0.55 * pow(10, (level - 15) * 3 / 20.0) : 0; /* 3 dB a step, like the YouTube volume */
  int hd = haptics(), hid = -1;
  if (hd >= 0) { struct ff_effect e; memset(&e, 0, sizeof e); e.type = FF_CONSTANT; e.id = -1; e.u.constant.level = 0x5fff; e.replay.length = once ? 250 : 700; if (!ioctl(hd, EVIOCSFF, &e)) hid = e.id; }
  snd_pcm_t *p = 0; static int16_t buf[48000 * 2]; snd_pcm_uframes_t per = 1024, bsz;
  if (gain > 0) {
    if (snd_pcm_open(&p, "hw:0,1", SND_PCM_STREAM_PLAYBACK, 0) < 0 || snd_pcm_set_params(p, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2, RATE, 1, 500000) < 0) { if (p) snd_pcm_close(p); p = 0; fprintf(stderr, "altos-ring: no speaker, vibrating only\n"); }
    /* this driver takes exactly one period per write: a partial one stalls the stream */
    else if (snd_pcm_get_params(p, &bsz, &per) < 0 || per < 64 || per > 48000) { snd_pcm_close(p); p = 0; fprintf(stderr, "altos-ring: odd period, vibrating only\n"); }
  }
  int k = 0;
  while (!quit) {
    if (once && done >= RATE * 17 / 10) break;
    if (k == 0 && hid >= 0 && !(once && done)) buzz(hd, hid, 1);
    if (p) {
      for (snd_pcm_uframes_t i = 0; i < per; i++) { int16_t s = (int16_t)(32767 * gain * tone((k + i) % CYCLE)); buf[2 * i] = buf[2 * i + 1] = s; }
      snd_pcm_sframes_t w = snd_pcm_writei(p, buf, per); if (w < 0 && snd_pcm_recover(p, w, 1) < 0) { snd_pcm_close(p); p = 0; }
      k = (k + per) % CYCLE; done += per;
    } else { usleep(100000); k = (k + RATE / 10) % CYCLE; if (k < RATE / 10) k = 0; done += RATE / 10; }
  }
  if (p) { if (once && !quit) snd_pcm_drain(p); else snd_pcm_drop(p); snd_pcm_close(p); } /* a chime plays to its end */
  if (hid >= 0) { buzz(hd, hid, 0); ioctl(hd, EVIOCRMFF, hid); }
  return 0;
}
