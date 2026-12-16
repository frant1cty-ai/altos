/* altos-phoned: the only program that talks to the modem's voice service (QMI VOICE over QRTR). Root.
   Clients (altos-term, the `phone` command) use /run/altos-phone.sock, root only. Everything they send is checked here:
   numbers must be 10-15 digits and never an emergency or service number; answer/end only act on calls that exist.
   Call audio (earpiece + microphone 1) is switched on only while a call is connected, by altos-callaudio. SPEAKER on|off
   moves it to the loudspeaker and back by restarting altos-callaudio (a short gap in the sound; mute is kept). It can be
   chosen before the call connects, falls back to the earpiece if the speaker route fails, and resets when no call is left.
   DTMF D (one of 0-9 * #) sends a key tone in the connected call: the modem's continuous DTMF, started and stopped
   160 ms later (QMI VOICE 0x29 / 0x2A), so menus that want "press 1" work. Refused when no call is connected.
   It also asks the modem's network service (QMI NAS, QRTR service 3) for the signal every SIG_EVERY seconds, and reports it
   to clients as "S BARS RAT" (bars 0-4 and LTE/3G/2G/..., "S 0 -" no service, "S -1 -" unknown) for altos-term's bar.
   Usage: altos-phoned            run the service
          altos-phoned cli list | dial NUMBER | answer | end | mute on|off | speaker on|off | dtmf D   (for testing over USB) */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#ifndef SOCK_PATH
#define SOCK_PATH "/run/altos-phone.sock"
#endif
#ifndef LOG_FILE
#define LOG_FILE "/var/lib/altos/calls"
#endif
#ifndef MISSED_FILE
#define MISSED_FILE "/var/lib/altos/calls-missed"
#endif
#ifndef AUDIO_CMD
#define AUDIO_CMD "/opt/altos-audio/altos-callaudio"
#endif
#ifndef RING_CMD
#define RING_CMD "/opt/altos-audio/altos-ring-run"
#endif
#ifndef UI_FILE
#define UI_FILE "/var/lib/altos/ui.conf"
#endif
#ifndef SIG_EVERY
#define SIG_EVERY 15
#endif
#define MAXCALL 8
#define MAXCLI 4

/* ---- numbers ---- */
static const char *emerg[] = {"911", "112", "999", "000", "08", "110", "118", "119", "100", "101", "102", "103", "933", "988", "311", "211", "411", "611", "811", 0};
/* 1 if n is a number we may dial: optional +, then 10 to 15 digits, and not an emergency/service number in any form */
static int dialable(const char *n) {
  const char *d = n + (*n == '+'); size_t l = strlen(d);
  if (l < 10 || l > 15) return 0;
  for (size_t i = 0; i < l; i++) if (d[i] < '0' || d[i] > '9') return 0;
  for (int i = 0; emerg[i]; i++) { size_t e = strlen(emerg[i]); if (l <= e + 1 && !strcmp(d + l - e, emerg[i])) return 0; }
  return 1;
}
/* numbers from the network: keep only 0-9 + * #, at most 20 */
static void clean(char *o, const uint8_t *s, int n) { int k = 0; for (int i = 0; i < n && k < 20; i++) if ((s[i] >= '0' && s[i] <= '9') || s[i] == '+' || s[i] == '*' || s[i] == '#') o[k++] = s[i]; o[k] = 0; }

