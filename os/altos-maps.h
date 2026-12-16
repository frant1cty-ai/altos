/* AltOS Maps (part of altos-term): a dark OpenStreetMap map in the AltOS 2.0 look, with the phone's position.
   Two helpers do the risky parts, each started only while the Maps page is on screen (unlocked, screen on, no call):
   - altos-maptiles, jailed (uid 5004 in MAPS_ROOT): downloads, caches and decodes tiles; sends back 256 x 256 RGBA
     tiles already turned dark (os/maps/altos-maptiles.c). altos-term only copies pixels it asked for.
   - altos-gps, as root: the modem's location service (os/maps/altos-gps.c); lines "F LAT LON ACC", "S INVIEW USED",
     "W", "X REASON".
   Touch: drag pans, two fingers pinch-zoom, double tap zooms in, a long press drops a pin; buttons act on release. */
#ifndef MAPS_ROOT
#define MAPS_ROOT "/opt/altos-maps"
#endif
#ifndef MAPS_JAIL
#define MAPS_JAIL "/usr/sbin/altos-jail"
#endif
#ifndef GPS_CMD
#define GPS_CMD "/usr/sbin/altos-gps"
#endif
#ifndef MAPS_CONF
#define MAPS_CONF "/var/lib/altos/maps.conf"
#endif
#ifndef MAPS_LOG
#define MAPS_LOG "/var/log/altos-maps.log"
#endif
#define MTS 512          /* screen pixels a tile covers at a whole zoom level (OpenStreetMap's 256 px tiles, doubled) */
#define MZMIN 1.0
#define MZMAX 19.0
#define MC 140           /* tiles kept in memory (256 KB each) */
#define MCARDY 1690      /* top of the bottom card */
#define MCX (W / 2)
#define MCY ((TOPY + MCARDY) / 2) /* the middle of the map that is not under the card */
#define MBG 22, 17, 42   /* where no tile is yet */

struct mtile { int z, st; unsigned x, y; long used, t; uint32_t *px; }; /* st: 0 free, 1 asked, 2 ready, 3 failed */
static struct mtile mc[MC];
static double mapu = 0.5, mapv = 0.42, mz = 2.6; /* view: the map point (Web Mercator, 0..1) at (MCX, MCY), and the zoom */
static int mfollow = 1, mgpson = 1, mpin, mloaded; static double mpu, mpv; static long mframe, mlastdraw, mneed, mtoast_t; static char mtoast[64];
static pid_t mtpid, mgpid, mdead[8]; static int mtin = -1, mtout = -1, mgin = -1, mgout = -1; static uint8_t *mtbuf; static int mtlen;
static char mgl[160]; static int mgll; static long mretry;
/* the position: mgstate 0 off, 1 looking, 2 have a fix, 3 not possible (mgwhy) */
static int mgstate, msvin = -1, msvused = -1; static double mlat, mlon, macc; static long mfix_t; static char mgwhy[16];
static int mkey[4] = {-1}; /* the visible tile range last asked for */

static double m2(double e) { return exp2(e); }
static void mll2uv(double la, double lo, double *u, double *v) { double r = la * M_PI / 180; *u = (lo + 180) / 360; *v = (1 - log(tan(r) + 1 / cos(r)) / M_PI) / 2; }
static void muv2ll(double u, double v, double *la, double *lo) { *lo = u * 360 - 180; *la = atan(sinh(M_PI * (1 - 2 * v))) * 180 / M_PI; }
static double mscale(void) { return MTS * m2(mz); } /* screen pixels per whole world */
static void mclamp(void) { if (mz < MZMIN) mz = MZMIN; if (mz > MZMAX) mz = MZMAX; mapu -= floor(mapu); if (mapv < 0) mapv = 0; if (mapv > 1) mapv = 1; }
static void mtoastset(const char *s) { snprintf(mtoast, sizeof mtoast, "%s", s); mtoast_t = now() + 2200; mneed = 1; }

