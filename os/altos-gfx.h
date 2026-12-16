/* altos-gfx.h: anti-aliased, alpha-blended drawing for altos-term's home and lock screens (AltOS 2.0).
   Included by altos-term.c after px() and rect(): everything here draws into fb exactly like rect(), so it works the
   same whether fb is the screen or a back buffer. Shapes are rounded rectangles (a circle is one with R = w / 2) with
   edges smoothed by coverage; "frosted" fills copy a blurred copy of the wallpaper through the shape and tint it.
   Line icons come ready-rasterized from tools/mkicons.py (os/altos-icons.h); text uses the Inter faces when present. */
#include "altos-icons.h"
static int utf8(const char *s, uint32_t *cp, int max);

static int gch(uint32_t c, int off) { return c >> off & 255; }
static void gblend(uint32_t *d, int r, int g, int b, int a) { /* a: 0..256 */
  if (a <= 0) return; if (a >= 256) { *d = px(r, g, b); return; }
  int dr = gch(*d, v.red.offset), dg = gch(*d, v.green.offset), db = gch(*d, v.blue.offset);
  *d = px(dr + ((r - dr) * a >> 8), dg + ((g - dg) * a >> 8), db + ((b - db) * a >> 8));
}
static float gsqrt(float s) { return s > 0 ? __builtin_sqrtf(s) : 0; }
/* Signed distance from (fx, fy) to a w x h rounded rectangle at the origin with corner radius R (negative inside). */
static float rrdist(float fx, float fy, float w, float h, float R) {
  float hx = w / 2, hy = h / 2, qx = (fx > hx ? fx - hx : hx - fx) - (hx - R), qy = (fy > hy ? fy - hy : hy - fy) - (hy - R);
  float mx = qx > 0 ? qx : 0, my = qy > 0 ? qy : 0, in = qx > qy ? qx : qy; if (in > 0) in = 0;
  return gsqrt(mx * mx + my * my) + in - R;
}
static int cov(float d) { float c = 0.5f - d; return c <= 0 ? 0 : c >= 1 ? 256 : (int)(c * 256); } /* pixel coverage of an edge at distance d */

/* What fills a shape: a colour (or a top-to-bottom gradient c0 -> c1) at opacity a0 -> a1 (0..256), drawn over src when it
   is set (a blurred wallpaper, frosted glass) or over what is on screen. */
