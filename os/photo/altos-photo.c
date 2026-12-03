/* altos-photo MAXW MAXH: decode one image (JPEG, PNG, GIF first frame, BMP) from stdin and write it, turned the way the
   camera held it and shrunk to fit MAXW x MAXH, to stdout as "AP01", width, height (uint32 little endian), then RGBX rows.
   The image comes from strangers (picture messages), so this runs only inside altos-jail (uid 5003, chroot
   /opt/altos-photo holding nothing but this static binary): a bug in the decoder reaches no file, device or other process.
   Exit 0 only when the whole picture was written. Decoder: stb_image 2.34 (public domain, os/photo/stb_image.h). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#define MAXIN (20 << 20)
#define MAXPIX 50000000L
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_GIF
#define STBI_ONLY_BMP
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_MAX_DIMENSIONS 12000
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#endif
#include "stb_image.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
/* EXIF orientation (1-8) from a JPEG's APP1 segment; 1 when absent or unreadable. Every read is bounds checked. */
static int orientation(const uint8_t *d, size_t n) {
  if (n < 4 || d[0] != 0xFF || d[1] != 0xD8) return 1;
  for (size_t i = 2; i + 4 <= n;) {
    if (d[i] != 0xFF) return 1;
    int m = d[i + 1]; size_t l = (size_t)d[i + 2] << 8 | d[i + 3];
    if (m == 0xDA || m == 0xD9 || l < 2 || i + 2 + l > n) return 1;
    if (m == 0xE1 && l >= 16 && !memcmp(d + i + 4, "Exif\0\0", 6)) {
      const uint8_t *t = d + i + 10; size_t tn = l - 8; int le = t[0] == 'I';
      if (tn < 8 || !(t[0] == t[1] && (t[0] == 'I' || t[0] == 'M'))) return 1;
#define U16(p) (le ? (uint32_t)(p)[0] | (uint32_t)(p)[1] << 8 : (uint32_t)(p)[0] << 8 | (uint32_t)(p)[1])
#define U32(p) (le ? (uint32_t)(p)[0] | (uint32_t)(p)[1] << 8 | (uint32_t)(p)[2] << 16 | (uint32_t)(p)[3] << 24 : (uint32_t)(p)[0] << 24 | (uint32_t)(p)[1] << 16 | (uint32_t)(p)[2] << 8 | (uint32_t)(p)[3])
      uint32_t off = U32(t + 4); if (off > tn - 2) return 1;
      uint32_t cnt = U16(t + off); if (cnt > 500) return 1;
      for (uint32_t k = 0; k < cnt; k++) { size_t e = off + 2 + (size_t)k * 12; if (e + 12 > tn) return 1;
        if (U16(t + e) == 0x0112) { uint32_t o = U16(t + e + 8); return o >= 1 && o <= 8 ? (int)o : 1; } }
      return 1;
    }
    i += 2 + l;
  }
  return 1;
}
static int put(const void *p, size_t n) { const uint8_t *b = p; while (n) { ssize_t w = write(1, b, n); if (w <= 0) return -1; b += w; n -= (size_t)w; } return 0; }
int main(int c, char **v) {
  if (c != 3) return 2;
  long mw = atol(v[1]), mh = atol(v[2]); if (mw < 16 || mw > 4096 || mh < 16 || mh > 4096) return 2;
  uint8_t *in = malloc(MAXIN + 1); size_t n = 0; if (!in) return 1;
  for (;;) { ssize_t r = read(0, in + n, MAXIN + 1 - n); if (r < 0) return 1; if (!r) break; n += (size_t)r; if (n > MAXIN) { fputs("altos-photo: too big\n", stderr); return 1; } }
  int w, h, ch; if (!stbi_info_from_memory(in, (int)n, &w, &h, &ch) || w < 1 || h < 1 || (long)w * h > MAXPIX) { fputs("altos-photo: not a picture it can read\n", stderr); return 1; }
  int o = orientation(in, n);
  uint8_t *src = stbi_load_from_memory(in, (int)n, &w, &h, &ch, 4); if (!src) { fprintf(stderr, "altos-photo: %s\n", stbi_failure_reason()); return 1; }
  free(in);
  int sw = o >= 5 ? h : w, sh = o >= 5 ? w : h; /* size once turned upright */
  double f = (double)mw / sw; if ((double)mh / sh < f) f = (double)mh / sh; if (f > 1) f = 1;
  uint32_t ow = (uint32_t)(sw * f), oh = (uint32_t)(sh * f); if (ow < 1) ow = 1; if (oh < 1) oh = 1;
  uint8_t *row = malloc((size_t)ow * 4); uint32_t hd[3] = {0, ow, oh}; memcpy(hd, "AP01", 4); if (!row || put(hd, 12)) return 1;
  for (uint32_t y = 0; y < oh; y++) {
    for (uint32_t x = 0; x < ow; x++) {
      /* the area of the upright picture this output pixel covers, sampled on a grid of at most 4 x 4 */
      double ux0 = x / f, ux1 = (x + 1) / f, uy0 = y / f, uy1 = (y + 1) / f; int sx = (int)(ux1 - ux0) > 4 ? 4 : (int)(ux1 - ux0) < 1 ? 1 : (int)(ux1 - ux0), sy = (int)(uy1 - uy0) > 4 ? 4 : (int)(uy1 - uy0) < 1 ? 1 : (int)(uy1 - uy0);
      uint32_t acc[3] = {0, 0, 0};
      for (int j = 0; j < sy; j++) for (int i = 0; i < sx; i++) {
        long ux = (long)(ux0 + (ux1 - ux0) * (i + 0.5) / sx), uy = (long)(uy0 + (uy1 - uy0) * (j + 0.5) / sy); if (ux >= sw) ux = sw - 1; if (uy >= sh) uy = sh - 1;
        long px, py; /* upright (ux, uy) back to the stored picture */
        switch (o) { case 2: px = w - 1 - ux; py = uy; break; case 3: px = w - 1 - ux; py = h - 1 - uy; break; case 4: px = ux; py = h - 1 - uy; break;
          case 5: px = uy; py = ux; break; case 6: px = uy; py = h - 1 - ux; break; case 7: px = w - 1 - uy; py = h - 1 - ux; break; case 8: px = w - 1 - uy; py = ux; break;
          default: px = ux; py = uy; }
        const uint8_t *s = src + ((size_t)py * w + px) * 4; for (int k = 0; k < 3; k++) acc[k] += s[k] * s[3] / 255; }
      for (int k = 0; k < 3; k++) { row[4 * x + k] = (uint8_t)(acc[k] / (sx * sy)); }
      row[4 * x + 3] = 255;
    }
    if (put(row, (size_t)ow * 4)) return 1;
  }
  stbi_image_free(src); free(row); return 0;
}