/* ---- the tile helper ---- */
static void mreap(void) { for (int i = 0; i < 8; i++) if (mdead[i] > 0 && waitpid(mdead[i], 0, WNOHANG) != 0) mdead[i] = 0; }
static void mbury(pid_t p) { if (p <= 0) return; kill(p, SIGTERM); for (int i = 0; i < 8; i++) if (!mdead[i]) { mdead[i] = p; return; } waitpid(p, 0, 0); }
static pid_t mspawn(int *in, int *out, const char *path, char *const *argv) { /* the child's stdin and stdout are pipes; stderr goes to MAPS_LOG */
  int a[2], b[2]; if (pipe2(a, O_CLOEXEC)) return -1; if (pipe2(b, O_CLOEXEC)) { close(a[0]); close(a[1]); return -1; }
  int lg = open(MAPS_LOG, O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
  pid_t p = fork();
  if (!p) { int n = open("/dev/null", O_RDWR); dup2(a[0], 0); dup2(b[1], 1); dup2(lg >= 0 ? lg : n, 2); for (int i = 3; i < 1024; i++) close(i);
    signal(SIGPIPE, SIG_DFL); setpgid(0, 0); execv(path, argv); _exit(127); }
  close(a[0]); close(b[1]); if (lg >= 0) close(lg);
  if (p < 0) { close(a[1]); close(b[0]); return -1; }
  *in = a[1]; *out = b[0]; fcntl(*out, F_SETFL, O_NONBLOCK); fcntl(*in, F_SETFL, O_NONBLOCK); return p;
}
static void mtstop(void) { if (mtin >= 0) close(mtin); if (mtout >= 0) close(mtout); mtin = mtout = -1; mbury(mtpid); mtpid = 0; mtlen = 0;
  for (int i = 0; i < MC; i++) if (mc[i].st == 1) mc[i].st = 0; mkey[0] = -1; }
static void mtstart(void) {
  if (mtpid > 0) return;
  if (!mtbuf && !(mtbuf = malloc(16 + 256 * 256 * 4))) return;
#ifdef MAPS_DIRECT
  char *av[] = {"altos-maptiles", 0}; mtpid = mspawn(&mtin, &mtout, MAPS_DIRECT, av);
#else
  { char b[1024]; int n = rdstr("/etc/resolv.conf", b, sizeof b); if (n > 0) { /* the jail's own copy, for curl's name lookups */
      int d = open(MAPS_ROOT "/etc/resolv.conf.new", O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0644);
      if (d >= 0) { strcat(b, "\n"); int ok = write(d, b, strlen(b)) == (ssize_t)strlen(b); fchmod(d, 0644); close(d); if (ok) rename(MAPS_ROOT "/etc/resolv.conf.new", MAPS_ROOT "/etc/resolv.conf"); } } }
  char *av[] = {"altos-jail", "5004", MAPS_ROOT, "/altos-maptiles", 0}; mtpid = mspawn(&mtin, &mtout, MAPS_JAIL, av);
#endif
  if (mtpid < 0) mtpid = 0;
}
static void mtsend(const char *s) { if (mtin < 0) return; ssize_t n = (ssize_t)strlen(s); if (write(mtin, s, n) != n) { /* full or gone: tried again on the next frame */ } }
static struct mtile *mfind(int z, unsigned x, unsigned y) { for (int i = 0; i < MC; i++) if (mc[i].st && mc[i].z == z && mc[i].x == x && mc[i].y == y) return &mc[i]; return 0; }
static struct mtile *mslot(void) { /* a free slot, else the one used longest ago that is not on screen now */
  struct mtile *b = 0; for (int i = 0; i < MC; i++) { if (!mc[i].st) return &mc[i]; if (mc[i].st != 1 && mc[i].used < mframe && (!b || mc[i].used < b->used)) b = &mc[i]; }
  if (b) b->st = 0; return b;
}
static void mtgot(const uint8_t *h, const uint8_t *rgba) {
  int st = h[4], z = h[5]; unsigned x = h[8] | h[9] << 8 | h[10] << 16 | (unsigned)h[11] << 24, y = h[12] | h[13] << 8 | h[14] << 16 | (unsigned)h[15] << 24;
  if (z > 19 || x >= 1u << z || y >= 1u << z) return;
  struct mtile *t = mfind(z, x, y);
  if (st == 2) { if (t && t->st == 1) t->st = 0; mneed = 1; return; } /* cancelled: asked again if still wanted */
  if (st != 1) { if (!t) t = mslot(); if (t && t->st != 2) { t->z = z; t->x = x; t->y = y; t->st = 3; t->t = now(); } return; }
  if (!t) t = mslot(); if (!t) return;
  if (!t->px && !(t->px = malloc(256 * 256 * 4))) { t->st = 0; return; }
  for (int i = 0; i < 256 * 256; i++) t->px[i] = px(rgba[i * 4], rgba[i * 4 + 1], rgba[i * 4 + 2]);
  t->z = z; t->x = x; t->y = y; t->st = 2; t->used = mframe; mneed = 1;
}
static void mtread(void) {
  for (;;) {
    int want = mtlen < 16 ? 16 : mtbuf[4] == 1 ? 16 + 256 * 256 * 4 : 16;
    if (mtlen >= 16 && memcmp(mtbuf, "MT01", 4)) { mtstop(); return; } /* out of step: start it again later */
    if (mtlen == want && mtlen >= 16) { mtgot(mtbuf, mtbuf + 16); mtlen = 0; continue; }
    ssize_t k = read(mtout, mtbuf + mtlen, want - mtlen);
    if (k > 0) { mtlen += k; continue; }
    if (k == 0 || (errno != EAGAIN && errno != EINTR)) { mtstop(); mretry = now() + 3000; }
    return;
  }
}
/* ---- the position helper ---- */
static void mgstop(void) { if (mgin >= 0) close(mgin); if (mgout >= 0) close(mgout); mgin = mgout = -1; mbury(mgpid); mgpid = 0; mgll = 0; if (mgstate != 3) mgstate = 0; }
static void mgstart(void) { if (mgpid > 0 || !mgpson) return; char *av[] = {"altos-gps", 0}; mgpid = mspawn(&mgin, &mgout, GPS_CMD, av); if (mgpid < 0) mgpid = 0; else { mgstate = 1; mgwhy[0] = 0; } mneed = 1; }
static void mgline(char *l) {
  double a, b, c; int i, j;
  if (sscanf(l, "F %lf %lf %lf", &a, &b, &c) == 3 && a >= -85 && a <= 85 && b >= -180 && b <= 180 && c >= 0 && c < 100000) {
    int first = mgstate != 2 || now() - mfix_t > 30000; mlat = a; mlon = b; macc = c; mfix_t = now(); mgstate = 2;
    if (mfollow) { mll2uv(a, b, &mapu, &mapv); if (first && mz < 15) mz = 16; mclamp(); } mneed = 1; }
  else if (sscanf(l, "S %d %d", &i, &j) == 2 && i >= 0 && i < 200 && j >= 0 && j < 200) { msvin = i; msvused = j; mneed = 1; }
  else if (!strncmp(l, "X ", 2)) { snprintf(mgwhy, sizeof mgwhy, "%.15s", l + 2); mgstate = 3; mneed = 1; }
}
static void mgread(void) {
  char b[512]; ssize_t k;
  while ((k = read(mgout, b, sizeof b)) > 0) for (ssize_t i = 0; i < k; i++) {
    if (b[i] != '\n') { if (mgll < (int)sizeof mgl - 1) mgl[mgll++] = b[i]; continue; } mgl[mgll] = 0; mgll = 0; mgline(mgl); }
  if (k == 0 || (k < 0 && errno != EAGAIN && errno != EINTR)) { int bad = mgstate == 3; mgstop(); if (bad) mgstate = 3; mretry = now() + 10000; }
}
/* ---- the view ---- */
static void mload(void) { if (mloaded) return; mloaded = 1; char b[96]; double u, v, z; int g; if (rdstr(MAPS_CONF, b, sizeof b) > 0 && sscanf(b, "%lf %lf %lf %d", &u, &v, &z, &g) == 4 && u >= 0 && u <= 1 && v >= 0 && v <= 1 && z >= MZMIN && z <= MZMAX) { mapu = u; mapv = v; mz = z; mgpson = g != 0; } }
static void msave(void) { if (!mloaded) return; char b[96]; snprintf(b, sizeof b, "%.6f %.6f %.2f %d\n", mapu, mapv, mz, mgpson); wrfile(MAPS_CONF, b); }
/* draw the part (ox, oy, size: in source pixels) of a 256-wide tile over the screen square (dx, dy, ds), smoothly */
static void mblit(const uint32_t *s, double ox, double oy, double size, double dx, double dy, double ds) {
  int x0 = dx < 0 ? 0 : (int)dx, x1 = dx + ds > W ? W : (int)ceil(dx + ds), y0 = dy < TOPY - 6 ? TOPY - 6 : (int)dy, y1 = dy + ds > H ? H : (int)ceil(dy + ds);
  if (x0 >= x1 || y0 >= y1) return; double k = size / ds; static int cx0[2048], cx1[2048], cw[2048]; int lo = (int)ox, hi = (int)(ox + size) - 1;
  for (int X = x0; X < x1 && X - x0 < 2048; X++) { double f = ox + (X + 0.5 - dx) * k - 0.5; if (f < lo) f = lo; if (f > hi) f = hi; int a = (int)f; cx0[X - x0] = a; cx1[X - x0] = a < hi ? a + 1 : a; cw[X - x0] = (int)((f - a) * 256); }
  int lo2 = (int)oy, hi2 = (int)(oy + size) - 1;
  for (int Y = y0; Y < y1; Y++) { double f = oy + (Y + 0.5 - dy) * k - 0.5; if (f < lo2) f = lo2; if (f > hi2) f = hi2; int a = (int)f, b = a < hi2 ? a + 1 : a, wy = (int)((f - a) * 256);
    const uint32_t *r0 = s + a * 256, *r1 = s + b * 256; uint32_t *d = (uint32_t *)(fb + (size_t)Y * ST);
    for (int X = x0; X < x1; X++) { int i = X - x0, wx = cw[i]; uint32_t p = r0[cx0[i]], q = r0[cx1[i]], r = r1[cx0[i]], t = r1[cx1[i]];
      uint32_t t1 = ((p & 0xff00ff) * (256 - wx) + (q & 0xff00ff) * wx) >> 8 & 0xff00ff, t2 = ((p >> 8 & 0xff00ff) * (256 - wx) + (q >> 8 & 0xff00ff) * wx) >> 8 & 0xff00ff;
      uint32_t b1 = ((r & 0xff00ff) * (256 - wx) + (t & 0xff00ff) * wx) >> 8 & 0xff00ff, b2 = ((r >> 8 & 0xff00ff) * (256 - wx) + (t >> 8 & 0xff00ff) * wx) >> 8 & 0xff00ff;
      d[X] = ((t1 * (256 - wy) + b1 * wy) >> 8 & 0xff00ff) | ((t2 * (256 - wy) + b2 * wy) << 0 & 0xff00ff00); } }
}
static void mcircle(double cx, double cy, double r, int R, int G, int B, int a) { if (r > 1500) r = 1500; int d = (int)(r * 2); if (d < 2) return; rrfill((int)(cx - r), (int)(cy - r), d, d, d / 2, R, G, B, a); }
/* buttons: back, search, zoom in, zoom out, follow me, and the card's three */
enum { MB_BACK, MB_SEARCH, MB_ZIN, MB_ZOUT, MB_LOC, MB_PIN, MB_COPY, MB_GPS, MB_N };
static int mbox(int i, int *x, int *y, int *w, int *h) {
  int cw = (W - 66 - 100 - 44) / 3;
  switch (i) {
    case MB_BACK: *x = 44; *y = TOPY + 30; *w = *h = 132; return 1;
    case MB_SEARCH: *x = 44 + 132 + 28; *y = TOPY + 30; *w = W - 44 - *x; *h = 132; return 1;
    case MB_ZIN: *x = W - 44 - 132; *y = 830; *w = 132; *h = 144; return 1;
    case MB_ZOUT: *x = W - 44 - 132; *y = 974; *w = 132; *h = 144; return 1;
    case MB_LOC: *x = W - 44 - 132; *y = 1152; *w = *h = 132; return 1;
    default: if (i < MB_PIN || i >= MB_N) return 0; *x = 33 + 50 + (i - MB_PIN) * (cw + 22); *y = MCARDY + 235; *w = cw; *h = 122; return 1; }
}
static int mhit(int x, int y) { for (int i = 0; i < MB_N; i++) { int bx, by, bw, bh; mbox(i, &bx, &by, &bw, &bh); if (x >= bx - 10 && x < bx + bw + 10 && y >= by - 10 && y < by + bh + 10) return i; }
  return y >= MCARDY ? 99 : -1; } /* 99: the card itself (not the map) */
static void mglass(int x, int y, int w, int h, int R, int lit) { rrfill(x, y, w, h, R, lit ? 70 : 30, lit ? 58 : 22, lit ? 100 : 48, lit ? 220 : 176); rrstroke(x, y, w, h, R, 3, 255, 255, 255, 70, 24); }
static void mpill(int i, const char *s, int ic, int lit, int down) {
  int x, y, w, h; mbox(i, &x, &y, &w, &h);
  if (lit) { rrgrad(x, y, w, h, h / 2, 167, 132, 236, 118, 82, 196, down ? 200 : 256); rrstroke(x, y, w, h, h / 2, 3, 255, 255, 255, 80, 30); }
  else { rrfill(x, y, w, h, h / 2, 255, 255, 255, down ? 52 : 20); rrstroke(x, y, w, h, h / 2, 3, 255, 255, 255, 60, 20); }
  int tw = itextw(s, 34, IF_MED), sx = x + w / 2 - (tw + 44 + 16) / 2; giconc(ic, sx + 22, y + h / 2, 244, 241, 250, 256); itext(s, sx + 60, y + h / 2, 34, IF_MED, 244, 241, 250, 256, 1);
}
static double mdist(double a1, double o1, double a2, double o2) { double p = M_PI / 180, x = sin((a2 - a1) * p / 2), y = sin((o2 - o1) * p / 2), h = x * x + cos(a1 * p) * cos(a2 * p) * y * y; return 2 * 6371000 * asin(sqrt(h < 1 ? h : 1)); }
static void mfmtd(char *b, int n, double m) { if (m < 1000) snprintf(b, n, "%.0f m", m < 10 ? 10 * floor(m / 10 + 0.5) : m >= 100 ? 10 * floor(m / 10 + 0.5) : m); else snprintf(b, n, m < 10000 ? "%.1f km" : "%.0f km", m / 1000); }
static int mbtn = -1; /* the button held down */
static void mdraw(void) {
  if (ui || cs || page != PG_MAPS) return;
  mframe++; mlastdraw = now(); mneed = 0; mclamp();
  int z = (int)floor(mz + 0.5); if (z < 0) z = 0; if (z > 19) z = 19; unsigned n = 1u << z; double ts = MTS * m2(mz - z), sc = mscale();
  double fx0 = (mapu - MCX / sc) * n, fy0 = (mapv - (MCY - (TOPY - 6)) / sc) * n; /* the tile coordinates of the map's top left corner */
  int tx0 = (int)floor(fx0), tx1 = (int)floor(fx0 + W / ts), ty0 = (int)floor(fy0), ty1 = (int)floor(fy0 + (H - TOPY + 6) / ts);
  struct { int x, y; double d; } want[64]; int nw = 0;
  for (int ty = ty0; ty <= ty1; ty++) for (int tx = tx0; tx <= tx1; tx++) {
    double dx = (tx - fx0) * ts, dy = TOPY - 6 + (ty - fy0) * ts;
    if (ty < 0 || ty >= (int)n) { rect((int)dx, (int)dy, (int)ceil(ts) + 1, (int)ceil(ts) + 1, 14, 10, 26); continue; }
    unsigned wx = ((tx % (int)n) + n) % n; struct mtile *t = mfind(z, wx, ty), *s = t && t->st == 2 ? t : 0; int k = 0;
    if (!s) for (k = 1; k <= 6 && k <= z; k++) { struct mtile *p = mfind(z - k, wx >> k, (unsigned)ty >> k); if (p && p->st == 2) { s = p; break; } }
    if (s) { double sz = 256.0 / (1 << k); s->used = mframe; mblit(s->px, (wx & ((1u << k) - 1)) * sz, ((unsigned)ty & ((1u << k) - 1)) * sz, sz, dx, dy, ts); }
    else rect((int)dx, (int)dy, (int)ceil(ts) + 1, (int)ceil(ts) + 1, MBG);
    if (t && t->st == 2) continue;
    if (t && t->st == 3 && now() - t->t > 20000) t->st = 0;
    if ((!t || t->st == 0) && nw < 64) { want[nw].x = wx; want[nw].y = ty; double cx = dx + ts / 2 - MCX, cy = dy + ts / 2 - MCY; want[nw++].d = cx * cx + cy * cy; } }
  if (mtpid > 0 && nw) { /* ask for what is missing, the middle first; a new view first cancels what was asked for the old one */
    int key[4] = {z, tx0, ty0, tx1 * 64 + ty1}; if (memcmp(key, mkey, sizeof key)) { mtsend("C\n"); for (int i = 0; i < MC; i++) if (mc[i].st == 1) mc[i].st = 0; memcpy(mkey, key, sizeof key); }
    for (int i = 1; i < nw; i++) for (int j = i; j > 0 && want[j].d < want[j - 1].d; j--) { __typeof__(want[0]) q = want[j]; want[j] = want[j - 1]; want[j - 1] = q; }
    for (int i = 0; i < nw; i++) { struct mtile *t = mfind(z, want[i].x, want[i].y); if (t && t->st) continue; t = mslot(); if (!t) break;
      t->z = z; t->x = want[i].x; t->y = want[i].y; t->st = 1; t->used = mframe; char b[48]; snprintf(b, 48, "T %d %u %u\n", z, (unsigned)want[i].x, (unsigned)want[i].y); mtsend(b); } }
  /* the position: how sure (a soft disc), then the dot; grey when the fix is old */
  if (mgstate == 2) { double u, v; mll2uv(mlat, mlon, &u, &v); double du = u - mapu; du -= floor(du + 0.5); double x = MCX + du * sc, y = MCY + (v - mapv) * sc, r = macc / (40075016.686 * cos(mlat * M_PI / 180)) * sc;
    int old = now() - mfix_t > 15000;
    if (r > 30) { mcircle(x, y, r, 147, 112, 219, 40); }
    mcircle(x, y, 30, 255, 255, 255, 256); mcircle(x, y, 22, old ? 140 : 147, old ? 136 : 112, old ? 150 : 219, 256); }
  if (mpin) { double du = mpu - mapu; du -= floor(du + 0.5); double x = MCX + du * sc, y = MCY + (mpv - mapv) * sc;
    rrfill((int)x - 18, (int)y - 7, 36, 14, 7, 0, 0, 0, 110); rrfill((int)x - 3, (int)y - 54, 6, 54, 3, 255, 255, 255, 256);
    mcircle(x, y - 84, 40, 255, 255, 255, 256); mcircle(x, y - 84, 34, 230, 170, 70, 256); mcircle(x, y - 84, 11, 255, 255, 255, 256); }
  /* the floating glass */
  int x, y, w, h;
  mbox(MB_BACK, &x, &y, &w, &h); mglass(x, y, w, h, w / 2, mbtn == MB_BACK); giconc(IC_BACK, x + w / 2 - 4, y + h / 2, 244, 241, 250, 256);
  mbox(MB_SEARCH, &x, &y, &w, &h); mglass(x, y, w, h, h / 2, mbtn == MB_SEARCH); giconc(IC_SEARCH, x + 66, y + h / 2, 201, 182, 242, 256);
  itext("Search places", x + 112, y + h / 2, 40, IF_REG, 244, 241, 250, 170, 1);
  mbox(MB_ZIN, &x, &y, &w, &h); mglass(x, y, w, 288, w / 2, 0); if (mbtn == MB_ZIN) rrfill(x, y, w, h, w / 2, 255, 255, 255, 40); if (mbtn == MB_ZOUT) rrfill(x, y + h, w, h, w / 2, 255, 255, 255, 40);
  rect(x + 28, y + h - 1, w - 56, 3, 80, 72, 100); giconc(IC_PLUS, x + w / 2, y + h / 2, 244, 241, 250, mz >= MZMAX ? 100 : 256); giconc(IC_MINUS, x + w / 2, y + h + h / 2, 244, 241, 250, mz <= MZMIN ? 100 : 256);
  mbox(MB_LOC, &x, &y, &w, &h); int fol = mfollow && mgstate == 2;
  if (fol) { rrgrad(x, y, w, h, w / 2, 167, 132, 236, 118, 82, 196, 256); rrstroke(x, y, w, h, w / 2, 3, 255, 255, 255, 90, 30); } else mglass(x, y, w, h, w / 2, mbtn == MB_LOC);
  giconc(IC_LOCATE, x + w / 2 - 3, y + h / 2 + 3, 255, 255, 255, mgstate == 2 || !mgpson ? 256 : 150);
  /* scale bar and the licence line, just above the card */
  { double mpp = 40075016.686 * cos(atan(sinh(M_PI * (1 - 2 * mapv)))) / sc, best = 1; static const double nice[] = {1, 2, 5}; for (double e = 1; e < 1e8; e *= 10) for (int i = 0; i < 3; i++) if (nice[i] * e / mpp <= 240) best = nice[i] * e;
    int bw = (int)(best / mpp); char b[24]; mfmtd(b, 24, best); int by = MCARDY - 70;
    rrfill(33, by - 46, bw + 40, 76, 20, 14, 10, 26, 150); itext(b, 53, by - 18, 28, IF_SEMI, 244, 241, 250, 230, 1);
    rect(53, by + 8, bw, 4, 230, 226, 240); rect(53, by - 4, 4, 16, 230, 226, 240); rect(53 + bw - 4, by - 4, 4, 16, 230, 226, 240);
    const char *at = "\xc2\xa9 OpenStreetMap contributors"; int aw = itextw(at, 26, IF_REG); rrfill(W - 33 - aw - 32, MCARDY - 60, aw + 32, 46, 14, 14, 10, 26, 170);
    itext(at, W - 33 - 16, MCARDY - 37, 26, IF_REG, 230, 226, 240, 220, 2); }
  /* the card */
  { int cx = 33, cy = MCARDY, cwid = W - 66, ch = H - 33 - MCARDY; rrfill(cx, cy, cwid, ch, 76, 28, 20, 44, 236); rrstroke(cx, cy, cwid, ch, 76, 3, 255, 255, 255, 64, 20);
    rrfill(W / 2 - 55, cy + 24, 110, 13, 7, 255, 255, 255, 56);
    int bx = cx + 50, byy = cy + 62, B = 106; char t1[48], t2[96]; int pinc = mpin;
    if (pinc) rrgrad(bx, byy, B, B, 32, 246, 195, 107, 217, 145, 43, 256); else if (mgstate == 3) rrgrad(bx, byy, B, B, 32, 255, 122, 107, 216, 57, 43, 256); else rrgrad(bx, byy, B, B, 32, 79, 209, 197, 31, 148, 136, 256);
    rrstroke(bx, byy, B, B, 32, 2, 255, 255, 255, 80, 0); giconc(pinc ? IC_PIN_L : IC_MAPS, bx + B / 2, byy + B / 2, 255, 255, 255, 256);
    if (pinc) { double la, lo; muv2ll(mpu, mpv, &la, &lo); strcpy(t1, "Dropped pin");
      if (mgstate == 2) { char d[24]; mfmtd(d, 24, mdist(mlat, mlon, la, lo)); snprintf(t2, sizeof t2, "%s away \xc2\xb7 %.5f, %.5f", d, la, lo); } else snprintf(t2, sizeof t2, "%.5f, %.5f", la, lo); }
    else if (!mgpson) { strcpy(t1, "GPS is off"); strcpy(t2, "Tap GPS to show where you are"); }
    else if (mgstate == 2 && now() - mfix_t <= 15000) { strcpy(t1, "You are here"); char d[24]; mfmtd(d, 24, macc < 1 ? 1 : macc);
      snprintf(t2, sizeof t2, "Accuracy %s%s", d, msvused > 0 ? "" : ""); if (msvused > 0) snprintf(t2 + strlen(t2), sizeof t2 - strlen(t2), " \xc2\xb7 %d satellites", msvused); }
    else if (mgstate == 3) { strcpy(t1, "Location unavailable"); snprintf(t2, sizeof t2, "%s", !strcmp(mgwhy, "locked") ? "The modem has GPS switched off (engine lock)" : !strcmp(mgwhy, "noservice") ? "The modem's location service is not up" : "The modem refused to start GPS"); }
    else { strcpy(t1, "Finding satellites"); if (msvin > 0) snprintf(t2, sizeof t2, "%d in view \xc2\xb7 %d locked \xc2\xb7 near a window is faster", msvin, msvused < 0 ? 0 : msvused); else strcpy(t2, "This can take a minute or two the first time"); }
    itext(t1, bx + B + 33, byy + 30, 50, IF_SEMI, 244, 241, 250, 256, 1); itext(t2, bx + B + 33, byy + 88, 32, IF_REG, 244, 241, 250, 190, 1);
    mpill(MB_PIN, mpin ? "Remove" : "Drop pin", IC_PIN, 0, mbtn == MB_PIN); mpill(MB_COPY, "Copy", IC_COPY, 0, mbtn == MB_COPY); mpill(MB_GPS, "GPS", IC_LOCATE, mgpson, mbtn == MB_GPS); }
  if (mtoast_t && now() < mtoast_t) { int tw = itextw(mtoast, 34, IF_MED), x2 = W / 2 - (tw + 72) / 2; rrfill(x2, MCARDY - 190, tw + 72, 92, 46, 40, 30, 62, 240); rrstroke(x2, MCARDY - 190, tw + 72, 92, 46, 3, 255, 255, 255, 70, 24); itext(mtoast, W / 2, MCARDY - 144, 34, IF_MED, 244, 241, 250, 256, 0); }
  dirty = 1;
}
/* ---- keeping the helpers to the page: called every turn of the main loop ---- */
static void mcheck(void) {
  mreap(); int want = page == PG_MAPS && !ui && !cs && on;
  if (!want) { if (mtpid > 0) mtstop(); if (mgpid > 0) { mgstop(); } if (mgstate == 3 && page != PG_MAPS) mgstate = 0; if (mbtn >= 0) mbtn = -1; return; }
  if (now() < mretry) return;
  if (mtpid <= 0) { mtstart(); mneed = 1; }
  if (mgpid <= 0 && mgpson && mgstate != 3) mgstart();
}
static int maptick(void) { /* redraws (at most ~25 a second), the long press and the toast; returns the poll timeout */
  if (page != PG_MAPS || ui || cs || !on) return -1;
  long n = now(); int to = -1;
  for (int i = 0; i < 10; i++) { struct touch *t = &T[i]; if (!t->down || t->text != 3 || t->gen != pgen || t->moved || t->sp != -2) continue;
    if (n - t->t >= 600) { double sc = mscale(); mpu = mapu + (t->x - MCX) / sc; mpu -= floor(mpu); mpv = mapv + (t->y - MCY) / sc; mpin = mpv >= 0 && mpv <= 1; t->moved = 1; mneed = 1; } else to = 20; }
  if (mtoast_t && n >= mtoast_t) { mtoast_t = 0; mneed = 1; } else if (mtoast_t) { int l = (int)(mtoast_t - n); if (to < 0 || l < to) to = l; }
  if (mgstate == 2 && n - mfix_t > 15000 && n - mfix_t < 16500) mneed = 1;
  if (mneed) { long w = 40 - (n - mlastdraw); if (w <= 0) mdraw(); else if (to < 0 || w < to) to = (int)w; }
  if ((mtpid > 0 || mgpid > 0) && (to < 0 || to > 1000)) to = 1000;
  return to;
}
static void mopen(void) { mload(); mbtn = -1; mneed = 1; if (mgstate == 3) mgstate = 0; }
static void mleave(void) { msave(); }
static void mact(int i) {
  switch (i) {
    case MB_BACK: mleave(); setpage(PG_HOME); return;
    case MB_SEARCH: mtoastset("Search comes in the next update"); return;
    case MB_ZIN: case MB_ZOUT: mz = floor(mz + 0.5) + (i == MB_ZIN ? 1 : -1); mclamp(); break;
    case MB_LOC:
      if (!mgpson) { mgpson = 1; mgstate = 0; mretry = 0; msave(); mtoastset("GPS on: finding satellites"); }
      else if (mgstate == 2) { mfollow = 1; mll2uv(mlat, mlon, &mapu, &mapv); if (mz < 15) mz = 16; mclamp(); }
      else if (mgstate == 3) { mgstate = 0; mretry = 0; mtoastset("Trying GPS again"); }
      else { mfollow = 1; mtoastset("Still finding satellites"); } break;
    case MB_PIN: if (mpin) mpin = 0; else { mpin = 1; mpu = mapu; mpv = mapv; } break;
    case MB_COPY: { double la, lo; char b[64]; if (mpin) muv2ll(mpu, mpv, &la, &lo); else if (mgstate == 2) { la = mlat; lo = mlon; } else muv2ll(mapu, mapv, &la, &lo);
      snprintf(b, sizeof b, "%.6f, %.6f", la, lo); mtoastset(wrfile(CLIP_FILE, b) ? "Could not copy" : mpin ? "Pin copied" : mgstate == 2 ? "Your position copied" : "Map centre copied"); break; }
    case MB_GPS: mgpson = !mgpson; if (!mgpson) { mgstop(); mgstate = 0; } else { mgstate = 0; mretry = 0; } msave(); break;
  }
  mneed = 1;
}
/* ---- touch on the Maps page (called for touches that began on it) ---- */
static int mpinch = -1, mpa, mpb; static double mpd0, mpz0, mpau, mpav, mau, mav; static long mlasttap; static int mltx, mlty;
static int mdown_n(void) { int n = 0; for (int i = 0; i < 10; i++) if (T[i].down && T[i].text == 3 && T[i].gen == pgen) n++; return n; }
static void manchor(int x, int y, double *u, double *v) { double sc = mscale(); *u = mapu + (x - MCX) / sc; *v = mapv + (y - MCY) / sc; }
static void mdown(struct touch *t) {
  int k = (int)(t - T), n = mdown_n(); t->t = now(); t->px = t->x; t->py = t->y; t->moved = 0;
  if (n >= 2) { /* a second finger: pinch between the first two */
    int a = -1, b = -1; for (int i = 0; i < 10; i++) if (T[i].down && T[i].text == 3 && T[i].gen == pgen) { if (a < 0) a = i; else if (b < 0) b = i; }
    if (b < 0) return; mpa = a; mpb = b; mpinch = 1; mbtn = -1; for (int i = 0; i < 10; i++) if (T[i].down && T[i].text == 3) { T[i].moved = 1; T[i].sp = -1; }
    double dx = T[a].x - T[b].x, dy = T[a].y - T[b].y; mpd0 = sqrt(dx * dx + dy * dy); if (mpd0 < 40) mpd0 = 40; mpz0 = mz; manchor((T[a].x + T[b].x) / 2, (T[a].y + T[b].y) / 2, &mpau, &mpav); mfollow = 0; mneed = 1; return; }
  (void)k; int b = mhit(t->x, t->y); t->sp = b >= 0 ? b : -2; /* -2: on the map */
  if (b >= 0 && b < MB_N) { mbtn = b; mneed = 1; } else manchor(t->x, t->y, &mau, &mav);
}
static void mmove(struct touch *t) {
  if (t->gen != pgen || ui || cs || !on) return;
  if (mpinch > 0) { if (!T[mpa].down || !T[mpb].down) return; double dx = T[mpa].x - T[mpb].x, dy = T[mpa].y - T[mpb].y, d = sqrt(dx * dx + dy * dy); if (d < 40) d = 40;
    mz = mpz0 + log2(d / mpd0); if (mz < MZMIN) mz = MZMIN; if (mz > MZMAX) mz = MZMAX; double sc = mscale(), mx = (T[mpa].x + T[mpb].x) / 2.0, my = (T[mpa].y + T[mpb].y) / 2.0;
    mapu = mpau - (mx - MCX) / sc; mapv = mpav - (my - MCY) / sc; mclamp(); mneed = 1; return; }
  int far = abs(t->x - t->px) > 24 || abs(t->y - t->py) > 24; if (far) t->moved = 1;
  if (t->sp >= 0) { if (far && t->sp < MB_N) { mbtn = -1; mneed = 1; } return; } /* a button: sliding off cancels it */
  if (t->sp == -2 && t->moved) { double sc = mscale(); mapu = mau - (t->x - MCX) / sc; mapv = mav - (t->y - MCY) / sc; mfollow = 0; mclamp(); mneed = 1; }
}
static void mup(struct touch *t) {
  if (t->gen != pgen || ui || cs || !on) { mbtn = -1; return; }
  if (mpinch > 0) { int k = (int)(t - T); if (k == mpa || k == mpb) { mpinch = -1; int o = k == mpa ? mpb : mpa; /* the other finger carries on panning */
      if (T[o].down) { T[o].sp = -2; T[o].moved = 1; manchor(T[o].x, T[o].y, &mau, &mav); } } return; }
  int b = t->sp; if (b >= 0 && b < MB_N) { int was = mbtn; mbtn = -1; mneed = 1; if (was == b && !t->moved && mhit(t->x, t->y) == b) mact(b); return; }
  if (b == -2 && !t->moved) { long n = now(); /* a double tap zooms in on that point */
    if (n - mlasttap < 350 && abs(t->x - mltx) < 80 && abs(t->y - mlty) < 80) { double u, v; manchor(t->x, t->y, &u, &v); mz = floor(mz + 0.5) + 1; if (mz > MZMAX) mz = MZMAX; double sc = mscale();
      mapu = u - (t->x - MCX) / sc; mapv = v - (t->y - MCY) / sc; mfollow = 0; mclamp(); mneed = 1; mlasttap = 0; return; }
    mlasttap = n; mltx = t->x; mlty = t->y; }
}