/* ---- QMI over QRTR ---- */
struct sq { uint16_t fam; uint32_t node, port; };
static int qs = -1; static struct sq to; static uint16_t txn;
static uint8_t rx[8192]; static int rn;
static uint8_t *tlv(const uint8_t *m, int n, int t, int *len) {
  for (int i = 7; i + 3 <= n;) { int tt = m[i], l = m[i + 1] | m[i + 2] << 8; if (i + 3 + l > n) return 0; if (tt == t) { *len = l; return (uint8_t *)m + i + 3; } i += 3 + l; }
  return 0;
}
static int qsend(uint16_t id, const uint8_t *t, int tn) {
  uint8_t m[256]; if (tn > 240) return -1; txn++; if (!txn) txn = 1;
  m[0] = 0; m[1] = txn; m[2] = txn >> 8; m[3] = id; m[4] = id >> 8; m[5] = tn; m[6] = tn >> 8; if (tn) memcpy(m + 7, t, tn);
#ifdef TEST_FD
  return send(qs, m, 7 + tn, 0) < 0 ? -1 : txn;
#else
  return sendto(qs, m, 7 + tn, 0, (void *)&to, sizeof to) < 0 ? -1 : txn;
#endif
}
static void ind(void);
/* wait for the response to txn t; indications that arrive meanwhile are handled. 0 ok, >0 modem error, -1 no answer */
static int qwait(int t, int ms) {
  for (int left = ms; left > 0; left -= 50) {
    struct pollfd p = {qs, POLLIN, 0}; if (poll(&p, 1, 50) <= 0) continue;
    struct sq f = to; socklen_t fl = sizeof f; rn = recvfrom(qs, rx, sizeof rx, 0, (void *)&f, &fl);
#ifdef TEST_FD
    f = to;
#endif
    if (rn < 7 || f.node != to.node || f.port != to.port) continue;
    if (rx[0] == 4) { ind(); continue; }
    if (rx[0] == 2 && (rx[1] | rx[2] << 8) == t) { int l; uint8_t *r = tlv(rx, rn, 2, &l); return r && l >= 4 ? (r[0] | r[1] << 8 ? r[2] | r[3] << 8 : 0) : -1; }
  }
  return -1;
}
static int lookup_svc(int svc) { /* service ports change when the modem restarts (for example when a SIM goes in) */
#ifdef TEST_PORT
  return TEST_PORT + (svc != 9);
#else
  FILE *f = popen("qrtr-lookup 2>/dev/null", "r"); int p = -1; char l[256];
  while (f && fgets(l, sizeof l, f)) { int s, v, i, n, po; if (sscanf(l, "%d %d %d %d %d", &s, &v, &i, &n, &po) == 5 && s == svc && n == 0) { p = po; break; } }
  if (f) pclose(f); return p;
#endif
}
static int lookup(void) { return lookup_svc(9); }
static long mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec; }

/* ---- signal (QMI NAS GET_SIG_INFO, 0x4F), on its own socket so the voice code never sees it. Never blocks: the request
   goes out with MSG_DONTWAIT and the answer is read in the main loop. sbars: -1 unknown, else 0-4; srat "-" = no service. */