struct gpaint { int r0, g0, b0, r1, g1, b1, a0, a1; const uint32_t *src; int flat; };
static struct gpaint gsolid(int r, int g, int b, int a) { struct gpaint p = {r, g, b, r, g, b, a, a, 0, -1}; return p; }
static struct gpaint ggrad(int r0, int g0, int b0, int r1, int g1, int b1, int a) { struct gpaint p = {r0, g0, b0, r1, g1, b1, a, a, 0, -1}; return p; }
static void gput(int X, int Y, int c, const struct gpaint *p, int j, int h) { /* one pixel at coverage c (0..256), row j of h */
  if (c <= 0 || X < 0 || Y < 0 || X >= W || Y >= H) return;
  uint32_t *d = (uint32_t *)(fb + (size_t)Y * ST) + X;
  int t = h > 1 ? j * 256 / (h - 1) : 0, a = p->a0 + (p->a1 - p->a0) * t / 256;
  int r = p->r0 + (p->r1 - p->r0) * t / 256, g = p->g0 + (p->g1 - p->g0) * t / 256, b = p->b0 + (p->b1 - p->b0) * t / 256;
  if (!p->src && p->flat < 0) { gblend(d, r, g, b, a * c >> 8); return; } /* plain colour over what is there */
  uint32_t s = p->src ? p->src[(size_t)Y * W + X] : (uint32_t)p->flat; /* frosted: the backdrop, tinted, then blended in by coverage */
  gblend(&s, r, g, b, a); if (c >= 256) *d = s; else gblend(d, gch(s, v.red.offset), gch(s, v.green.offset), gch(s, v.blue.offset), c);
}
/* The first column of row j that is wholly inside a w x h rounded rectangle of radius R (the row is mirrored at the right). */
static int rredge(int j, int w, int h, int R) {
  if (j >= R && j < h - R) return 0;
  float dy = j < R ? R - (j + 0.5f) : j + 0.5f - (h - R); int a = (int)(R - gsqrt((float)R * R - dy * dy)) + 1; (void)w; return a > R ? R : a;
}
/* Fill a rounded rectangle; only the two or three pixels at each end of a corner row need the distance. */
static void rrpaint(int x, int y, int w, int h, int R, const struct gpaint *p) {
  if (w <= 0 || h <= 0) return; if (R > w / 2) R = w / 2; if (R > h / 2) R = h / 2;
  for (int j = 0; j < h; j++) {
    if (y + j < 0 || y + j >= H) continue;
    int a = rredge(j, w, h, R), b = w - a, lo = a - 3 < 0 ? 0 : a - 3;
    for (int i = lo; i < a && i < w; i++) gput(x + i, y + j, cov(rrdist(i + 0.5f, j + 0.5f, w, h, R)), p, j, h);
    for (int i = a; i < b; i++) gput(x + i, y + j, 256, p, j, h);
    for (int i = b > a ? b : a; i < w && i < b + 3; i++) gput(x + i, y + j, cov(rrdist(i + 0.5f, j + 0.5f, w, h, R)), p, j, h);
  }
}
static void rrfill(int x, int y, int w, int h, int R, int r, int g, int b, int a) { struct gpaint p = gsolid(r, g, b, a); rrpaint(x, y, w, h, R, &p); }
static void rrgrad(int x, int y, int w, int h, int R, int r0, int g0, int b0, int r1, int g1, int b1, int a) { struct gpaint p = ggrad(r0, g0, b0, r1, g1, b1, a); rrpaint(x, y, w, h, R, &p); }
/* The border of a rounded rectangle, t pixels wide, opacity a0 at the top fading to a1 at the bottom (a lit glass edge). */
static void rrstroke(int x, int y, int w, int h, int R, int t, int r, int g, int b, int a0, int a1) {
  if (w <= 2 * t || h <= 2 * t) return; if (R > w / 2) R = w / 2; if (R > h / 2) R = h / 2;
  int Ri = R - t > 0 ? R - t : 0, wi = w - 2 * t, hi = h - 2 * t;
  for (int j = 0; j < h; j++) {
    int Y = y + j; if (Y < 0 || Y >= H) continue;
    int a = a0 + (a1 - a0) * j / (h > 1 ? h - 1 : 1), ao = rredge(j, w, h, R) - 3, ji = j - t, ai, m; if (ao < 0) ao = 0;
    m = (w + 1) / 2;
    ai = ji < 0 || ji >= hi ? m : t + rredge(ji, wi, hi, Ri) + 3; if (ai > m) ai = m; /* columns ao .. ai-1 (and their mirror) hold the edge */
    for (int side = 0; side < 2; side++) for (int k = ao; k < ai; k++) {
      int i = side ? w - 1 - k : k; if (side ? i < m : i >= m) continue;
      int co = cov(rrdist(i + 0.5f, j + 0.5f, w, h, R)), ci = cov(rrdist(i - t + 0.5f, j - t + 0.5f, wi, hi, Ri)), c = co - ci;
      int X = x + i; if (c > 0 && X >= 0 && X < W) gblend((uint32_t *)(fb + (size_t)Y * ST) + X, r, g, b, a * c >> 8);
    }
  }
}
/* A soft shadow under a rounded rectangle: opacity a inside, fading out over blur pixels past the edge. */
static void rrshadow(uint32_t *buf, int stride, int x, int y, int w, int h, int R, int blur, int a) { /* stride: pixels a row */
  for (int j = -blur; j < h + blur; j++) { int Y = y + j; if (Y < 0 || Y >= H) continue;
    for (int i = -blur; i < w + blur; i++) { int X = x + i; if (X < 0 || X >= W) continue;
      float d = rrdist(i + 0.5f, j + 0.5f, w, h, R), t = (d + blur * 0.4f) / (blur * 1.4f); if (t >= 1) continue;
      if (t < 0) t = 0; float k = 1 - t; k = k * k * (3 - 2 * k); /* smoothstep */
      gblend(buf + (size_t)Y * stride + X, 0, 0, 0, (int)(a * k)); } }
}
/* Blur src into dst (both W x H): a box blur, 3 passes each way (about a gaussian of r * 1.7), worked at half size. */
static void gblur(const uint32_t *src, uint32_t *dst, int r) {
  int w2 = (W + 1) / 2, h2 = (H + 1) / 2; size_t n = (size_t)w2 * h2; uint16_t *c[3]; int M = w2 > h2 ? w2 : h2; int *acc = malloc(sizeof(int) * (M + 1)); uint16_t *tmp = malloc(2 * (size_t)M);
  r = r / 2 > 0 ? r / 2 : 1;
  for (int k = 0; k < 3; k++) c[k] = malloc(n * 2);
  if (!acc || !tmp || !c[0] || !c[1] || !c[2]) { if (dst != src) memcpy(dst, src, (size_t)W * H * 4); goto out; }
  for (int y = 0; y < h2; y++) for (int x = 0; x < w2; x++) { int x1 = 2 * x + 1 < W ? 2 * x + 1 : 2 * x, y1 = 2 * y + 1 < H ? 2 * y + 1 : 2 * y; /* 2 x 2 average */
    uint32_t q[4] = {src[(size_t)2 * y * W + 2 * x], src[(size_t)2 * y * W + x1], src[(size_t)y1 * W + 2 * x], src[(size_t)y1 * W + x1]}; size_t i = (size_t)y * w2 + x;
    c[0][i] = (gch(q[0], v.red.offset) + gch(q[1], v.red.offset) + gch(q[2], v.red.offset) + gch(q[3], v.red.offset)) * 64; /* 8.6 fixed point */
    c[1][i] = (gch(q[0], v.green.offset) + gch(q[1], v.green.offset) + gch(q[2], v.green.offset) + gch(q[3], v.green.offset)) * 64;
    c[2][i] = (gch(q[0], v.blue.offset) + gch(q[1], v.blue.offset) + gch(q[2], v.blue.offset) + gch(q[3], v.blue.offset)) * 64; }
  for (int k = 0; k < 3; k++) for (int pass = 0; pass < 6; pass++) {
    int horiz = pass % 2 == 0, len = horiz ? w2 : h2, lines = horiz ? h2 : w2;
    for (int l = 0; l < lines; l++) {
      uint16_t *p = c[k] + (horiz ? (size_t)l * w2 : (size_t)l); size_t step = horiz ? 1 : (size_t)w2;
      acc[0] = 0; for (int i = 0; i < len; i++) acc[i + 1] = acc[i] + p[i * step];
      for (int i = 0; i < len; i++) { int a = i - r < 0 ? 0 : i - r, b = i + r + 1 > len ? len : i + r + 1; tmp[i] = (uint16_t)((acc[b] - acc[a]) / (b - a)); }
      for (int i = 0; i < len; i++) p[i * step] = tmp[i];
    }
  }
  for (int y = 0; y < H; y++) { float fy = (y + 0.5f) / 2 - 0.5f; if (fy < 0) fy = 0; int y0 = (int)fy, y1 = y0 + 1 < h2 ? y0 + 1 : y0, wy = (int)((fy - y0) * 256); /* back to full size, bilinear */
    for (int x = 0; x < W; x++) { float fx = (x + 0.5f) / 2 - 0.5f; if (fx < 0) fx = 0; int x0 = (int)fx, x1 = x0 + 1 < w2 ? x0 + 1 : x0, wx = (int)((fx - x0) * 256), o[3];
      for (int k = 0; k < 3; k++) { const uint16_t *q = c[k]; int t = q[(size_t)y0 * w2 + x0] * (256 - wx) + q[(size_t)y0 * w2 + x1] * wx, u = q[(size_t)y1 * w2 + x0] * (256 - wx) + q[(size_t)y1 * w2 + x1] * wx;
        o[k] = (int)(((long long)t * (256 - wy) + (long long)u * wy) >> 24); if (o[k] > 255) o[k] = 255; }
      dst[(size_t)y * W + x] = px(o[0], o[1], o[2]); } }
out:
  for (int k = 0; k < 3; k++) free(c[k]); free(acc); free(tmp);
}
/* An icon from os/altos-icons.h in one colour, its top left at (x, y), opacity a (0..256). */
static void gicon(int k, int x, int y, int r, int g, int b, int a) {
  if (k < 0 || k >= IC_N) return;
  for (int j = 0; j < icon_tab[k].h; j++) { int Y = y + j; if (Y < 0 || Y >= H) continue;
    for (int i = 0; i < icon_tab[k].w; i++) { int X = x + i, m = icon_px(k, i, j); if (!m || X < 0 || X >= W) continue;
      gblend((uint32_t *)(fb + (size_t)Y * ST) + X, r, g, b, a * (m + (m >> 7)) >> 8); } }
}
static void giconc(int k, int cx, int cy, int r, int g, int b, int a) { if (k >= 0 && k < IC_N) gicon(k, cx - icon_tab[k].w / 2, cy - icon_tab[k].h / 2, r, g, b, a); }

