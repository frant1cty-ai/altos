/* callpcm: open the voice-call device (hw:0,2, "VoiceMMode1") both ways with no data flowing. That starts the ADSP's voice
   session, which carries call audio between the modem and the codec directly. Runs until SIGTERM/SIGINT, then stops it.
   Started only by altos-callaudio, which sets and clears the mixer around it. */
#include <alsa/asoundlib.h>
#include <signal.h>
#include <stdio.h>
#include <unistd.h>
static volatile sig_atomic_t quit;
static void stop(int s) { (void)s; quit = 1; }
static snd_pcm_t *open1(snd_pcm_stream_t dir) {
  snd_pcm_t *p; snd_pcm_hw_params_t *h; int e;
  if ((e = snd_pcm_open(&p, "hw:0,2", dir, 0)) < 0) { fprintf(stderr, "open %s: %s\n", dir ? "capture" : "playback", snd_strerror(e)); return 0; }
  snd_pcm_hw_params_alloca(&h); snd_pcm_hw_params_any(p, h);
  if ((e = snd_pcm_hw_params_set_access(p, h, SND_PCM_ACCESS_RW_INTERLEAVED)) < 0 || (e = snd_pcm_hw_params_set_format(p, h, SND_PCM_FORMAT_S16_LE)) < 0 ||
      (e = snd_pcm_hw_params_set_channels(p, h, 1)) < 0 || (e = snd_pcm_hw_params_set_rate(p, h, 8000, 0)) < 0 || (e = snd_pcm_hw_params(p, h)) < 0 ||
      (e = snd_pcm_prepare(p)) < 0 || (e = snd_pcm_start(p)) < 0) { fprintf(stderr, "start %s: %s\n", dir ? "capture" : "playback", snd_strerror(e)); snd_pcm_close(p); return 0; }
  return p;
}
int main(void) {
  signal(SIGTERM, stop); signal(SIGINT, stop); signal(SIGHUP, stop);
  snd_pcm_t *rx = open1(SND_PCM_STREAM_PLAYBACK), *tx = rx ? open1(SND_PCM_STREAM_CAPTURE) : 0;
  if (!rx || !tx) { if (rx) { snd_pcm_drop(rx); snd_pcm_close(rx); } return 1; }
  printf("voice path started\n"); fflush(stdout);
  for (int i = 0; !quit && i < 2 * 3600 * 10; i++) usleep(100000); /* at most 2 hours */
  snd_pcm_drop(tx); snd_pcm_drop(rx); snd_pcm_close(tx); snd_pcm_close(rx);
  printf("voice path stopped\n"); return 0;
}
