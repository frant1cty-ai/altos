/* altos-splash: the AltOS boot animation. altos-ui runs it once per boot, before altos-term takes the screen.
   About 9 s: a green retro terminal showing this boot's real first kernel lines and the AltOS start lines, a CRT-style
   glitch, a white flash, then the logo slamming in on purple with light rays, two rings, sparks, the wordmark, a loading
   bar and the credit. The approved design is os/logo/boot-animation-preview.html; this follows its timeline (css px x W/336).
   Text uses the phone's DejaVu fonts. It reads no input, writes only the screen and the backlight, and ends by itself.
   Build: tools/mkbins.sh.   On the PC:  altos-splash --frames DIR MS...  writes those moments as DIR/fMS.ppm;
   altos-splash --bench  renders every frame in memory and prints the time per frame.
   ALTOS_SPLASH_FONTS (default /usr/share/fonts/dejavu) and ALTOS_SPLASH_KLOG (a file instead of the kernel log) are for tests. */
#include <fcntl.h>
#include <linux/fb.h>
#include <math.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/klog.h>
#include <sys/mman.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>
#include <pthread.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include "altos-logo.h"

static int W = 1080, H = 2160; static double S; /* S: device pixels per design (css) pixel */
static uint32_t *cv;                            /* the frame being drawn, 0x00RRGGBB */
static FT_Library ftl; static FT_Face fmono, fbold, fsans;