/* Text in Inter (os/fonts, installed in FONT_DIR), blended over what is on screen. Characters Inter lacks fall back to the
   DejaVu faces. Vertically centred on the capital letters at cy; align 0 centres on x, 1 starts at x, 2 ends at x.
   track: extra pixels between letters (negative tightens the big clock). Returns the width. */
enum { IF_THIN, IF_LIGHT, IF_REG, IF_MED, IF_SEMI, IF_N };
static FT_Face ifc[IF_N]; static int itrack;
static FT_Face iface(uint32_t ch, int wt, FT_UInt *gi) {
  if (wt >= 0 && wt < IF_N && ifc[wt] && (*gi = FT_Get_Char_Index(ifc[wt], ch))) return ifc[wt];
  if (nface > 1 && (*gi = FT_Get_Char_Index(face[1], ch))) return face[1]; /* DejaVu Sans */
  int k = pick(ch, gi); return face[k];
}
static int iadv(uint32_t ch, int wt, int size) {
  FT_UInt gi; FT_Face f = iface(ch, wt, &gi); FT_Set_Pixel_Sizes(f, 0, size);
  return FT_Load_Glyph(f, gi, FT_LOAD_DEFAULT) ? 0 : (int)((f->glyph->advance.x + 32) >> 6);
}
static int itext32(const uint32_t *cp, int n, int x, int cy, int size, int wt, int r, int g, int b, int a, int align) {
  int w = 0; for (int i = 0; i < n; i++) w += iadv(cp[i], wt, size) + (i < n - 1 ? itrack : 0);
  int X = align == 0 ? x - w / 2 : align == 1 ? x : x - w, base_ = cy + size * 727 / 2000; /* Inter's capitals are 0.727 em tall */
  for (int i = 0; i < n; i++) {
    FT_UInt gi; FT_Face f = iface(cp[i], wt, &gi); FT_Set_Pixel_Sizes(f, 0, size);
    if (!FT_Load_Glyph(f, gi, FT_LOAD_RENDER)) {
      FT_GlyphSlot gl = f->glyph; int gx = X + gl->bitmap_left, gy = base_ - gl->bitmap_top;
      for (unsigned j = 0; j < gl->bitmap.rows; j++) { int Y = gy + (int)j; if (Y < 0 || Y >= H) continue;
        for (unsigned k = 0; k < gl->bitmap.width; k++) { int XX = gx + (int)k, m = gl->bitmap.buffer[j * gl->bitmap.pitch + k];
          if (m && XX >= 0 && XX < W) gblend((uint32_t *)(fb + (size_t)Y * ST) + XX, r, g, b, a * (m + (m >> 7)) >> 8); } }
      X += (int)((gl->advance.x + 32) >> 6);
    }
    X += itrack;
  }
  for (int i = 0; i < nface; i++) FT_Set_Pixel_Sizes(face[i], 0, 29); /* the terminal's size, as utext leaves it */
  return w;
}
static int itext(const char *s, int x, int cy, int size, int wt, int r, int g, int b, int a, int align) { uint32_t cp[96]; int n = utf8(s, cp, 96); return itext32(cp, n, x, cy, size, wt, r, g, b, a, align); }
static int itextw(const char *s, int size, int wt) { uint32_t cp[96]; int n = utf8(s, cp, 96), w = 0; for (int i = 0; i < n; i++) w += iadv(cp[i], wt, size) + (i < n - 1 ? itrack : 0);
  for (int i = 0; i < nface; i++) FT_Set_Pixel_Sizes(face[i], 0, 29); return w; }
#ifndef FONT_DIR
#define FONT_DIR "/usr/share/altos/fonts" /* the .otf files of os/fonts; without them the home and lock screens fall back to DejaVu */
#endif
static void ifonts(void) {
  static const char *nm[IF_N] = {"InterDisplay-ExtraLight", "Inter-Light", "Inter-Regular", "Inter-Medium", "Inter-SemiBold"};
  for (int i = 0; i < IF_N; i++) { char p[256]; snprintf(p, sizeof p, "%s/%s.otf", FONT_DIR, nm[i]); if (FT_New_Face(ftl, p, 0, &ifc[i])) ifc[i] = 0; }
}