static int ns = -1, sbars = -1, smiss, spend; static struct sq nto; static uint16_t stxn; static long snext, ssent; static char srat[8] = "-";
static int dirty_sig(int b, const char *r) { if (b == sbars && !strcmp(r, srat)) return 0; sbars = b; snprintf(srat, sizeof srat, "%s", r); return 1; }
static int rbars(int v, int t4, int t3, int t2, int t1) { return v >= t4 ? 4 : v >= t3 ? 3 : v >= t2 ? 2 : v >= t1 ? 1 : 0; }
static void sig_ask(void) {
#ifdef TEST_FD
#ifndef TEST_NAS_FD
  return;
#endif
#endif
  if (ns < 0) return;
#ifndef TEST_NAS_FD
  if (!nto.port) { int p = lookup_svc(3); if (p < 0) return; nto.fam = 42; nto.node = 0; nto.port = p; }
#endif
  uint8_t m[7]; stxn++; if (!stxn) stxn = 1; m[0] = 0; m[1] = stxn; m[2] = stxn >> 8; m[3] = 0x4f; m[4] = 0; m[5] = 0; m[6] = 0;
#ifdef TEST_NAS_FD
  int r = send(ns, m, 7, MSG_DONTWAIT);
#else
  int r = sendto(ns, m, 7, MSG_DONTWAIT, (void *)&nto, sizeof nto);
#endif
  spend = r == 7; ssent = mono();
}
/* 1 if what the bar shows changed */
static int sig_answer(const uint8_t *m, int n) {
  if (n < 7 || m[0] != 2 || (m[1] | m[2] << 8) != stxn || (m[3] | m[4] << 8) != 0x4f || !spend) return 0;
  spend = 0; smiss = 0; int l; const uint8_t *r = tlv(m, n, 2, &l); if (!r || l < 4) return 0;
  if (r[0] | r[1] << 8) return dirty_sig(0, "-"); /* no signal information: no service */
  const uint8_t *d;
  if ((d = tlv(m, n, 0x17, &l)) && l >= 2) { int v = (int16_t)(d[0] | d[1] << 8); if (v >= -140 && v <= -44) return dirty_sig(rbars(v, -85, -95, -105, -115), "5G"); }
  if ((d = tlv(m, n, 0x14, &l)) && l >= 4) { int v = (int16_t)(d[2] | d[3] << 8); if (v >= -140 && v <= -44) return dirty_sig(rbars(v, -85, -95, -105, -115), "LTE"); }
  static const struct { int t; const char *n; } k[] = {{0x13, "3G"}, {0x15, "3G"}, {0x11, "EV"}, {0x10, "1x"}, {0x12, "2G"}};
  for (int i = 0; i < 5; i++) if ((d = tlv(m, n, k[i].t, &l)) && l >= 1) { int v = (int8_t)d[0]; if (v >= -125 && v <= -20) return dirty_sig(rbars(v, -89, -97, -103, -107), k[i].n); }
  return dirty_sig(0, "-");
}
static int sig_tick(void) { /* 1 if what the bar shows changed */
  long t = mono(); int ch = 0;
  if (spend && t - ssent >= 4) { spend = 0; if (++smiss >= 3) { smiss = 0; nto.port = 0; ch = dirty_sig(-1, "-"); } } /* the modem may have restarted: look the port up again */
  if (!spend && t >= snext) { snext = t + SIG_EVERY; sig_ask(); }
  return ch;
}