static long nowms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000; }
static inline int cl8(double v) { return v < 0 ? 0 : v > 255 ? 255 : (int)(v + 0.5); }
static inline uint32_t rgb(int r, int g, int b) { return (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b; }
/* blend a premultiplied colour (r, g, b already times a/255) over the pixel */
static inline void over(uint32_t *p, int r, int g, int b, int a) {
  uint32_t d = *p; int k = 255 - a;
  int dr = (d >> 16 & 255) * k / 255 + r, dg = (d >> 8 & 255) * k / 255 + g, db = (d & 255) * k / 255 + b;
  *p = rgb(dr > 255 ? 255 : dr, dg > 255 ? 255 : dg, db > 255 ? 255 : db);
}
/* CSS cubic-bezier(x1, y1, x2, y2) at progress x (0..1); y may overshoot */
static double bez(double x1, double y1, double x2, double y2, double x) {
  if (x <= 0) return 0; if (x >= 1) return 1;
  double lo = 0, hi = 1, t = x;
  for (int i = 0; i < 40; i++) { t = (lo + hi) / 2; double u = 1 - t, bx = 3 * x1 * t * u * u + 3 * x2 * t * t * u + t * t * t; if (bx < x) lo = t; else hi = t; }
  double u = 1 - t; return 3 * y1 * t * u * u + 3 * y2 * t * t * u + t * t * t;
}
static double prog(double t, double delay, double dur) { t = (t - delay) / dur; return t < 0 ? 0 : t > 1 ? 1 : t; }
#define EASE(p) bez(.25, .1, .25, 1, p)
#define EASEOUT(p) bez(0, 0, .58, 1, p)
#define EASEINOUT(p) bez(.42, 0, .58, 1, p)
static uint32_t rnd_s = 2463534242u;
static double rnd(void) { rnd_s ^= rnd_s << 13; rnd_s ^= rnd_s >> 17; rnd_s ^= rnd_s << 5; return (rnd_s >> 8) / 16777216.0; }
/* run fn over rows [0, n) in NTH bands at once (the phone has 8 cores); a band whose thread cannot start runs here */
#define NTH 4
struct job { void (*fn)(int, int); int y0, y1; };
static void *runjob(void *a) { struct job *j = a; j->fn(j->y0, j->y1); return 0; }
static void par(void (*fn)(int, int), int n) {
  pthread_t th[NTH]; struct job jb[NTH]; int ok[NTH];
  for (int i = 0; i < NTH; i++) { jb[i] = (struct job){fn, n * i / NTH, n * (i + 1) / NTH}; ok[i] = i && !pthread_create(&th[i], 0, runjob, &jb[i]); }
  fn(jb[0].y0, jb[0].y1);
  for (int i = 1; i < NTH; i++) { if (ok[i]) pthread_join(th[i], 0); else fn(jb[i].y0, jb[i].y1); }
}

/* 3-pass box blur of an 8-bit buffer (about a gaussian of sigma ~ r * 0.6 * sqrt(3)... see bw()) */
static void blur1(uint8_t *a, int w, int h, int r, int step, int n, int lstep) { /* one pass along lines of n values */
  uint8_t *tmp = malloc((size_t)n); if (!tmp) return;
  for (int l = 0; l < (lstep == 1 ? w : h); l++) {
    uint8_t *p = a + (size_t)l * lstep; int sum = 0, d = 2 * r + 1;
    for (int i = -r; i <= r; i++) if (i >= 0 && i < n) sum += p[(size_t)i * step];
    for (int i = 0; i < n; i++) { tmp[i] = (uint8_t)(sum / d);
      int add = i + r + 1, sub = i - r; if (add < n) sum += p[(size_t)add * step]; if (sub >= 0) sum -= p[(size_t)sub * step]; }
    for (int i = 0; i < n; i++) p[(size_t)i * step] = tmp[i];
  }
  free(tmp);
}
static void blur(uint8_t *a, int w, int h, double sigma) { /* sigma in pixels */
  int r = (int)((sqrt(4 * sigma * sigma + 1) - 1) / 2 + 0.5); if (r < 1) return;
  for (int k = 0; k < 3; k++) { blur1(a, w, h, r, 1, w, w); blur1(a, w, h, r, w, h, 1); }
}

/* ---- text masks (FreeType) ---- */
struct mask { int w, h, base; uint8_t *a; };
static int adv(FT_Face f, int c) { return FT_Load_Char(f, c, FT_LOAD_DEFAULT) ? 0 : (int)(f->glyph->advance.x >> 6); }
/* one line of text, h = the font's line height; mono: 1-bit glyphs (the retro terminal) */
static struct mask textmask(FT_Face f, int size, const char *s, int mono) {
  struct mask m = {0, 0, 0, 0}; if (!f) return m;
  FT_Set_Pixel_Sizes(f, 0, size);
  int asc = f->size->metrics.ascender >> 6, desc = -(f->size->metrics.descender >> 6);
  for (const char *p = s; *p; p++) m.w += adv(f, (uint8_t)*p);
  m.h = asc + desc; m.base = asc; if (m.w <= 0) m.w = 1; m.a = calloc((size_t)m.w * m.h, 1); if (!m.a) { m.w = 0; return m; }
  int x = 0;
  for (const char *p = s; *p; p++) {
    if (FT_Load_Char(f, (uint8_t)*p, FT_LOAD_RENDER | (mono ? FT_LOAD_TARGET_MONO | FT_LOAD_MONOCHROME : 0))) continue;
    FT_GlyphSlot g = f->glyph; FT_Bitmap *b = &g->bitmap;
    for (unsigned yy = 0; yy < b->rows; yy++) for (unsigned xx = 0; xx < b->width; xx++) {
      int v = b->pixel_mode == FT_PIXEL_MODE_MONO ? (b->buffer[yy * b->pitch + xx / 8] >> (7 - xx % 8) & 1) * 255 : b->buffer[yy * b->pitch + xx];
      int X = x + g->bitmap_left + (int)xx, Y = asc - g->bitmap_top + (int)yy;
      if (X >= 0 && X < m.w && Y >= 0 && Y < m.h && v > m.a[Y * m.w + X]) m.a[Y * m.w + X] = (uint8_t)v;
    }
    x += (int)(g->advance.x >> 6);
  }
  return m;
}
/* draw a mask with its top left at (x, y): colour from col(i, x) (column-dependent for gradients), times opacity */
static void drawmask(const struct mask *m, int x0, int y0, double op, const uint8_t *cols /* m->w * 3, or 0 */, int r, int g, int b) {
  if (!m->a || op <= 0) return; if (op > 1) op = 1;
  for (int y = 0; y < m->h; y++) { int Y = y0 + y; if (Y < 0 || Y >= H) continue;
    for (int x = 0; x < m->w; x++) { int X = x0 + x, a = m->a[y * m->w + x]; if (X < 0 || X >= W || !a) continue;
      a = (int)(a * op + 0.5); const uint8_t *c = cols ? cols + x * 3 : 0;
      over(cv + (size_t)Y * W + X, (c ? c[0] : r) * a / 255, (c ? c[1] : g) * a / 255, (c ? c[2] : b) * a / 255, a); } }
}

/* ---- part 1: the terminal ---- */
#define TS 3   /* each terminal pixel is TS x TS device pixels: a chunky, retro look from DejaVu Sans Mono */
#define TP 12  /* the terminal font's size in its own pixels */
#define MAXL 20
enum { CK_NONE, CK_GREEN, CK_WHITE };
struct tline { char s[96]; uint8_t ck[96]; int dim; long t; };
static struct tline tl[MAXL]; static int ntl, typed = -1; /* typed: the line typed character by character */
static long tev[200]; static int tevn[200], tevp[200], nev; /* states: from tev[i], tevn[i] full lines plus tevp[i] typed characters */
static long TG, TM, TEND;                                  /* glitch start, modern start, end (ms) */
static int TW, CWl, LHl, PADL, PADT, COLS, BASE;      /* terminal grid in its own pixels */
static uint8_t *glyph[128]; static int GW, GH;             /* 1-bit glyphs, GW x GH cells, 0/1 */
static uint32_t *tim; static uint8_t *gacc, *tnz;          /* the terminal picture; glow accumulator; which rows of tim are not black */
#define GM 32                                              /* glow margin, device px */
static uint8_t *strip[MAXL]; static int stripn[MAXL];      /* per line: its blurred glow (W x stripH), and for how many characters */

static void addline(const char *s, int dim, int ok) {
  if (ntl >= MAXL) return; struct tline *l = &tl[ntl++]; int n = 0;
  for (; s[n] && n < 90; n++) { l->s[n] = s[n] >= 32 && s[n] < 127 ? s[n] : '?'; l->ck[n] = CK_GREEN; }
  if (ok) { while (n < 32) { l->s[n] = ' '; l->ck[n++] = CK_GREEN; } for (const char *k = "[ ok ]"; *k; k++) { l->s[n] = *k; l->ck[n++] = CK_WHITE; } }
  l->s[n] = 0; l->dim = dim;
}
static void klines(void) { /* this boot's first kernel lines, else a stand-in from uname */
  char *buf = 0; int n = 0; const char *f = getenv("ALTOS_SPLASH_KLOG");
  if (f) { FILE *fp = fopen(f, "r"); if (fp) { buf = malloc(1 << 20); if (buf) n = (int)fread(buf, 1, (1 << 20) - 1, fp); fclose(fp); } }
  else { int sz = klogctl(10, 0, 0); if (sz > 0 && sz < (64 << 20) && (buf = malloc((size_t)sz + 1))) n = klogctl(3, buf, sz); }
  int got = 0, alt = 0;
  if (buf && n > 0) { buf[n] = 0; const char *want[] = {"Booting Linux", "Linux version", "Machine model"}; int done[3] = {0, 0, 0};
    for (char *l = buf; l && *l && got < 7; ) { char *e = strchr(l, '\n'); if (e) *e = 0;
      if (l[0] == '<' && strchr(l, '>')) l = strchr(l, '>') + 1; /* klogctl keeps the <level> prefix */
      char line[160]; snprintf(line, sizeof line, "%s", l); line[COLS < 150 ? COLS : 150] = 0;
      for (int k = 0; k < 3; k++) if (!done[k] && strstr(l, want[k])) { done[k] = 1; addline(line, 1, 0); got++; }
      if (strstr(l, "altos: ") && alt < 3 && !strstr(l, "RESCUE")) { addline(line, 1, 0); got++; alt++; }
      l = e ? e + 1 : 0; } }
  free(buf);
  if (!got) { struct utsname u; char line[160]; if (uname(&u)) strcpy(u.release, "?"), strcpy(u.machine, "?");
    addline("[    0.000000] Booting Linux on physical CPU 0x0", 1, 0);
    snprintf(line, sizeof line, "[    0.000000] Linux version %s (%s)", u.release, u.machine); line[COLS] = 0; addline(line, 1, 0); }
}
static void tbuild(void) { /* the terminal's lines and when each appears (the preview's timing) */
  FT_Set_Pixel_Sizes(fmono, 0, TP); CWl = adv(fmono, 'M'); if (CWl < 4) CWl = 7;
  TW = W / TS; LHl = (int)(18.75 * S / TS + 0.5); PADL = (int)(16 * S / TS + 0.5); PADT = (int)(46 * S / TS + 0.5);
  COLS = (TW - 2 * PADL) / CWl;
  int asc = fmono->size->metrics.ascender >> 6, desc = -(fmono->size->metrics.descender >> 6); BASE = (LHl - asc - desc) / 2 + asc;
  GW = CWl; GH = LHl;
  for (int c = 32; c < 127; c++) { char s[2] = {(char)c, 0}; struct mask m = textmask(fmono, TP, s, 1); glyph[c] = calloc((size_t)GW * GH, 1);
    if (glyph[c] && m.a) for (int y = 0; y < m.h; y++) for (int x = 0; x < m.w && x < GW; x++) { int Y = y + BASE - m.base; if (Y >= 0 && Y < GH && m.a[y * m.w + x]) glyph[c][Y * GW + x] = 1; }
    free(m.a); }
  klines(); int nk = ntl;
  char rel[32] = "", line[96]; FILE *fp = fopen("/etc/alpine-release", "r"); if (fp) { if (fgets(rel, sizeof rel, fp)) rel[strcspn(rel, "\n")] = 0; fclose(fp); }
  addline("", 0, 0);
  snprintf(line, sizeof line, "   AltOS is starting up (Alpine%s%s)", *rel ? " " : " Linux", rel); addline(line, 0, 0);
  const char *svc[] = {" * Mounting userdata ...", " * USB network and SSH ...", " * Compressed swap ...", " * Starting Wi-Fi ...",
                       " * Speaker, calls and texts ...", " * Mobile data ...", " * Launching AltOS shell ..."};
  for (int i = 0; i < 7; i++) addline(svc[i], 0, 1);
  addline("", 0, 0); addline("> exec altos-ui --splash", 0, 0); typed = ntl - 1;
  long t = 300; nev = 0; tev[nev] = 0; tevn[nev] = 0; tevp[nev++] = 0;
  for (int i = 0; i < ntl; i++) {
    if (i == typed) { int n = (int)strlen(tl[i].s); for (int j = 1; j <= n && nev < 190; j++) { tev[nev] = t; tevn[nev] = i; tevp[nev++] = j; t += 45; }
      tev[nev] = t; tevn[nev] = i + 1; tevp[nev++] = 0; t += 450; }
    else { tev[nev] = t; tevn[nev] = i + 1; tevp[nev++] = 0; t += i < nk ? 120 : i > nk + 1 && tl[i].ck[33] == CK_WHITE ? 170 + (long)(rnd() * 120) : 220; }
  }
  TG = t; TM = TG + 480; TEND = TM + 3700;
}
static int stripH(void) { return LHl * TS + 2 * GM; }
static void mkstrip(int i, int nch) { /* line i's glow, first nch characters */
  int sh = stripH(); if (!strip[i]) strip[i] = malloc((size_t)W * sh); if (!strip[i]) return; uint8_t *a = strip[i]; memset(a, 0, (size_t)W * sh);
  for (int c = 0; c < nch && tl[i].s[c]; c++) { const uint8_t *gl = glyph[(uint8_t)tl[i].s[c] & 127]; if (!gl) continue;
    for (int y = 0; y < GH; y++) for (int x = 0; x < GW; x++) if (gl[y * GW + x]) { int X0 = (PADL + c * CWl + x) * TS, Y0 = GM + y * TS;
      for (int yy = 0; yy < TS; yy++) for (int xx = 0; xx < TS; xx++) if (X0 + xx < W) a[(size_t)(Y0 + yy) * W + X0 + xx] = 255; } }
  blur(a, W, sh, 3 * S); /* text-shadow 0 0 6px: sigma 3 css px */
  double k = 0.6 * (tl[i].dim ? 0.55 : 1); for (size_t j = 0; j < (size_t)W * sh; j++) a[j] = (uint8_t)(a[j] * k + 0.5);
  stripn[i] = nch;
}
static int td_nfull, td_part, td_cur, td_shown;
static void tdrows(int y0, int y1) { /* compose rows of the terminal picture: glyphs, their glow, the cursor, scanlines */
  int nfull = td_nfull, part = td_part, cur = td_cur, shown = td_shown, cl = nfull, cc = part, ch_ = (int)(14 * S / TS + 0.5); /* the cursor: after the typed characters, or at the start of the next line */
  for (int y = y0; y < y1; y++) { uint32_t *o = tim + (size_t)y * W; const uint8_t *g = gacc + (size_t)y * W; int ly = y / TS - PADT, li = ly >= 0 ? ly / LHl : -1, ry = ly - li * LHl; uint32_t any = 0;
    int dark = y % 9 >= 6; /* scanlines: 2 clear, 1 at 40% black, per 3 css px */
    for (int x = 0; x < W; x++) {
      int r = 0, gg = 0, b = 0, c = CK_NONE;
      if (li >= 0 && li < shown && li < ntl) { int col = (x / TS - PADL); if (col >= 0) { int ch = col / CWl, cx = col % CWl, n = li < nfull ? (int)strlen(tl[li].s) : part;
          if (ch < n && glyph[(uint8_t)tl[li].s[ch] & 127] && glyph[(uint8_t)tl[li].s[ch] & 127][ry * GW + cx]) c = tl[li].ck[ch]; } }
      int kc = cur && li == cl && ry >= 3 && ry < 3 + ch_ && x / TS - PADL >= cc * CWl && x / TS - PADL < cc * CWl + CWl; if (kc) c = CK_GREEN;
      if (c) { double k = !kc && li >= 0 && li < ntl && tl[li].dim ? 0.55 : 1; if (c == CK_WHITE) r = gg = b = cl8(255 * k); else { r = cl8(57 * k); gg = cl8(255 * k); b = cl8(122 * k); } }
      else if (g[x]) { r = 57 * g[x] / 255; gg = 255 * g[x] / 255; b = 122 * g[x] / 255; }
      if (dark) { r = r * 6 / 10; gg = gg * 6 / 10; b = b * 6 / 10; }
      o[x] = rgb(r, gg, b); any |= o[x];
    } tnz[y] = any != 0; }
}
static void tdraw(int nfull, int part, int cur) { /* the terminal picture into tim */
  int sh = stripH(), shown = nfull + (part > 0);
  int last = (PADT + (nfull + 2) * LHl) * TS + GM; if (last > H) last = H; /* below that, nothing */
  memset(gacc, 0, (size_t)W * last);
  for (int i = 0; i < shown && i < ntl; i++) { int n = i < nfull ? (int)strlen(tl[i].s) : part; if (!strip[i] || stripn[i] != n) mkstrip(i, n); if (!strip[i]) continue;
    int y0 = (PADT + i * LHl) * TS - GM;
    for (int y = 0; y < sh; y++) { int Y = y0 + y; if (Y < 0 || Y >= last) continue; uint8_t *g = gacc + (size_t)Y * W, *s = strip[i] + (size_t)y * W;
      for (int x = 0; x < W; x++) { int v = g[x] + s[x]; g[x] = (uint8_t)(v > 255 ? 255 : v); } } }
  memset(tim + (size_t)last * W, 0, (size_t)(H - last) * W * 4); memset(tnz + last, 0, (size_t)(H - last));
  td_nfull = nfull; td_part = part; td_cur = cur; td_shown = shown; par(tdrows, last);
}
static int tstate = -1, tcur = -1;
static void tupdate(long t) { /* bring tim up to time t */
  int i = 0; while (i + 1 < nev && tev[i + 1] <= t) i++;
  int cur = (t - tev[i]) % 700 < 350; /* the cursor blinks, restarting at every change */
  if (i != tstate || cur != tcur) { tdraw(tevn[i], tevp[i], cur); tstate = i; tcur = cur; }
}
static void term(long t) { tupdate(t); memcpy(cv, tim, (size_t)W * H * 4); }

/* ---- part 2: the glitch (0.5 s): jitter, hue shift, squash to a bright line ---- */
static double gtx, gty, gsk, gsx, gsy; static int gm[9], goff, gns; /* this frame's distortion; colour matrix (x 1024) and offset */
static void glrows(int y0, int y1) {
  double cx = W / 2.0, cy = H / 2.0;
  for (int y = y0; y < y1; y++) { uint32_t *o = cv + (size_t)y * W; double vy = y - cy - gty, sy0 = cy + (vy - 0.5) / gsy, sy1 = cy + (vy + 0.5) / gsy;
    int rows[16], n = 0; for (int j = 0; j < gns; j++) { int Y = (int)(sy0 + (sy1 - sy0) * (j + 0.5) / gns); if (Y >= 0 && Y < H && tnz[Y]) rows[n++] = Y; }
    if (!n) { memset(o, 0, (size_t)W * 4); continue; } /* only black under this row */
    double u0 = (-cx - gtx - gsk * vy) / gsx + cx, du = 1 / gsx; int ns = gns;
    for (int x = 0; x < W; x++) { int X = (int)(u0 + x * du); if (X < 0 || X >= W) { o[x] = 0; continue; }
      int R = 0, G = 0, B = 0; for (int j = 0; j < n; j++) { uint32_t q = tim[(size_t)rows[j] * W + X]; R += q >> 16 & 255; G += q >> 8 & 255; B += q & 255; }
      if (!(R | G | B)) { o[x] = 0; continue; } /* the background stays black */
      R /= ns; G /= ns; B /= ns;
      int r2 = (gm[0] * R + gm[1] * G + gm[2] * B + goff) >> 10, g2 = (gm[3] * R + gm[4] * G + gm[5] * B + goff) >> 10, b2 = (gm[6] * R + gm[7] * G + gm[8] * B + goff) >> 10;
      o[x] = rgb(r2 < 0 ? 0 : r2 > 255 ? 255 : r2, g2 < 0 ? 0 : g2 > 255 ? 255 : g2, b2 < 0 ? 0 : b2 > 255 ? 255 : b2); } }
}
static void glitch(long t) {
  static const double K[6][9] = { /* p, tx, ty, skew deg, sx, sy, hue deg, contrast, brightness */
    {0, 0, 0, 0, 1, 1, 0, 1, 1}, {.2, -6, 2, 8, 1, 1, 90, 1, 1}, {.4, 5, -3, 0, 1, 1, 200, 2, 1},
    {.6, -3, 0, 0, 1, .6, 100, 1.5, 2}, {.8, 0, 0, 0, 1.1, .04, 0, 1, 3}, {1, 0, 0, 0, .2, .004, 0, 1, 5}};
  if (tstate != nev - 1) tupdate(TG - 1); /* the glitch distorts the terminal's last picture */
  double p = prog(t, TG, 500), v[9]; int k = 0; while (k < 4 && p > K[k + 1][0]) k++;
  double f = (p - K[k][0]) / (K[k + 1][0] - K[k][0]); for (int j = 1; j < 9; j++) v[j] = K[k][j] + (K[k + 1][j] - K[k][j]) * f;
  double op = 1 - p; gtx = v[1] * S; gty = v[2] * S; gsk = tan(v[3] * M_PI / 180); gsx = v[4]; gsy = v[5];
  double a = v[6] * M_PI / 180, c = cos(a), s = sin(a), m[9] = { /* CSS hue-rotate */
    .213 + c * .787 - s * .213, .715 - c * .715 - s * .715, .072 - c * .072 + s * .928,
    .213 - c * .213 + s * .143, .715 + c * .285 + s * .140, .072 - c * .072 - s * .283,
    .213 - c * .213 - s * .787, .715 - c * .715 + s * .715, .072 + c * .928 + s * .072};
  double ct = v[7], br = v[8], kk = ct * br * op; /* then contrast, brightness and opacity: one matrix and an offset */
  for (int j = 0; j < 9; j++) gm[j] = (int)(m[j] * kk * 1024); goff = (int)((.5 - .5 * ct) * br * op * 255 * 1024);
  gns = 1 / gsy > 1.5 ? (int)(1 / gsy < 16 ? 1 / gsy : 16) : 1; /* squashed: average several source rows per row */
  par(glrows, H);
}

/* ---- part 3: the logo on purple ---- */
static int HW, HHh; static uint8_t *bgh; static uint16_t *angh; /* background and ray angles at half resolution */
static uint8_t *lspr; static int LW, LHt, LCX, LCY;           /* logo plus glow, premultiplied RGBA; its centre on screen */
static struct mask word[5], cred1, cred2; static int wx[5], wy, wadv[5]; static uint8_t *wcol[5];
static int barx, bary, barw, barh, cy1, cy2;
struct spark { double x, y, vx, vy, l, z; int c; }; static struct spark sp[90];
static const uint8_t PAL[4][3] = {{192, 123, 255}, {122, 44, 255}, {230, 196, 255}, {255, 255, 255}};

static void mbuild(void) {
  HW = W / 2; HHh = H / 2; bgh = malloc((size_t)HW * HHh * 3); angh = malloc((size_t)HW * HHh * 2); if (!bgh || !angh) exit(1);
  double gx = W * .5, gy = H * .42, R = .64 * hypot(gx > W - gx ? gx : W - gx, gy > H - gy ? gy : H - gy); /* circle at 50% 42%, farthest corner */
  static const int bay[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
  for (int y = 0; y < HHh; y++) for (int x = 0; x < HW; x++) { double X = x * 2 + 1, Y = y * 2 + 1, d = hypot(X - gx, Y - gy) / R; if (d > 1) d = 1;
    double dz = (bay[y & 3][x & 3] + 0.5) / 16 - 0.5; uint8_t *o = bgh + ((size_t)y * HW + x) * 3;
    o[0] = (uint8_t)cl8(42 + (8 - 42) * d + dz); o[1] = (uint8_t)cl8(15 + (6 - 15) * d + dz); o[2] = (uint8_t)cl8(77 + (15 - 77) * d + dz);
    double a = atan2(X - W / 2.0, -(Y - H / 2.0)); if (a < 0) a += 2 * M_PI; angh[(size_t)y * HW + x] = (uint16_t)((int)(a / (2 * M_PI) * 4096) & 4095); }
  /* the logo: 168 css px tall, with drop-shadow(0 0 24px #b46bffaa) */
  unsigned char *src = malloc(LOGO_W * LOGO_H * 4); if (!src) exit(1); logo_decode(src);
  int lh = (int)(168 * S + 0.5), lw; unsigned char *lg = logo_scale(src, lh, &lw); free(src); if (!lg) exit(1);
  double sig = 12 * S; int m = (int)(3 * sig); LW = lw + 2 * m; LHt = lh + 2 * m;
  uint8_t *ga = calloc((size_t)LW * LHt, 1); lspr = malloc((size_t)LW * LHt * 4); if (!ga || !lspr) exit(1);
  for (int y = 0; y < lh; y++) for (int x = 0; x < lw; x++) ga[(size_t)(y + m) * LW + x + m] = lg[((size_t)y * lw + x) * 4 + 3];
  blur(ga, LW, LHt, sig);
  for (int y = 0; y < LHt; y++) for (int x = 0; x < LW; x++) { size_t i = (size_t)y * LW + x; double g = ga[i] / 255.0 * 0.667;
    double r = 180 * g, gg = 107 * g, b = 255 * g, a = g;
    if (y >= m && y < m + lh && x >= m && x < m + lw) { const unsigned char *q = lg + ((size_t)(y - m) * lw + x - m) * 4; double la = q[3] / 255.0;
      r = q[0] + r * (1 - la); gg = q[1] + gg * (1 - la); b = q[2] + b * (1 - la); a = la + a * (1 - la); }
    lspr[i * 4] = (uint8_t)cl8(r); lspr[i * 4 + 1] = (uint8_t)cl8(gg); lspr[i * 4 + 2] = (uint8_t)cl8(b); lspr[i * 4 + 3] = (uint8_t)cl8(a * 255); }
  free(ga); free(lg);
  /* layout: the logo centred at 43% of the height, then (14 css px gaps) the wordmark and the bar; the credit at the bottom */
  LCX = W / 2; LCY = (int)(H * .43);
  int wtop = LCY + lh / 2 + (int)(14 * S) + (int)(6 * S), fs = (int)(46 * S + 0.5), ls = (int)(-1 * S - 0.5), tot = 0;
  const char *L = "AltOS";
  for (int i = 0; i < 5; i++) { char s[2] = {L[i], 0}; word[i] = textmask(fbold, fs, s, 0); wadv[i] = word[i].w + ls; tot += wadv[i]; }
  if (fbold) { FT_Set_Pixel_Sizes(fbold, 0, fs); int asc = fbold->size->metrics.ascender >> 6, desc = -(fbold->size->metrics.descender >> 6); wy = wtop + (fs - asc - desc) / 2; }
  for (int i = 0, x = W / 2 - tot / 2; i < 5; i++) { wx[i] = x; x += wadv[i];
    if (i >= 3 && word[i].w > 0) { wcol[i] = malloc((size_t)word[i].w * 3); for (int k = 0; wcol[i] && k < word[i].w; k++) { double f = (double)k / (wadv[i] > 1 ? wadv[i] - 1 : 1); if (f > 1) f = 1;
        wcol[i][k * 3] = (uint8_t)cl8(192 + (122 - 192) * f); wcol[i][k * 3 + 1] = (uint8_t)cl8(123 + (44 - 123) * f); wcol[i][k * 3 + 2] = 255; } } }
  barw = (int)(150 * S + 0.5); barh = (int)(4 * S + 0.5); barx = W / 2 - barw / 2; bary = wtop + fs + (int)(14 * S) + (int)(10 * S);
  int f1 = (int)(13 * S + 0.5), f2 = (int)(15 * S + 0.5), l1 = (int)(13 * 1.55 * S + 0.5), l2 = (int)(15 * 1.55 * S + 0.5);
  cred1 = textmask(fsans, f1, "Developed by", 0); cred2 = textmask(fsans, f2, "Thomas Booth-MacLean", 0);
  int top = H - (int)(42 * S) - l1 - l2; cy1 = top + (l1 - cred1.h) / 2; cy2 = top + l1 + (l2 - cred2.h) / 2;
  for (int i = 0; i < 90; i++) { double a = rnd() * 6.283, s = 2 + rnd() * 6; sp[i] = (struct spark){0, 0, cos(a) * s, sin(a) * s, 1, 1 + rnd() * 2.5, (int)(rnd() * 4) & 3}; }
}
static uint8_t lr[4096], lg[4096], lb[4096], la[4096]; static int rot;
static void bgrow(int y0, int y1);
static void bgrays(long tm) {
  double op = EASE(prog(tm, 0, 1000)); rot = (int)((tm % 14000) / 14000.0 * 4096);
  static const double st[10][4] = {{192, 123, 255, .149}, {0, 0, 0, 0}, {122, 44, 255, .149}, {0, 0, 0, 0}, {230, 196, 255, .122}, {0, 0, 0, 0}, {192, 123, 255, .149}, {0, 0, 0, 0}, {122, 44, 255, .149}, {0, 0, 0, 0}};
  for (int i = 0; i < 4096; i++) { double f = i / 4096.0 * 10; int k = (int)f; double u = f - k, pr, pg, pb, pa;
    if (k >= 9) pr = pg = pb = pa = 0; /* 90% to 100%: transparent */
    else { const double *A = st[k], *B = st[k + 1]; pr = A[0] * A[3] * (1 - u) + B[0] * B[3] * u; pg = A[1] * A[3] * (1 - u) + B[1] * B[3] * u; pb = A[2] * A[3] * (1 - u) + B[2] * B[3] * u; pa = A[3] * (1 - u) + B[3] * u; }
    lr[i] = (uint8_t)cl8(pr * op); lg[i] = (uint8_t)cl8(pg * op); lb[i] = (uint8_t)cl8(pb * op); la[i] = (uint8_t)cl8(pa * op * 255); }
  par(bgrow, HHh);
}
static void bgrow(int y0, int y1) {
  for (int y = y0; y < y1; y++) { const uint8_t *b = bgh + (size_t)y * HW * 3; const uint16_t *an = angh + (size_t)y * HW; uint32_t *o0 = cv + (size_t)y * 2 * W, *o1 = o0 + W;
    for (int x = 0; x < HW; x++) { int i = (an[x] - rot) & 4095, k = 255 - la[i];
      uint32_t c = rgb(b[x * 3] * k / 255 + lr[i], b[x * 3 + 1] * k / 255 + lg[i], b[x * 3 + 2] * k / 255 + lb[i]);
      o0[x * 2] = o0[x * 2 + 1] = o1[x * 2] = o1[x * 2 + 1] = c; } }
}
static void ring(long tm, long delay, int r, int g, int b) { /* 120 css px, 3 px border: grows to 4.5x, thins and fades */
  double p = bez(.2, .7, .3, 1, prog(tm, delay, 1000)); if (p >= 1) return;
  double s = .3 + (4.5 - .3) * p, ro = 60 * S * s, ri = (60 * S - 3 * S * (1 - p)) * s, op = 1 - p; if (ro - ri < .05) return;
  int y0 = (int)(LCY - ro - 1), y1 = (int)(LCY + ro + 1);
  for (int y = y0 < 0 ? 0 : y0; y <= y1 && y < H; y++) { double dy = y + .5 - LCY, xo = ro * ro - dy * dy; if (xo < 0) continue; xo = sqrt(xo) + 1;
    double xi = ri * ri - dy * dy; xi = xi > 0 ? sqrt(xi) - 1 : -1;
    for (int side = 0; side < 2; side++) { int a0 = side ? (int)(LCX + (xi > 0 ? xi : 0)) : (int)(LCX - xo), a1 = side ? (int)(LCX + xo) : (int)(LCX - (xi > 0 ? xi : 0));
      if (!side && xi <= 0) a1 = LCX - 1; if (side && xi <= 0) a0 = LCX;
      for (int x = a0 < 0 ? 0 : a0; x <= a1 && x < W; x++) { double d = hypot(x + .5 - LCX, dy), cov = (ro - d + .5 < 1 ? ro - d + .5 : 1) - (ri - d + .5 > 0 ? ri - d + .5 : 0);
        if (cov > 1) cov = 1; if (cov <= 0) continue; int A = (int)(cov * op * 255); over(cv + (size_t)y * W + x, r * A / 255, g * A / 255, b * A / 255, A); } } }
}
static void sparks(long tm) {
  if (tm < 250) return; int steps = (int)((tm - 250) / (1000 / 60.0));
  for (int i = 0; i < 90; i++) { struct spark q = sp[i];
    for (int k = 0; k < steps && q.l > 0; k++) { q.x += q.vx; q.y += q.vy; q.vx *= .95; q.vy = q.vy * .95 + .05; q.l -= .014; }
    if (q.l <= 0) continue; int A = (int)(q.l * 255), X = (int)(LCX + q.x * S), Y = (int)(LCY + q.y * S), z = (int)(q.z * S + .5); const uint8_t *c = PAL[q.c];
    for (int y = Y; y < Y + z; y++) for (int x = X; x < X + z; x++) if (x >= 0 && x < W && y >= 0 && y < H) over(cv + (size_t)y * W + x, c[0] * A / 255, c[1] * A / 255, c[2] * A / 255, A); }
}
static double ls_c, ls_s, ls_ext, ls_eyt; static int ls_a; static void slamrows(int y0, int y1);
static void logo(long tm) { /* slams in from 3x and -25 degrees (0.55 s, overshoot), then stays */
  double e = bez(.3, 1.6, .5, 1, prog(tm, 0, 550)), sc = 3 + (1 - 3) * e, rot = (-25 + 25 * e) * M_PI / 180, op = e > 1 ? 1 : e;
  if (op <= 0) return; int A0 = (int)(op * 256);
  if (tm >= 550) { int x0 = LCX - LW / 2, y0 = LCY - LHt / 2; /* at rest: straight copy */
    for (int y = 0; y < LHt; y++) { int Y = y0 + y; if (Y < 0 || Y >= H) continue; const uint8_t *q = lspr + (size_t)y * LW * 4;
      for (int x = 0; x < LW; x++, q += 4) { int X = x0 + x; if (q[3] && X >= 0 && X < W) over(cv + (size_t)Y * W + X, q[0], q[1], q[2], q[3]); } }
    return; }
  double c = cos(rot), s = sin(rot), hx = LW / 2.0, hy = LHt / 2.0; ls_ext = sc * (hx * fabs(c) + hy * fabs(s)); ls_eyt = sc * (hx * fabs(s) + hy * fabs(c));
  ls_c = c / sc; ls_s = s / sc; ls_a = A0; par(slamrows, H);
}
static void slamrows(int y0, int y1) { /* the logo rotated and scaled: inverse mapping, bilinear, 16.16 fixed point */
  double hx = LW / 2.0, hy = LHt / 2.0; int xa = (int)(LCX - ls_ext), xb = (int)(LCX + ls_ext); if (xa < 0) xa = 0; if (xb > W - 1) xb = W - 1;
  if (y0 < LCY - ls_eyt) y0 = (int)(LCY - ls_eyt); if (y1 > LCY + ls_eyt + 1) y1 = (int)(LCY + ls_eyt + 1); if (y0 < 0) y0 = 0; if (y1 > H) y1 = H;
  for (int y = y0; y < y1; y++) { double dy = y + .5 - LCY, dx = xa + .5 - LCX;
    int32_t u = (int32_t)(((ls_c * dx + ls_s * dy) + hx - .5) * 65536), v = (int32_t)(((-ls_s * dx + ls_c * dy) + hy - .5) * 65536), du = (int32_t)(ls_c * 65536), dv = (int32_t)(-ls_s * 65536);
    uint32_t *o = cv + (size_t)y * W;
    for (int x = xa; x <= xb; x++, u += du, v += dv) { int iu = u >> 16, iv = v >> 16; if (iu < -1 || iv < -1 || iu >= LW || iv >= LHt) continue;
      int fu = (u >> 8) & 255, fv = (v >> 8) & 255, acc[4] = {0, 0, 0, 0};
      for (int k = 0; k < 4; k++) { int X = iu + (k & 1), Y = iv + (k >> 1); if (X < 0 || Y < 0 || X >= LW || Y >= LHt) continue;
        int w = (k & 1 ? fu : 256 - fu) * (k >> 1 ? fv : 256 - fv); const uint8_t *q = lspr + ((size_t)Y * LW + X) * 4; for (int j = 0; j < 4; j++) acc[j] += w * q[j]; }
      int A = (acc[3] >> 16) * ls_a >> 8; if (A <= 0) continue; over(o + x, (acc[0] >> 16) * ls_a >> 8, (acc[1] >> 16) * ls_a >> 8, (acc[2] >> 16) * ls_a >> 8, A); } }
}
static void wordmark(long tm) { /* letter by letter, 80 ms apart, rising from 30 css px with an overshoot */
  for (int i = 0; i < 5; i++) { double e = bez(.2, 1.4, .4, 1, prog(tm, 550 + i * 80, 500)); if (e <= 0) continue;
    drawmask(&word[i], wx[i], wy + (int)(30 * S * (1 - e)), e, wcol[i], 233, 236, 245); }
}
static void bar(long tm) { /* 150 x 4 css px, fades in at 1.2 s, fills over 2.2 s from 1.3 s */
  double op = EASE(prog(tm, 1200, 300)), fw = barw * EASEINOUT(prog(tm, 1300, 2200)), r = barh / 2.0; if (op <= 0) return;
  for (int y = bary; y < bary + barh; y++) for (int x = barx; x < barx + barw; x++) {
    double px = x + .5 - barx, py = y + .5 - bary, cx = px < r ? r : px > barw - r ? barw - r : px, d = hypot(px - cx, py - r), cov = r - d + .5; /* a pill */
    if (cov <= 0) continue; if (cov > 1) cov = 1;
    uint32_t *o = cv + (size_t)y * W + x; int A = (int)(cov * op * 255 * .102); over(o, A, A, A, A);
    if (px < fw) { double f = fw > 1 ? px / fw : 0; int R, G, B; if (f < .5) { f *= 2; R = cl8(192 + 38 * f); G = cl8(123 + 73 * f); B = 255; } else { f = f * 2 - 1; R = cl8(230 - 108 * f); G = cl8(196 - 152 * f); B = 255; }
      double fc = fw - px < 1 ? fw - px : 1; A = (int)(cov * op * fc * 255); over(o, R * A / 255, G * A / 255, B * A / 255, A); } }
}
static void credit(long tm) {
  double e = EASEOUT(prog(tm, 1600, 700)); if (e <= 0) return; int dy = (int)(8 * S * (1 - e));
  drawmask(&cred1, W / 2 - cred1.w / 2, cy1 + dy, e, 0, 201, 205, 224); drawmask(&cred2, W / 2 - cred2.w / 2, cy2 + dy, e, 0, 255, 255, 255);
}
static int flA; static void flrows(int y0, int y1) { for (size_t i = (size_t)y0 * W; i < (size_t)y1 * W; i++) over(cv + i, flA, flA, flA, flA); }
static void flash(long tm) {
  double a = .95 * (1 - EASEOUT(prog(tm, 0, 450))); if (tm >= 450 || a <= 0) return; flA = (int)(a * 255); par(flrows, H);
}
static void modern(long tm) { bgrays(tm); ring(tm, 250, 192, 123, 255); ring(tm, 400, 122, 44, 255); sparks(tm); logo(tm); wordmark(tm); bar(tm); credit(tm); flash(tm); }
static void frame(long t) { if (t < TG) term(t); else if (t < TM) glitch(t); else modern(t - TM); }

/* ---- output ---- */
static int fbd = -1, nbuf = 1, cur; static uint8_t *fbm; static struct fb_var_screeninfo v; static struct fb_fix_screeninfo fx;
static uint8_t *pbase;
static void prows(int y0, int y1) {
  uint8_t *base = pbase; uint32_t am = v.transp.length ? 255u << v.transp.offset : 0;
  for (int y = y0; y < y1; y++) { uint32_t *o = (uint32_t *)(base + (size_t)y * fx.line_length); const uint32_t *s = cv + (size_t)y * W;
    for (int x = 0; x < W; x++) { uint32_t p = s[x]; o[x] = (p >> 16 & 255) << v.red.offset | (p >> 8 & 255) << v.green.offset | (p & 255) << v.blue.offset | am; } }
}
static void present(int buf) {
  pbase = fbm + (size_t)buf * v.yres * fx.line_length; par(prows, H);
  v.yoffset = (unsigned)buf * v.yres; v.activate = FB_ACTIVATE_VBL; ioctl(fbd, FBIOPAN_DISPLAY, &v);
}
static void light(void) { /* the brightness altos-term will use, so nothing jumps when it starts */
  int b = 0; FILE *f = fopen("/var/lib/altos/ui.conf", "r"); if (f) { if (fscanf(f, "%d", &b) != 1) b = 0; fclose(f); }
  if (b < 10 || b > 255) b = 200; f = fopen("/sys/class/leds/lcd-backlight/brightness", "w"); if (f) { fprintf(f, "%d\n", b); fclose(f); }
}
static FT_Face font(const char *name) {
  const char *d = getenv("ALTOS_SPLASH_FONTS"); char p[512]; FT_Face f; snprintf(p, sizeof p, "%s/%s", d ? d : "/usr/share/fonts/dejavu", name);
  if (FT_New_Face(ftl, p, 0, &f)) { fprintf(stderr, "altos-splash: no font %s\n", p); return 0; } return f;
}
int main(int argc, char **argv) {
  alarm(25); /* whatever happens, never hold up the screen for long */
  int frames = argc > 2 && !strcmp(argv[1], "--frames"), bench = argc > 1 && !strcmp(argv[1], "--bench");
  if (!frames && !bench) {
    fbd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
    if (fbd < 0 || ioctl(fbd, FBIOGET_VSCREENINFO, &v) || ioctl(fbd, FBIOGET_FSCREENINFO, &fx) || v.bits_per_pixel != 32) { perror("altos-splash: fb0"); return 1; }
    W = (int)v.xres; H = (int)v.yres; nbuf = v.yres_virtual >= 2 * v.yres && fx.smem_len >= 2u * v.yres * fx.line_length ? 2 : 1;
    fbm = mmap(0, (size_t)nbuf * v.yres * fx.line_length, PROT_READ | PROT_WRITE, MAP_SHARED, fbd, 0); if (fbm == MAP_FAILED) { perror("altos-splash: mmap"); return 1; }
    rnd_s ^= (uint32_t)nowms() * 2654435761u; if (!rnd_s) rnd_s = 1;
  }
  S = W / 336.0;
  cv = malloc((size_t)W * H * 4); tim = calloc((size_t)W * H, 4); gacc = malloc((size_t)W * H); tnz = calloc((size_t)H, 1); if (!cv || !tim || !gacc || !tnz) return 1;
  if (FT_Init_FreeType(&ftl)) return 1; fmono = font("DejaVuSansMono.ttf"); fbold = font("DejaVuSans-Bold.ttf"); fsans = font("DejaVuSans.ttf");
  if (!fmono) return 1; /* no terminal font: let altos-term start at once */
  tbuild(); mbuild();
  if (frames) { for (int i = 3; i < argc; i++) { long t = atol(argv[i]); char p[600]; snprintf(p, sizeof p, "%s/f%05ld.ppm", argv[2], t); frame(t);
      FILE *f = fopen(p, "wb"); if (!f) { perror(p); return 1; } fprintf(f, "P6 %d %d 255\n", W, H);
      for (size_t k = 0; k < (size_t)W * H; k++) { uint8_t c[3] = {(uint8_t)(cv[k] >> 16), (uint8_t)(cv[k] >> 8), (uint8_t)cv[k]}; fwrite(c, 1, 3, f); } fclose(f); }
    printf("glitch %ld modern %ld end %ld\n", TG, TM, TEND); return 0; }
  if (bench) { fx.line_length = (uint32_t)W * 4; v.yres = (uint32_t)H; v.red.offset = 0; v.green.offset = 8; v.blue.offset = 16; fbm = malloc((size_t)W * H * 4); if (!fbm) return 1;
    long ph[3] = {0, 0, 0}, mx[3] = {0, 0, 0}; int n[3] = {0, 0, 0};
    for (long t = 0; t <= TEND; t += 17) { long a = nowms(); frame(t); pbase = fbm; par(prows, H); long d = nowms() - a; int k = t < TG ? 0 : t < TM ? 1 : 2; ph[k] += d; n[k]++; if (d > mx[k]) mx[k] = d; }
    const char *nm[] = {"terminal", "glitch", "logo"}; for (int k = 0; k < 3; k++) printf("%s: %d frames, %.1f ms average, %ld ms worst\n", nm[k], n[k], n[k] ? (double)ph[k] / n[k] : 0, mx[k]);
    printf("total %ld ms\n", TEND); return 0; }
  ioctl(fbd, FBIOBLANK, FB_BLANK_UNBLANK); light();
  long start = nowms();
  for (;;) { long t = nowms() - start; if (t > TEND) t = TEND; frame(t); cur = nbuf > 1 ? !cur : 0; present(cur); if (t >= TEND) break; }
  if (cur) present(0); /* leave the last frame in the first buffer, shown: that is the one altos-term draws into */
  return 0;
}
