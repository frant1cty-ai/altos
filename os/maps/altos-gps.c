/* altos-gps: the phone's position for Maps, from the modem's location service (QMI LOC, QRTR service 16), the same way
   altos-phoned talks to the voice service. altos-term starts it (as root) only while the Maps page is on screen, unlocked,
   with the screen on and no call, and stops it otherwise; it also stops when altos-term closes its input.
   It writes nothing to any file, NV item or partition, and never changes the engine lock.

   stdout, one line each:  F LAT LON ACC     a fix (degrees, metres of horizontal uncertainty)
                           S INVIEW USED     satellites in view and used (from the modem's NMEA)
                           W                 waiting: session running, no fix yet
                           X REASON          stopped for good: noservice, refused, locked, socket
   Session: periodic fixes one second apart with intermediate reports; STOP and unregister on exit. */
#define _GNU_SOURCE
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#ifndef TEST_SOCK
struct sq { unsigned short fam; unsigned int node, port; }; static struct sq to;
#endif
static int s = -1; static uint16_t txn = 300; static volatile sig_atomic_t stop_now;
static long ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000; }
static void on_sig(int x) { (void)x; stop_now = 1; }
static void say(const char *f, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *f, ...) { char b[128]; va_list a; va_start(a, f); int n = vsnprintf(b, sizeof b, f, a); va_end(a); if (n > 0 && write(1, b, (size_t)n) != n) stop_now = 1; }

static int lookup(void) {
#ifdef TEST_SOCK
  return 16;
#else
  FILE *f = popen("qrtr-lookup 2>/dev/null", "r"); int p = -1; char l[256];
  while (f && fgets(l, sizeof l, f)) { int sv, v, i, n, po; if (sscanf(l, "%d %d %d %d %d", &sv, &v, &i, &n, &po) == 5 && sv == 16 && n == 0 && p < 0) p = po; }
  if (f) pclose(f);
  return p;
#endif
}
static int msend(const uint8_t *m, int n) {
#ifdef TEST_SOCK
  return send(s, m, n, 0) == n ? 0 : -1;
#else
  return sendto(s, m, n, 0, (void *)&to, sizeof to) == n ? 0 : -1;
#endif
}
static const uint8_t *tlv(const uint8_t *m, int n, int t, int *len) {
  int i = 7; while (i + 3 <= n) { int tt = m[i], l = m[i + 1] | m[i + 2] << 8; if (i + 3 + l > n) return 0; if (tt == t) { *len = l; return m + i + 3; } i += 3 + l; } return 0;
}
static uint32_t u32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static int req(uint16_t id, const uint8_t *t, int tl) {
  uint8_t m[64]; if (tl > 56) return -1; txn++; m[0] = 0; m[1] = txn; m[2] = txn >> 8; m[3] = id; m[4] = id >> 8; m[5] = tl; m[6] = tl >> 8;
  if (tl) memcpy(m + 7, t, tl); return msend(m, 7 + tl) ? -1 : txn;
}
static int inview = -1, used = -1, fixq; static long lastw;
static void nmea(const char *z) {
  size_t n = strlen(z); if (n < 7 || z[0] != '$') return;
  if (!strncmp(z + 3, "GSV", 3)) { int tot, idx, iv; if (sscanf(z + 7, "%d,%d,%d", &tot, &idx, &iv) == 3 && idx == 1 && iv >= 0 && iv < 200 && z[2] == 'P') { if (iv != inview) { inview = iv; say("S %d %d\n", inview, used < 0 ? 0 : used); } } }
  else if (!strncmp(z + 3, "GGA", 3)) { const char *p = z; int f = 0; while (*p && f < 6) if (*p++ == ',') f++; int q = atoi(p); while (*p && *p != ',') p++; int u = *p ? atoi(p + 1) : 0;
    fixq = q; if (u >= 0 && u < 200 && u != used) { used = u; say("S %d %d\n", inview < 0 ? 0 : inview, used); } }
}
/* one message from the modem; returns 1 when it answers request x (result in *res) */
static int handle(const uint8_t *m, int n, int x, int *res) {
  if (n < 7) return 0; int id = m[3] | m[4] << 8, l; const uint8_t *v;
  if (m[0] == 2) { if (x >= 0 && (m[1] | m[2] << 8) == x) { v = tlv(m, n, 2, &l); *res = v && l >= 4 ? (v[0] | v[1] << 8) : -1; return 1; } return 0; }
  if (m[0] != 4) return 0;
  if (id == 0x24) { /* position report: status, then latitude, longitude (doubles), horizontal uncertainty (float) */
    v = tlv(m, n, 1, &l); uint32_t st = v && l >= 4 ? u32(v) : 99; double la, lo; float hu = -1;
    const uint8_t *a = tlv(m, n, 0x10, &l); int la_ok = a && l == 8; const uint8_t *b = tlv(m, n, 0x11, &l); int lo_ok = b && l == 8;
    if ((v = tlv(m, n, 0x12, &l)) && l == 4) memcpy(&hu, v, 4);
    if (la_ok && lo_ok) { memcpy(&la, a, 8); memcpy(&lo, b, 8); }
    if ((st == 0 || st == 1) && la_ok && lo_ok && la >= -90 && la <= 90 && lo >= -180 && lo <= 180 && la == la && lo == lo && hu > 0 && hu < 100000) say("F %.7f %.7f %.0f\n", la, lo, hu);
    else if (st == 7) { say("X locked\n"); stop_now = 2; }
  } else if (id == 0x26) { v = tlv(m, n, 1, &l); if (v && l > 0) { char z[256]; int k = l < 255 ? l : 255; memcpy(z, v, k); z[k] = 0; z[strcspn(z, "\r\n")] = 0; nmea(z); } }
  else if (id == 0x3B) { v = tlv(m, n, 0x10, &l); if (v && l >= 4 && (u32(v) == 2 || u32(v) == 4)) { say("X locked\n"); stop_now = 2; } }
  return 0;
}
/* send a request and wait (handling whatever else comes) for its answer; the QMI result, or -1 */
static int ask(uint16_t id, const uint8_t *t, int tl) {
  int x = req(id, t, tl), res = -1; if (x < 0) return -1; long end = ms() + 3000; uint8_t m[4096];
  while (ms() < end) { struct pollfd p = {s, POLLIN, 0}; int left = (int)(end - ms()); if (poll(&p, 1, left < 0 ? 0 : left) <= 0) continue;
    int n = recv(s, m, sizeof m, 0); if (n > 0 && handle(m, n, x, &res)) return res; }
  return -1;
}
int main(void) {
  signal(SIGINT, on_sig); signal(SIGTERM, on_sig); signal(SIGHUP, on_sig); signal(SIGPIPE, on_sig); setvbuf(stdout, 0, _IONBF, 0);
  int p = lookup(); if (p < 0) { say("X noservice\n"); return 1; }
#ifdef TEST_SOCK
  struct sockaddr_un a = {.sun_family = AF_UNIX}; snprintf(a.sun_path, sizeof a.sun_path, "%s", getenv("GPS_SOCK") ? getenv("GPS_SOCK") : "./gps.sock");
  s = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0); if (s < 0 || connect(s, (void *)&a, sizeof a)) { say("X socket\n"); return 1; }