/* ---- calls ---- */
struct call { int id, state, dir, mode; char num[24]; long since, start; int answered; };
static struct call C[MAXCALL]; static int nc, missed, muted, spk, dirty = 1, silenced; static pid_t audio, ringer;
enum { ST_ORIG = 1, ST_INCOMING = 2, ST_CONV = 3, ST_CCIP = 4, ST_ALERT = 5, ST_HOLD = 6, ST_WAIT = 7, ST_DISC = 8, ST_END = 9, ST_SETUP = 10 };
static void savemissed(void) { char b[16]; int d = open(MISSED_FILE ".new", O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600); if (d < 0) return; int l = snprintf(b, 16, "%d\n", missed); if (write(d, b, l) == l && !fsync(d)) rename(MISSED_FILE ".new", MISSED_FILE); close(d); }
static void logcall(struct call *c) {
  int d = open(LOG_FILE, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600); if (d < 0) return;
  dprintf(d, "%ld %s %d %ld %s\n", (long)time(0), c->dir == 2 ? "in" : "out", c->answered, c->start ? mono() - c->start : 0, c->num[0] ? c->num : "unknown"); fsync(d); close(d);
}
static void audio_start(void) { /* by spk and muted as they are */
  if (audio > 0) return;
  char *a[5] = {"altos-callaudio", "mic", 0, 0, 0}; int k = 2; if (spk) a[k++] = "speaker"; if (muted) a[k++] = "muted";
  pid_t p = fork(); if (p < 0) return;
  if (!p) { for (int i = 3; i < 256; i++) close(i); execv(AUDIO_CMD, a); _exit(127); }
  audio = p;
}
static void audio_on(void) { if (audio > 0) return; muted = 0; audio_start(); }
static void audio_off(void) { if (audio <= 0) return; kill(audio, SIGTERM); for (int i = 0; i < 50 && waitpid(audio, 0, WNOHANG) == 0; i++) usleep(100000); if (waitpid(audio, 0, WNOHANG) == 0) { kill(audio, SIGKILL); waitpid(audio, 0, 0); } audio = 0; muted = 0; }
static void stopkid(pid_t *k) { if (*k <= 0) return; kill(*k, SIGTERM); for (int i = 0; i < 30 && waitpid(*k, 0, WNOHANG) == 0; i++) usleep(100000); if (waitpid(*k, 0, WNOHANG) == 0) { kill(*k, SIGKILL); waitpid(*k, 0, 0); } *k = 0; }
static void ring_on(void) { /* at the volume level the user set with the volume buttons (ui.conf, 5th field), and by the
  sound mode (7th field): 0 ring, 1 vibrate (level 0 only buzzes), 2 silent (no ringer at all; the screen still shows the call) */
  if (ringer > 0) return; int lv = 6, mode = 0; char b[64]; int d = open(UI_FILE, O_RDONLY | O_CLOEXEC);
  if (d >= 0) { int n = read(d, b, 63); close(d); if (n > 0) { b[n] = 0; int x[7]; int k = sscanf(b, "%d %d %d %d %d %d %d", x, x + 1, x + 2, x + 3, x + 4, x + 5, x + 6);
    if (k >= 5 && x[4] >= 0 && x[4] <= 15) lv = x[4]; if (k == 7 && x[6] >= 0 && x[6] <= 2) mode = x[6]; } }
  if (mode == 2) return; if (mode == 1) lv = 0;
  char l[8]; snprintf(l, 8, "%d", lv); pid_t p = fork(); if (p < 0) return;
  if (!p) { for (int i = 3; i < 256; i++) close(i); execl(RING_CMD, "altos-ring", l, (char *)0); _exit(127); }
  ringer = p;
}
static void setspk(int s) {
  if (s == spk) return; spk = s; dirty = 1;
  if (audio > 0) { int m = muted; audio_off(); muted = m; audio_start(); }
}
static void setmute(int m) {
  if (audio <= 0) return; pid_t p = fork(); if (p < 0) return;
  if (!p) { for (int i = 3; i < 256; i++) close(i); execl(AUDIO_CMD, "altos-callaudio", "mute", m ? "on" : "off", (char *)0); _exit(127); }
  int st; waitpid(p, &st, 0); if (WIFEXITED(st) && !WEXITSTATUS(st)) { muted = m; dirty = 1; }
}
/* a fresh list of calls from the modem: info TLV (7 bytes a call) and number TLV */
static void calls(const uint8_t *info, int il, const uint8_t *num, int nl) {
  struct call n[MAXCALL]; int k = 0;
  if (info && il >= 1) for (int i = 0; i < info[0] && k < MAXCALL && 1 + i * 7 + 7 <= il; i++) {
    const uint8_t *e = info + 1 + i * 7; memset(&n[k], 0, sizeof n[k]); n[k].id = e[0]; n[k].state = e[1]; n[k].dir = e[3]; n[k].mode = e[4];
    for (int j = 0; j < nc; j++) if (C[j].id == n[k].id) { strcpy(n[k].num, C[j].num); n[k].since = C[j].since; n[k].start = C[j].start; n[k].answered = C[j].answered; }
    if (!n[k].since) n[k].since = mono();
    k++;
  }
  if (num && nl >= 1) for (int i = 0, o = 1; i < num[0] && o + 3 <= nl; i++) { int id = num[o], len = num[o + 2]; if (o + 3 + len > nl) break;
    for (int j = 0; j < k; j++) if (n[j].id == id) clean(n[j].num, num + o + 3, len); o += 3 + len; }
  for (int j = 0; j < k; j++) if (n[j].state == ST_CONV && !n[j].start) { n[j].start = mono(); n[j].answered = 1; }
  for (int j = 0; j < nc; j++) { int still = 0; for (int i = 0; i < k; i++) if (n[i].id == C[j].id && n[i].state != ST_END) still = 1;
    if (!still) { if (C[j].dir == 2 && !C[j].answered) { missed++; savemissed(); } logcall(&C[j]); } }
  int live = 0, conv = 0; nc = 0;
  for (int i = 0; i < k; i++) if (n[i].state != ST_END) { C[nc++] = n[i]; live = 1; if (n[i].state == ST_CONV || n[i].state == ST_HOLD) conv = 1; }
  int ringing = 0; for (int i = 0; i < nc; i++) if (C[i].state == ST_INCOMING) ringing = 1;
  if (!ringing) silenced = 0;
  if (ringing && !silenced) ring_on(); else stopkid(&ringer);
  if (conv) audio_on(); else audio_off();
  if (!nc && spk) spk = 0; /* the next call starts on the earpiece */
  (void)live; dirty = 1;
}
static void ind(void) { if ((rx[3] | rx[4] << 8) != 0x2e) return; int il, nl; uint8_t *i = tlv(rx, rn, 1, &il), *n = tlv(rx, rn, 0x10, &nl); calls(i, il, n, nl); }
static int poll_calls(void) { int t = qsend(0x2f, 0, 0); if (t < 0) return -1; int r = qwait(t, 3000); if (r) return r; int il, nl; uint8_t *i = tlv(rx, rn, 0x10, &il), *n = tlv(rx, rn, 0x11, &nl); calls(i, il, n, nl); return 0; }
static int connect_modem(void) {
  int p = lookup(); if (p < 0) return -1; to.fam = 42; to.node = 0; to.port = p;
  uint8_t r[] = {0x13, 1, 0, 1}; int t = qsend(0x03, r, sizeof r); if (t < 0 || qwait(t, 3000)) return -1; /* call notification events on */
  return poll_calls();
}

