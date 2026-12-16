/* altos-maptiles: the Maps tile helper. altos-term starts it jailed (altos-jail 5004 /opt/altos-maps /altos-maptiles),
   so it runs as uid 5004 in /opt/altos-maps with the inet group only, and is the only part of Maps that touches the
   network or decodes a downloaded file.

   stdin, one request a line:   T Z X Y   a tile (OpenStreetMap's standard tiles, 256 x 256)
                                C         forget every request not yet started (each gets a "cancelled" answer)
   stdout, one answer a request: a 16-byte header "MT01", status (1 tile follows, 0 failed, 2 cancelled), Z, 0, 0,
                                X, Y (uint32 little endian), then for status 1 the tile as 256 x 256 RGBA, already turned
                                into AltOS's dark purple map look.
   Tiles are fetched by curl (in the jail), at most MAXPAR at a time, kept in /cache/Z/X/Y.png and reused; a cached tile
   older than REFRESH_DAYS is asked for again with If-Modified-Since. The cache is trimmed to CACHE_MB at start.
   OpenStreetMap's tile policy: our own User-Agent, caching, no bulk or offline downloads (only what is on screen). */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STB_IMAGE_IMPLEMENTATION
#include "../photo/stb_image.h"

#ifndef CACHE
#define CACHE "/cache"
#endif
#ifndef CURL
#define CURL "/usr/bin/curl"
#endif
#ifndef TILE_URL
#define TILE_URL "https://tile.openstreetmap.org/%d/%u/%u.png"
#endif
#define UA "AltOS-Maps/1.0 (phone map viewer; tiles cached on the device)"
#define MAXQ 64
#define MAXPAR 4
#define MAXFILE (1 << 20)
#define REFRESH_DAYS 30
#ifndef CACHE_MB
#define CACHE_MB 256
#endif

struct req { int z; unsigned x, y; };
static struct req q[MAXQ]; static int nq;

static int wall(const void *p, size_t n) { const char *c = p; while (n) { ssize_t k = write(1, c, n); if (k < 0 && errno == EINTR) continue; if (k <= 0) return -1; c += k; n -= (size_t)k; } return 0; }
static void put32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static void answer(const struct req *r, int st, const uint8_t *rgba) {
  uint8_t h[16] = {'M', 'T', '0', '1', (uint8_t)st, (uint8_t)r->z, 0, 0}; put32(h + 8, r->x); put32(h + 12, r->y);
  if (wall(h, 16) || (st == 1 && wall(rgba, 256 * 256 * 4))) exit(0); /* altos-term has gone */
}
/* The dark look: lightness turned over (dark land, bright text), colours kept but softened, then a purple cast, so the
   map sits under the AltOS 2.0 glass. Same idea as "invert, then turn the hue half way round". */