#else
  s = socket(42, SOCK_DGRAM | SOCK_CLOEXEC, 0); if (s < 0) { say("X socket\n"); return 1; } to.fam = 42; to.node = 0; to.port = p;
#endif
  ask(0x3B, 0, 0); /* engine lock: only read; a locked engine ends here */
  if (stop_now == 2) return 1;
  uint8_t t[32]; uint64_t mask = 0x1 | 0x4; /* position reports and NMEA */
  t[0] = 1; t[1] = 8; t[2] = 0; memcpy(t + 3, &mask, 8);
  if (ask(0x21, t, 11) != 0) { say("X refused\n"); return 1; }
  int k = 0; t[k++] = 1; t[k++] = 1; t[k++] = 0; t[k++] = 1;                           /* session 1 */
  t[k++] = 0x10; t[k++] = 4; t[k++] = 0; t[k++] = 1; t[k++] = 0; t[k++] = 0; t[k++] = 0; /* periodic */
  t[k++] = 0x12; t[k++] = 4; t[k++] = 0; t[k++] = 1; t[k++] = 0; t[k++] = 0; t[k++] = 0; /* intermediate reports on */
  t[k++] = 0x13; t[k++] = 4; t[k++] = 0; t[k++] = 0xe8; t[k++] = 0x03; t[k++] = 0; t[k++] = 0; /* 1000 ms */
  int started = ask(0x22, t, k) == 0;
  if (!started) say("X refused\n");
  uint8_t m[4096]; lastw = ms();
  while (started && !stop_now) {
    struct pollfd pf[2] = {{s, POLLIN, 0}, {0, POLLIN, 0}};
    if (poll(pf, 2, 1000) < 0) { if (errno == EINTR) continue; break; }
    if (pf[1].revents) { char b[64]; ssize_t r = read(0, b, sizeof b); if (r <= 0) break; } /* altos-term went away */
    if (pf[0].revents & POLLIN) { int n = recv(s, m, sizeof m, 0); int res; if (n > 0) handle(m, n, -1, &res); else if (n == 0) break; }
    if (ms() - lastw > 5000) { lastw = ms(); if (!fixq) say("W\n"); }
  }
  int was = stop_now; stop_now = 0;
  if (started) { t[0] = 1; t[1] = 1; t[2] = 0; t[3] = 1; ask(0x23, t, 4); }
  mask = 0; t[0] = 1; t[1] = 8; t[2] = 0; memcpy(t + 3, &mask, 8); ask(0x21, t, 11);
  return was == 2 || !started;
}