/* ---- clients ---- */
static int cl[MAXCLI], ls = -1;
static void snapshot(char *b, int z) {
  int o = snprintf(b, z, "P %d %d %d\nS %d %s\n", missed, muted, spk, sbars, srat);
  for (int i = 0; i < nc && o < z - 64; i++) o += snprintf(b + o, z - o, "C %d %d %d %d %ld %s\n", C[i].id, C[i].state, C[i].dir, C[i].mode, C[i].start ? mono() - C[i].start : -1, C[i].num[0] ? C[i].num : "-");
}
static void reply(int c, const char *s) { send(c, s, strlen(s), MSG_DONTWAIT | MSG_NOSIGNAL); }
static void command(int c, char *m) {
  char a[32] = "", b[32] = ""; int n = sscanf(m, "%31s %31s", a, b); char r[96];
  if (n >= 1 && !strcmp(a, "LIST")) { dirty = 1; return; }
  if (n == 2 && !strcmp(a, "DIAL")) {
    if (!dialable(b)) { reply(c, "E That number can't be dialled here. AltOS can't make emergency calls yet: use another phone.\n"); return; }
    if (nc) { reply(c, "E There is already a call\n"); return; }
    uint8_t t[40]; int l = strlen(b); t[0] = 1; t[1] = l; t[2] = 0; memcpy(t + 3, b, l);
    int x = qsend(0x20, t, 3 + l), e = x < 0 ? -1 : qwait(x, 10000);
    if (e) { snprintf(r, sizeof r, "E Could not dial (modem error %d)\n", e); reply(c, r); } else poll_calls();
    return;
  }
  if (n >= 1 && (!strcmp(a, "ANSWER") || !strcmp(a, "END"))) {
    int ans = !strcmp(a, "ANSWER"), want = n == 2 ? atoi(b) : -1, id = -1;
    for (int i = 0; i < nc; i++) if ((want < 0 || C[i].id == want) && (ans ? C[i].state == ST_INCOMING : 1)) { id = C[i].id; break; }
    if (id < 0) { reply(c, "E No such call\n"); return; }
    uint8_t t[4] = {1, 1, 0, (uint8_t)id}; int x = qsend(ans ? 0x22 : 0x21, t, 4), e = x < 0 ? -1 : qwait(x, 5000);
    if (e) { snprintf(r, sizeof r, "E Modem error %d\n", e); reply(c, r); }
    poll_calls(); return;
  }
  if (n == 2 && !strcmp(a, "MUTE")) { setmute(!strcmp(b, "on")); return; }
  if (n == 2 && !strcmp(a, "SPEAKER")) { if (!nc) { reply(c, "E No call\n"); return; } setspk(!strcmp(b, "on")); return; }
  if (n == 2 && !strcmp(a, "DTMF")) { /* a key tone in the connected call */
    int id = -1; for (int i = 0; i < nc; i++) if (C[i].state == ST_CONV) { id = C[i].id; break; }
    if (strlen(b) != 1 || !strchr("0123456789*#", b[0])) { reply(c, "E Not a key\n"); return; }
    if (id < 0) { reply(c, "E No connected call\n"); return; }
    uint8_t t[5] = {1, 2, 0, (uint8_t)id, (uint8_t)b[0]}; int x = qsend(0x29, t, 5), e = x < 0 ? -1 : qwait(x, 2000);
    if (e) { snprintf(r, sizeof r, "E Key tone failed (modem error %d)\n", e); reply(c, r); return; }
    struct timespec ts = {0, 160000000}; nanosleep(&ts, 0); /* how long the key is held */
    uint8_t u[4] = {1, 1, 0, (uint8_t)id}; x = qsend(0x2a, u, 4); if (x >= 0) qwait(x, 2000); return;
  }
  if (n >= 1 && !strcmp(a, "SILENCE")) { silenced = 1; stopkid(&ringer); return; }
  if (n >= 1 && !strcmp(a, "SEEN")) { if (missed) { missed = 0; savemissed(); dirty = 1; } return; }
  reply(c, "E Unknown command\n");
}
static volatile sig_atomic_t quit;
static void onsig(int s) { (void)s; quit = 1; }
static int cli(int c, char **v) {
  int s = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0); struct sockaddr_un a = {AF_UNIX, SOCK_PATH};
  if (s < 0 || connect(s, (void *)&a, sizeof a)) { perror("altos-phoned is not running"); return 1; }
  char m[64] = "LIST";
  if (c >= 3 && !strcmp(v[2], "dial") && c >= 4) snprintf(m, 64, "DIAL %.20s", v[3]);
  else if (c >= 3 && !strcmp(v[2], "answer")) strcpy(m, "ANSWER"); else if (c >= 3 && !strcmp(v[2], "end")) strcpy(m, "END");
  else if (c >= 4 && !strcmp(v[2], "mute")) snprintf(m, 64, "MUTE %.3s", v[3]);
  else if (c >= 4 && !strcmp(v[2], "speaker")) snprintf(m, 64, "SPEAKER %.3s", v[3]);
  else if (c >= 4 && !strcmp(v[2], "dtmf")) snprintf(m, 64, "DTMF %.1s", v[3]);
  send(s, m, strlen(m), 0);
  char b[1024]; for (int i = 0; i < 2; i++) { struct pollfd p = {s, POLLIN, 0}; if (poll(&p, 1, 3000) <= 0) break; int n = recv(s, b, sizeof b - 1, 0); if (n <= 0) break; b[n] = 0; fputs(b, stdout); }
  return 0;
}
int main(int c, char **v) {
  if (c >= 2 && !strcmp(v[1], "cli")) return cli(c, v);
  signal(SIGPIPE, SIG_IGN); signal(SIGTERM, onsig); signal(SIGINT, onsig); umask(077);
  { char b[16]; int d = open(MISSED_FILE, O_RDONLY | O_CLOEXEC); if (d >= 0) { int n = read(d, b, 15); if (n > 0) { b[n] = 0; missed = atoi(b); } close(d); } if (missed < 0 || missed > 9999) missed = 0; }
  for (int i = 0; i < MAXCLI; i++) cl[i] = -1;
  ls = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0); struct sockaddr_un a = {AF_UNIX, SOCK_PATH}; unlink(SOCK_PATH);
  if (ls < 0 || bind(ls, (void *)&a, sizeof a) || chmod(SOCK_PATH, 0600) || listen(ls, 4)) { perror("socket"); return 1; }
