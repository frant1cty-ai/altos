/* altos-play: mpv (libmpv) drawing into memory shared with altos-term. Runs unprivileged in a chroot.
   fd 3 = channel, fd 4 = three frame slots. URLs arrive on a FIFO that only this user can write. */
#define _GNU_SOURCE
#include "altos-video.h"
#include <errno.h>
#include <fcntl.h>
#include <mpv/client.h>
#include <mpv/render.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifndef FIFO
#define FIFO "/run/altos-play/url"
#endif
static int ev, slotfree[VSLOTS] = {1, 1, 1}, blocked = 1, full; /* full: V_MODE 1, the picture turned clockwise for landscape */ static uint32_t epoch; static mpv_handle *m; static time_t lastreload = -10;
static void wake(void *u) { (void)u; uint64_t one = 1; if (write(ev, &one, 8) < 0) {} }
static void tell(uint32_t type, uint32_t a) { struct vmsg x = {VMAGIC, type, a, epoch}; send(3, &x, sizeof x, MSG_DONTWAIT | MSG_NOSIGNAL); }
static void cmd(const char *a, const char *b, const char *c) { const char *v[] = {a, b, c, 0}; mpv_command_async(m, 0, v); }
static int urlok(const char *u) { /* only plain YouTube watch links, nothing that mpv or yt-dlp could read as an option */
  static const char *h[] = {"https://www.youtube.com/watch?v=", "https://youtube.com/watch?v=", "https://youtu.be/", 0};
  for (int i = 0; h[i]; i++) { size_t n = strlen(h[i]); if (strncmp(u, h[i], n)) continue; const char *q = u + n; if (strlen(q) != 11) return 0;
    return strspn(q, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") == 11; }
  return 0; }
int main(int c, char **v) {
  if (c > 1 && !strcmp(v[1], "--check-url")) return c > 2 && urlok(v[2]) ? 0 : 1;
  signal(SIGPIPE, SIG_IGN); umask(077); ev = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC); fcntl(3, F_SETFD, FD_CLOEXEC); fcntl(4, F_SETFD, FD_CLOEXEC);
  uint8_t *mem = mmap(0, VFRAME * VSLOTS, PROT_READ | PROT_WRITE, MAP_SHARED, 4, 0); if (mem == MAP_FAILED) return 1;
  unlink(FIFO); if (mkfifo(FIFO, 0600)) return 1; int uf = open(FIFO, O_RDWR | O_NONBLOCK | O_CLOEXEC); if (uf < 0) return 1;
  if (!(m = mpv_create())) return 1;
  static const char *o[][2] = {{"config", "no"}, {"vo", "libmpv"}, {"hwdec", "no"}, {"idle", "yes"}, {"input-default-bindings", "no"}, {"input-terminal", "no"}, {"terminal", "no"}, {"profile", "sw-fast"}, {"sws-allow-zimg", "no"}, {"sws-scaler", "fast-bilinear"}, {"cache", "yes"}, {"demuxer-max-bytes", "48MiB"}, {"demuxer-max-back-bytes", "8MiB"}, {"vd-lavc-threads", "4"}, {"osc", "no"}, {"osd-level", "0"}, {"audio-display", "no"}, {"ytdl", "yes"}, {"ytdl-format", "bestvideo[vcodec^=avc1][height<=480][fps<=30]+bestaudio[ext=m4a]/best[height<=480]"}, {0, 0}};
  for (int i = 0; o[i][0]; i++) mpv_set_option_string(m, o[i][0], o[i][1]);
  mpv_set_option_string(m, "pause", "yes"); /* nothing plays until the terminal allows it */
  /* sound: the jail holds only the playback device; the mixer is set by root at startup. Volume starts at 0 and
     follows the terminal's V_VOLUME. Without a sound card it falls back to no sound. */
  mpv_set_option_string(m, "ao", "alsa"); mpv_set_option_string(m, "audio-device", "alsa/plughw:0,0");
  mpv_set_option_string(m, "audio-fallback-to-null", "yes"); mpv_set_option_string(m, "volume", "0"); mpv_set_option_string(m, "volume-max", "100");
  /* The phone's PCM driver refuses most buffer requests (which ones depends on rate and channels) and then falls back to 5.6 s in
     348 ms periods; its position only moves once a period, so mpv misjudges the sound by about 0.6 s and drops nearly every video
     frame. Always 16-bit stereo 48 kHz with 160 ms in 8 periods: accepted, 20 ms periods (exact sync); mpv's own 1 s buffer covers
     the hiccups. After a sound underrun this driver stalls every write until the device is reopened (ao-reload, below). */
  mpv_set_option_string(m, "audio-format", "s16"); mpv_set_option_string(m, "audio-samplerate", "48000"); mpv_set_option_string(m, "audio-channels", "stereo");
  mpv_set_option_string(m, "alsa-buffer-time", "160000"); mpv_set_option_string(m, "alsa-periods", "8");
  mpv_set_option_string(m, "audio-buffer", "1");
  if (mpv_initialize(m) < 0) return 1;
#ifdef TEST_LOG
  mpv_request_log_messages(m, "info");
#else
  mpv_request_log_messages(m, "warn");
#endif
  mpv_render_context *r; mpv_render_param cp[] = {{MPV_RENDER_PARAM_API_TYPE, (void *)MPV_RENDER_API_TYPE_SW}, {0, 0}}; if (mpv_render_context_create(&r, m, cp) < 0) return 1;
  mpv_set_wakeup_callback(m, wake, 0); mpv_render_context_set_update_callback(r, wake, 0);
  int redraw = 0; char line[256]; size_t ln = 0;
#ifdef TEST_FILE
  cmd("loadfile", TEST_FILE, 0);
#endif
  for (;;) {
    struct pollfd p[3] = {{3, POLLIN, 0}, {uf, POLLIN, 0}, {ev, POLLIN, 0}}; if (poll(p, 3, -1) < 0 && errno != EINTR) break;
    uint64_t z; if (read(ev, &z, 8) < 0) {}
    struct vmsg x; ssize_t n;
    while ((n = recv(3, &x, sizeof x, MSG_DONTWAIT | MSG_TRUNC)) > 0) {
      if (n != sizeof x || x.magic != VMAGIC) goto out;
      if (x.type == V_RELEASE && x.a < VSLOTS) slotfree[x.a] = 1;
      else if (x.type == V_PAUSE) { blocked = 1; mpv_set_property_string(m, "pause", "yes"); }
      else if (x.type == V_EPOCH) { epoch = x.epoch; blocked = 0; redraw = 1; for (int i = 0; i < VSLOTS; i++) slotfree[i] = 1; }
      else if (x.type == V_TOGGLE) cmd("cycle", "pause", 0);
      else if (x.type == V_SEEK) { char b[16]; int d = (int)x.a - 1000; if (d > 600) d = 600; if (d < -600) d = -600; snprintf(b, 16, "%d", d); cmd("seek", b, "relative");
        /* the driver breaks on the reset a seek does: start the sound on a freshly opened device instead */
        cmd("ao-reload", 0, 0); struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); lastreload = ts.tv_sec; }
      else if (x.type == V_STOP) cmd("stop", 0, 0);
      else if (x.type == V_MODE && x.a <= 1) { if ((int)x.a != full) { full = x.a; cmd("vf", full ? "set" : "clr", full ? "transpose=clock" : ""); } redraw = 1; }
      else if (x.type == V_VOLUME && x.a <= 100) { char b[8]; snprintf(b, 8, "%u", x.a); mpv_set_property_string(m, "volume", b); }
    }
    if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) break; /* altos-term is gone */
    char b[256]; ssize_t k; while ((k = read(uf, b, sizeof b)) > 0) for (ssize_t i = 0; i < k; i++) { if (b[i] != '\n') { if (ln < sizeof line) line[ln++] = b[i]; continue; }
      if (ln && ln < sizeof line) { line[ln] = 0; if (strlen(line) == ln && urlok(line)) { mpv_set_property_string(m, "pause", blocked ? "yes" : "no"); cmd("loadfile", line, 0); } } ln = 0; }
    mpv_event *e; while ((e = mpv_wait_event(m, 0))->event_id != MPV_EVENT_NONE) { if (e->event_id == MPV_EVENT_SHUTDOWN) goto out;
#ifdef TEST_LOG
      if (e->event_id == MPV_EVENT_LOG_MESSAGE) { mpv_event_log_message *l = e->data; fprintf(stderr, "[%s] %s", l->prefix, l->text); }
#endif
      if (e->event_id == MPV_EVENT_LOG_MESSAGE) { mpv_event_log_message *l = e->data; /* sound underrun: reopen the device before the driver stalls */
        if (l->prefix && l->text && ((!strcmp(l->prefix, "cplayer") && strstr(l->text, "underrun detected")) || (!strcmp(l->prefix, "ao/alsa") && strstr(l->text, "timed out")))) {
          struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); if (ts.tv_sec - lastreload >= 2) { lastreload = ts.tv_sec; cmd("ao-reload", 0, 0); } } }
      if (e->event_id == MPV_EVENT_END_FILE) tell(V_HIDE, 0); }
    uint64_t f = mpv_render_context_update(r); int play = 0; mpv_get_property(m, "idle-active", MPV_FORMAT_FLAG, &play); play = !play; int vid = 0; mpv_get_property(m, "vo-configured", MPV_FORMAT_FLAG, &vid); play = play && vid;
    if ((f & MPV_RENDER_UPDATE_FRAME) || (redraw && play)) {
      int s = -1, skip = 1, sz[2] = {VW, full ? VHF : VH}; size_t st = VW * 4; for (int i = 0; i < VSLOTS; i++) if (slotfree[i]) { s = i; break; }
      /* right way round for the mode: the turn filter takes a moment to come and go, and frames from the other mode are not sent */
      int64_t pw = 0, ph = 0, ow = 0, oh = 0, turned = 0; mpv_get_property(m, "video-params/w", MPV_FORMAT_INT64, &pw); mpv_get_property(m, "video-params/h", MPV_FORMAT_INT64, &ph);
      mpv_get_property(m, "video-out-params/w", MPV_FORMAT_INT64, &ow); mpv_get_property(m, "video-out-params/h", MPV_FORMAT_INT64, &oh);
      int known = pw > 0 && ph > 0 && ow > 0 && oh > 0 && pw != ph; if (known) turned = ow == ph && oh == pw;
      int show = s >= 0 && !blocked && play && (!known || turned == full);
      mpv_render_param q[] = {{MPV_RENDER_PARAM_SW_SIZE, sz}, {MPV_RENDER_PARAM_SW_FORMAT, (void *)"rgb0"}, {MPV_RENDER_PARAM_SW_STRIDE, &st}, {MPV_RENDER_PARAM_SW_POINTER, mem + VFRAME * (s < 0 ? 0 : s)}, {show ? MPV_RENDER_PARAM_INVALID : MPV_RENDER_PARAM_SKIP_RENDERING, &skip}, {0, 0}};
      mpv_render_context_render(r, q); mpv_render_context_report_swap(r); if (show) { redraw = 0; slotfree[s] = 0; tell(V_FRAME, s); }
    }
  }
out: mpv_render_context_free(r); mpv_terminate_destroy(m); unlink(FIFO); return 0;
}