static void dark(uint8_t *p) {
  for (int i = 0; i < 256 * 256; i++, p += 4) {
    float r = p[0], g = p[1], b = p[2];
    float Y = 0.299f * r + 0.587f * g + 0.114f * b, I = 0.596f * r - 0.274f * g - 0.322f * b, Q = 0.211f * r - 0.523f * g + 0.312f * b;
    Y = 255 - Y; Y = 14 + Y * 0.86f; I *= 0.55f; Q *= 0.55f;
    float R = Y + 0.956f * I + 0.621f * Q, G = Y - 0.272f * I - 0.647f * Q, B = Y - 1.106f * I + 1.703f * Q;
    R = R * 0.90f + 8; G = G * 0.82f + 5; B = B * 0.96f + 22;
    p[0] = R < 0 ? 0 : R > 255 ? 255 : (uint8_t)R; p[1] = G < 0 ? 0 : G > 255 ? 255 : (uint8_t)G; p[2] = B < 0 ? 0 : B > 255 ? 255 : (uint8_t)B; p[3] = 255; }
}
static void path(char *b, size_t n, const struct req *r, const char *ext) { snprintf(b, n, CACHE "/%d/%u/%u%s", r->z, r->x, r->y, ext); }
/* the cached file as a dark 256 x 256 tile; 0 if it is missing, too big or not exactly such a PNG */
static uint8_t *load(const char *f) {
  int d = open(f, O_RDONLY | O_CLOEXEC | O_NOFOLLOW); if (d < 0) return 0; struct stat st; uint8_t *buf = 0, *px = 0;
  if (fstat(d, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 || st.st_size > MAXFILE || !(buf = malloc((size_t)st.st_size))) { close(d); return 0; }
  size_t k = 0; while (k < (size_t)st.st_size) { ssize_t r = read(d, buf + k, (size_t)st.st_size - k); if (r <= 0) break; k += (size_t)r; } close(d);
  int w, h, c; if (k == (size_t)st.st_size && stbi_info_from_memory(buf, (int)k, &w, &h, &c) && w == 256 && h == 256) px = stbi_load_from_memory(buf, (int)k, &w, &h, &c, 4);
  free(buf); if (px && (w != 256 || h != 256)) { stbi_image_free(px); px = 0; }
  if (px) dark(px); return px;
}
static void mkdirs(const struct req *r) { char b[64]; snprintf(b, 64, CACHE "/%d", r->z); mkdir(b, 0700); snprintf(b, 64, CACHE "/%d/%u", r->z, r->x); mkdir(b, 0700); }
static int valid(const struct req *r) { return r->z >= 0 && r->z <= 19 && r->x < (1u << r->z) && r->y < (1u << r->z); }

/* fetch up to MAXPAR tiles with one curl (one connection, several transfers); a file that is not a good tile is thrown away */
static void fetch(struct req *r, int n, int *fresh) {
  char *av[8 + MAXPAR * 6]; char url[MAXPAR][96], out[MAXPAR][64], old[MAXPAR][64]; int a = 0;
  av[a++] = "curl"; av[a++] = "-sS"; av[a++] = "--max-time"; av[a++] = "20"; av[a++] = "-A"; av[a++] = UA;
  if (n > 1) av[a++] = "--parallel";
  for (int i = 0; i < n; i++) { mkdirs(&r[i]); snprintf(url[i], 96, TILE_URL, r[i].z, r[i].x, r[i].y); path(out[i], 64, &r[i], ".part"); path(old[i], 64, &r[i], ".png");
    av[a++] = "-o"; av[a++] = out[i]; av[a++] = "-f"; av[a++] = url[i]; }
#ifdef TILE_URL_ENV /* test builds only: every tile from one local file */
  for (int i = 0; i < n && getenv("ALTOS_TILE_URL"); i++) snprintf(url[i], 96, "%s", getenv("ALTOS_TILE_URL"));
#endif
  av[a] = 0; (void)fresh;
  pid_t p = fork(); if (p < 0) return;
  if (!p) { int nul = open("/dev/null", O_RDWR); if (nul < 0) nul = 2; /* never curl on our tile stream */ dup2(nul, 0); dup2(nul, 1); execv(CURL, av); _exit(127); }
  int st; while (waitpid(p, &st, 0) < 0 && errno == EINTR) ;
  for (int i = 0; i < n; i++) { uint8_t *px = load(out[i]); if (px) { stbi_image_free(px); rename(out[i], old[i]); } else unlink(out[i]); }
}
/* trim the cache to CACHE_MB, oldest files first (it only holds what was looked at) */
struct ent { time_t t; off_t s; char p[48]; };
static void trim(void) {
  struct ent *e = 0; int n = 0, cap = 0; off_t tot = 0; DIR *zd = opendir(CACHE); if (!zd) return; struct dirent *a, *b, *c;
  while ((a = readdir(zd))) { if (a->d_name[0] == '.' || strlen(a->d_name) > 2) continue; char p1[64]; snprintf(p1, 64, CACHE "/%s", a->d_name); DIR *xd = opendir(p1); if (!xd) continue;
    while ((b = readdir(xd))) { if (b->d_name[0] == '.' || strlen(b->d_name) > 7) continue; char p2[64]; snprintf(p2, 64, "%s/%s", p1, b->d_name); DIR *yd = opendir(p2); if (!yd) continue;
      while ((c = readdir(yd))) { if (c->d_name[0] == '.' || strlen(c->d_name) > 14) continue; struct stat st; char p3[64]; snprintf(p3, 64, "%s/%s", p2, c->d_name);
        if (lstat(p3, &st) || !S_ISREG(st.st_mode)) continue; if (n == cap) { cap = cap ? cap * 2 : 1024; struct ent *ne = realloc(e, sizeof *e * cap); if (!ne) break; e = ne; }
        e[n].t = st.st_mtime; e[n].s = st.st_size; snprintf(e[n].p, sizeof e[n].p, "%s", p3); n++; tot += st.st_size; }
      closedir(yd); }
    closedir(xd); }
  closedir(zd);
  if (tot > (off_t)CACHE_MB << 20) { for (int i = 1; i < n; i++) for (int j = i; j > 0 && e[j - 1].t > e[j].t; j--) { struct ent t = e[j]; e[j] = e[j - 1]; e[j - 1] = t; } /* small n in practice */
    for (int i = 0; i < n && tot > ((off_t)CACHE_MB << 20) / 4 * 3; i++) if (!unlink(e[i].p)) tot -= e[i].s; }
  free(e);
}
static char line[256]; static int ll;
/* read what altos-term sent; wait at most ms (-1: until something comes). 0 on end of input */
static int input(int ms) {
  fd_set f; FD_ZERO(&f); FD_SET(0, &f); struct timeval tv = {ms / 1000, ms % 1000 * 1000};
  int r = select(1, &f, 0, 0, ms < 0 ? 0 : &tv); if (r <= 0) return r < 0 && errno != EINTR ? 0 : 1;
  char b[1024]; ssize_t k = read(0, b, sizeof b); if (k <= 0) return 0;
  for (ssize_t i = 0; i < k; i++) {
    if (b[i] != '\n') { if (ll < (int)sizeof line - 1) line[ll++] = b[i]; continue; }
    line[ll] = 0; ll = 0; struct req r; int z; unsigned x, y; char extra;
    if (!strcmp(line, "C")) { for (int j = 0; j < nq; j++) answer(&q[j], 2, 0); nq = 0; }
    else if (sscanf(line, "T %d %u %u %c", &z, &x, &y, &extra) == 3) { r.z = z; r.x = x; r.y = y; if (!valid(&r)) answer(&r, 0, 0);
      else { int dup = 0; for (int j = 0; j < nq; j++) if (q[j].z == z && q[j].x == x && q[j].y == y) dup = 1;
        if (!dup) { if (nq == MAXQ) { answer(&q[0], 2, 0); memmove(q, q + 1, sizeof q[0] * --nq); } q[nq++] = r; } } }
  }
  return 1;
}
int main(void) {
  signal(SIGPIPE, SIG_DFL); umask(077); mkdir(CACHE, 0700); trim();
  for (;;) {
    if (!input(nq ? 0 : -1)) return 0;
    if (!nq) continue;
    /* cached tiles go back at once; up to MAXPAR missing (or old) ones are fetched together */
    struct req get[MAXPAR]; int fresh[MAXPAR], ng = 0, keep = 0; time_t now = time(0);
    for (int j = 0; j < nq; j++) { char f[64]; path(f, 64, &q[j], ".png"); struct stat st; uint8_t *px = 0;
      int have = !stat(f, &st), old = have && now - st.st_mtime > REFRESH_DAYS * 86400L;
      if (have && (px = load(f))) { answer(&q[j], 1, px); stbi_image_free(px); if (old && ng < MAXPAR) { get[ng] = q[j]; fresh[ng++] = 1; } /* sent; refetched quietly */ continue; }
      if (have) unlink(f); /* damaged */
      if (ng < MAXPAR) { get[ng] = q[j]; fresh[ng++] = 0; } else q[keep++] = q[j]; }
    nq = keep;
    if (!ng) continue;
    fetch(get, ng, fresh);
    for (int i = 0; i < ng; i++) { if (fresh[i]) continue; char f[64]; path(f, 64, &get[i], ".png"); uint8_t *px = load(f); answer(&get[i], px ? 1 : 0, px); if (px) stbi_image_free(px); }
  }
}