#ifdef TEST_FD
  qs = TEST_FD;
#ifdef TEST_NAS_FD
  ns = TEST_NAS_FD;
#endif
#else
  qs = socket(42, SOCK_DGRAM | SOCK_CLOEXEC, 0); if (qs < 0) { perror("qrtr"); return 1; }
  ns = socket(42, SOCK_DGRAM | SOCK_CLOEXEC, 0); /* the signal; calls work without it */
#endif
  long next = 0; int up = 0, fails = 0;
  while (!quit) {
    long t = mono();
    if (!up && t >= next) { up = !connect_modem(); if (!up) next = t + 10; else fails = 0; if (up) fprintf(stderr, "connected to the voice service on port %u\n", to.port); }
    if (up && t >= next) { if (poll_calls()) { if (++fails >= 3) { up = 0; fails = 0; nc = 0; audio_off(); dirty = 1; } } else fails = 0; next = t + (nc ? 1 : 60); }
    if (audio > 0 && spk && waitpid(audio, 0, WNOHANG) == audio) { /* speaker call audio stopped on its own: the route failed */
      audio = 0; if (nc) { fprintf(stderr, "speaker route failed, back to the earpiece\n"); spk = 0; dirty = 1; audio_start(); } }
    if (dirty) { char b[1024]; snapshot(b, sizeof b); for (int i = 0; i < MAXCLI; i++) if (cl[i] >= 0) reply(cl[i], b); dirty = 0; }
    if (sig_tick()) dirty = 1;
    struct pollfd p[3 + MAXCLI] = {{qs, POLLIN, 0}, {ls, POLLIN, 0}}; for (int i = 0; i < MAXCLI; i++) p[2 + i] = (struct pollfd){cl[i], POLLIN, 0};
    p[2 + MAXCLI] = (struct pollfd){ns, POLLIN, 0};
    if (poll(p, 3 + MAXCLI, nc ? 500 : 2000) < 0) continue;
    if (ns >= 0 && (p[2 + MAXCLI].revents & POLLIN)) { uint8_t b[2048]; struct sq f = nto; socklen_t fl = sizeof f; int n = recvfrom(ns, b, sizeof b, MSG_DONTWAIT, (void *)&f, &fl);
#ifdef TEST_NAS_FD
      f = nto;
#endif
      if (n > 0 && f.node == nto.node && f.port == nto.port && sig_answer(b, n)) dirty = 1; }
    if (p[0].revents & POLLIN) { struct sq f = to; socklen_t fl = sizeof f; rn = recvfrom(qs, rx, sizeof rx, 0, (void *)&f, &fl);
#ifdef TEST_FD
      f = to;
#endif
      if (rn >= 7 && rx[0] == 4 && f.node == to.node && f.port == to.port) ind(); }
    if (p[1].revents & POLLIN) { int n = accept4(ls, 0, 0, SOCK_CLOEXEC | SOCK_NONBLOCK); if (n >= 0) { int k = -1; for (int i = 0; i < MAXCLI; i++) if (cl[i] < 0) { k = i; break; } if (k < 0) close(n); else { cl[k] = n; dirty = 1; } } }
    for (int i = 0; i < MAXCLI; i++) if (cl[i] >= 0 && p[2 + i].revents) { char m[128]; int n = recv(cl[i], m, sizeof m - 1, MSG_DONTWAIT); if (n <= 0) { close(cl[i]); cl[i] = -1; continue; } m[n] = 0; command(cl[i], m); }
    if (nc && t != mono()) dirty = 1; /* a new second for the call timer */
  }
  stopkid(&ringer); audio_off(); unlink(SOCK_PATH); return 0;
}
