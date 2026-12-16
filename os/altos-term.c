/* altos-term: framebuffer terminal + touch keyboard for the Cat S62 (mdss fb, FocalTech touch). */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <poll.h>
#include <pty.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <math.h>
#include <crypt.h>
#include <sys/random.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/inotify.h>
#include "altos-video.h"
#include <unistd.h>
#include <vterm.h>
#include <ft2build.h>
#include FT_FREETYPE_H

#ifndef PIN_FILE
#define PIN_FILE "/etc/altos/pin"
#define FAIL_FILE "/var/lib/altos/pin-fails"
#define UI_FILE "/var/lib/altos/ui.conf"
#endif
#ifndef TAP_FILE
#define TAP_FILE "/run/altos-tap"
#endif
#ifndef OPEN_TEXTS
#define OPEN_TEXTS() spawn("exec tmux new-window -S -n texts /usr/bin/altos-texts")
#endif
#ifndef POWEROFF
#define POWEROFF() (sync(), kill(1, SIGUSR2)) /* busybox init: stop everything, unmount, power off */
#endif
#ifndef VIDEO_CMD
#define VIDEO_CMD "/usr/bin/altos-video"
#endif
#ifndef PHOTO_DIR
#define PHOTO_DIR "/run" /* altos-texts leaves a photo it decoded (in a jail) here, root only */
#endif
#define PHOTO_NAME "altos-photo"
#ifndef OPEN_APP
#define OPEN_APP(cmd) spawn(cmd)
#endif
#ifndef MUSIC_CMD
#define MUSIC_CMD "exec /usr/bin/altos-spotify"
#endif
#ifndef MUSIC_SOCK /* ncspot's control socket inside the Spotify jail (uid MUSIC_UID) */
#define MUSIC_SOCK "/opt/altos-spotify/run/altos-music/ncspot/ncspot.sock"
#define MUSIC_UID 5002
#endif
#ifndef WIRELESS_FILE
#define WIRELESS_FILE "/proc/net/wireless"
#endif
#ifndef WLAN_STATE
#define WLAN_STATE "/sys/class/net/wlan0/operstate"
#endif
#ifndef PHONE_SOCK
#define PHONE_SOCK "/run/altos-phone.sock"
#endif
#ifndef CALL_LOG
#define CALL_LOG "/var/lib/altos/calls"
#endif
#ifndef PIN_ROUNDS
#define PIN_ROUNDS 100000
#endif
#ifndef UNREAD_DIR /* altos-texts leaves its unread summary here (root, 0600); see "text alerts" below */
#define UNREAD_DIR PHOTO_DIR
#endif
#define UNREAD_NAME "altos-unread"
#ifndef ALERT /* one short chime and buzz for a new text; level 0 only buzzes. See os/calls/altos-ring.c */
#define ALERT(level) do { char c_[80]; snprintf(c_, sizeof c_, "exec /opt/altos-audio/altos-ring-run %d once", level); spawn(c_); } while (0)
#endif
#ifndef OPEN_CONTACTS
#define OPEN_CONTACTS() spawn("exec tmux new-window -S -n texts '/usr/bin/altos-texts --contacts'")
#endif
#ifndef UNREAD_INIT /* the unread count at start, for the Texts badge (no alert: it is not marked new) */
#define UNREAD_INIT() spawn("exec /usr/bin/altos-texts --unread")
#endif
#ifndef WALL_FILE /* a photo wallpaper: AP01 like the photo viewer, made by altos-wallpaper (root, 0600) */
#define WALL_FILE "/var/lib/altos/wallpaper"
#endif
#ifndef CHEAT_FILE /* the command cheat sheet (CHEATSHEET.md in the repository), shown read-only by the Cheat sheet tile */
#define CHEAT_FILE "/usr/share/altos/cheatsheet.md"
#endif
#include "contacts.h"
#include "altos-logo.h"

#define CW 18
#define CH 36
/* accent colour: purple. ACR/G/B fills, ACR2.. light text on dark, ACRD.. pressed */
#define ACR 147
#define ACG 112
#define ACB 219
#define ACR2 177
#define ACG2 150
#define ACB2 240
#define ACRD 118
#define ACGD 88
#define ACBD 182
#define MAXR 6
#define MAXK 12
static int W, H, ST, COLS, ROWS, TOPY = 64, KBY, fbd, pty_fd, on = 1;
/* fb is where everything is drawn: a buffer in memory, never the screen itself. present() copies a finished frame to the
   hidden half of the screen memory (scr, two pages when the driver has room) and pans to it at the next refresh, so a
   half-drawn frame is never shown (drawing straight onto the shown page made the lock screen flash on each digit, home
   flash on taps and the terminal glitch while scrolling). */
static uint8_t *fb, *scr; static int npg = 1, shown; static long lastpres; static struct fb_var_screeninfo v;
static FT_Library ftl; static FT_Face face[2]; static int nface, base;
static VTerm *vt; static VTermScreen *vs; static VTermPos cur; static int curvis = 1, dirty = 1;
static int shift, ctrl, alt, sym, hidden, ui; /* ui: 0 normal, else a PIN screen (6: powering off) */
enum { PG_APP, PG_HOME, PG_SET, PG_PHONE, PG_CHEAT, PG_MAPS }; static int page = PG_HOME, pgen;
enum { A_CLAUDE, A_PHONE, A_TEXTS, A_TUBE, A_MAPS, A_TERM, A_CHEAT, A_SET, A_LOCK, A_OFF, A_N }; /* home items */
#define NT 8 /* home tiles */
enum { P_PAD = 0, P_DEL = 12, P_CALL, P_CONT, P_REC, P_N = P_REC + 3 }; /* phone page items: 12 keys, delete, call, contacts, 3 recent calls */
/* calls, as reported by altos-phoned. cs: 0 no call, 1 a call is ringing in, 2 in a call. While cs != 0 the call screen
   replaces everything, even the lock screen, and only its buttons work. */
struct pcall { int id, state, dir, secs; char num[24]; };
static struct pcall pc[4]; static int npc, pmissed, pmuted, pspk, cs, cgen, phfd = -1, cblank; static long phnext, conn_t; /* cblank: screen off because of a call, not locked */
enum { S_BRIGHT, S_WALL, S_SLEEP, S_SOUND, S_KBD, S_EXTRA, S_LOCK, S_PIN, S_NOPIN, S_WIFI, S_N, S_OFF }; /* settings items */ /* what is on screen when unlocked; pgen changes with it */
static int kbmode, extras = 1, pref, vol = 6; static long volshow; /* vol: 0..15, sent to the player; volshow: when the level bar goes */ /* keyboard: 0 phone style, 1 terminal; extras: the phone keyboard's Esc/Tab/arrows row */
static int wall = 1, sound; /* wall: 0 plain, 1.. built in (WALLS), WALLS: the photo; sound: 0 ring, 1 vibrate, 2 silent */
static int bright = 200, sleepi = 2; static const int sleeps[] = {30, 60, 120, 300, 0}; static long last_in; static volatile sig_atomic_t quit;

static uint32_t px(int r, int g, int b) { return (uint32_t)r << v.red.offset | (uint32_t)g << v.green.offset | (uint32_t)b << v.blue.offset | (v.transp.length ? 255u << v.transp.offset : 0); }
static void rect(int x, int y, int w, int h, int r, int g, int b) {
  uint32_t c = px(r, g, b);
  if (x < 0) { w += x; x = 0; } if (y < 0) { h += y; y = 0; }
  if (x + w > W) w = W - x; if (y + h > H) h = H - y;
  for (int j = 0; j < h; j++) { uint32_t *p = (uint32_t *)(fb + (size_t)(y + j) * ST) + x; for (int i = 0; i < w; i++) p[i] = c; }
}
/* The AltOS logo (os/altos-logo.h): logosz gives it h pixels tall (kept once scaled, a few sizes), logo draws it with its
   top left at (x, y), blended over what is on screen. Both return its width, 0 if it cannot be made. */
static const unsigned char *logosz(int h, int *w) {
  static unsigned char *src, *sc[4]; static int sh[4], sw[4];
  *w = 0; if (!src && (src = malloc(LOGO_W * LOGO_H * 4))) logo_decode(src);
  if (!src || h < 4) return 0;
  int k = 0; while (k < 4 && sc[k] && sh[k] != h) k++;
  if (k == 4) { k = 3; free(sc[3]); sc[3] = 0; }
  if (!sc[k]) { sc[k] = logo_scale(src, h, &sw[k]); sh[k] = h; if (!sc[k]) return 0; }
  *w = sw[k]; return sc[k];
}
static int logow(int h) { int w; logosz(h, &w); return w; }
static int logotint(int x, int y, int h, int tr, int tg, int tb);
static int logo(int x, int y, int h) { return logotint(x, y, h, -1, 0, 0); }
static int logotint(int x, int y, int h, int tr, int tg, int tb) { /* tr >= 0: the drawing in one colour (the white of the tile icons), its sketched strokes kept */
  int w; const unsigned char *q = logosz(h, &w); if (!q) return 0;
  for (int j = 0; j < h; j++) { int Y = y + j; if (Y < 0 || Y >= H) continue; uint32_t *p = (uint32_t *)(fb + (size_t)Y * ST);
    for (int i = 0; i < w; i++) { const unsigned char *c = q + ((size_t)j * w + i) * 4; int X = x + i, a = c[3]; if (!a || X < 0 || X >= W) continue;
      uint32_t d = p[X]; int dr = d >> v.red.offset & 255, dg = d >> v.green.offset & 255, db = d >> v.blue.offset & 255;
      if (tr >= 0) p[X] = px(dr + (tr - dr) * a / 255, dg + (tg - dg) * a / 255, db + (tb - db) * a / 255);
      else p[X] = px(c[0] + dr * (255 - a) / 255, c[1] + dg * (255 - a) / 255, c[2] + db * (255 - a) / 255); } }
  return w;
}
static int pick(uint32_t ch, FT_UInt *gi) { /* the face to draw ch with: pref first, then any, else a replacement mark */
  if (pref < nface && (*gi = FT_Get_Char_Index(face[pref], ch))) return pref;
  for (int k = 0; k < nface; k++) if ((*gi = FT_Get_Char_Index(face[k], ch))) return k;
  *gi = FT_Get_Char_Index(face[0], 0xFFFD); return 0;
}
/* Rendered glyphs are kept (by face, glyph and pixel size): rendering every character again on each redraw made
   scrolling the cheat sheet and the terminal slow on the phone. */
struct gcache { int k, ppem, left, top, w, h; FT_UInt gi; unsigned char *bm; };
static struct gcache gcache[4096];
static const struct gcache *gget(int k, FT_UInt gi) {
  int ppem = face[k]->size->metrics.y_ppem; struct gcache *c = &gcache[(gi * 2654435761u ^ (unsigned)ppem * 40503u ^ (unsigned)k * 97u) & 4095];
  if (c->bm && c->k == k && c->gi == gi && c->ppem == ppem) return c;
  if (FT_Load_Glyph(face[k], gi, FT_LOAD_RENDER)) return 0;
  FT_GlyphSlot g = face[k]->glyph; int w = (int)g->bitmap.width, h = (int)g->bitmap.rows; unsigned char *bm = malloc((size_t)w * h + 1); if (!bm) return 0;
  for (int j = 0; j < h; j++) memcpy(bm + (size_t)j * w, g->bitmap.buffer + (size_t)j * g->bitmap.pitch, (size_t)w);
  free(c->bm); c->bm = bm; c->k = k; c->gi = gi; c->ppem = ppem; c->left = g->bitmap_left; c->top = g->bitmap_top; c->w = w; c->h = h; return c;
}
static void glyph(uint32_t ch, int x, int y, int cw, int bl, int fr, int fg, int fb_, int br, int bg, int bb) {
  FT_UInt gi; int k = pick(ch, &gi); const struct gcache *g = gget(k, gi); if (!g) return;
  int gx = x + g->left, gy = y + bl - g->top; (void)cw;
  for (int j = 0; j < g->h; j++) for (int i = 0; i < g->w; i++) {
    int X = gx + i, Y = gy + j, a = g->bm[j * g->w + i];
    if (!a || X < 0 || Y < 0 || X >= W || Y >= H) continue;
    uint32_t *d = (uint32_t *)(fb + (size_t)Y * ST) + X; int r0 = br, g0 = bg, b0 = bb;
    if (br < 0) { r0 = *d >> v.red.offset & 255; g0 = *d >> v.green.offset & 255; b0 = *d >> v.blue.offset & 255; } /* over a wallpaper: blend with what is there */
    *d = px(r0 + (fr - r0) * a / 255, g0 + (fg - g0) * a / 255, b0 + (fb_ - b0) * a / 255);
  }
}
/* Block elements and light box lines are drawn directly so they join up with no gaps. */
static int special(uint32_t c, int x, int y, int r, int g, int b) {
  if (c == 0x2588) { rect(x, y, CW, CH, r, g, b); return 1; }
  if (c == 0x2580) { rect(x, y, CW, CH / 2, r, g, b); return 1; }
  if (c >= 0x2581 && c <= 0x2587) { int h = CH * (c - 0x2580) / 8; rect(x, y + CH - h, CW, h, r, g, b); return 1; }
  if (c >= 0x2589 && c <= 0x258F) { rect(x, y, CW * (0x2590 - c) / 8, CH, r, g, b); return 1; }
  if (c == 0x2590) { rect(x + CW / 2, y, CW - CW / 2, CH, r, g, b); return 1; }
  if (c >= 0x2596 && c <= 0x259F) { /* quadrants: 1=UL 2=UR 4=LL 8=LR */
    static const uint8_t q[] = {4, 8, 1, 13, 9, 7, 11, 2, 6, 14}; int m = q[c - 0x2596];
    if (m & 1) rect(x, y, CW / 2, CH / 2, r, g, b);
    if (m & 2) rect(x + CW / 2, y, CW / 2, CH / 2, r, g, b);
    if (m & 4) rect(x, y + CH / 2, CW / 2, CH / 2, r, g, b);
    if (m & 8) rect(x + CW / 2, y + CH / 2, CW / 2, CH / 2, r, g, b);
    return 1;
  }
  int mx = x + CW / 2 - 1, my = y + CH / 2 - 1, L = 0, R = 0, U = 0, D = 0;
  switch (c) {
    case 0x2500: L = R = 1; break; case 0x2502: U = D = 1; break;
    case 0x250C: case 0x256D: R = D = 1; break; case 0x2510: case 0x256E: L = D = 1; break;
    case 0x2514: case 0x2570: R = U = 1; break; case 0x2518: case 0x256F: L = U = 1; break;
    case 0x251C: R = U = D = 1; break; case 0x2524: L = U = D = 1; break;
    case 0x252C: L = R = D = 1; break; case 0x2534: L = R = U = 1; break; case 0x253C: L = R = U = D = 1; break;
    default: return 0;
  }
  if (L) rect(x, my, CW / 2 + 1, 2, r, g, b);
  if (R) rect(mx, my, x + CW - mx, 2, r, g, b);
  if (U) rect(mx, y, 2, CH / 2 + 1, r, g, b);
  if (D) rect(mx, my, 2, y + CH - my, r, g, b);
  return 1;
}
static int x0(void) { return (W - COLS * CW) / 2; }
/* ---- video: the player never touches the screen; frames are drawn here and only when vmay() ---- */
static int vsock = -1, vshow, vrate, vhot, vfull; /* vfull: the picture fills the screen, turned for landscape */ static pid_t vpid; static uint8_t *vmem; static uint32_t vepoch; static long vsec;
static int pshow; /* a photo from Texts covers the app page; see "photos" below */
static int vmay(void) { return vsock >= 0 && ui == 0 && on && page == PG_APP && !cs && !pshow; }
/* ---- copy and paste: a long press on the terminal selects (a word, or nothing on a blank), dragging moves the end, the
   marks at either end can be dragged after; a bar over the text offers Copy, Paste and Select all. The clipboard is
   CLIP_FILE (root's, in /run: gone at power off); anything root writes there can be pasted. Only on the app page,
   unlocked, screen on, no call; the lock, screen off, another page and a new keyboard layout drop the selection. ---- */
#ifndef CLIP_FILE
#define CLIP_FILE "/run/altos-clip"
#endif
#define CLIP_MAX 16384
#define BARH 112
static int selon, selbar; /* selon: 1 a selection sa..sb, 2 only a spot (a blank was pressed); selbar: 1 the bar, 2 "Copied" */
static VTermPos sa, sb; static int barx, bary, barw, barn, bard = -1, barb[3]; static long seltoast;
static void selclear(void), barpaint(void);
static int pbefore(VTermPos a, VTermPos b) { return a.row < b.row || (a.row == b.row && a.col < b.col); }
static int insel(int r, int c) { if (selon != 1) return 0; VTermPos a = pbefore(sb, sa) ? sb : sa, b = pbefore(sb, sa) ? sa : sb, p = {r, c};
  return !pbefore(p, a) && !pbefore(b, p); }
static int underbar(int r, int c, int n) { return selbar && TOPY + (r + 1) * CH > bary && TOPY + r * CH < bary + BARH && x0() + (c + n) * CW > barx && x0() + c * CW < barx + barw; } /* n cells wide */
static int tshown(void);
static void cell(int row, int col) {
  if (pshow || vfull) return; /* under the photo or the full-screen picture */
  if (vshow && TOPY + row * CH < TOPY + VH) return; /* under the picture */
  if (ui || page != PG_APP || cs) return; /* nothing from the terminal may show on the lock screen, home, settings or a call */
  if (tshown()) return; /* under Texts' own picture */
  VTermScreenCell c; VTermPos p = {row, col};
  if (!vterm_screen_get_cell(vs, p, &c)) return;
  if (underbar(row, col, c.width > 1 ? c.width : 1)) return; /* the copy and paste bar covers it (a wide character, a part of it) */
  if (c.chars[0] == (uint32_t)-1) return; /* right half of a wide character */
  vterm_screen_convert_color_to_rgb(vs, &c.fg); vterm_screen_convert_color_to_rgb(vs, &c.bg);
  VTermColor f = c.fg, b = c.bg; int rev = c.attrs.reverse;
  if (curvis && cur.row == row && cur.col == col) rev = !rev;
  if (rev) { VTermColor t = f; f = b; b = t; }
  int sl = insel(row, col); if (sl) { b.rgb.red = ACRD; b.rgb.green = ACGD; b.rgb.blue = ACBD; f.rgb.red = f.rgb.green = f.rgb.blue = 255; }
  int x = x0() + col * CW, y = TOPY + row * CH, w = CW * (c.width > 1 ? c.width : 1);
  rect(x, y, w, CH, b.rgb.red, b.rgb.green, b.rgb.blue);
  if (c.attrs.conceal || !c.chars[0] || c.chars[0] == ' ') goto ul;
  if (!special(c.chars[0], x, y, f.rgb.red, f.rgb.green, f.rgb.blue)) {
    glyph(c.chars[0], x, y, w, base, f.rgb.red, f.rgb.green, f.rgb.blue, b.rgb.red, b.rgb.green, b.rgb.blue);
    if (c.attrs.bold) glyph(c.chars[0], x + 1, y, w, base, f.rgb.red, f.rgb.green, f.rgb.blue, b.rgb.red, b.rgb.green, b.rgb.blue);
  }
ul:
  if (c.attrs.underline) rect(x, y + CH - 4, w, 2, f.rgb.red, f.rgb.green, f.rgb.blue);
  if (sl) { VTermPos a = pbefore(sb, sa) ? sb : sa, e = pbefore(sb, sa) ? sa : sb; /* the marks to drag: left of the first cell, right of the last */
    if (a.row == row && a.col == col) rect(x, y, 6, CH, ACR2, ACG2, ACB2);
    if (e.row == row && (e.col == col || (c.width > 1 && e.col == col + 1))) rect(x + w - 6, y, 6, CH, ACR2, ACG2, ACB2); }
}
/* A scroll moves the pixels instead of drawing every cell again. Damage is reported per cell (TERM_DAMAGE), so libvterm
   calls back in order and the pixels always match its cells when a move comes; its merged SCROLL mode keeps damage pending
   across a scroll and cannot always move it along, which left stale characters. Refused (vterm then damages dest, drawn
   cell by cell, which cell() filters) whenever the terminal may not or does not fully show: locked, another page, a call,
   a picture. */
#define TERM_DAMAGE VTERM_DAMAGE_CELL
static int moverect(VTermRect d, VTermRect s, void *u) {
  (void)u; if (ui || page != PG_APP || cs || pshow || vfull || vshow || selon || selbar) return 0; /* a selection stays where it is */
  int x = x0() + s.start_col * CW, dx = x0() + d.start_col * CW, w = (s.end_col - s.start_col) * CW, n = (s.end_row - s.start_row) * CH;
  int sy = TOPY + s.start_row * CH, dy = TOPY + d.start_row * CH;
  if (w <= 0 || n <= 0 || x < 0 || dx < 0 || x + w > W || dx + w > W || sy < TOPY || dy < TOPY || sy + n > KBY || dy + n > KBY) return 0;
  if (dy < sy) for (int j = 0; j < n; j++) memmove(fb + (size_t)(dy + j) * ST + dx * 4, fb + (size_t)(sy + j) * ST + x * 4, (size_t)w * 4);
  else for (int j = n - 1; j >= 0; j--) memmove(fb + (size_t)(dy + j) * ST + dx * 4, fb + (size_t)(sy + j) * ST + x * 4, (size_t)w * 4);
  /* the cursor is drawn into its cell: where it was carried to, and where it is (it does not move with the text), draw again */
  if (cur.row >= s.start_row && cur.row < s.end_row && cur.col >= s.start_col && cur.col < s.end_col) cell(cur.row + d.start_row - s.start_row, cur.col + d.start_col - s.start_col);
  if (cur.row >= d.start_row && cur.row < d.end_row && cur.col >= d.start_col && cur.col < d.end_col) cell(cur.row, cur.col);
  dirty = 1; return 1;
}
static int damage(VTermRect r, void *u) { (void)u; for (int i = r.start_row; i < r.end_row; i++) for (int j = r.start_col; j < r.end_col; j++) cell(i, j); dirty = 1; return 1; }
static int movecur(VTermPos p, VTermPos o, int vis, void *u) { (void)u; cur = p; curvis = vis; cell(o.row, o.col); cell(p.row, p.col); dirty = 1; return 1; }
static int prop(VTermProp p, VTermValue *val, void *u) { (void)u; if (p == VTERM_PROP_CURSORVISIBLE) { curvis = val->boolean; cell(cur.row, cur.col); dirty = 1; } return 1; }
static VTermScreenCallbacks cbs = {.damage = damage, .moverect = moverect, .movecursor = movecur, .settermprop = prop};
static void out(const char *s, size_t n, void *u) { (void)u; while (n) { ssize_t k = write(pty_fd, s, n); if (k < 0) { if (errno == EINTR) continue; if (errno == EAGAIN) { usleep(1000); continue; } return; } s += k; n -= k; } }

static long now(void);
static void present(void) { /* show the finished frame in fb (see fb above) */
  dirty = 0; lastpres = now(); if (!scr) return;
  if (scr != fb) { int t = npg > 1 ? !shown : 0; memcpy(scr + (size_t)t * ST * H, fb, (size_t)ST * H); shown = t; }
  v.yoffset = (unsigned)shown * H; v.activate = FB_ACTIVATE_VBL; ioctl(fbd, FBIOPAN_DISPLAY, &v);
}
static void light(int n) { int d = open("/sys/class/leds/lcd-backlight/brightness", O_WRONLY | O_CLOEXEC); if (d >= 0) { dprintf(d, "%d", n); close(d); } }
static long now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000 + t.tv_nsec / 1000000; }
#include "altos-gfx.h" /* AltOS 2.0: anti-aliased shapes, frosted glass, line icons, Inter text */
#include "altos-tframe.h" /* Texts draws its own screens: see "---- Texts frames" */
/* ---- wallpaper: only behind the home screen and the lock screen (never under the terminal, a call or a PIN change).
   The built in ones are drawn here. "Photo" is WALL_FILE, made by altos-wallpaper from a picture decoded in the photo jail;
   it is checked like a photo (root, 0600, exact size) and darkened so white text stays readable. ---- */
#define WALLS 4 /* 0 plain, 1..3 built in, WALLS: the photo */
static const char *wallname[] = {"Plain", "Dusk", "Aurora", "Night", "Photo"};
static uint32_t *wbuf, *wblur, *whome, *wcall, *wcblur; static int wmade = -1, wok; /* wcall, wcblur: dimmed copies behind the call screen */
 /* wblur: the wallpaper blurred (behind frosted glass); whome: with the tiles' shadows */
static double wlen(double x, double y) { double s = x * x + y * y, r = s > 1 ? s / 2 : 1; for (int i = 0; i < 12; i++) r = (r + s / r) / 2; return s ? r : 0; }
static int wphoto(void) { /* the photo, scaled and cropped to fill the screen (smoothly), darkened; 0 if there is no usable file */
  int d = open(WALL_FILE, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK); struct stat st; uint32_t h[3]; uint8_t *img = 0; int ok = 0; if (d < 0) return 0;
  if (!fstat(d, &st) && S_ISREG(st.st_mode) && st.st_uid == 0 && !(st.st_mode & 077) && read(d, h, 12) == 12 && !memcmp(h, "AP01", 4) &&
      h[1] >= 1 && h[1] <= (uint32_t)W && h[2] >= 1 && h[2] <= (uint32_t)H && st.st_size == 12 + (off_t)h[1] * h[2] * 4 && (img = malloc((size_t)h[1] * h[2] * 4))) {
    size_t n = (size_t)h[1] * h[2] * 4, k = 0; while (k < n) { ssize_t r = read(d, img + k, n - k); if (r <= 0) break; k += r; } ok = k == n; }
  close(d);
  if (ok) {
    int iw = h[1], ih = h[2]; double sc = (double)W / iw > (double)H / ih ? (double)W / iw : (double)H / ih; /* cover the screen */
    double ox = (iw - W / sc) / 2, oy = (ih - H / sc) / 2;
    for (int y = 0; y < H; y++) { double fy = oy + (y + 0.5) / sc - 0.5; if (fy < 0) fy = 0; if (fy > ih - 1) fy = ih - 1; int y0 = (int)fy, y1 = y0 + 1 < ih ? y0 + 1 : y0; int wy = (int)((fy - y0) * 256);
      for (int x = 0; x < W; x++) { double fx = ox + (x + 0.5) / sc - 0.5; if (fx < 0) fx = 0; if (fx > iw - 1) fx = iw - 1; int x0_ = (int)fx, x1 = x0_ + 1 < iw ? x0_ + 1 : x0_; int wx = (int)((fx - x0_) * 256);
        const uint8_t *a = img + ((size_t)y0 * iw + x0_) * 4, *b = img + ((size_t)y0 * iw + x1) * 4, *c = img + ((size_t)y1 * iw + x0_) * 4, *e = img + ((size_t)y1 * iw + x1) * 4; int o[3];
        for (int q = 0; q < 3; q++) { int t = a[q] * (256 - wx) + b[q] * wx, u = c[q] * (256 - wx) + e[q] * wx; o[q] = (t * (256 - wy) + u * wy) >> 16; }
        wbuf[(size_t)y * W + x] = px(o[0] * 3 / 5, o[1] * 3 / 5, o[2] * 3 / 5); } } }
  free(img); return ok;
}
static void wglass(void);
/* Dusk (AltOS 2.0): a violet glow from the top centre and a faint one at the right over deep plum, with two soft waves
   across the middle (the redesign mockup's background, drawn at 1080 / 390 of its size). */
static void wbez(float *yt, float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3, float sc) {
  for (int k = 0; k <= 4000; k++) { float t = k / 4000.f, u = 1 - t, bx = u * u * u * x0 + 3 * u * u * t * x1 + 3 * u * t * t * x2 + t * t * t * x3, by = u * u * u * y0 + 3 * u * u * t * y1 + 3 * u * t * t * y2 + t * t * t * y3;
    int X = (int)(bx * sc); if (X >= 0 && X < W) yt[X] = by * sc; } }
static void wdusk(void) {
  float sc = (float)W / 390, *w1 = malloc(sizeof(float) * W), *w2 = malloc(sizeof(float) * W); if (!w1 || !w2) { free(w1); free(w2); return; }
  for (int x = 0; x < W; x++) w1[x] = w2[x] = 1e9f;
  wbez(w1, 0, 250, 90, 210, 160, 300, 260, 250, sc); wbez(w1, 260, 250, 360, 200, 390, 230, 390, 230, sc);
  wbez(w2, 0, 300, 110, 270, 200, 350, 300, 300, sc); wbez(w2, 300, 300, 400, 250, 390, 285, 390, 285, sc);
  for (int x = 1; x < W; x++) { if (w1[x] > 1e8f) w1[x] = w1[x - 1]; if (w2[x] > 1e8f) w2[x] = w2[x - 1]; }
  static const int bay[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5}; /* ordered dither: no banding in the dark gradients */
  for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
    double fy = (double)y / H, r, g, b, t, u, a;
    if (fy < 0.6) { u = fy / 0.6; r = 36 + (18 - 36) * u; g = 22 + (13 - 22) * u; b = 58 + (28 - 58) * u; }
    else { u = (fy - 0.6) / 0.4; r = 18 + (11 - 18) * u; g = 13 + (9 - 13) * u; b = 28 + (16 - 28) * u; }
    double ex = (x - W) / (0.8 * W), ey = (y - 0.7 * H) / (0.4 * H); t = __builtin_sqrt(ex * ex + ey * ey); /* the faint glow at the right */
    if (t < 0.7) { a = 0.22 * (1 - t / 0.7); r = 147 * a + r * (1 - a); g = 112 * a + g * (1 - a); b = 219 * a + b * (1 - a); }
    ex = (x - W / 2.0) / (1.2 * W); ey = y / (0.55 * H); t = __builtin_sqrt(ex * ex + ey * ey); /* the glow from the top */
    if (t < 0.38) { u = t / 0.38; r = 107 + (58 - 107) * u; g = 63 + (33 - 63) * u; b = 168 + (96 - 168) * u; }
    else if (t < 0.72) { u = (t - 0.38) / 0.34; r = 58 * (1 - u) + r * u; g = 33 * (1 - u) + g * u; b = 96 * (1 - u) + b * u; }
    double c1 = y + 0.5 - w1[x], c2 = y + 0.5 - w2[x]; c1 = c1 < 0 ? 0 : c1 > 1 ? 1 : c1; c2 = c2 < 0 ? 0 : c2 > 1 ? 1 : c2; /* the waves, smoothed */
    a = 0.07 * c1; r = 147 * a + r * (1 - a); g = 112 * a + g * (1 - a); b = 219 * a + b * (1 - a);
    a = 0.25 * c2; r = 10 * a + r * (1 - a); g = 6 * a + g * (1 - a); b = 18 * a + b * (1 - a);
    double d = (bay[(y & 3) * 4 + (x & 3)] + 0.5) / 16; int R_ = (int)(r + d), G_ = (int)(g + d), B_ = (int)(b + d);
    wbuf[(size_t)y * W + x] = px(R_ > 255 ? 255 : R_, G_ > 255 ? 255 : G_, B_ > 255 ? 255 : B_); }
  free(w1); free(w2);
}
static void wmake(void) { /* (re)draw the wallpaper into wbuf when the choice changed */
  if (wmade == wall) return; wmade = wall; wok = 0;
  if (!wall) return;
  if (!wbuf && !(wbuf = malloc((size_t)W * H * 4))) return;
  if (wall == WALLS) { wok = wphoto(); if (wok) wglass(); return; }
  if (wall == 1) { wdusk(); wok = 1; wglass(); return; }
  uint32_t seed = 12345;
  for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
    double fy = (double)y / H, fx = (double)x / W, r, g, b;
    if (wall == 1) { /* dusk: purple glow at the top fading to near black */
      double gl = 1 - wlen((fx - 0.5) * 1.2, fy * 1.6); if (gl < 0) gl = 0; gl *= gl;
      r = 16 + 30 * (1 - fy) + 70 * gl; g = 15 + 14 * (1 - fy) + 40 * gl; b = 18 + 46 * (1 - fy) + 110 * gl; }
    else if (wall == 2) { /* aurora: two soft blobs, teal and purple, on blue black */
      double a = 1 - wlen(fx - 0.22, (fy - 0.28) * 0.55) / 0.5, c = 1 - wlen(fx - 0.82, (fy - 0.62) * 0.55) / 0.55; if (a < 0) a = 0; if (c < 0) c = 0; a *= a; c *= c;
      r = 11 + 14 * a + 80 * c; g = 14 + 80 * a + 48 * c; b = 20 + 78 * a + 120 * c; }
    else { /* night: deep blue to black */
      r = 9 + 8 * fy; g = 12 + 6 * fy; b = 34 - 16 * fy; }
    wbuf[(size_t)y * W + x] = px(r > 255 ? 255 : (int)r, g > 255 ? 255 : (int)g, b > 255 ? 255 : (int)b);
  }
  if (wall == 3) for (int i = 0; i < 260; i++) { /* stars, always in the same places */
    seed = seed * 1103515245 + 12345; int x = seed >> 8 & 2047; seed = seed * 1103515245 + 12345; int y = seed >> 8 & 2047; seed = seed * 1103515245 + 12345; int l = 90 + (seed >> 8) % 140, s = (seed >> 20) % 5 == 0 ? 3 : 2;
    if (x >= W - 3 || y >= H * 3 / 5) continue; for (int j = 0; j < s; j++) for (int k = 0; k < s; k++) wbuf[(size_t)(y + j) * W + x + k] = px(l, l, l + 20 > 255 ? 255 : l + 20); }
  wok = 1; wglass();
}
static int bgon(void) { return wall && wok && (cs ? ui == 0 || ui == 1 : (ui == 1) || (!ui && (page == PG_HOME || page == PG_PHONE))); } /* a call, the dialer: the dimmed copy */
static int bgdim(void) { return cs || (!ui && page == PG_PHONE); }
static int box(int pg, int i, int *x, int *y, int *w, int *h);
static void wglass(void) { /* after a new wallpaper: its blurred copy for frosted glass, and the home screen's copy with the tiles' soft shadows */
  if (!wblur) wblur = malloc((size_t)W * H * 4); if (!whome) whome = malloc((size_t)W * H * 4);
  if (wblur) gblur(wbuf, wblur, 18);
  if (whome) { memcpy(whome, wbuf, (size_t)W * H * 4); for (int i = 0; i < NT; i++) { int x, y, w, h; box(PG_HOME, i, &x, &y, &w, &h); rrshadow(whome, W, x, y + 22, w, h, 56, 56, 72); } }
  if (!wcall) wcall = malloc((size_t)W * H * 4); if (!wcblur) wcblur = malloc((size_t)W * H * 4);
  for (int k = 0; k < 2; k++) { const uint32_t *a = k ? wblur : wbuf; uint32_t *d = k ? wcblur : wcall; if (!a || !d) continue; /* 45 % of (11, 8, 18) over it */
    for (size_t i = 0; i < (size_t)W * H; i++) { uint32_t c = a[i]; d[i] = px(((c >> v.red.offset & 255) * 141 + 11 * 115) >> 8, ((c >> v.green.offset & 255) * 141 + 8 * 115) >> 8, ((c >> v.blue.offset & 255) * 141 + 18 * 115) >> 8); } }
}
static const uint32_t *bgsrc(void) { return !bgon() ? 0 : bgdim() ? (wcall ? wcall : wbuf) : !ui && page == PG_HOME && whome ? whome : wbuf; }
static void bgfill(int x, int y, int w, int h) { /* the background of the home or lock screen: wallpaper or plain */
  if (!bgon()) { rect(x, y, w, h, 20, 20, 19); return; }
  const uint32_t *s = bgsrc();
  if (x < 0) { w += x; x = 0; } if (y < 0) { h += y; y = 0; } if (x + w > W) w = W - x; if (y + h > H) h = H - y;
  for (int j = 0; j < h; j++) memcpy((uint32_t *)(fb + (size_t)(y + j) * ST) + x, s + (size_t)(y + j) * W + x, (size_t)(w > 0 ? w : 0) * 4);
}
/* frosted glass over the home or lock screen: the blurred wallpaper, or the plain background */
static struct gpaint glass(int r, int g, int b, int a) { struct gpaint p = gsolid(r, g, b, a); if (bgon() && wblur) p.src = bgdim() && wcblur ? wcblur : wblur; else p.flat = (int)px(20, 20, 19); return p; }
static void glassbox(int x, int y, int w, int h, int R, int a, int edge) { /* a frosted panel with a lit edge */
  struct gpaint p = glass(255, 255, 255, a); rrpaint(x, y, w, h, R, &p); rrstroke(x, y, w, h, R, 3, 255, 255, 255, edge * 7 / 4, edge * 2 / 3); }
#define BG3 (bgon() ? -1 : 20), (bgon() ? -1 : 20), (bgon() ? -1 : 19) /* text background: blend with the wallpaper, or plain */
/* UI text in DejaVu Sans (proportional). */
static int utf8(const char *s, uint32_t *cp, int max) {
  const uint8_t *p = (const uint8_t *)s; int n = 0;
  while (*p && n < max) { uint32_t c = *p++; int more = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0; if (more) c &= 0x3f >> more;
    while (more-- && (*p & 0xc0) == 0x80) c = c << 6 | (*p++ & 63); cp[n++] = c; }
  return n;
}
static int adv(uint32_t ch) { FT_UInt gi; int k = pick(ch, &gi); return FT_Load_Glyph(face[k], gi, FT_LOAD_DEFAULT) ? 0 : (int)(face[k]->glyph->advance.x >> 6); }
/* Vertically centred on cy; align 0 centres on x, 1 starts at x, 2 ends at x. Returns the width. */
static int utext32(const uint32_t *cp, int n, int x, int cy, int size, int fr, int fg, int fb_, int r, int g, int b, int align) {
  for (int i = 0; i < nface; i++) FT_Set_Pixel_Sizes(face[i], 0, size);
  pref = nface > 1; int w = 0; for (int i = 0; i < n; i++) w += adv(cp[i]);
  FT_Face f = face[pref]; int bl = (int)((f->size->metrics.ascender + f->size->metrics.descender) >> 6) / 2;
  int px_ = align == 0 ? x - w / 2 : align == 1 ? x : x - w;
  for (int i = 0; i < n; i++) { glyph(cp[i], px_, cy, 0, bl, fr, fg, fb_, r, g, b); px_ += adv(cp[i]); }
  pref = 0; for (int i = 0; i < nface; i++) FT_Set_Pixel_Sizes(face[i], 0, 29);
  return w;
}
static int utext(const char *s, int x, int cy, int size, int fr, int fg, int fb_, int r, int g, int b, int align) { uint32_t cp[64]; int n = utf8(s, cp, 64); return utext32(cp, n, x, cy, size, fr, fg, fb_, r, g, b, align); }

/* Keyboard. Characters are sent on release (slide to correct; another finger down sends the first), control keys act on
   touch, sliding on space moves the cursor. Two styles: phone (the default, 4 rows plus an optional Esc/Tab/arrows row, no
   hold-for-symbol, which typed wrong characters) and terminal (the older 6 rows; holding a key types its corner symbol). */
enum { K_ESC = 1, K_TAB, K_CTRL, K_UP, K_DN, K_LT, K_RT, K_SHIFT, K_BS, K_SYM, K_SYM2, K_ENT, K_STAB, K_ALT, K_HIDE, K_HOME, K_END, K_PGUP, K_PGDN, K_DEL, K_KBD, K_PAD };
struct key { int c; const char *l; int w; int alt; };
#define L(c, a) {c, 0, 2, a}
#define P(c) {c, 0, 2, 0}
#define Q(c) {c, 0, 4, 0}
#define LT "\xe2\x86\x90"
#define DN "\xe2\x86\x93"
#define UP "\xe2\x86\x91"
#define RT "\xe2\x86\x92"
#define BKSP "\xe2\x8c\xab"
#define DIGITS {P('1'),P('2'),P('3'),P('4'),P('5'),P('6'),P('7'),P('8'),P('9'),P('0')}
#define TBOTTOM(name) {{K_KBD,"Phone",2,0},{K_SYM,name,2,0},L(',','<'),L('/','?'),{' ',"space",5,0},L('-','_'),L('.','>'),{K_ENT,"Enter",3,0}}
#define EXTRAS {{K_ESC,"Esc",2,0},{K_TAB,"Tab",2,0},{K_STAB,"S-Tab",2,0},{K_CTRL,"Ctrl",2,0},{K_LT,LT,2,0},{K_DN,DN,2,0},{K_UP,UP,2,0},{K_RT,RT,2,0},{K_HIDE,"Hide",2,0}}
#define PUNCT(name) {{K_SYM2,name,4,0},Q('.'),Q(','),Q('?'),Q('!'),Q('\''),{K_BS,BKSP,4,0}}
#define PBOTTOM(name) {{K_SYM,name,4,0},{K_KBD,"Term",3,0},{' ',"space",9,0},{K_ENT,"return",4,0}}
static struct key lay[5][MAXR][MAXK] = {
  /* 0, 1: terminal letters and symbols */
  {{{K_ESC,"Esc",2,0},{K_TAB,"Tab",2,0},{K_STAB,"S-Tab",2,0},{K_CTRL,"Ctrl",2,0},{K_ALT,"Alt",2,0},{K_LT,LT,2,0},{K_DN,DN,2,0},{K_UP,UP,2,0},{K_RT,RT,2,0},{K_HIDE,"Hide",2,0}},
   DIGITS,
   {L('q','!'),L('w','@'),L('e','#'),L('r','$'),L('t','%'),L('y','^'),L('u','&'),L('i','*'),L('o','('),L('p',')')},
   {{K_PAD,"",1,0},L('a','_'),L('s','='),L('d','+'),L('f','['),L('g',']'),L('h','{'),L('j','}'),L('k','\\'),L('l','|'),{K_PAD,"",1,0}},
   {{K_SHIFT,"Shift",3,0},L('z','~'),L('x','`'),L('c','\''),L('v','"'),L('b',':'),L('n',';'),L('m','?'),{K_BS,"Bksp",3,0}},
   TBOTTOM("123")},
  {{{K_ESC,"Esc",2,0},{K_TAB,"Tab",2,0},{K_CTRL,"Ctrl",2,0},{K_ALT,"Alt",2,0},{K_HOME,"Home",2,0},{K_END,"End",2,0},{K_PGUP,"PgUp",2,0},{K_PGDN,"PgDn",2,0},{K_DEL,"Del",2,0},{K_HIDE,"Hide",2,0}},
   DIGITS,
   {P('!'),P('@'),P('#'),P('$'),P('%'),P('^'),P('&'),P('*'),P('('),P(')')},
   {P('_'),P('='),P('+'),P('['),P(']'),P('{'),P('}'),P('\\'),P('|'),P('~')},
   {P('`'),P('\''),P('"'),P(':'),P(';'),P('?'),P('<'),P('>'),{K_BS,"Bksp",3,0}},
   TBOTTOM("abc")},
  /* 2, 3, 4: phone letters, numbers and symbols; row 0 is the extra row */
  {EXTRAS,
   {P('q'),P('w'),P('e'),P('r'),P('t'),P('y'),P('u'),P('i'),P('o'),P('p')},
   {{K_PAD,"",1,0},P('a'),P('s'),P('d'),P('f'),P('g'),P('h'),P('j'),P('k'),P('l'),{K_PAD,"",1,0}},
   {{K_SHIFT,"\xe2\x87\xa7",3,0},P('z'),P('x'),P('c'),P('v'),P('b'),P('n'),P('m'),{K_BS,BKSP,3,0}},
   PBOTTOM("123")},
  {EXTRAS, DIGITS,
   {P('-'),P('/'),P(':'),P(';'),P('('),P(')'),P('$'),P('&'),P('@'),P('"')},
   PUNCT("#+="), PBOTTOM("ABC")},
  {EXTRAS,
   {P('['),P(']'),P('{'),P('}'),P('#'),P('%'),P('^'),P('*'),P('+'),P('=')},
   {P('_'),P('\\'),P('|'),P('~'),P('<'),P('>'),P('`'),P(0x20ac),P(0xa3),P(0x2022)},
   PUNCT("123"), PBOTTOM("ABC")}};
#define LONG_MS 500
#define REP_MS 400
#define SPACE_STEP 40
struct touch { int x, y, down, text, moved, done, sp, gen, big, drop; struct key *k; int kx, ky, kw, px, py, pw; long t; };
static struct touch T[10];
static int gen; static long shift_t; /* gen changes when the whole keyboard is redrawn */
static int ischar(struct key *k) { return k->c > K_PAD; }
static int repeats(struct key *k) { return k->c == K_BS || k->c == K_DEL || (k->c >= K_UP && k->c <= K_RT); }
static int nrow(void) { return kbmode ? 6 : 5; }
static int first(void) { return !kbmode && !extras; } /* the phone extra row is row 0 */
static int rh(int r) { return kbmode ? 143 : r ? 165 : 106; }
static int kbh(void) { int h = kbmode ? 0 : 30; for (int r = first(); r < nrow(); r++) h += rh(r); return h; }
static int rowy(int r) { int y = KBY; for (int i = first(); i < r; i++) y += rh(i); return y; }
static int lyr(void) { return kbmode ? (sym ? 1 : 0) : 2 + (sym > 2 ? 0 : sym); }
static struct key *K(int r, int i) { return &lay[lyr()][r][i]; }
static int rowlen(int r, int *tot) { int n = 0; *tot = 0; for (; n < MAXK && K(r, n)->w; n++) *tot += K(r, n)->w; return n; }
static int rowat(int ty) { if (ty < KBY || ty >= H) return -1; for (int r = first(); r < nrow() - 1; r++) if (ty < rowy(r) + rh(r)) return r; return nrow() - 1; }
static struct key *hit(int tx, int ty, int *kx, int *ky, int *kw) {
  int r = rowat(ty); if (r < 0) return 0;
  int tot, n = rowlen(r, &tot), acc = 0;
  for (int i = 0; i < n; i++) {
    struct key *k = K(r, i); int a = W * acc / tot; acc += k->w; int b = W * acc / tot;
    if (tx >= b && i < n - 1) continue;
    if (k->c == K_PAD) { /* edge padding belongs to its neighbour */
      if (i) { k--; b = a; a = W * (acc - 1 - k->w) / tot; } else { k++; a = b; b = W * (acc + k->w) / tot; } }
    *kx = a; *ky = rowy(r); *kw = b - a; return k;
  }
  return 0;
}
static void rrectr(int x, int y, int w, int h, int R, int r, int g, int b) {
  if (R > h / 2) R = h / 2; if (R > w / 2) R = w / 2;
  for (int j = 0; j < h; j++) { int d = j < R ? R - j : j >= h - R ? j - (h - R) + 1 : 0, i = 0;
    while (d && i < R && (R - i) * (R - i) + d * d > R * R) i++;
    rect(x + i, y + j, w - 2 * i, 1, r, g, b); }
}
static void rrect(int x, int y, int w, int h, int r, int g, int b) { rrectr(x, y, w, h, 12, r, g, b); }
static void label(const uint32_t *cp, int n, int cx, int cy, int size, int fr, int fg, int fb_, int r, int g, int b) {
  for (int i = 0; i < nface; i++) FT_Set_Pixel_Sizes(face[i], 0, size);
  int adv_ = face[0]->size->metrics.max_advance >> 6, bl = (int)((face[0]->size->metrics.ascender + face[0]->size->metrics.descender) >> 6) / 2;
  for (int i = 0; i < n; i++) glyph(cp[i], cx - n * adv_ / 2 + i * adv_, cy, adv_, bl, fr, fg, fb_, r, g, b);
  for (int i = 0; i < nface; i++) FT_Set_Pixel_Sizes(face[i], 0, 29);
}
static long offt; /* when Power off was first tapped, 0 if not armed */
static int plugged(void);
static int haspin(void) { struct stat t; return !(stat(PIN_FILE, &t) && errno == ENOENT); } /* unreadable counts as set: fail closed */
#define KBG(ph) (ph) ? 34 : 20, (ph) ? 33 : 20, (ph) ? 31 : 19
static void drawkey(struct key *k, int x, int y, int w, int h, int down) {
  int ph = !kbmode; rect(x, y, w, h, KBG(ph)); if (k->c == K_PAD) return;
  int lit = (k->c == K_SHIFT && shift) || (k->c == K_CTRL && ctrl) || (k->c == K_ALT && alt), r, g, b, fr = 240, fg = 238, fb_ = 230;
  if (ph) { if (lit) { r = 234; g = 230; b = 222; fr = fg = fb_ = 30; } else if (down) { r = ACR; g = ACG; b = ACB; } else if (ischar(k)) { r = 92; g = 90; b = 86; } else { r = 58; g = 57; b = 54; } }
  else { int act = down || lit; r = act ? ACR : ischar(k) ? 58 : 38; g = act ? ACG : ischar(k) ? 57 : 37; b = act ? ACB : ischar(k) ? 54 : 35; }
  if (ph) rrectr(x + 6, y + 8, w - 12, h - 16, 14, r, g, b); else rrect(x + 4, y + 5, w - 8, h - 10, r, g, b);
  uint32_t cp[16]; int n;
  if (k->l) { const char *s = k->l; if (k->c == K_SHIFT && shift == 2) s = ph ? "\xe2\x87\xaa" : "CAPS"; n = utf8(s, cp, 16); }
  else { cp[0] = k->c; if (shift && k->c >= 'a' && k->c <= 'z') cp[0] -= 32; n = 1; }
  if (ph) utext32(cp, n, x + w / 2, y + h / 2, n == 1 ? 48 : 32, fr, fg, fb_, r, g, b, 0);
  else label(cp, n, x + w / 2, y + h / 2 + (k->alt ? 10 : 0), n == 1 ? 46 : 28, fr, fg, fb_, r, g, b);
  if (!ph && k->alt) { uint32_t a = k->alt; label(&a, 1, x + w - 22, y + 28, 26, 165, 160, 150, r, g, b); }
}
static void drawrow(int r, int x0_, int x1_) {
  int tot, n = rowlen(r, &tot), acc = 0, y = rowy(r);
  for (int i = 0; i < n; i++) { int a = W * acc / tot; acc += K(r, i)->w; int b = W * acc / tot; if (b > x0_ && a < x1_) drawkey(K(r, i), a, y, b - a, rh(r), 0); }
}
static void drawkb(void) {
  gen++; dirty = 1; if (hidden || ui || page != PG_APP || cs || pshow || vfull) return;
  rect(0, KBY, W, H - KBY, KBG(!kbmode));
  for (int r = first(); r < nrow(); r++) drawrow(r, 0, W);
}
/* Put back what a key popup covered: keys, and terminal cells when it reached above the keyboard. */
static void kbarea(int x0_, int x1_, int y0, int y1) {
  if (vshow && y0 < TOPY + VH) y0 = TOPY + VH;
  if (y0 < KBY && y0 < y1) { int ye = y1 < KBY ? y1 : KBY; rect(x0_, y0, x1_ - x0_, ye - y0, 20, 20, 19);
    int r0 = (y0 - TOPY) / CH, r1 = (ye - TOPY + CH - 1) / CH; if (r0 < 0) r0 = 0; if (r1 > ROWS) r1 = ROWS;
    for (int r = r0; r < r1; r++) for (int c = 0; c < COLS; c++) cell(r, c); }
  for (int r = first(); r < nrow(); r++) { int y = rowy(r); if (y + rh(r) > y0 && y < y1) drawrow(r, x0_, x1_); }
}
/* The enlarged key is drawn above the key, over the row above or the bottom of the terminal. */
static void popup(struct touch *t, int c) {
  if (ui || page != PG_APP || cs || pshow || vfull) return;
  if (c >= 'a' && c <= 'z' && shift) c -= 32;
  int kh = rh(rowat(t->ky)), w = kbmode ? 124 : t->kw + 36, h = kbmode ? kh - 4 : kh + 10, x = t->kx + t->kw / 2 - w / 2, y = t->ky - h;
  if (x < 0) x = 0; if (x + w > W) x = W - w;
  uint32_t cp = c; rrectr(x, y, w, h, kbmode ? 12 : 18, ACR, ACG, ACB);
  if (kbmode) label(&cp, 1, x + w / 2, y + h / 2, 64, 255, 255, 255, ACR, ACG, ACB); else utext32(&cp, 1, x + w / 2, y + h / 2, 80, 255, 255, 255, ACR, ACG, ACB, 0);
  t->big = 1; t->px = x; t->py = y; t->pw = w; dirty = 1;
}
static void unpop(struct touch *t) {
  if (t->gen != gen || !t->k || hidden || ui || page != PG_APP || cs || pshow || vfull) { t->big = 0; return; }
  drawkey(t->k, t->kx, t->ky, t->kw, rh(rowat(t->ky)), 0); dirty = 1;
  if (!t->big) return;
  t->big = 0; kbarea(t->px, t->px + t->pw, t->py, t->ky);
}
static void status(int force), redraw(void), saveui(void), setpage(int p), banner(void);
static void vheat(int hot), vblock(void), vallow(void), vend(void), vredraw(void);
static void tgeom(void);
static void relayout(int h) {
  selclear(); hidden = h; KBY = h ? H : H - kbh(); ROWS = (KBY - TOPY) / CH;
  struct winsize ws = {.ws_row = ROWS, .ws_col = COLS, .ws_xpixel = W, .ws_ypixel = KBY};
  vshow = 0; vterm_set_size(vt, ROWS, COLS); ioctl(pty_fd, TIOCSWINSZ, &ws); tgeom(); redraw();
}
/* ---- settings, status line, sleep and PIN lock ---- */
static int rdint(const char *f, int def) { char b[32]; int d = open(f, O_RDONLY | O_CLOEXEC), n; if (d < 0) return def; n = read(d, b, 31); close(d); if (n <= 0) return def; b[n] = 0; return atoi(b); }
static int rdstr(const char *f, char *b, int z) { int d = open(f, O_RDONLY | O_CLOEXEC), n = -1; b[0] = 0; if (d < 0) return -1; n = read(d, b, z - 1); close(d); if (n < 0) n = 0; b[n] = 0; b[strcspn(b, "\n")] = 0; return n; }
static int wrfile(const char *f, const char *t) { /* atomic, root-only */
  char n[128]; snprintf(n, 128, "%s.new", f); int d = open(n, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600), l = strlen(t); if (d < 0) return -1;
  int ok = write(d, t, l) == l && !fsync(d); close(d); if (!ok) { unlink(n); return -1; } return rename(n, f); }
static int plugged(void) { char b[24]; return rdstr("/sys/class/power_supply/battery/status", b, 24) > 0 && strcmp(b, "Discharging"); } /* usb/online stays 0 on a PC port */
/* ui.conf: brightness sleep keyboard extra-row volume wallpaper sound. altos-phoned reads volume and sound for the ringer. */
static void saveui(void) { char b[64]; snprintf(b, 64, "%d %d %d %d %d %d %d\n", bright, sleepi, kbmode, extras, vol, wall, sound); wrfile(UI_FILE, b); }
static void loadui(void) { char b[64]; int x, y, k, e, q, wl, sd; int n = rdstr(UI_FILE, b, 64) > 0 ? sscanf(b, "%d %d %d %d %d %d %d", &x, &y, &k, &e, &q, &wl, &sd) : 0;
  if (n >= 2) { if (x >= 10 && x <= 255) bright = x; if (y >= 0 && y < 5) sleepi = y; }
  if (n >= 4 && (k == 0 || k == 1) && (e == 0 || e == 1)) { kbmode = k; extras = e; }
  if (n >= 5 && q >= 0 && q <= 15) vol = q;
  if (n >= 6 && wl >= 0 && wl <= WALLS) wall = wl;
  if (n >= 7 && sd >= 0 && sd <= 2) sound = sd; }
static void text(const char *t, int x, int y, int r, int g, int b) { for (; *t; t++, x += CW) glyph((uint8_t)*t, x, y, CW, base, r, g, b, 38, 37, 35); }
static int ncpu = -1, cpuz[24]; static char stold[128];
static void hm12(char *o, const struct tm *tm) { int h = tm->tm_hour % 12; snprintf(o, 16, "%d:%02d %s", h ? h : 12, tm->tm_min % 60, tm->tm_hour < 12 ? "AM" : "PM"); } /* 9:01 PM */
static void homeclock(void), drawitem(int i, int down), drawpin(void);
static int tunread; static long bannert; /* text alerts, see below */
/* Signal meters at the right of the bar. Cell: altos-phoned's "S BARS RAT" (csig -1 unknown: the service is not running or
   the modem does not answer; crat "-": no service). Wi-Fi: wlan0's level from /proc/net/wireless. */
static int csig = -1; static char crat[8] = "-";
static int wbars(int dbm) { return dbm >= -55 ? 4 : dbm >= -66 ? 3 : dbm >= -77 ? 2 : dbm >= -88 ? 1 : 0; }
static int wifisig(void) { /* -1 off or not joined, 0-4 bars, 5 joined but no level known (for example as a hotspot) */
  char w[16], b[1024]; rdstr(WLAN_STATE, w, sizeof w); if (strcmp(w, "up")) return -1;
  int d = open(WIRELESS_FILE, O_RDONLY | O_CLOEXEC), n; if (d < 0) return 5; n = read(d, b, sizeof b - 1); close(d); if (n <= 0) return 5; b[n] = 0;
  char *l = strstr(b, "wlan0:"); float q, lv; if (!l || sscanf(l + 6, " %*x %f %f", &q, &lv) != 2) return 5;
  if (lv > 0 && lv < 256) lv -= 256; /* some drivers give the level as an unsigned byte */
  return lv >= -120 && lv < -1 ? wbars((int)lv) : 5; }
#define MLIT 232, 228, 220
#define MDIM 88, 86, 82
static void cellmeter(int x, int y, int h, int bars) { /* four rising bars, lit up to bars; 44 px wide */
  for (int i = 0; i < 4; i++) { int bh = h * (i + 1) / 4; if (i < bars) rect(x + i * 12, y + h - bh, 8, bh, MLIT); else rect(x + i * 12, y + h - bh, 8, bh, MDIM); } }
static void wifimeter(int x, int y, int h, int bars) { /* a dot and three arcs in a 90-degree fan, lit up to bars (5: all, in the
  accent colour: joined, level unknown); 2h wide */
  for (int j = 0; j < h; j++) for (int i = 0; i < 2 * h; i++) {
    float dx = i - h + 0.5f, dy = h - j - 0.5f, r2 = dx * dx + dy * dy; if (dy <= 0 || (dx < 0 ? -dx : dx) > dy || r2 >= (float)h * h) continue;
    int k = 0; while (k < 3 && r2 * 16 >= (float)(k + 1) * (k + 1) * h * h) k++; /* ring k: radius k/4 to (k+1)/4 of h */
    if (k && r2 * 16 > (k + 0.6f) * (k + 0.6f) * h * h) continue; /* the gaps between the arcs */
    if (bars == 5) rect(x + i, y + j, 1, 1, ACR2, ACG2, ACB2); else if (k < bars) rect(x + i, y + j, 1, 1, MLIT); else rect(x + i, y + j, 1, 1, MDIM); } }
#define MH 32 /* meter height */
#define MW (44 + 18 + 2 * MH) /* both meters and the gap between them */
static int lastmin = -1;
static void status(int force) {
  if (ui == 6) return;
  char p[80], t[96], bs[24];
  if (ncpu < 0) { ncpu = 0; for (int i = 0; i < 64 && ncpu < 24; i++) { snprintf(p, 80, "/sys/class/thermal/thermal_zone%d/type", i); if (rdstr(p, t, 40) > 0 && !strncmp(t, "cpu", 3) && strstr(t, "-usr")) cpuz[ncpu++] = i; } }
  int hot = -1; for (int i = 0; i < ncpu; i++) { snprintf(p, 80, "/sys/class/thermal/thermal_zone%d/temp", cpuz[i]); int q = rdint(p, -1) / 1000; if (q > hot) hot = q; }
  vheat(hot);
  if (vfull) { rect(0, 0, W, TOPY - 6, 0, 0, 0); dirty = 1; return; } /* full-screen picture: the bar stays black */
  int cap = rdint("/sys/class/power_supply/battery/capacity", -1), bt = rdint("/sys/class/power_supply/battery/temp", -10000) / 10;
  rdstr("/sys/class/power_supply/battery/status", bs, 24);
  int chg = !strcmp(bs, "Charging") || !strcmp(bs, "Full"), ws = wifisig();
  char c1[16] = "--", c2[16] = "--", c3[16] = "--"; if (cap >= 0) snprintf(c1, 16, "%d%%%s", cap, chg ? "+" : ""); if (bt > -100) snprintf(c2, 16, "%dC", bt); if (hot >= 0) snprintf(c3, 16, "%dC", hot);
  snprintf(t, 96, "%s%s%s  batt %s  cpu %s  %s", cs == 2 ? (pmuted ? (pspk ? "muted  speaker  " : "muted  ") : (pspk ? "MIC ON  speaker  " : "MIC ON  ")) : "", sound == 2 ? "silent  " : sound == 1 ? "vibrate  " : "", c1, c2, c3,
    csig < 0 ? "" : strcmp(crat, "-") ? crat : "no svc");
  { size_t e = strlen(t); while (e && t[e - 1] == ' ') t[--e] = 0; }
  char key[128]; snprintf(key, sizeof key, "%s|%d|%d", t, csig < 0 ? -1 : strcmp(crat, "-") ? csig : -2, ws); /* what is drawn */
  { time_t tt = time(0); struct tm tm; localtime_r(&tt, &tm);
    if (!ui && page == PG_HOME) { if (force || tm.tm_min != lastmin) homeclock(); }
    else if (ui == 1 && !cs && on && tm.tm_min != lastmin) { drawpin(); return; } } /* the lock screen's clock */
  if (volshow && !force) return; /* the volume bar has the line for a moment */
  if (bannert && !ui && !cs) { banner(); return; } /* so does a new text */
  if (!force && !strcmp(key, stold)) return;
  int wch = strcmp(key, stold) && !force, glassy = bgon(); strcpy(stold, key); if (glassy) bgfill(0, 0, W, TOPY - 6); else rect(0, 0, W, TOPY - 6, 38, 37, 35);
  int bad = (cap >= 0 && cap <= 15 && !chg) || hot >= 70 || bt >= 45;
  { int my = (TOPY - 6 - MH) / 2, mx = W - 14 - MW; cellmeter(mx, my, MH, csig > 0 && strcmp(crat, "-") ? csig : 0); wifimeter(mx + 44 + 18, my, MH, ws < 0 ? 0 : ws); }
  if (glassy) itext(t, W - 14 - MW - 22, (TOPY - 6) / 2, 30, IF_MED, bad ? 255 : 244, bad ? 120 : 241, bad ? 120 : 250, 236, 2);
  else text(t, W - 14 - MW - 18 - (int)strlen(t) * CW, 11, bad ? 240 : 200, bad ? 100 : 196, bad ? 100 : 186);
  if (!ui && !cs && page != PG_HOME) { if (glassy) itext("< Home", 18, (TOPY - 6) / 2, 34, IF_MED, 201, 182, 242, 256, 1); else text("< Home", 14, 11, ACR2, ACG2, ACB2); }
  else if (!cs && (ui == 1 || (!ui && page == PG_HOME))) { int lw = logo(16, 9, TOPY - 24); /* the logo where "< Home" goes elsewhere */
    if (glassy) itext("AltOS", 16 + lw + 12, (TOPY - 6) / 2, 32, IF_SEMI, 201, 182, 242, 256, 1); else text("AltOS", 16 + lw + 10, 11, ACR2, ACG2, ACB2); }
  if (wch && !ui && page == PG_SET) drawitem(S_WIFI, 0);
  dirty = 1;
}
static char pin[9], pin1[9], msg[48]; static int pinl, fails; static long until; /* until: end of the wrong-PIN delay */
static void wipe(void) { explicit_bzero(pin, sizeof pin); pinl = 0; }
static void ctext(const char *t, int y, int size, int r, int g, int b) { uint32_t cp[48]; int n = 0; while (t[n] && n < 48) { cp[n] = (uint8_t)t[n]; n++; } label(cp, n, W / 2, y, size, r, g, b, 20, 20, 19); }
static void padkey(int i, const char *l) { /* a round frosted key centred in its touch box (300 x 210 at 60 + col * 330, 800 + row * 240) */
  int x = 60 + i % 3 * 330, y = 800 + i / 3 * 240, cx = x + 150, cy = y + 105, D = 188; if (!*l) return;
  if (!strcmp(l, "Del")) { giconc(IC_DEL, cx, cy, 244, 241, 250, 236); return; } /* delete and cancel have no key behind them */
  if (!strcmp(l, "Cancel")) { itext(l, cx, cy, 38, IF_MED, 244, 241, 250, 220, 0); return; }
  if (!strcmp(l, "OK")) { rrfill(cx - D / 2, cy - D / 2, D, D, D / 2, ACR, ACG, ACB, 200); rrstroke(cx - D / 2, cy - D / 2, D, D, D / 2, 3, 255, 255, 255, 90, 40);
    itext(l, cx, cy, 42, IF_SEMI, 255, 255, 255, 256, 0); return; }
  glassbox(cx - D / 2, cy - D / 2, D, D, D / 2, 24, 40); itext(l, cx, cy, 78, IF_LIGHT, 244, 241, 250, 256, 0);
}
static void drawcall(int full);
static const char *tsender(void);
static void lockrow(int y, int texts, const char *s) { /* one notification on the lock screen (who, never what) */
  int x = 88, w = W - 176, h = 92; glassbox(x, y, w, h, 44, 22, 34);
  if (texts) rrgrad(x + 16, y + 16, 60, 60, 18, 111, 178, 255, 58, 115, 217, 256); else rrgrad(x + 16, y + 16, 60, 60, 18, 95, 209, 139, 46, 158, 94, 256);
  rrstroke(x + 16, y + 16, 60, 60, 18, 2, 255, 255, 255, 70, 0); giconc(texts ? IC_TEXTS_S : IC_PHONE_S, x + 46, y + 47, 255, 255, 255, 256);
  itext(s, x + 100, y + h / 2, 34, IF_REG, 244, 241, 250, 256, 1); }
static void bigclock(const char *a, int size, int cy) { /* "9:41 AM": the time thin and large, AM / PM small beside it */
  char t[16]; snprintf(t, sizeof t, "%s", a); char *sp = strchr(t, ' '), *ap = sp ? sp + 1 : 0; if (sp) *sp = 0;
  int as = size * 36 / 100; itrack = -size / 30; int w1 = itextw(t, size, IF_THIN); itrack = 0; int w2 = ap ? itextw(ap, as, IF_LIGHT) + 16 : 0, x = W / 2 - (w1 + w2) / 2;
  itrack = -size / 30; itext(t, x, cy, size, IF_THIN, 244, 241, 250, 256, 1); itrack = 0;
  if (ap) itext(ap, x + w1 + 16, cy + (size - as) * 727 / 2000, as, IF_LIGHT, 244, 241, 250, 236, 1);
}
#define PBY 630 /* the lock screen's PIN line: the prompt or a message, then a dot for each digit typed */
static void pinband(void) {
  bgfill(0, PBY, W, 770 - PBY);
  itext(msg[0] ? msg : pinl ? "" : "Enter PIN to unlock", W / 2, 672, 36, IF_REG, msg[0] ? ACR2 : 244, msg[0] ? ACG2 : 241, msg[0] ? ACB2 : 250, msg[0] ? 256 : 200, 0);
  for (int i = 0; i < pinl; i++) rrfill(W / 2 - pinl * 28 + i * 56 + 13, 724, 30, 30, 15, ACR2, ACG2, ACB2, 256); /* one dot a digit */
  dirty = 1;
}
static void drawpin(void) {
  if (cs && ui == 1) { drawcall(1); return; } /* a call covers the lock screen; the PIN pad is not usable meanwhile */
  static const char *title[] = {"", "AltOS is locked", "Enter current PIN", "New PIN, 4 to 8 digits", "Enter it again", "PIN to remove lock"};
  static const char *d[] = {"1","2","3","4","5","6","7","8","9","","0","Del","","OK",""};
  if (ui == 1) { /* clock, date, what came in (who, never what), then the PIN */
    static const char *dn[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    static const char *mn[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
    time_t t = time(0); struct tm tm; localtime_r(&t, &tm); char a[16], b[64]; lastmin = tm.tm_min;
    if (t < 1700000000) { strcpy(a, "--:--"); b[0] = 0; } else { hm12(a, &tm); snprintf(b, 48, "%s %d %s", dn[tm.tm_wday % 7], tm.tm_mday, mn[tm.tm_mon % 12]); }
    wmake(); bgfill(0, 0, W, H); status(1);
    bigclock(a, 220, 215); itext(b, W / 2, 362, 42, IF_REG, 244, 241, 250, 210, 0);
    int y = 418;
    if (tunread) { const char *w = tsender(); snprintf(b, 64, "%d new text%s%s%s", tunread, tunread > 1 ? "s" : "", w ? " \xc2\xb7 " : "", w ? w : ""); lockrow(y, 1, b); y += 106; }
    if (pmissed) { snprintf(b, 64, "%d missed call%s", pmissed, pmissed > 1 ? "s" : ""); lockrow(y, 0, b); }
    pinband();
  } else { rect(0, 0, W, H, 20, 20, 19); status(1); ctext(title[ui], 360, 48, 234, 230, 222); ctext(msg, 480, 32, ACR2, ACG2, ACB2);
    for (int i = 0; i < pinl; i++) rrfill(W / 2 - pinl * 30 + i * 60 + 16, 590, 28, 28, 14, ACR, ACG, ACB, 256); }
  for (int i = 0; i < 15; i++) padkey(i, i == 9 && ui != 1 ? "Cancel" : d[i]);
  dirty = 1;
}
static void dropt(void) { for (int i = 0; i < 10; i++) { T[i].k = 0; T[i].text = 0; T[i].done = 1; } gen++; pgen++; selclear(); }
static void pinscreen(int m) { vblock(); bannert = 0; ui = m; offt = 0; wipe(); dropt(); shift = ctrl = alt = 0; drawpin(); }
static void leave(void) { wipe(); explicit_bzero(pin1, sizeof pin1); msg[0] = 0; dropt(); ui = 0; sym = 0; redraw(); vallow(); }
static void lock(void) { if (!haspin()) return; explicit_bzero(pin1, sizeof pin1); msg[0] = 0; pinscreen(1); }
static int same(const char *a, const char *b) { size_t n = strlen(a), x = n ^ strlen(b); for (size_t i = 0; i < n && b[i]; i++) x |= (unsigned char)(a[i] ^ b[i]); return !x; }
static int checkpin(void) { char h[160]; if (rdstr(PIN_FILE, h, 160) < 20 || strncmp(h, "$6$", 3)) return 0; char *c = crypt(pin, h); return c && same(c, h); }
static int storepin(void) {
  static const char a[] = "./0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"; unsigned char r[16]; char s[64], h[160];
  if (getrandom(r, 16, 0) != 16) return -1;
  int n = snprintf(s, 64, "$6$rounds=%d$", PIN_ROUNDS); for (int i = 0; i < 16; i++) s[n++] = a[r[i] & 63]; s[n] = 0;
  char *c = crypt(pin, s); if (!c || strncmp(c, "$6$", 3) || strlen(c) > 150) return -1; snprintf(h, 160, "%s\n", c); return wrfile(PIN_FILE, h); }
static void penalty(void) { int d = fails < 5 ? 0 : fails < 8 ? 30 : fails < 12 ? 300 : 1800; until = d ? now() + d * 1000L : 0; }
static void setfails(int n) { char b[16]; fails = n; snprintf(b, 16, "%d\n", n); wrfile(FAIL_FILE, b); penalty(); }
static void pinok(void) {
  if (now() < until) { snprintf(msg, 48, "Too many tries. Wait %ld s", (until - now()) / 1000 + 1); wipe(); drawpin(); return; }
  if (pinl < 4) { strcpy(msg, "At least 4 digits"); wipe(); drawpin(); return; }
  if (ui == 1 || ui == 2 || ui == 5) {
    setfails(fails + 1); /* counted before checking, so pulling the power cannot dodge it */
    if (!checkpin()) { wipe(); if (until) snprintf(msg, 48, "Wrong PIN. Wait %ld s", (until - now()) / 1000 + 1); else strcpy(msg, "Wrong PIN"); drawpin(); return; }
    setfails(0); msg[0] = 0;
    if (ui == 1) leave(); else if (ui == 2) pinscreen(3); else if (unlink(PIN_FILE)) { strcpy(msg, "Could not remove it"); wipe(); drawpin(); } else leave();
  } else if (ui == 3) { memcpy(pin1, pin, sizeof pin); msg[0] = 0; pinscreen(4); }
  else if (ui == 4) {
    if (!same(pin, pin1)) { explicit_bzero(pin1, sizeof pin1); strcpy(msg, "They did not match. Try again"); pinscreen(3); return; }
    if (storepin()) { strcpy(msg, "Could not save the PIN"); pinscreen(3); return; }
    setfails(0); leave();
  }
}
static void pintap(int x, int y) {
  if (ui == 6) return; /* shutting down */
  int c = (x - 60) / 330, r = (y - 800) / 240; if (x < 60 || y < 800 || c > 2 || r > 4 || (x - 60) % 330 >= 300 || (y - 800) % 240 >= 210) return;
  int i = r * 3 + c; if (i == 13) { pinok(); return; }
  if (i == 9 && ui != 1) { leave(); return; }
  if (i == 11) { if (pinl) pin[--pinl] = 0; } else if (i <= 8 || i == 10) { if (pinl < 8) { pin[pinl++] = i == 10 ? '0' : '1' + i; pin[pinl] = 0; } } else return;
  if (ui == 1 && !cs) pinband(); else drawpin(); /* a digit on the lock screen redraws only the PIN line */
}
static void setpower(int o) {
  if (ui == 6) return;
  last_in = now(); if (o == on) return;
  if (!o) vblock();
  offt = 0; on = o; if (on) { cblank = 0; if (cs && (ui == 0 || ui == 1)) drawcall(1); /* never a stale screen under a call */ ioctl(fbd, FBIOBLANK, FB_BLANK_UNBLANK); status(1); present(); light(bright); if (!ui) vredraw(); vallow(); }
  else { light(0); bannert = 0; if (ui != 1) { if (haspin()) lock(); else if (ui) leave(); else dropt(); } else { wipe(); drawpin(); } present(); ioctl(fbd, FBIOBLANK, FB_BLANK_POWERDOWN); }
}
static int idle(void) { /* sleep timer; returns the longest the poll may wait */
  if (!on || !sleeps[sleepi]) return 5000;
  for (int i = 0; i < 10; i++) if (T[i].down) { last_in = now(); break; }
  if (cs == 1) last_in = now(); /* stays on while a call rings in */
  long left = last_in + sleeps[sleepi] * 1000L - now(); static int dimmed;
  if (left <= 0) { dimmed = 0; setpower(0); return 5000; }
  if (left <= 8000) { if (!dimmed) { light(bright < 20 ? bright : bright / 4 > 10 ? bright / 4 : 10); dimmed = 1; } } else if (dimmed) { light(bright); dimmed = 0; }
  long w = left > 8000 ? left - 8000 : left; return w < 5000 ? (w < 20 ? 20 : (int)w) : 5000;
}
/* ---- Texts frames (altos-tframe.h): altos-texts draws its screens in pixels and hands them over a memfd. They are shown in
   the page area only while Texts is the app on screen: the app page, unlocked, screen on, no call, no photo or picture, and
   Texts (or Contacts) the last app opened from home. Meanwhile no terminal cell is drawn there and a long press selects
   nothing. Touches still reach Texts as before (mouse reports in cells). Only root may connect. ---- */
static int tsrv = -1, tcl = -1, tsel, tgot, th_; static uint8_t *tmem; /* tgot: a frame has come and no TF_HIDE since */
static void redraw(void);
static int twant(void) { return tcl >= 0 && tmem && tsel && !ui && on && page == PG_APP && !cs && !pshow && !vfull && !vshow; } /* Texts' picture belongs on screen */
static int tshown(void) { return twant() && tgot; }
static int tlast = -1; /* what Texts was last told (TF_SHOWN) */
static void tsend(uint32_t type, uint32_t a, uint32_t b, int fd) {
  struct tfmsg m = {TF_MAGIC, type, a, b}; struct iovec io = {&m, sizeof m}; char cb[CMSG_SPACE(sizeof(int))]; struct msghdr h = {.msg_iov = &io, .msg_iovlen = 1};
  if (fd >= 0) { memset(cb, 0, sizeof cb); h.msg_control = cb; h.msg_controllen = sizeof cb; struct cmsghdr *c = CMSG_FIRSTHDR(&h); c->cmsg_level = SOL_SOCKET; c->cmsg_type = SCM_RIGHTS; c->cmsg_len = CMSG_LEN(sizeof(int)); memcpy(CMSG_DATA(c), &fd, sizeof fd); }
  if (tcl >= 0) sendmsg(tcl, &h, MSG_DONTWAIT | MSG_NOSIGNAL); }
static void tblit(void) { /* the frame into the page area, converted to the screen's pixel format */
  int h = KBY - TOPY, n = th_ < h ? th_ : h; uint32_t al = v.transp.length ? 255u << v.transp.offset : 0;
  for (int y = 0; y < h; y++) { uint32_t *d = (uint32_t *)(fb + (size_t)(TOPY + y) * ST);
    if (y >= n) { for (int x = 0; x < W; x++) d[x] = px(20, 20, 19); continue; }
    const uint8_t *q = tmem + (size_t)y * TF_W * 4; for (int x = 0; x < W && x < TF_W; x++) d[x] = (uint32_t)q[4 * x] << v.red.offset | (uint32_t)q[4 * x + 1] << v.green.offset | (uint32_t)q[4 * x + 2] << v.blue.offset | al; }
  dirty = 1; }
static void tgeom(void) { if (tcl >= 0 && tmem) { tsend(TF_GEOM, TOPY, KBY - TOPY, -1); tsend(TF_CELL, (uint32_t)CW | (uint32_t)x0() << 16, CH, -1); } }
static void ttell(void) { int w = twant(); if (tcl >= 0 && tmem && w != tlast) { tlast = w; tsend(TF_SHOWN, w, 0, -1); } } /* after every event */
static void tbg(void) { /* the dimmed wallpaper and its blur, R G B X, sealed read-only */
  wmake(); int ok = wall && wok && wcall && wcblur, m = ok ? memfd_create("altos-tbg", MFD_CLOEXEC | MFD_ALLOW_SEALING) : -1; uint8_t *p = MAP_FAILED;
  if (m >= 0 && !ftruncate(m, TF_BGSIZE)) p = mmap(0, TF_BGSIZE, PROT_READ | PROT_WRITE, MAP_SHARED, m, 0);
  if (p == MAP_FAILED) { if (m >= 0) close(m); tsend(TF_BG, 0, 0, -1); return; }
  for (int k = 0; k < 2; k++) { const uint32_t *a = k ? wcblur : wcall; uint8_t *d = p + k * TF_SIZE;
    for (int y = 0; y < H && y < TF_HMAX; y++) for (int x = 0; x < W && x < TF_W; x++) { uint32_t c = a[(size_t)y * W + x]; uint8_t *o = d + ((size_t)y * TF_W + x) * 4; o[0] = c >> v.red.offset; o[1] = c >> v.green.offset; o[2] = c >> v.blue.offset; o[3] = 255; } }
  munmap(p, TF_BGSIZE); fcntl(m, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL); tsend(TF_BG, 1, 0, m); close(m); }
static void tdrop(void) { int was = tshown(); if (tcl >= 0) close(tcl); tcl = -1; if (tmem) munmap(tmem, TF_SIZE); tmem = 0; tgot = 0; if (was) redraw(); }
static void tinit(void) {
  int s_ = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0); struct sockaddr_un a = {.sun_family = AF_UNIX}; snprintf(a.sun_path, sizeof a.sun_path, "%s", TF_SOCK);
  if (s_ < 0) return; unlink(TF_SOCK); mode_t um = umask(077);
  if (bind(s_, (void *)&a, sizeof a) || chmod(TF_SOCK, 0600) || listen(s_, 2)) { close(s_); s_ = -1; } umask(um); tsrv = s_; }
static void taccept(void) { /* a new Texts replaces an old one */
  int c = accept4(tsrv, 0, 0, SOCK_CLOEXEC | SOCK_NONBLOCK); if (c < 0) return;
  struct ucred u; socklen_t ul = sizeof u; if (getsockopt(c, SOL_SOCKET, SO_PEERCRED, &u, &ul) || u.uid != 0) { close(c); return; }
  tdrop(); tcl = c; tlast = -1; }
static void tread(void) {
  for (int i = 0; i < 16 && tcl >= 0; i++) {
    struct tfmsg m; char cb[CMSG_SPACE(sizeof(int) * 4)]; struct iovec io = {&m, sizeof m}; struct msghdr h = {.msg_iov = &io, .msg_iovlen = 1, .msg_control = cb, .msg_controllen = sizeof cb};
    ssize_t n = recvmsg(tcl, &h, MSG_DONTWAIT | MSG_CMSG_CLOEXEC); int fd = -1;
    if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
    for (struct cmsghdr *c = CMSG_FIRSTHDR(&h); n > 0 && c; c = CMSG_NXTHDR(&h, c)) if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS)
      for (size_t k = 0; k < (c->cmsg_len - CMSG_LEN(0)) / sizeof(int); k++) { int f; memcpy(&f, CMSG_DATA(c) + k * sizeof(int), sizeof f); if (fd < 0) fd = f; else close(f); }
    if (n != sizeof m || m.magic != TF_MAGIC || (h.msg_flags & (MSG_TRUNC | MSG_CTRUNC))) { if (fd >= 0) close(fd); tdrop(); return; }
    if (m.type == TF_HELLO && !tmem && fd >= 0) {
      struct stat st; int seals = fcntl(fd, F_GET_SEALS); uint8_t *p = MAP_FAILED;
      if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size == (off_t)TF_SIZE && seals >= 0 && (seals & (F_SEAL_SHRINK | F_SEAL_GROW)) == (F_SEAL_SHRINK | F_SEAL_GROW))
        p = mmap(0, TF_SIZE, PROT_READ, MAP_SHARED, fd, 0);
      close(fd); if (p == MAP_FAILED) { tdrop(); return; }
      tmem = p; tlast = -1; tgeom(); tbg(); ttell(); continue; }
    if (fd >= 0) close(fd);
    if (!tmem) { tdrop(); return; } /* nothing but HELLO first */
    if (m.type == TF_FRAME) { th_ = m.a > TF_HMAX ? TF_HMAX : m.a; int was = tshown(); tgot = 1;
      if (tshown()) { if (!was) { bgfill(0, TOPY, W, KBY - TOPY); } tblit(); drawkb(); }
      tsend(TF_DONE, 0, 0, -1); continue; }
    if (m.type == TF_HIDE) { int was = tshown(); tgot = 0; if (was) redraw(); continue; }
    tdrop(); return;
  }
}
/* ---- photos: altos-texts decodes a picture message in a jail (altos-photo, uid 5003) and renames the result to
   PHOTO_DIR/PHOTO_NAME: "AP01", width, height (uint32, little endian), then RGBX rows. It is shown only on the app page,
   unlocked, screen on, no call, and only if it arrives while that is so. Any tap below the bar closes it; anything that
   hides the video (lock, screen off, home, a call) drops it. The file is root's, read once and removed. ---- */
static int pino = -1; static uint32_t *pimg; static int pw_, ph_;
static void pdrop(void) { free(pimg); pimg = 0; pshow = 0; }
static void pdraw(void) {
  if (!pshow || ui || !on || page != PG_APP || cs) return;
  rect(0, TOPY - 6, W, H - TOPY + 6, 0, 0, 0); status(1);
  int ax = (W - pw_) / 2, ay = TOPY + (H - TOPY - 70 - ph_) / 2; if (ay < TOPY) ay = TOPY; uint32_t al = v.transp.length ? 255u << v.transp.offset : 0;
  for (int y = 0; y < ph_ && ay + y < H; y++) { uint32_t *d = (uint32_t *)(fb + (size_t)(ay + y) * ST) + ax; const uint8_t *q = (const uint8_t *)(pimg + (size_t)y * pw_);
    for (int x = 0; x < pw_; x++) d[x] = px(q[4 * x], q[4 * x + 1], q[4 * x + 2]) | al; }
  utext("Tap to close", W / 2, H - 40, 30, 154, 149, 138, 0, 0, 0, 0); dirty = 1;
}
static void phclose(void) { pdrop(); redraw(); vallow(); }
static void pload(void) {
  int d = open(PHOTO_DIR "/" PHOTO_NAME, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK); struct stat st; uint32_t h[3]; uint32_t *img = 0;
  if (d < 0) return;
  unlink(PHOTO_DIR "/" PHOTO_NAME);
  if (fstat(d, &st) || !S_ISREG(st.st_mode) || st.st_uid != 0 || (st.st_mode & 077) || read(d, h, 12) != 12 || memcmp(h, "AP01", 4)) goto out;
  if (h[1] < 1 || h[1] > (uint32_t)W || h[2] < 1 || h[2] > (uint32_t)(H - TOPY - 70) || st.st_size != 12 + (off_t)h[1] * h[2] * 4) goto out;
  if (ui || !on || page != PG_APP || cs) goto out; /* only while the app page is really on screen */
  size_t n = (size_t)h[1] * h[2] * 4; if (!(img = malloc(n))) goto out;
  for (size_t k = 0; k < n;) { ssize_t r = read(d, (uint8_t *)img + k, n - k); if (r <= 0) goto out; k += r; }
  pdrop(); vblock(); pimg = img; img = 0; pw_ = h[1]; ph_ = h[2]; pshow = 1; dropt(); pdraw();
out: free(img); close(d);
}
static void uload(int alert);
static void pnotify(void) { /* bounded: one read of events, then at most one load */
  char b[4096] __attribute__((aligned(8))); ssize_t n = read(pino, b, sizeof b); int hit = 0;
  int uhit = 0;
  for (ssize_t i = 0; n > 0 && i + (ssize_t)sizeof(struct inotify_event) <= n;) { struct inotify_event *e = (void *)(b + i);
    if (e->len && !strcmp(e->name, PHOTO_NAME)) hit = 1; if (e->len && !strcmp(e->name, UNREAD_NAME)) uhit = 1; i += sizeof *e + e->len; }
  if (hit) pload();
  if (uhit) uload(1);
}
static void corners(int x, int y, int s, int in, int r, int g, int b) { /* four corner marks in an s x s box: out = full screen, in = leave it */
  int a = s / 3, t = 5;
  for (int i = 0; i < 4; i++) { int cx = i & 1 ? x + s : x, cy = i & 2 ? y + s : y, dx = i & 1 ? -1 : 1, dy = i & 2 ? -1 : 1;
    if (in) { cx += dx * a; cy += dy * a; dx = -dx; dy = -dy; }
    rect(dx > 0 ? cx : cx - a, dy > 0 ? cy : cy - t, a, t, r, g, b); rect(dx > 0 ? cx : cx - t, dy > 0 ? cy : cy - a, t, a, r, g, b); }
}
/* the leave-full-screen mark: the phone's top right corner, the viewer's top left, in the black bar */
static void vexiticon(void) { int y = (H - VHF) / 2 - 60; if (y < 0) y = 0; rect(W - 110, y, 110, 60, 0, 0, 0); corners(W - 82, y + 8, 44, 1, 200, 196, 186); }
static void vsend(uint32_t type, uint32_t a) { struct vmsg m = {VMAGIC, type, a, vepoch}; if (vsock >= 0) send(vsock, &m, sizeof m, MSG_DONTWAIT | MSG_NOSIGNAL); }
static void vredraw(void) { if (ui || !on || page != PG_APP || cs || pshow || vfull) return; rect(0, TOPY - 6, W, VH + 12, 20, 20, 19); status(1); VTermRect r = {0, ROWS, 0, COLS}; vterm_screen_flush_damage(vs); damage(r, 0); barpaint(); }
static void vdrain(void) { char b[64]; for (int i = 0; i < 256 && vsock >= 0 && recv(vsock, b, sizeof b, MSG_DONTWAIT | MSG_TRUNC) > 0; i++); }
static int vnormal(void) { /* leave full screen; 1 if it was on. The caller redraws. Old frames carry an old epoch. */
  if (!vfull) return 0; vfull = 0; if (vsock >= 0) { vepoch++; vsend(V_MODE, 0); } return 1; }
static void vhide(void) { if (vnormal()) { vshow = 0; vdrain(); if (!ui && on && !cs && page == PG_APP) redraw(); vallow(); return; } if (vshow) { vshow = 0; vredraw(); } }
/* Called whenever the picture must vanish (lock, screen off, power off). Old frames carry an old epoch and are dropped. */
static void vblock(void) { pdrop(); if (vsock < 0) { vfull = 0; return; } vnormal(); vshow = 0; vepoch++; vsend(V_PAUSE, 0); vdrain(); }
static void vallow(void) { if (vmay()) vsend(V_EPOCH, 0); }
static void vend(void) {
  if (vsock < 0) return;
  int wf = vnormal(); vsend(V_STOP, 0); close(vsock); vsock = -1; vepoch++; if (vmem) munmap(vmem, VFRAME * VSLOTS); vmem = 0;
  if (vpid > 0) { kill(-vpid, SIGTERM); for (int i = 0; i < 10 && waitpid(vpid, 0, WNOHANG) == 0; i++) usleep(20000); if (waitpid(vpid, 0, WNOHANG) == 0) { kill(-vpid, SIGKILL); waitpid(vpid, 0, 0); } }
  vpid = 0; vhide(); if (!ui && page == PG_HOME) drawitem(A_TUBE, 0);
  if (wf && !ui && on && !cs && page == PG_APP) redraw();
}
/* Make the channel. Returns the player's two descriptors; both sides are close-on-exec and the memory cannot be resized. */
static int vopen(int *psock, int *pmem) {
  int sv[2]; if (vsock >= 0 || socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, sv)) return -1;
  int m = memfd_create("altos-video", MFD_CLOEXEC | MFD_ALLOW_SEALING);
  if (m < 0 || ftruncate(m, VFRAME * VSLOTS) || fcntl(m, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_SEAL)) { close(sv[0]); close(sv[1]); if (m >= 0) close(m); return -1; }
  vmem = mmap(0, VFRAME * VSLOTS, PROT_READ, MAP_SHARED, m, 0);
  if (vmem == MAP_FAILED) { vmem = 0; close(sv[0]); close(sv[1]); close(m); return -1; }
  vsock = sv[0]; *psock = sv[1]; *pmem = m; vepoch++; vrate = 0; vsec = 0; vhot = 0; return 0;
}
static void vstart(void) {
  int s, m; if (vopen(&s, &m)) return;
  pid_t p = fork();
  if (!p) { /* only 0-4 survive: std streams, the socket, the memory */
    setpgid(0, 0); int n = open("/dev/null", O_RDWR); s = fcntl(s, F_DUPFD, 20); m = fcntl(m, F_DUPFD, 20);
    dup2(n, 0); dup2(n, 1); dup2(n, 2); dup2(s, 3); dup2(m, 4); for (int i = 5; i < 1024; i++) close(i);
    fcntl(3, F_SETFD, 0); fcntl(4, F_SETFD, 0); signal(SIGPIPE, SIG_DFL); execl(VIDEO_CMD, "altos-video", (char *)0); _exit(127); }
  close(s); close(m); if (p < 0) { vend(); return; } setpgid(p, p); vpid = p; vsend(V_VOLUME, vol * 100 / 15); vallow();
}
static void vframe(uint32_t slot) {
  const uint32_t *f = (const uint32_t *)(vmem + VFRAME * slot); uint32_t al = v.transp.length ? 255u << v.transp.offset : 0;
  if (vfull) { int y0 = (H - VHF) / 2; if (y0 < 0) y0 = 0; /* the player turned it; black bars above and below */
    for (int y = 0; y < VHF && y0 + y < H; y++) { uint32_t *d = (uint32_t *)(fb + (size_t)(y0 + y) * ST); const uint32_t *q = f + (size_t)y * VW; for (int x = 0; x < VW && x < W; x++) d[x] = (q[x] & 0xffffff) | al; }
    vexiticon(); dirty = 1; return; }
  for (int y = 0; y < VH; y++) { uint32_t *d = (uint32_t *)(fb + (size_t)(TOPY + y) * ST); const uint32_t *q = f + (size_t)y * VW; for (int x = 0; x < VW && x < W; x++) d[x] = (q[x] & 0xffffff) | al; }
  rect(W - 84, TOPY, 84, 60, 20, 20, 19); text("X", W - 52, TOPY + 10, 240, 238, 230);
  rect(0, TOPY, 84, 60, 20, 20, 19); corners(24, TOPY + 12, 36, 0, 240, 238, 230); dirty = 1; /* full screen */
}
static void vsetfull(int f) { /* full screen: the picture turned clockwise over the whole screen (hold the phone with its top to the left) */
  if (f == vfull || vsock < 0 || !vshow || ui || cs || !on || page != PG_APP || pshow) return;
  if (f) { vfull = 1; vepoch++; vsend(V_MODE, 1); vdrain(); dropt(); rect(0, 0, W, H, 0, 0, 0); vexiticon(); dirty = 1; }
  else { vnormal(); vdrain(); redraw(); }
  vallow();
}
static void vread(void) { /* bounded work per call; any message that is not exactly right ends the player */
  struct vmsg m; int drawn = 0;
  for (int i = 0; i < 8 && vsock >= 0; i++) {
    ssize_t n = recv(vsock, &m, sizeof m, MSG_DONTWAIT | MSG_TRUNC);
    if (n < 0) { if (errno != EAGAIN && errno != EINTR) vend(); return; }
    if (n != sizeof m || m.magic != VMAGIC) { vend(); return; }
    long t = now() / 1000; if (t != vsec) { vsec = t; vrate = 0; } if (++vrate > 240) { vend(); return; }
    if (m.type == V_HIDE) vhide();
    else if (m.type == V_FRAME) { if (m.a >= VSLOTS) { vend(); return; }
      if (vmay() && m.epoch == vepoch && !vhot && !drawn) { if (!vshow) { vshow = 1; } vframe(m.a); drawn = 1; }
      vsend(V_RELEASE, m.a); }
    else { vend(); return; }
  }
}
static int vhit(int x, int y) { (void)x; return vshow && y >= TOPY && y < TOPY + VH && y < KBY; }
/* Volume buttons: work whenever the screen is on, locked or not (like any phone); the bar is drawn only when unlocked. */
static void volbar(void) {
  rect(0, 0, W, TOPY - 6, 38, 37, 35); text("Volume", 14, 11, 200, 196, 186);
  for (int i = 0; i < 15; i++) rect(180 + i * 44, 18, 36, 22, i < vol ? ACR : 70, i < vol ? ACG : 68, i < vol ? ACB : 64);
  char b[16]; snprintf(b, 16, vol ? "%d/15" : "muted", vol); text(b, 180 + 15 * 44 + 16, 11, 200, 196, 186); dirty = 1;
}
/* ---- Spotify: ncspot runs jailed (os/altos-spotify) and takes one command per line on a Unix socket; on connect it first
   sends one status line. We check the socket's owner is the music user, read at most one status line (bounded wait) and
   send at most one short command. Nothing it sends is shown or kept. ---- */
static long msync_until, msync_next; static int mcall; /* mcall: we paused the music for a call */
enum { M_ALWAYS, M_IFPLAYING, M_IFPAUSED };
static int mtalk(const char *cmd, int when) { /* returns -1 if not reachable, else 1 if it was playing, 0 if not */
  int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0), st = -1; if (s < 0) return -1;
  struct sockaddr_un a = {.sun_family = AF_UNIX}; snprintf(a.sun_path, sizeof a.sun_path, "%s", MUSIC_SOCK);
  struct ucred c; socklen_t cl = sizeof c; char b[1024]; size_t n = 0;
  if (connect(s, (void *)&a, sizeof a) || getsockopt(s, SOL_SOCKET, SO_PEERCRED, &c, &cl) || cl != sizeof c || c.uid != (uid_t)(MUSIC_UID)) goto out;
  for (long end = now() + 100; n < sizeof b - 1 && !memchr(b, '\n', n);) { /* the status line, waiting at most 100 ms */
    int left = (int)(end - now()); struct pollfd p = {s, POLLIN, 0}; if (left <= 0 || poll(&p, 1, left) <= 0) break;
    ssize_t k = recv(s, b + n, sizeof b - 1 - n, MSG_DONTWAIT); if (k <= 0) break; n += k; }
  b[n] = 0; { char *e = memchr(b, '\n', n); if (e) *e = 0; }
  st = strstr(b, "{\"mode\":{\"Playing\"") == b;
  int paused = strstr(b, "{\"mode\":{\"Paused\"") == b;
  if (cmd && (when == M_ALWAYS || (when == M_IFPLAYING && st) || (when == M_IFPAUSED && paused))) send(s, cmd, strlen(cmd), MSG_DONTWAIT | MSG_NOSIGNAL);
out: close(s); return st;
}
static int mvol(void) { char b[48]; snprintf(b, sizeof b, "voldown 100\nvolup %d\n", vol * 100 / 15); return mtalk(b, M_ALWAYS); }
static void mtick(void) { /* after opening Spotify, give it our volume as soon as it listens (it starts at its own level) */
  if (!msync_until || now() < msync_next) return; msync_next = now() + 1000;
  if (mvol() >= 0 || now() > msync_until) msync_until = 0;
}
static void phsend(const char *m);
static void volkey(int up) {
  if (ui == 6 || !on) return;
  if (cs == 1) { phsend("SILENCE"); last_in = now(); return; } /* a call ringing in: the buttons silence it */
  int n = vol + (up ? 1 : -1); if (n < 0) n = 0; if (n > 15) n = 15;
  if (n != vol) { vol = n; saveui(); vsend(V_VOLUME, vol * 100 / 15); mvol(); }
  last_in = now(); if (!ui) { volshow = now() + 1500; volbar(); }
}
static void voltick(void) { if (volshow && now() > volshow) { volshow = 0; if (!ui && on) status(1); } }
static void vheat(int hot) { if (vsock < 0) return; if (hot >= 57 && !vhot) { vhot = 1; vsend(V_PAUSE, 0); } else if (hot >= 0 && hot < 47) vhot = 0; }
static void poweroff_tap(void) { /* two separate taps, 0.4 to 4 s apart */
  long d = now() - offt; if (offt && d < 400) return;
  if (!offt || d > 4000) { offt = now(); drawitem(page == PG_HOME ? A_OFF : S_OFF, 0); return; }
  offt = 0; saveui(); dropt(); vblock(); vend(); ui = 6; rect(0, 0, W, H, 20, 20, 19); logo(W / 2 - logow(380) / 2, H / 2 - 520, 380); ctext("Powering off...", H / 2, 48, 234, 230, 222); present(); POWEROFF();
}
static void offtick(void) { if (offt && now() - offt > 4000) { offt = 0; if (!ui) drawitem(page == PG_HOME ? A_OFF : S_OFF, 0); } }
__attribute__((unused)) static void spawn(const char *cmd) { /* run a command that outlives nothing of ours: no shared descriptors, no zombie */
  pid_t p = fork(); if (p < 0) return; if (p) { waitpid(p, 0, 0); return; }
  if (fork()) _exit(0);
  setsid(); int n = open("/dev/null", O_RDWR); if (n >= 0) { dup2(n, 0); dup2(n, 1); dup2(n, 2); } for (int i = 3; i < 256; i++) close(i);
  signal(SIGPIPE, SIG_DFL); execl("/bin/sh", "sh", "-c", cmd, (char *)0); _exit(127);
}
/* ---- home screen and settings. Drawn and handled only while unlocked (ui == 0); every action happens on release. ---- */
#define WIFI_CMD "exec tmux new-window -S -n wifi 'wifi-connect; echo; echo Done. Tap Home at the top left.; read x'"
static const char *tname[] = {"Claude", "Phone", "Texts", "YouTube", "Maps", "Terminal", "Cheat sheet", "Settings"};
static int box(int pg, int i, int *x, int *y, int *w, int *h) {
  if (pg == PG_CHEAT || pg == PG_MAPS) return 0; /* no items: the cheat sheet scrolls; Maps has its own buttons (altos-maps.h) */
  if (pg == PG_HOME) { if (i < NT) { *x = 60 + i % 2 * 500; *y = 590 + i / 2 * 305; *w = 460; *h = 280; }
    else { *x = 60 + (i - NT) * 500; *y = 1880; *w = 460; *h = 160; } return i >= 0 && i < A_N; }
  if (pg == PG_PHONE) {
    if (i < 12) { *x = 90 + i % 3 * 310; *y = 790 + i / 3 * 230; *w = 280; *h = 200; return 1; }
    if (i == P_DEL) { *x = W - 200; *y = 180; *w = 160; *h = 120; return 1; }
    if (i == P_CALL) { *x = W / 2 - 220; *y = 1760; *w = 440; *h = 170; return 1; }
    if (i == P_CONT) { *x = 40; *y = 180; *w = 160; *h = 120; return 1; }
    *x = 60; *y = 420 + (i - P_REC) * 115; *w = W - 120; *h = 105; return i >= P_REC && i < P_N; }
  if (i == S_OFF) { *x = 60; *y = 1880; *w = W - 120; *h = 160; return 1; }
  *x = 0; *y = 230 + i * 160; *w = W; *h = 160; return i >= 0 && i < S_N;
}
static int itemat(int x, int y) {
  int n = page == PG_HOME ? A_N : page == PG_PHONE ? P_N : page == PG_CHEAT || page == PG_MAPS ? 0 : S_OFF + 1;
  for (int i = 0; i < n; i++) { int bx, by, bw, bh; if (box(page, i, &bx, &by, &bw, &bh) && x >= bx && x < bx + bw && y >= by && y < by + bh) return i; }
  return -1;
}
static int wifiup(void) { char w[16]; rdstr("/sys/class/net/wlan0/operstate", w, 16); return !strcmp(w, "up"); }
static void homeclock(void) {
  static const char *dn[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
  static const char *mn[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
  if (ui || cs || page != PG_HOME) return;
  time_t t = time(0); struct tm tm; localtime_r(&t, &tm); char a[16], b[48]; lastmin = tm.tm_min;
  if (t < 1700000000) { strcpy(a, "--:--"); strcpy(b, "Waiting for the time"); }
  else { hm12(a, &tm); snprintf(b, 48, "%s %d %s", dn[tm.tm_wday % 7], tm.tm_mday, mn[tm.tm_mon % 12]); }
  bgfill(0, TOPY - 6, W, 566 - TOPY);
  bigclock(a, 200, 250); itext(b, W / 2, 390, 42, IF_REG, 244, 241, 250, 200, 0);
  if (tunread || pmissed) { /* what came in, as a small frosted chip: who and how many, never what */
    char c[64] = ""; if (tunread) snprintf(c, 32, "%d new text%s", tunread, tunread > 1 ? "s" : "");
    if (pmissed) snprintf(c + strlen(c), 32, "%s%d missed call%s", tunread ? " \xc2\xb7 " : "", pmissed, pmissed > 1 ? "s" : "");
    int tw = itextw(c, 32, IF_REG), w = tw + 36 + 16 + 20 + 36, x = W / 2 - w / 2, y = 448, h = 72;
    glassbox(x, y, w, h, h / 2, 20, 28); rrfill(x + 36, y + h / 2 - 8, 16, 16, 8, 255, 138, 138, 256);
    itext(c, x + 36 + 16 + 20, y + h / 2, 32, IF_REG, 244, 241, 250, 236, 1); }
  dirty = 1;
}
/* Home tile icons (AltOS 2.0): a white line icon on a rounded, coloured badge (tools/mkicons.py, os/icons/). */
static const int ticon[NT] = {IC_CLAUDE, IC_PHONE, IC_TEXTS, IC_TUBE, IC_MAPS, IC_TERM, -1, IC_SET};
static const unsigned char tbadge[NT][6] = {{0, 0, 0, 0, 0, 0}, {95, 209, 139, 46, 158, 94}, {111, 178, 255, 58, 115, 217}, {255, 122, 107, 216, 57, 43},
  {79, 209, 197, 31, 148, 136}, {75, 79, 92, 36, 38, 46}, {246, 195, 107, 217, 145, 43}, {154, 163, 181, 92, 100, 120}}; /* top and bottom colours */
#define BADGE 116
static void icon(int i, int cx, int cy) { /* the badge centred on (cx, cy) */
  int x = cx - BADGE / 2, y = cy - BADGE / 2; const unsigned char *c = tbadge[i];
  rrfill(x, y + 8, BADGE, BADGE, 36, 0, 0, 0, 40); /* its shadow */
  if (i == A_CLAUDE) rrfill(x, y, BADGE, BADGE, 36, 255, 255, 255, 46); else rrgrad(x, y, BADGE, BADGE, 36, c[0], c[1], c[2], c[3], c[4], c[5], 256);
  rrstroke(x, y, BADGE, BADGE, 36, 2, 255, 255, 255, 80, 0);
  if (i == A_CHEAT) { int h = 96; logotint(cx - logow(h) / 2, cy - h / 2, h, 255, 255, 255); return; } /* the AltOS logo, white like the other icons */
  giconc(ticon[i], cx, cy, 255, 255, 255, 256);
}
static void pill(int x, int y, int w, int h, int ic, const char *s, int down, int armed, int red) { /* the Lock and Power off buttons */
  int ph = 122, py = y + (h - ph) / 2;
  if (armed) { rrfill(x, py, w, ph, ph / 2, 196, 58, 48, 256); rrstroke(x, py, w, ph, ph / 2, 3, 255, 255, 255, 70, 30); }
  else glassbox(x, py, w, ph, ph / 2, down ? 48 : 20, 32);
  int fr = red && !armed ? 255 : 244, fg = red && !armed ? 154 : 241, fb_ = red && !armed ? 154 : 250, tw = itextw(s, 36, IF_MED), iw = armed ? 0 : 46 + 20, sx = x + w / 2 - (tw + iw) / 2;
  if (!armed) giconc(ic, sx + 23, py + ph / 2, fr, fg, fb_, 256);
  itext(s, sx + iw, py + ph / 2, 36, IF_MED, fr, fg, fb_, 256, 1);
}
static const char *sleepname(void) { static char b[16]; int q = sleeps[sleepi]; if (!q) return "Never"; snprintf(b, 16, q < 60 ? "%d sec" : "%d min", q < 60 ? q : q / 60); return b; }
#define SLX 460
static void drawphitem(int i, int down);
static void drawitem(int i, int down) {
  int x, y, w, h; if (ui || cs || page == PG_APP || page == PG_CHEAT || page == PG_MAPS || !box(page, i, &x, &y, &w, &h)) return;
  if (page == PG_PHONE) { drawphitem(i, down); return; }
  bgfill(x, y, w, h); dirty = 1;
  if ((page == PG_HOME && i == A_OFF) || (page == PG_SET && i == S_OFF) || (page == PG_HOME && i == A_LOCK)) { /* buttons */
    int off = i != A_LOCK || page != PG_HOME, armed = off && offt, r = armed ? 150 : down ? 72 : 46, g = armed ? 52 : down ? 70 : 45, b = armed ? 40 : down ? 66 : 42;
    const char *s = !off ? (haspin() ? "Lock" : "Screen off") : !armed ? "Power off" : plugged() ? "Tap again (may restart)" : "Tap again to power off";
    (void)r; (void)g; (void)b; pill(x, y, w, h, off ? IC_POWER : IC_LOCK, s, down, armed, off); return; }
  if (page == PG_HOME) { /* a frosted tile (Claude's is purple glass): badge, name, and a corner note */
    int c = i == A_CLAUDE, R = 56;
    if (c) { struct gpaint p = glass(0, 0, 0, 0); p.r0 = 167; p.g0 = 132; p.b0 = 236; p.r1 = 118; p.g1 = 82; p.b1 = 196; p.a0 = p.a1 = down ? 196 : 236; rrpaint(x, y, w, h, R, &p);
      rrstroke(x, y, w, h, R, 3, 255, 255, 255, 96, 40); }
    else glassbox(x, y, w, h, R, down ? 52 : 20, 34);
    icon(i, x + w / 2, y + 108);
    itext(tname[i], x + w / 2, y + 220, 40, IF_MED, 244, 241, 250, 256, 0);
    if (i == A_TEXTS && tunread) { char n[8]; snprintf(n, 8, tunread > 99 ? "99+" : "%d", tunread); int bw = itextw(n, 30, IF_SEMI) + 30; if (bw < 54) bw = 54;
      rrfill(x + w - 26 - bw, y + 24, bw, 54, 27, 255, 107, 107, 256); itext(n, x + w - 26 - bw / 2, y + 51, 30, IF_SEMI, 255, 255, 255, 256, 0); }
    if (i == A_PHONE && pmissed) { char n[24]; snprintf(n, 24, "%d missed", pmissed); itext(n, x + w - 34, y + 46, 30, IF_SEMI, 255, 176, 176, 256, 2); }
    if (i == A_TUBE && vsock >= 0) itext("Open", x + w - 34, y + 46, 30, IF_MED, 244, 241, 250, 170, 2);
    return; }
  int bg = down ? 38 : 20, cy = y + h / 2, has = haspin(); char val[32] = "";
  rect(x, y, w, h - 1, bg, bg, bg - 1); rect(60, y + h - 1, W - 120, 1, 58, 57, 54);
  static const char *nm[] = {"Brightness", "Wallpaper", "Screen off after", "Sound", "Keyboard", "Extra keys row", 0, 0, "Remove PIN", "Wi-Fi"};
  static const char *sn[] = {"Ring", "Vibrate", "Silent"};
  const char *n = i == S_LOCK ? (has ? "Lock now" : "Screen off now") : i == S_PIN ? (has ? "Change PIN" : "Set PIN") : nm[i];
  if (i == S_WALL) strcpy(val, wallname[wall]); else if (i == S_SOUND) strcpy(val, sn[sound]); else if (i == S_SLEEP) strcpy(val, sleepname()); else if (i == S_KBD) strcpy(val, kbmode ? "Terminal" : "Phone"); else if (i == S_EXTRA) strcpy(val, extras ? "On" : "Off");
  else if (i == S_NOPIN && !has) strcpy(val, "No PIN set"); else if (i == S_WIFI) strcpy(val, wifiup() ? "Connected  \xe2\x80\xba" : "Not connected  \xe2\x80\xba");
  int dim = i == S_NOPIN && !has; utext(n, 60, cy, 38, dim ? 110 : 234, dim ? 108 : 230, dim ? 102 : 222, bg, bg, bg - 1, 1);
  if (i == S_BRIGHT) { int tw = W - 80 - SLX, kx = SLX + (bright - 10) * tw / 245; rrectr(SLX, cy - 6, tw, 12, 6, 58, 57, 54); rrectr(SLX, cy - 6, kx - SLX + 6, 12, 6, ACR, ACG, ACB); rrectr(kx - 24, cy - 24, 48, 48, 24, 240, 238, 230); }
  else utext(val, W - 60, cy, 34, 165, 160, 150, bg, bg, bg - 1, 2);
}
/* contacts (see contacts.h), read again whenever the file changes */
static struct contact ctc[CT_MAX]; static int nct; static struct timespec ctm_; static ino_t cti_; static off_t ctz_ = -1;
static const char *cname(const char *num) {
  struct stat st; if (stat(CONTACTS_FILE, &st)) { nct = 0; ctz_ = -1; }
  else if (st.st_size != ctz_ || st.st_ino != cti_ || st.st_mtim.tv_sec != ctm_.tv_sec || st.st_mtim.tv_nsec != ctm_.tv_nsec) { ctz_ = st.st_size; cti_ = st.st_ino; ctm_ = st.st_mtim; nct = ct_load(ctc, CT_MAX); }
  return ct_find(ctc, nct, num);
}
/* ---- phone: dialer page and call screens. altos-phoned does the calling; this only draws and sends commands. ---- */
static const char *emerg[] = {"911", "112", "999", "000", "08", "110", "118", "119", "100", "101", "102", "103", "933", "988", "311", "211", "411", "611", "811", 0};
static int isemerg(const char *n) { const char *d = n + (*n == '+'); for (int i = 0; emerg[i]; i++) if (!strcmp(d, emerg[i]) || (strlen(d) == strlen(emerg[i]) + 1 && d[0] == '1' && !strcmp(d + 1, emerg[i]))) return 1; return 0; }
static int dialable(const char *n) { /* the same rule altos-phoned enforces */
  const char *d = n + (*n == '+'); size_t l = strlen(d); if (l < 10 || l > 15) return 0;
  for (size_t i = 0; i < l; i++) if (d[i] < '0' || d[i] > '9') return 0;
  for (int i = 0; emerg[i]; i++) { size_t e = strlen(emerg[i]); if (l <= e + 1 && !strcmp(d + l - e, emerg[i])) return 0; }
  return 1;
}
static char dnum[20], pmsg[100]; static long pmsg_t;
static void phsend(const char *m) { if (phfd >= 0) send(phfd, m, strlen(m), MSG_DONTWAIT | MSG_NOSIGNAL); }
struct recent { char num[24], what[24]; };
static int recents(struct recent *r, int max) { /* the last calls from the call log, newest first */
  char b[4096]; int d = open(CALL_LOG, O_RDONLY | O_CLOEXEC), n = 0, k = 0; if (d < 0) return 0;
  off_t z = lseek(d, 0, SEEK_END); if (z > (off_t)sizeof b - 1) lseek(d, z - (off_t)(sizeof b - 1), SEEK_SET); else lseek(d, 0, SEEK_SET);
  n = read(d, b, sizeof b - 1); close(d); if (n <= 0) return 0; b[n] = 0;
  for (char *e = b + n; e > b && k < max;) {
    char *l = e - 1; while (l > b && l[-1] != '\n') l--; char line[160]; int ll = e - l; if (ll > 159) ll = 159; memcpy(line, l, ll); line[ll] = 0; e = l > b ? l - 1 : b;
    long t, sec; char dir[8], num[32]; int ans;
    if (sscanf(line, "%ld %7s %d %ld %31s", &t, dir, &ans, &sec, num) != 5) continue;
    int ok = 1; for (char *c = num; *c; c++) if (!((*c >= '0' && *c <= '9') || *c == '+' || *c == '*' || *c == '#')) ok = 0;
    if (!ok || strlen(num) > 20) continue;
    strcpy(r[k].num, num); snprintf(r[k].what, 24, !strcmp(dir, "in") ? (ans ? "Incoming" : "Missed") : "Outgoing"); k++;
  }
  return k;
}
static void initials(const char *nm_, char *o), dialkey(int cx, int cy, int i, int down);
static void drawphitem(int i, int down) { /* the dialer (AltOS 2.0 look; the touch areas are the old ones) */
  int x, y, w, h; if (!box(PG_PHONE, i, &x, &y, &w, &h)) return;
  bgfill(x, y, w, h); dirty = 1;
  if (i < 12) { dialkey(x + w / 2, y + h / 2, i, down); return; }
  if (i == P_DEL) { if (dnum[0]) giconc(IC_DEL, x + w / 2, y + h / 2, down ? 201 : 244, down ? 182 : 241, down ? 242 : 250, 236); return; }
  if (i == P_CALL) { int k = down ? 200 : 256, ph = 168, py = y + (h - ph) / 2; rrfill(x, py + 14, w, ph, ph / 2, 0, 0, 0, 56);
    rrgrad(x, py, w, ph, ph / 2, 95 * k >> 8, 209 * k >> 8, 139 * k >> 8, 46 * k >> 8, 158 * k >> 8, 94 * k >> 8, 256); rrstroke(x, py, w, ph, ph / 2, 3, 255, 255, 255, 64, 0);
    int tw = itextw("Call", 46, IF_SEMI), sx = x + w / 2 - (tw + 62 + 20) / 2; giconc(IC_PHONE, sx + 31, py + ph / 2, 255, 255, 255, 256); itext("Call", sx + 82, py + ph / 2, 46, IF_SEMI, 255, 255, 255, 256, 1); return; }
  if (i == P_CONT) { glassbox(x, y, w, h, h / 2, down ? 60 : 24, 36); giconc(IC_CONT, x + w / 2, y + h / 2, 244, 241, 250, 256); return; }
  struct recent rc[3]; int n = recents(rc, 3); if (i - P_REC >= n) return;
  struct recent *e = &rc[i - P_REC]; int miss = !strcmp(e->what, "Missed"); const char *nm_ = cname(e->num); char in[4]; initials(nm_ ? nm_ : "", in);
  glassbox(x, y, w, h, 40, down ? 56 : 20, 30);
  int ax = x + 22, ay = y + (h - 72) / 2; if (miss) rrgrad(ax, ay, 72, 72, 36, 255, 122, 107, 216, 57, 43, 256); else rrgrad(ax, ay, 72, 72, 36, 154, 163, 181, 92, 100, 120, 256);
  itext(in, ax + 36, ay + 36, 28, IF_SEMI, 255, 255, 255, 256, 0);
  itext(nm_ ? nm_ : e->num, ax + 100, y + h / 2, 38, IF_MED, miss ? 255 : 244, miss ? 176 : 241, miss ? 176 : 250, 256, 1);
  itext(e->what, x + w - 28, y + h / 2, 30, IF_REG, miss ? 255 : 244, miss ? 176 : 241, miss ? 176 : 250, miss ? 256 : 168, 2);
}
static void drawnumber(void) {
  bgfill(210, 160, W - 420, 250); const char *nm_ = dnum[0] ? cname(dnum) : 0;
  if (dnum[0]) { int sz = 84; while (sz > 40 && itextw(dnum, sz, IF_LIGHT) > W - 440) sz -= 4; itext(dnum, W / 2, 238, sz, IF_LIGHT, 244, 241, 250, 256, 0); }
  else itext("Enter a number", W / 2, 238, 40, IF_REG, 244, 241, 250, 120, 0);
  if (nm_) { int sz = 36; while (sz > 24 && itextw(nm_, sz, IF_MED) > W - 440) sz -= 2; itext(nm_, W / 2, 322, sz, IF_MED, 201, 182, 242, 256, 0); }
  if (pmsg[0]) { int sz = 28; while (sz > 18 && itextw(pmsg, sz, IF_REG) > W - 440) sz -= 2; itext(pmsg, W / 2, 384, sz, IF_REG, 255, 176, 176, 256, 0); }
  drawphitem(P_DEL, 0); dirty = 1;
}
static void phact(int i) { /* a released tap on the phone page */
  if (i < 12) { size_t l = strlen(dnum); if (l < sizeof dnum - 1) { dnum[l] = "123456789*0#"[i]; dnum[l + 1] = 0; } pmsg[0] = 0; drawphitem(i, 0); drawnumber(); return; }
  if (i == P_DEL) { size_t l = strlen(dnum); if (l) dnum[l - 1] = 0; pmsg[0] = 0; drawnumber(); return; }
  if (i == P_CONT) { drawphitem(i, 0); tsel = 1; setpage(PG_APP); OPEN_CONTACTS(); return; }
  if (i == P_CALL) {
    if (isemerg(dnum)) strcpy(pmsg, "AltOS can't call emergency numbers yet. Use another phone.");
    else if (!dialable(dnum)) strcpy(pmsg, "Enter the full number, with the area code");
    else if (phfd < 0) strcpy(pmsg, "The phone service isn't running");
    else { char m[40]; snprintf(m, 40, "DIAL %s", dnum); phsend(m); pmsg[0] = 0; }
    drawphitem(i, 0); drawnumber(); return;
  }
  struct recent rc[3]; int n = recents(rc, 3); if (i - P_REC < n) { snprintf(dnum, sizeof dnum, "%.19s", rc[i - P_REC].num); pmsg[0] = 0; }
  drawphitem(i, 0); drawnumber();
}
/* call screen buttons: 0 decline, 1 answer (ringing in); 2 mute, 3 end, 4 speaker, 5 keypad (in a call); with the keypad open:
   6..17 the keys 1-9 * 0 #, 18 hide (Mute, Keypad and Speaker are not there then; End stays). */
#define CB_N 19
static int ckp; static char dtmf[24]; /* ckp: the in-call keypad is open; dtmf: the keys sent in this call, last 20 */
static int cbox(int b, int *x, int *y, int *w, int *h) {
  if (cs == 1 && (b == 0 || b == 1)) { *x = b ? 590 : 90; *y = 1650; *w = 400; *h = 220; return 1; }
  if (cs != 2) return 0;
  if (b == 3) { *x = 340; *y = 1650; *w = 400; *h = 220; return 1; }
  if (!ckp && (b == 2 || b == 4 || b == 5)) { *x = b == 2 ? 90 : b == 5 ? 390 : 690; *y = 1300; *w = 300; *h = 200; return 1; }
  if (ckp && b >= 6 && b <= 17) { *x = 90 + (b - 6) % 3 * 310; *y = 610 + (b - 6) / 3 * 215; *w = 280; *h = 200; return 1; }
  if (ckp && b == 18) { *x = 760; *y = 1680; *w = 260; *h = 160; return 1; }
  return 0;
}
static int cbtn(int x, int y) { for (int b = 0; b < CB_N; b++) { int bx, by, bw, bh; if (cbox(b, &bx, &by, &bw, &bh) && x >= bx && x < bx + bw && y >= by && y < by + bh) return b; } return -1; }
static void ccircle(int cx, int cy, int D, int red, int down) { /* Decline / End (red) and Answer (green): a round gradient button */
  int k = down ? 200 : 256; /* pressed: darker */
  rrfill(cx - D / 2, cy - D / 2 + 14, D, D, D / 2, 0, 0, 0, 60); /* its shadow */
  if (red) rrgrad(cx - D / 2, cy - D / 2, D, D, D / 2, 255 * k >> 8, 122 * k >> 8, 107 * k >> 8, 216 * k >> 8, 57 * k >> 8, 43 * k >> 8, 256);
  else rrgrad(cx - D / 2, cy - D / 2, D, D, D / 2, 95 * k >> 8, 209 * k >> 8, 139 * k >> 8, 46 * k >> 8, 158 * k >> 8, 94 * k >> 8, 256);
  rrstroke(cx - D / 2, cy - D / 2, D, D, D / 2, 3, 255, 255, 255, 64, 0);
}
static void dialkey(int cx, int cy, int i, int down) { /* a round frosted dial key: 1-9 * 0 # (i 0..11) with its letters */
  static const char *lt[] = {"", "ABC", "DEF", "GHI", "JKL", "MNO", "PQRS", "TUV", "WXYZ", "", "+", ""}; int D = 188; char l[2] = {"123456789*0#"[i], 0};
  glassbox(cx - D / 2, cy - D / 2, D, D, D / 2, down ? 64 : 24, 40);
  itext(l, cx, lt[i][0] ? cy - 14 : cy, 78, IF_LIGHT, 244, 241, 250, 256, 0); if (lt[i][0]) itext(lt[i], cx, cy + 50, 24, IF_SEMI, 244, 241, 250, 150, 0); }
static void drawcbtn(int b, int down) {
  int x, y, w, h; if (!cbox(b, &x, &y, &w, &h)) return;
  bgfill(x, y, w, h); dirty = 1;
  if (b <= 1 || b == 3) { /* Decline, Answer, End: a red or green circle and its name under it */
    static const char *l[] = {"Decline", "Answer", "", "End"};
    int cx = x + w / 2, cy = y + 92; ccircle(cx, cy, 184, b != 1, down);
    giconc(b == 1 ? IC_CALL : IC_ENDC, cx, cy, 255, 255, 255, 256); itext(l[b], cx, y + 205, 34, IF_MED, 244, 241, 250, 236, 0); return; }
  if (b >= 2 && b <= 5) { /* Mute, Speaker, Keypad: round glass, filled white while on */
    int on_ = (b == 2 && pmuted) || (b == 4 && pspk), cx = x + w / 2, cy = y + 78, D = 156;
    if (on_) { rrfill(cx - D / 2, cy - D / 2, D, D, D / 2, down ? 200 : 244, down ? 196 : 241, down ? 206 : 250, 256); }
    else glassbox(cx - D / 2, cy - D / 2, D, D, D / 2, down ? 60 : 26, 40);
    int ic = b == 2 ? (pmuted ? IC_MICOFF : IC_MIC) : b == 4 ? IC_SPK : IC_KEYS; giconc(ic, cx, cy, on_ ? 36 : 255, on_ ? 26 : 255, on_ ? 54 : 255, 256);
    itext(b == 2 ? (pmuted ? "Muted" : "Mute") : b == 4 ? "Speaker" : "Keypad", cx, y + 186, 32, IF_MED, 244, 241, 250, 236, 0); return; }
  if (b == 18) { itext("Hide", x + w / 2, y + h / 2, 40, IF_MED, down ? 150 : 201, down ? 130 : 182, down ? 190 : 242, 256, 0); return; }
  dialkey(x + w / 2, y + h / 2, b - 6, down); /* a key */
}
/* ringing in: incoming or waiting, or an incoming call the modem is still setting up (it may report that first) */
static struct pcall *ring(void) { for (int i = 0; i < npc; i++) if (pc[i].state == 2 || pc[i].state == 7 || (pc[i].dir == 2 && (pc[i].state == 10 || pc[i].state == 4))) return &pc[i]; return 0; }
static struct pcall *active(void) { for (int i = 0; i < npc; i++) if (pc[i].state != 2 && pc[i].state != 7) return &pc[i]; return npc ? &pc[0] : 0; }
static void initials(const char *nm_, char *o) { /* "Alex Rivera" -> "AR"; one word -> its first letter (ASCII letters and digits only) */
  int k = 0, start = 1; for (const char *c = nm_; *c && k < 2; c++) { int al = (*c >= 'A' && *c <= 'Z') || (*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9');
    if (al && start) o[k++] = *c >= 'a' && *c <= 'z' ? *c - 32 : *c; start = *c == ' '; }
  if (!k) o[k++] = '#'; o[k] = 0; }
static void fittext(const char *t, int cy, int size, int wt, int r, int g, int b, int a) { /* centred, smaller until it fits the width */
  while (size > 30 && itextw(t, size, wt) > W - 120) size -= 4; itext(t, W / 2, cy, size, wt, r, g, b, a, 0); }
static void drawcall(int full) {
  if (!cs || ui == 6) return;
  struct pcall *c = cs == 1 ? ring() : active(); if (!c) return;
  const char *who = c->num[0] && strcmp(c->num, "-") ? c->num : 0, *nm_ = who ? cname(who) : 0;
  char st[40]; static const char *nm[] = {"", "Calling\xe2\x80\xa6", "Incoming call", "", "Calling\xe2\x80\xa6", "Ringing\xe2\x80\xa6", "On hold", "Call waiting", "Ending\xe2\x80\xa6", "Ended", "Calling\xe2\x80\xa6"};
  if (c->state == 3 && c->secs >= 0) snprintf(st, 40, "%d:%02d", c->secs / 60, c->secs % 60); else snprintf(st, 40, "%s", c->state >= 0 && c->state <= 10 ? nm[c->state] : "");
  if (full) { wmake(); bgfill(0, 0, W, H); status(1); }
  if (cs == 2 && ckp) { /* the keypad: who and how long at the top, then the keys sent */
    bgfill(0, 150, W, 380);
    fittext(nm_ ? nm_ : who ? who : "Unknown number", 200, 56, IF_MED, 244, 241, 250, 256); itext(st, W / 2, 268, 36, IF_MED, 201, 182, 242, 256, 0);
    if (dtmf[0]) { char sp[48]; int k = 0; for (int i = 0; dtmf[i] && k < 46; i++) { if (i) sp[k++] = ' '; sp[k++] = dtmf[i]; } sp[k] = 0; fittext(sp, 396, 94, IF_LIGHT, 244, 241, 250, 256); }
    itext("Each key is sent as a tone", W / 2, 488, 30, IF_REG, 244, 241, 250, 158, 0);
  } else {
    if (full) { /* the avatar: initials on a purple circle; ringing: two faint rings round it */
      int cx = W / 2, cy = cs == 1 ? 470 : 450, D = cs == 1 ? 300 : 266; char in[4]; initials(nm_ ? nm_ : "", in);
      if (cs == 1) for (int k = 2; k >= 1; k--) { int R = D + k * 70; rrstroke(cx - R / 2, cy - R / 2, R, R, R / 2, 3, 201, 182, 242, 90 / k, 90 / k); }
      rrfill(cx - D / 2, cy - D / 2 + 16, D, D, D / 2, 0, 0, 0, 56);
      rrgrad(cx - D / 2, cy - D / 2, D, D, D / 2, 167, 132, 236, 118, 82, 196, 256); rrstroke(cx - D / 2, cy - D / 2, D, D, D / 2, 3, 255, 255, 255, 70, 0);
      itext(in, cx, cy, D * 36 / 100, IF_SEMI, 255, 255, 255, 256, 0); }
    int y0 = cs == 1 ? 720 : 680; bgfill(0, y0, W, 1180 - y0);
    if (nm_) { fittext(nm_, y0 + 70, 92, IF_LIGHT, 244, 241, 250, 256); itext(who, W / 2, y0 + 158, 40, IF_REG, 244, 241, 250, 184, 0); }
    else fittext(who ? who : "Unknown number", y0 + 70, 92, IF_LIGHT, 244, 241, 250, 256);
    itext(st, W / 2, y0 + 226, 40, IF_MED, 201, 182, 242, 256, 0);
    if (ui == 1) { int tw = itextw("Locked", 30, IF_MED) + 110, px_ = W / 2 - tw / 2, py = y0 + 290; glassbox(px_, py, tw, 66, 33, 22, 34);
      giconc(IC_LOCK, px_ + 46, py + 33, 244, 241, 250, 220); itext("Locked", px_ + 80, py + 33, 30, IF_MED, 244, 241, 250, 220, 1); }
    if (cs == 1 && full) itext("Volume keys silence the ring", W / 2, 1560, 30, IF_REG, 244, 241, 250, 150, 0);
  }
  if (full) for (int b = 0; b < CB_N; b++) drawcbtn(b, 0);
  dirty = 1;
}
static void phconnect(void) { /* the call service may start after us or restart; try again every 5 s */
  if (phfd >= 0 || now() < phnext) return; phnext = now() + 5000;
  int s = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0); struct sockaddr_un a = {.sun_family = AF_UNIX}; snprintf(a.sun_path, sizeof a.sun_path, "%s", PHONE_SOCK);
  if (s >= 0 && !connect(s, (void *)&a, sizeof a)) phfd = s; else if (s >= 0) close(s);
}
static void redraw(void), setpage(int p);
static void phstate(void) { /* after a new report: switch screens when the call state changes */
  int was = cs; cs = ring() ? 1 : npc ? 2 : 0;
  struct pcall *a = cs == 2 ? active() : 0; if (a && a->state == 3) { if (!conn_t) conn_t = now(); } else conn_t = 0;
  if (ui == 6) return;
  if (!cs && was && cblank && !on) setpower(1); /* the call ended while its screen was off */
  if (cs != was) {
    cgen++; dropt(); ckp = 0; dtmf[0] = 0; /* a new call starts without the keypad */
    if (cs && !was) { if (ui >= 2) { wipe(); explicit_bzero(pin1, sizeof pin1); msg[0] = 0; ui = 0; } vblock(); if (mtalk("playpause\n", M_IFPLAYING) == 1) mcall = 1; }
    if (!cs && was && mcall) { mcall = 0; mtalk("playpause\n", M_IFPAUSED); } /* the music we paused for the call goes on */
    if (cs == 1 && !on) setpower(1); /* a call ringing in always wakes the screen, whatever state came before */
    if (cs) { if (on) drawcall(1); } else { if (on) redraw(); if (!ui) vallow(); }
    status(1); return;
  }
  if (cs && on && (ui == 0 || ui == 1)) { drawcall(0); status(0); }
}
static void phread(void) { /* reports from altos-phoned: "P missed muted", then "C id state dir mode secs number" per call, or "E message" */
  char b[1100]; ssize_t n = recv(phfd, b, sizeof b - 1, MSG_DONTWAIT);
  if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) { close(phfd); phfd = -1; npc = 0; csig = -1; strcpy(crat, "-"); phstate(); return; }
  if (n < 0) return; b[n] = 0;
  if (b[0] == 'E' && b[1] == ' ') { int k = 0; for (char *c = b + 2; *c && *c != '\n' && k < 99; c++) pmsg[k++] = *c >= 32 && *c < 127 ? *c : '?'; pmsg[k] = 0; pmsg_t = now(); if (page == PG_PHONE && !cs && !ui) drawnumber(); return; }
  if (b[0] != 'P') return;
  int m, mu, sp = 0, oldmiss = pmissed, oldmu = pmuted, oldsp = pspk; char *l = b; /* "P missed muted speaker"; an older service sends no speaker */
  int k = sscanf(l, "P %d %d %d", &m, &mu, &sp); if (k < 2 || m < 0 || m > 9999 || (mu != 0 && mu != 1) || (sp != 0 && sp != 1)) return;
  pmissed = m; pmuted = mu; pspk = sp; npc = 0;
  { int sb = -1; char sr[8] = "-", *q = strstr(b, "\nS "); /* the signal, right after the P line */
    if (q && (sscanf(q + 3, "%d %7s", &sb, sr) != 2 || sb < -1 || sb > 4 || (strcmp(sr, "-") && strcmp(sr, "LTE") && strcmp(sr, "5G") && strcmp(sr, "3G") && strcmp(sr, "2G") && strcmp(sr, "EV") && strcmp(sr, "1x")))) { sb = -1; strcpy(sr, "-"); }
    if (sb != csig || strcmp(sr, crat)) { csig = sb; strcpy(crat, sr); if (on) status(0); } }
  while ((l = strchr(l, '\n')) && *++l && npc < 4) {
    struct pcall c; char num[32]; int mode;
    if (sscanf(l, "C %d %d %d %d %d %31s", &c.id, &c.state, &c.dir, &mode, &c.secs, num) != 6 || c.id < 0 || c.id > 255 || c.state < 0 || c.state > 12 || strlen(num) > 20) continue;
    int ok = 1; for (char *q = num; *q; q++) if (!((*q >= '0' && *q <= '9') || *q == '+' || *q == '*' || *q == '#' || *q == '-')) ok = 0;
    if (!ok) strcpy(num, "-"); strcpy(c.num, num); if (c.secs > 360000) c.secs = 360000; pc[npc++] = c;
  }
  phstate();
  if (cs == 2 && on && (ui == 0 || ui == 1) && (pmuted != oldmu || pspk != oldsp)) { drawcbtn(2, 0); drawcbtn(4, 0); status(0); } /* lit or not */
  if (!cs && !ui && on && page == PG_HOME && pmissed != oldmiss) { drawitem(A_PHONE, 0); homeclock(); }
}
/* ---- text alerts. altos-texts keeps UNREAD_DIR/UNREAD_NAME (root, 0600) up to date: "U UNREAD NEWEST KEY NEW":
   how many texts are unread, the store line of the newest, its sender (digits, or "-" for a group or a sender with no
   number) and NEW 1 when a text just arrived. Nothing of a message itself ever reaches this program. A new text (NEW 1 and a
   newer message than any alerted for before) gives: a line in the bar (only while unlocked), a badge on the Texts tile, the count and the
   sender's name on the lock screen, and by the sound mode a chime (Ring), a buzz (Vibrate) or nothing (Silent). Ring and
   Vibrate also turn the screen on for a short while; Silent never does. During a call only the count changes. ---- */
static int talerted; static char tkey[CT_KEY]; /* talerted: the newest store line already alerted for (or there at start) */
static const char *tsender(void) { /* the newest unread text's sender, by name when it is a contact; 0 for a group */
  if (!tkey[0] || !strcmp(tkey, "-")) return 0; const char *n = cname(tkey); return n ? n : tkey; }
static void banner(void) {
  if (ui || cs || !on || vfull) return;
  char b[96]; const char *w = tsender(); snprintf(b, sizeof b, "New text from %s", w ? w : "a group");
  rect(0, 0, W, TOPY - 6, 58, 44, 92); utext("\xe2\x9c\x89", 36, 29, 32, 240, 238, 230, 58, 44, 92, 0);
  utext(b, 72, 29, 30, 245, 243, 238, 58, 44, 92, 1); utext("Open", W - 24, 29, 30, ACR2, ACG2, ACB2, 58, 44, 92, 2); dirty = 1;
}
static void bantick(void) { if (bannert && now() > bannert) { bannert = 0; if (!ui && on) status(1); } }
static void tshow(void) { /* the count changed: badge and lock screen */
  if (!on || ui == 6 || cs) return;
  if (ui == 1) drawpin(); else if (!ui && page == PG_HOME) { drawitem(A_TEXTS, 0); homeclock(); }
}
static void tnew(void) {
  if (ui == 6 || cs) return; /* never over a call */
  if (sound < 2) { ALERT(sound == 0 ? vol : 0);
    if (!on) { setpower(1); if (sleeps[sleepi] > 12) last_in = now() - sleeps[sleepi] * 1000L + 12000; } /* on for about 12 s */
    else last_in = now(); }
  if (!ui && on) { bannert = now() + 6000; banner(); }
}
static void uload(int alert) {
  int d = open(UNREAD_DIR "/" UNREAD_NAME, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK); struct stat st; char b[96], k[32], kk[CT_KEY]; int u, nw, nf = 0;
  if (d < 0) return;
  int n = !fstat(d, &st) && S_ISREG(st.st_mode) && st.st_uid == 0 && !(st.st_mode & 077) && st.st_size < (off_t)sizeof b ? read(d, b, sizeof b - 1) : -1; close(d);
  if (n <= 0) return; b[n] = 0;
  if (sscanf(b, "U %d %d %31s %d", &u, &nw, k, &nf) != 4 || (nf != 0 && nf != 1) || u < 0 || u > 99999 || nw < 0) return;
  if (strcmp(k, "-") && !ct_key(k, kk)) strcpy(k, "-"); /* only digits get through */
  /* by the newest line, not the count: Texts, when open, may write the new count (not marked new) a moment earlier */
  int fresh = alert && nf == 1 && u > 0 && nw > talerted, was = tunread;
  if (!alert || fresh) talerted = nw; tunread = u; snprintf(tkey, CT_KEY, "%s", k);
  if (fresh) tnew();
  if (fresh || u != was) tshow();
}
/* 10 s into a connected call with no touches, the screen goes off (a cheek cannot press anything). It does not lock:
   power brings back the call screen, and the end of the call turns it back on. Not on speaker: the phone is held away. */
static void calltick(void) {
  if (cs != 2 || !on || ui == 6 || pspk || !conn_t || now() - conn_t < 10000 || now() - last_in < 10000) return;
  dropt(); cblank = 1; on = 0; light(0); present(); ioctl(fbd, FBIOBLANK, FB_BLANK_POWERDOWN);
}
static void callup(struct touch *t) { /* a released tap on the call screen */
  int b = t->sp; if (t->gen != cgen || !cs || !on || ui == 6 || b < 0) return;
  drawcbtn(b, 0); if (cbtn(t->x, t->y) != b) return;
  struct pcall *c = b <= 1 ? ring() : active(); char m[24];
  if (b == 2) { phsend(pmuted ? "MUTE off" : "MUTE on"); return; }
  if (b == 4) { phsend(pspk ? "SPEAKER off" : "SPEAKER on"); return; }
  if (b == 5 || b == 18) { ckp = b == 5; drawcall(1); return; } /* open or hide the keypad */
  if (b >= 6 && b <= 17) { char k = "123456789*0#"[b - 6], m2[12]; size_t l = strlen(dtmf); if (l >= 20) { memmove(dtmf, dtmf + 1, l); l--; }
    dtmf[l] = k; dtmf[l + 1] = 0; snprintf(m2, sizeof m2, "DTMF %c", k); phsend(m2); drawcall(0); return; }
  if (!c) return; snprintf(m, 24, "%s %d", b == 1 ? "ANSWER" : "END", c->id); phsend(m);
}
/* ---- the cheat sheet (Cheat sheet tile): CHEAT_FILE, a small Markdown file, read when the tile is tapped and shown
   read-only in the monospace font, wrapped to the screen. Headings, code (``` blocks and a table row's first cell),
   text, bullets and rules; tables become the command on one line and its meaning indented under it. A drag scrolls. ---- */
#define CMAXW 64
#define CMAXL 2000
#define CY0 240 /* top of the text: under the page title */
enum { CK_TEXT, CK_HEAD, CK_CODE, CK_RULE };
struct cline { unsigned char k, n; uint32_t c[CMAXW]; };
static struct cline *cl; static int ncl, ctop;
static int cwid(void) { int n = (W - 72) / CW - 1; return n < 8 ? 8 : n > CMAXW ? CMAXW : n; } /* columns, one left for the scroll bar */
static int crows(void) { return (H - CY0 - 24) / CH; }
static void cadd(int k, const uint32_t *c, int n) { if (ncl >= CMAXL) return; struct cline *l = &cl[ncl++]; l->k = k; l->n = n > CMAXW ? CMAXW : n; if (n) memcpy(l->c, c, l->n * 4); }
static void cgap(void) { if (ncl && (cl[ncl - 1].n || cl[ncl - 1].k == CK_RULE)) cadd(CK_TEXT, 0, 0); }
/* wraps cp[0..n) at width: text breaks at spaces with ind columns of hanging indent; code breaks anywhere, continued two further in */
static void cwrap(int k, const uint32_t *cp, int n, int ind) {
  int w = cwid(), first = 1; uint32_t b[CMAXW];
  while (n > 0 && ncl < CMAXL) {
    int pre = first ? 0 : (k == CK_CODE ? 2 : ind); if (pre > w / 2) pre = w / 2; int room = w - pre, take = n;
    if (take > room) { take = room; int s = room; while (s > 0 && cp[s] != ' ') s--; if (s > (k == CK_CODE ? room / 2 : 2)) take = s; } /* at a space if one is near */
    for (int i = 0; i < pre; i++) b[i] = ' '; memcpy(b + pre, cp, take * 4); cadd(k, b, pre + take);
    cp += take; n -= take; while (n > 0 && *cp == ' ' && (k != CK_CODE || take < room)) { cp++; n--; } first = 0;
  }
}
/* one Markdown span: drops ** and `, the emoji variation selector and control characters, turns \| into | */
static int cspan(const char *s, int len, uint32_t *cp, int max, int code) {
  char t[1024]; int m = 0;
  for (int i = 0; i < len && m < (int)sizeof t - 1; i++) {
    if (!code && s[i] == '*' && i + 1 < len && s[i + 1] == '*') { i++; continue; }
    if (!code && s[i] == '`') continue;
    if (s[i] == '\\' && i + 1 < len && s[i + 1] == '|') continue;
    t[m++] = s[i] == '\t' ? ' ' : s[i];
  }
  t[m] = 0; uint32_t u[1024]; int n = utf8(t, u, 1024), k = 0;
  while (n > 0 && u[n - 1] == ' ') n--; int i = 0; while (i < n && u[i] == ' ' && !code) i++;
  for (; i < n && k < max; i++) if (u[i] >= 32 && u[i] != 127 && !(u[i] >= 0x80 && u[i] < 0xa0) && u[i] != 0xfe0f && !(u[i] >= 0x200b && u[i] <= 0x200f) && !(u[i] >= 0x202a && u[i] <= 0x202e) && !(u[i] >= 0x2066 && u[i] <= 0x2069)) cp[k++] = u[i];
  return k;
}
static int cplain(const char *s) { /* a line that carries on the text above it */
  while (*s == ' ') s++; return *s && *s != '#' && *s != '|' && strncmp(s, "```", 3) && strcmp(s, "---") && strcmp(s, "***") && !((*s == '-' || *s == '*') && s[1] == ' ');
}
static int csep(const char *s) { int dash = 0; for (; *s; s++) { if (*s == '-') dash = 1; else if (*s != '|' && *s != ':' && *s != ' ') return 0; } return dash; } /* |---|---| */
static void cline1(char *s, const char *next, int *fence) {
  uint32_t cp[1024]; int n;
  if (!strncmp(s, "```", 3)) { *fence = !*fence; return; }
  if (*fence) { n = cspan(s, strlen(s), cp, 1024, 1); cwrap(CK_CODE, cp, n, 0); return; }
  char *p = s; while (*p == ' ') p++;
  if (!*p) { cgap(); return; }
  if (p[0] == '#') { int h = 0; while (p[h] == '#') h++; if (h == 1) return; /* the file's own title: the page has one */
    cgap(); n = cspan(p + h, strlen(p + h), cp, 1024, 0); cwrap(CK_HEAD, cp, n, 0); return; }
  if (!strcmp(p, "---") || !strcmp(p, "***")) { cgap(); cadd(CK_RULE, 0, 0); return; }
  if (*p == '|') {
    if (csep(p) || (next && csep(next))) return; /* the separator and the header row above it */
    char *c = p + 1, *cell[8]; int nc = 0;
    while (*c && nc < 8) { cell[nc++] = c; while (*c && !(*c == '|' && c[-1] != '\\')) c++; if (*c) *c++ = 0; }
    if (nc && !*cell[nc - 1]) nc--;
    for (int i = 0; i < nc; i++) { int code = i == 0 && strchr(cell[i], '`'); n = cspan(cell[i], strlen(cell[i]), cp, 1024, 0);
      if (i == 0) cwrap(code ? CK_CODE : CK_TEXT, cp, n, 2);
      else { uint32_t q[1026]; q[0] = q[1] = ' '; memcpy(q + 2, cp, n * 4); cwrap(CK_TEXT, q, n + 2, 4); } }
    return;
  }
  if ((p[0] == '-' || p[0] == '*') && p[1] == ' ') { cp[0] = 0x2022; cp[1] = ' '; n = cspan(p + 2, strlen(p + 2), cp + 2, 1022, 0); cwrap(CK_TEXT, cp, n + 2, 2); return; }
  n = cspan(p, strlen(p), cp, 1024, 0); cwrap(CK_TEXT, cp, n, 0);
}
static void cload(void) {
  ctop = 0; ncl = 0; if (!cl && !(cl = malloc(sizeof *cl * CMAXL))) return;
  static char buf[128 * 1024]; int fd = open(CHEAT_FILE, O_RDONLY | O_CLOEXEC | O_NOFOLLOW), len = 0;
  if (fd >= 0) { struct stat st; if (!fstat(fd, &st) && S_ISREG(st.st_mode)) { ssize_t k; while (len < (int)sizeof buf - 1 && (k = read(fd, buf + len, sizeof buf - 1 - len)) > 0) len += k; } close(fd); }
  if (len <= 0) { uint32_t cp[128]; int n = utf8("No cheat sheet yet: it goes in " CHEAT_FILE, cp, 128); cwrap(CK_TEXT, cp, n, 0); return; }
  buf[len] = 0; for (int i = 0; i < len; i++) if (!buf[i]) buf[i] = ' ';
  int fence = 0; char *s = buf;
  while (s && *s && ncl < CMAXL) {
    char *e = strchr(s, '\n'); if (e) *e = 0; char *next = e ? e + 1 : 0;
    size_t l = strlen(s); if (l && s[l - 1] == '\r') s[--l] = 0;
    char *q = s; while (*q == ' ') q++;
    if (!fence && *q && *q != '#' && *q != '|' && strncmp(q, "```", 3)) /* text: join the lines of a paragraph */
      while (next && l < 1000) { char *ne = strchr(next, '\n'); if (ne) *ne = 0; size_t nl = strlen(next); if (nl && next[nl - 1] == '\r') next[--nl] = 0;
        if (!cplain(next)) { if (ne) *ne = '\n'; break; }
        char *t = next; while (*t == ' ') t++; s[l++] = ' '; memmove(s + l, t, strlen(t) + 1); l = strlen(s); next = ne ? ne + 1 : 0; }
    char nb[1024] = ""; if (next) { char *ne = strchr(next, '\n'); size_t nl = ne ? (size_t)(ne - next) : strlen(next); if (nl > sizeof nb - 1) nl = sizeof nb - 1; memcpy(nb, next, nl); nb[nl] = 0; }
    char *np = nb; while (*np == ' ') np++;
    if (l > 1000) s[1000] = 0;
    cline1(s, next ? np : 0, &fence); s = next;
  }
  while (ncl && !cl[ncl - 1].n && cl[ncl - 1].k != CK_RULE) ncl--;
}
#define CBARX (W - 30) /* the scroll bar's strip, right of the text */
static void cbar(void) { int rows = crows(); rect(CBARX, CY0, W - CBARX, H - CY0, 20, 20, 19);
  if (ncl > rows) { int th = H - CY0 - 24, bh = th * rows / ncl, by = CY0 + th * ctop / ncl; if (bh < 40) bh = 40; if (by + bh > CY0 + th) by = CY0 + th - bh; rrectr(W - 18, by, 8, bh, 4, 110, 108, 102); } }
static void crow(int r) { /* screen row r of the cheat sheet */
  int w = cwid(), x = 36, y = CY0 + r * CH; rect(0, y, CBARX, CH, 20, 20, 19); if (ctop + r >= ncl) return;
  { struct cline *l = &cl[ctop + r];
    if (l->k == CK_RULE) { rect(x, y + CH / 2, w * CW, 2, 58, 57, 54); return; }
    int code = l->k == CK_CODE, br = code ? 36 : 20, bg = code ? 35 : 20, bb = code ? 33 : 19;
    if (code) rect(x - 8, y, w * CW + 16, CH, br, bg, bb);
    int fr = l->k == CK_HEAD ? ACR2 : code ? 234 : 190, fg = l->k == CK_HEAD ? ACG2 : code ? 230 : 186, fb_ = l->k == CK_HEAD ? ACB2 : code ? 222 : 176;
    for (int i = 0; i < l->n; i++) if (l->c[i] != ' ') { if (!special(l->c[i], x + i * CW, y, fr, fg, fb_)) glyph(l->c[i], x + i * CW, y, CW, base, fr, fg, fb_, br, bg, bb); }
  }
}
static void cdraw(void) {
  if (ui || cs || page != PG_CHEAT) return;
  int rows = crows(); rect(0, CY0, W, H - CY0, 20, 20, 19);
  for (int r = 0; r < rows; r++) crow(r);
  cbar(); dirty = 1;
}
static void cscroll(int d) { if (ui || cs || page != PG_CHEAT) return; int rows = crows(), mx = ncl - rows; if (mx < 0) mx = 0; int t = ctop + d; t = t < 0 ? 0 : t > mx ? mx : t; if (t == ctop) return;
  d = t - ctop; ctop = t; if (d >= rows || -d >= rows) { cdraw(); return; }
  int n = rows - (d > 0 ? d : -d); size_t rb = (size_t)CH * ST; /* move the rows that stay, then draw only the ones that came in */
  if (d > 0) { memmove(fb + (size_t)CY0 * ST, fb + (size_t)CY0 * ST + d * rb, n * rb); for (int r = n; r < rows; r++) crow(r); }
  else { memmove(fb + (size_t)CY0 * ST - d * rb, fb + (size_t)CY0 * ST, n * rb); for (int r = 0; r < -d; r++) crow(r); }
  cbar(); dirty = 1; }
#include "altos-maps.h" /* the Maps page */
static void redraw(void) {
  if (ui) { if (ui != 6) drawpin(); return; }
  if (cs) { drawcall(1); return; }
  if (page == PG_APP && vfull) { rect(0, 0, W, H, 0, 0, 0); vexiticon(); dirty = 1; return; } /* the next frame fills it */
  if (page == PG_HOME || page == PG_PHONE) wmake(); bgfill(0, 0, W, H); status(1);
  if (page == PG_APP && pshow) pdraw();
  else if (page == PG_APP && tshown()) { tblit(); drawkb(); }
  else if (page == PG_APP) { VTermRect all = {0, ROWS, 0, COLS}; vterm_screen_flush_damage(vs); damage(all, 0); drawkb(); barpaint(); }
  else if (page == PG_PHONE) { for (int i = 0; i < P_N; i++) drawphitem(i, 0); drawnumber(); }
  else if (page == PG_MAPS) mdraw();
  else if (page == PG_CHEAT) { utext("Cheat sheet", 60, 150, 60, 240, 238, 230, 20, 20, 19, 1); logo(W - 60 - logow(120), 90, 120); cdraw(); }
  else { if (page == PG_SET) { utext("Settings", 60, 150, 60, 240, 238, 230, 20, 20, 19, 1); logo(W - 60 - logow(120), 90, 120);
      utext("AltOS \xc2\xb7 Developed by Thomas Booth-MacLean", W / 2, 2100, 28, 165, 160, 150, 20, 20, 19, 0); }
    for (int i = 0; i <= S_OFF; i++) drawitem(i, 0); }
  dirty = 1;
}
static void setpage(int p) {
  if (ui || cs) return;
  if (p == PG_PHONE) { pmsg[0] = 0; phsend("SEEN"); }
  if (p != PG_APP) vblock(); /* the picture pauses and vanishes while home or settings is up */
  if (page == PG_MAPS && p != PG_MAPS) mleave();
  offt = 0; page = p; dropt(); shift = ctrl = alt = 0; sym = 0; redraw(); vallow();
}
static void bright_at(int x) { int b = 10 + (x - SLX) * 245 / (W - 80 - SLX); bright = b < 10 ? 10 : b > 255 ? 255 : b; if (on) light(bright); drawitem(S_BRIGHT, 1); }
__attribute__((unused)) static void openmusic(void) { if (vsock >= 0) vsend(V_STOP, 0); setpage(PG_APP); OPEN_APP(MUSIC_CMD); msync_until = now() + 120000; msync_next = 0; mtick(); } /* Spotify: no tile since Maps took its place */
static void opentexts(void) { if (vsock >= 0) vsend(V_STOP, 0); bannert = 0; tsel = 1; setpage(PG_APP); OPEN_TEXTS(); } /* the picture would cover it */
static void act(int i) {
  if (page == PG_PHONE) { phact(i); return; }
  int home = page == PG_HOME, off = home ? A_OFF : S_OFF;
  if (i != off && offt) { offt = 0; drawitem(off, 0); }
  if (i == off) { drawitem(i, 0); poweroff_tap(); return; }
  if (home && i != A_TEXTS && i < NT) tsel = 0; /* another app: Texts' picture stays hidden until Texts is opened again */
  if (home) switch (i) {
    case A_CLAUDE: setpage(PG_APP); OPEN_APP("tmux select-window -t main:0 2>/dev/null || exec tmux new-window -t main:0 /usr/bin/altos-session"); return;
    case A_TEXTS: opentexts(); return;
    case A_TUBE: mtalk("playpause\n", M_IFPLAYING); setpage(PG_APP); if (vsock < 0) vstart(); /* one player on the speaker at a time */ else OPEN_APP("exec tmux select-window -t main:youtube"); return;
    case A_MAPS: mopen(); setpage(PG_MAPS); return;
    case A_TERM: setpage(PG_APP); OPEN_APP("exec tmux new-window -S -n shell 'exec bash -l'"); return;
    case A_CHEAT: cload(); setpage(PG_CHEAT); return;
    case A_SET: setpage(PG_SET); return;
    case A_PHONE: setpage(PG_PHONE); return;
    case A_LOCK: drawitem(i, 0); setpower(0); return;
  } else switch (i) {
    case S_SLEEP: sleepi = (sleepi + 1) % 5; saveui(); break;
    case S_SOUND: sound = (sound + 1) % 3; saveui(); status(1); break;
    case S_WALL: { struct stat st_; wall = (wall + 1) % (WALLS + 1); if (wall == WALLS && stat(WALL_FILE, &st_)) wall = 0; wmade = -1; saveui(); break; } /* Photo only when there is one */
    case S_KBD: kbmode = !kbmode; sym = 0; saveui(); relayout(hidden); return;
    case S_EXTRA: extras = !extras; saveui(); relayout(hidden); return;
    case S_LOCK: drawitem(i, 0); setpower(0); return;
    case S_PIN: msg[0] = 0; pinscreen(haspin() ? 2 : 3); return;
    case S_NOPIN: if (haspin()) { msg[0] = 0; pinscreen(5); return; } break;
    case S_WIFI: setpage(PG_APP); OPEN_APP(WIFI_CMD); return;
  }
  drawitem(i, 0);
}
/* ---- copy and paste (state and highlight: see cell) ---- */
static int selvis(void) { return !ui && on && page == PG_APP && !cs && !pshow && !vfull; }
static void selrows(int r0, int r1) { if (!selvis()) return; if (r0 < 0) r0 = 0; if (r1 >= ROWS) r1 = ROWS - 1; for (int r = r0; r <= r1; r++) for (int c = 0; c < COLS; c++) cell(r, c); dirty = 1; }
static void selspan(int *r0, int *r1) { *r0 = sa.row < sb.row ? sa.row : sb.row; *r1 = sa.row < sb.row ? sb.row : sa.row; }
static int bwid(int k) { return k == 2 ? 290 : k == 3 ? 270 : 210; } /* Copy, Paste, Select all, Copied */
static const char *blab(int k) { return k == 0 ? "Copy" : k == 1 ? "Paste" : k == 2 ? "Select all" : "Copied"; }
static int clipread(char *o, int max);
static void barpaint(void) {
  if (!selbar || !selvis()) return;
  rrfill(barx, bary, barw, BARH, BARH / 2, 46, 44, 54, 250); rrstroke(barx, bary, barw, BARH, BARH / 2, 3, 255, 255, 255, 50, 20);
  int x = barx + 16, paste = clipread(0, 0) > 0;
  for (int i = 0; i < barn; i++) { int k = barb[i], w = bwid(k), off = k == 1 && !paste;
    if (i) rect(x - 1, bary + 28, 2, BARH - 56, 86, 83, 94);
    if (bard == i && !off) rrfill(x + 6, bary + 12, w - 12, BARH - 24, (BARH - 24) / 2, ACR, ACG, ACB, 256);
    if (k == 3) itext(blab(k), x + w / 2, bary + BARH / 2, 38, IF_MED, ACR2, ACG2, ACB2, 256, 0);
    else itext(blab(k), x + w / 2, bary + BARH / 2, 38, IF_MED, off ? 120 : 244, off ? 117 : 241, off ? 126 : 250, 256, 0);
    x += w; }
  dirty = 1;
}
static void barhide(void) {
  if (!selbar) return; selbar = 0; bard = -1; if (!selvis()) return;
  int ye = bary + BARH < KBY ? bary + BARH : KBY; if (ye <= bary) return;
  rect(barx, bary, barw, ye - bary, 20, 20, 19); selrows((bary - TOPY) / CH, (ye - 1 - TOPY) / CH);
}
static void barlayout(int k) { /* k: 1 the bar's buttons for the selection, 2 "Copied" */
  barn = 0; if (k == 2) barb[barn++] = 3; else { if (selon == 1) barb[barn++] = 0; barb[barn++] = 1; barb[barn++] = 2; }
  barw = 32; for (int i = 0; i < barn; i++) barw += bwid(barb[i]); barx = (W - barw) / 2;
}
static void barshow(void) { /* the bar above the selection, else under it, always between the bar (or the picture) and the keyboard */
  if (!selon || !selvis()) return; barhide(); barlayout(1); int r0, r1; selspan(&r0, &r1);
  int lim = vshow ? TOPY + VH + 8 : TOPY + 8, y = TOPY + r0 * CH - BARH - 24;
  if (y < lim) y = TOPY + (r1 + 1) * CH + 24; if (y + BARH > KBY - 8) y = KBY - 8 - BARH; if (y < lim) y = lim;
  bary = y; selbar = 1; barpaint();
}
static int barbtn(int x, int y) { /* the button under (x, y), -1 if none */
  if (selbar != 1 || y < bary || y >= bary + BARH || x < barx || x >= barx + barw) return -1;
  int a = barx + 16; for (int i = 0; i < barn; i++) { a += bwid(barb[i]); if (x < a) return i; } return barn - 1;
}
static void selclear(void) { if (!selon && !selbar) return; int r0, r1, had = selon == 1; selspan(&r0, &r1); selon = 0; barhide(); if (had) selrows(r0, r1); }
static VTermPos tcell(int x, int y) { int r = y < TOPY ? 0 : (y - TOPY) / CH, c = x < x0() ? 0 : (x - x0()) / CW; VTermPos p = {r >= ROWS ? ROWS - 1 : r, c >= COLS ? COLS - 1 : c}; return p; }
static int blank(int r, int c) { VTermScreenCell x; VTermPos p = {r, c}; if (!vterm_screen_get_cell(vs, p, &x)) return 1; return x.chars[0] != (uint32_t)-1 && (!x.chars[0] || x.chars[0] == ' '); }
static void selstart(struct touch *t) { /* a long press: the word under the finger, or just the spot on a blank */
  t->done = 1; if (!selvis()) return; selclear(); VTermPos p = tcell(t->x, t->y); sa = sb = p;
  if (blank(p.row, p.col)) selon = 2;
  else { while (sa.col > 0 && !blank(p.row, sa.col - 1)) sa.col--; while (sb.col < COLS - 1 && !blank(p.row, sb.col + 1)) sb.col++; selon = 1; selrows(p.row, p.row); }
  t->text = 6; t->moved = 0; t->px = t->x; t->py = t->y;
}
static void selmove(struct touch *t) { /* text 6 moves the end, 7 the start */
  if (!selon || !selvis()) return;
  if (!t->moved) { if (abs(t->x - t->px) < 30 && abs(t->y - t->py) < 30) return; t->moved = 1; } /* a trembling finger keeps the word */
  VTermPos p = tcell(t->x, t->y), *e = t->text == 7 ? &sa : &sb; if (selon == 1 && p.row == e->row && p.col == e->col) return;
  int o0, o1, n0, n1; selspan(&o0, &o1); selon = 1; *e = p; selspan(&n0, &n1); selrows(o0 < n0 ? o0 : n0, o1 > n1 ? o1 : n1);
}
static int selgrab(struct touch *t) { /* a touch on one of the selection's ends drags it */
  VTermPos a = pbefore(sb, sa) ? sb : sa, e = pbefore(sb, sa) ? sa : sb;
  int ax = x0() + a.col * CW, ay = TOPY + a.row * CH + CH / 2, ex = x0() + (e.col + 1) * CW, ey = TOPY + e.row * CH + CH / 2;
  int da = abs(t->x - ax) + abs(t->y - ay), de = abs(t->x - ex) + abs(t->y - ey), na = abs(t->x - ax) < 60 && abs(t->y - ay) < 50, ne = abs(t->x - ex) < 60 && abs(t->y - ey) < 50;
  if (!na && !ne) return 0;
  sa = a; sb = e; barhide(); t->text = ne && (!na || de <= da) ? 6 : 7; t->done = t->moved = 1; return 1;
}
static int u8put(char *o, uint32_t c) {
  if (c < 0x80) { o[0] = (char)c; return 1; } if (c < 0x800) { o[0] = (char)(0xc0 | c >> 6); o[1] = (char)(0x80 | (c & 63)); return 2; }
  if (c < 0x10000) { o[0] = (char)(0xe0 | c >> 12); o[1] = (char)(0x80 | (c >> 6 & 63)); o[2] = (char)(0x80 | (c & 63)); return 3; }
  o[0] = (char)(0xf0 | c >> 18); o[1] = (char)(0x80 | (c >> 12 & 63)); o[2] = (char)(0x80 | (c >> 6 & 63)); o[3] = (char)(0x80 | (c & 63)); return 4;
}
static int u8get(const unsigned char *s, int n, uint32_t *c) { /* the length of one well-formed UTF-8 character at s, 0 if malformed */
  int l = s[0] < 0x80 ? 1 : s[0] >= 0xc2 && s[0] <= 0xdf ? 2 : s[0] >= 0xe0 && s[0] <= 0xef ? 3 : s[0] >= 0xf0 && s[0] <= 0xf4 ? 4 : 0;
  if (!l || l > n) return 0; uint32_t v = l == 1 ? s[0] : s[0] & (0x7f >> l);
  for (int i = 1; i < l; i++) { if ((s[i] & 0xc0) != 0x80) return 0; v = v << 6 | (s[i] & 63); }
  if ((l == 3 && (v < 0x800 || (v >= 0xd800 && v <= 0xdfff))) || (l == 4 && (v < 0x10000 || v > 0x10ffff))) return 0; *c = v; return l;
}
static int seltext(char *o, int max) { /* the selected text: lines end in a newline unless the text runs on into the next row */
  int n = 0; if (selon != 1) { o[0] = 0; return 0; } VTermPos a = pbefore(sb, sa) ? sb : sa, e = pbefore(sb, sa) ? sa : sb;
  for (int r = a.row; r <= e.row && r < ROWS; r++) { int c0 = r == a.row ? a.col : 0, c1 = r == e.row ? e.col : COLS - 1, end = n;
    for (int c = c0; c <= c1; c++) { VTermScreenCell x; VTermPos p = {r, c}; if (!vterm_screen_get_cell(vs, p, &x) || x.chars[0] == (uint32_t)-1) continue;
      if (!x.chars[0]) { x.chars[0] = ' '; x.chars[1] = 0; }
      for (int k = 0; k < VTERM_MAX_CHARS_PER_CELL && x.chars[k]; k++) { if (n + 4 >= max) goto full; n += u8put(o + n, x.chars[k]); }
      if (x.chars[0] != ' ') end = n; }
    n = end; /* no spaces at a line's end */
    if (r < e.row && !(c1 == COLS - 1 && !blank(r, COLS - 1))) { if (n + 1 >= max) goto full; o[n++] = '\n'; } }
full: while (n && o[n - 1] == '\n') n--; o[n] = 0; return n;
}
static int clipread(char *o, int max) { /* the clipboard: a regular file of this user's that nobody else can write, at most CLIP_MAX; o 0: only its size */
  int d = open(CLIP_FILE, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC), n = -1; if (d < 0) return -1; struct stat t;
  if (!fstat(d, &t) && S_ISREG(t.st_mode) && t.st_uid == geteuid() && !(t.st_mode & 022) && t.st_size <= CLIP_MAX) {
    if (!o) n = (int)t.st_size; else { ssize_t k = 0; n = 0; while (n < max && (k = read(d, o + n, max - n)) > 0) n += (int)k; if (k < 0) n = -1; } }
  close(d); return n;
}
static int pasteok(uint32_t c) { /* no control characters (an Escape could act on the terminal) and no invisible or direction-changing ones */
  return c >= 0x20 && c != 0x7f && !(c >= 0x80 && c < 0xa0) && !(c >= 0x200b && c <= 0x200f) && !(c >= 0x202a && c <= 0x202e) && !(c >= 0x2060 && c <= 0x2069) && c != 0xfeff;
}
static int pcap_; static void capout(const char *s, size_t n, void *u) { (void)s; (void)u; pcap_ += (int)n; }
static int bracketed(void) { pcap_ = 0; vterm_output_set_callback(vt, capout, 0); vterm_keyboard_start_paste(vt); vterm_output_set_callback(vt, out, 0); return pcap_ > 0; }
/* What a paste types. A program that asked for bracketed paste (Claude) gets the text as it is, lines ending in Enter, between
   the paste marks. Anything else (the shell, Texts, Contacts) gets one line: a newline or tab becomes a space, so a paste can
   never run a command or send a text by itself. */
static int clipfilter(const char *in, int n, char *o, int br) {
  int m = 0; while (n && (in[n - 1] == '\n' || in[n - 1] == '\r')) n--;
  for (int i = 0; i < n;) { uint32_t c; int l = u8get((const unsigned char *)in + i, n - i, &c); if (!l) { i++; continue; } i += l;
    if (c == '\r' || c == '\n') { if (c == '\r' && i < n && in[i] == '\n') i++; if (br) o[m++] = '\r'; else if (m && o[m - 1] != ' ') o[m++] = ' '; continue; }
    if (c == '\t') { o[m++] = br ? '\t' : ' '; continue; }
    if (pasteok(c)) m += u8put(o + m, c); }
  return m;
}
static void clippaste(void) {
  static char in[CLIP_MAX], o[CLIP_MAX + 8]; if (!selvis()) return; int n = clipread(in, CLIP_MAX); if (n <= 0) return;
  int br = bracketed(), m = clipfilter(in, n, o, br); if (!m) return;
  if (br) out("\033[200~", 6, 0); out(o, m, 0); if (br) out("\033[201~", 6, 0);
}
static void selcopy(void) {
  static char o[CLIP_MAX + 1]; int n = seltext(o, sizeof o), y = bary; selclear();
  if (n > 0 && !wrfile(CLIP_FILE, o) && selvis()) { barlayout(2); bary = y; selbar = 2; barpaint(); seltoast = now() + 1200; }
}
static void baract(int k) {
  if (k == 0) selcopy();
  else if (k == 1) { if (clipread(0, 0) > 0) { clippaste(); selclear(); } else barpaint(); }
  else if (k == 2) { sa.row = sa.col = 0; sb.row = ROWS - 1; sb.col = COLS - 1; selon = 1; selrows(0, ROWS - 1); barshow(); }
}
static int seltick(void) { if (selbar != 2) return -1; long l = seltoast - now(); if (l <= 0) { barhide(); return -1; } return (int)l; }
static void pgdown(struct touch *t) {
  t->text = 3; t->done = 1; t->gen = pgen; t->sp = itemat(t->x, t->y);
  if (page == PG_CHEAT) { t->sp = -1; t->py = t->y; return; } /* a drag scrolls; py: where the last whole line was taken */
  if (page == PG_MAPS) { mdown(t); return; }
  if (t->sp < 0) return;
  if (page == PG_SET && t->sp == S_BRIGHT) bright_at(t->x); else drawitem(t->sp, 1);
}
static void pgmove(struct touch *t) {
  if (page == PG_MAPS) { mmove(t); return; }
  if (page == PG_CHEAT) { if (t->gen == pgen && !ui && !cs && on) { int d = (t->py - t->y) / CH; if (d) { t->py -= d * CH; cscroll(d); } } return; }
  if (t->gen == pgen && !ui && on && page == PG_SET && t->sp == S_BRIGHT) bright_at(t->x); }
static void pgup(struct touch *t) {
  if (page == PG_MAPS) { mup(t); return; }
  int i = t->sp; if (t->gen != pgen || ui || cs || !on || page == PG_APP || i < 0) return;
  if (page == PG_SET && i == S_BRIGHT) { saveui(); drawitem(i, 0); return; }
  if (itemat(t->x, t->y) != i) { drawitem(i, 0); return; } /* slid off: nothing happens */
  act(i);
}
static void press(struct key *k) {
  VTermModifier m = (shift ? VTERM_MOD_SHIFT : 0) | (ctrl ? VTERM_MOD_CTRL : 0) | (alt ? VTERM_MOD_ALT : 0); VTermKey s = VTERM_KEY_NONE;
  switch (k->c) {
    case K_SHIFT: if (shift == 1 && now() - shift_t < 400) shift = 2; else shift = !shift; shift_t = now(); drawkb(); return;
    case K_CTRL: ctrl = !ctrl; drawkb(); return;
    case K_ALT: alt = !alt; drawkb(); return;
    case K_SYM: sym = kbmode ? !sym : sym ? 0 : 1; drawkb(); return;
    case K_SYM2: sym = sym == 1 ? 2 : 1; drawkb(); return;
    case K_KBD: kbmode = !kbmode; sym = 0; saveui(); relayout(0); return;
    case K_HIDE: relayout(1); return;
    case K_ESC: s = VTERM_KEY_ESCAPE; break; case K_TAB: s = VTERM_KEY_TAB; break; case K_BS: s = VTERM_KEY_BACKSPACE; break;
    case K_ENT: s = VTERM_KEY_ENTER; break; case K_UP: s = VTERM_KEY_UP; break; case K_DN: s = VTERM_KEY_DOWN; break;
    case K_LT: s = VTERM_KEY_LEFT; break; case K_RT: s = VTERM_KEY_RIGHT; break;
    case K_HOME: s = VTERM_KEY_HOME; break; case K_END: s = VTERM_KEY_END; break; case K_DEL: s = VTERM_KEY_DEL; break;
    case K_PGUP: s = VTERM_KEY_PAGEUP; break; case K_PGDN: s = VTERM_KEY_PAGEDOWN; break;
    case K_STAB: s = VTERM_KEY_TAB; m = VTERM_MOD_SHIFT; break;
  }
  if (shift == 2) m &= ~VTERM_MOD_SHIFT; /* caps lock affects letters only */
  if (k->c == K_STAB) m = VTERM_MOD_SHIFT;
  /* Backspace and Enter stay plain with one-shot shift, so a stray Shift cannot change what they send. */
  if (s == VTERM_KEY_BACKSPACE || s == VTERM_KEY_ENTER) m &= ~VTERM_MOD_SHIFT;
  if (s) vterm_keyboard_key(vt, s, m);
  else { int c = k->c; if (shift && c >= 'a' && c <= 'z') c -= 32; vterm_keyboard_unichar(vt, c, m & ~VTERM_MOD_SHIFT); }
  int back = !kbmode && sym && k->c == ' '; /* phone style: space after numbers goes back to letters */
  if (shift == 1 || ctrl || alt || back) { if (shift == 1) shift = 0; ctrl = alt = 0; if (back) sym = 0; drawkb(); }
}
static void commit(struct touch *t) { if (t->k && !t->done) { t->done = 1; unpop(t); press(t->k); } }
static void show(struct touch *t) { t->gen = gen; drawkey(t->k, t->kx, t->ky, t->kw, rh(rowat(t->ky)), 1); if (ischar(t->k) && t->k->c != ' ') popup(t, t->k->c); dirty = 1; }
static void tdown(struct touch *t) {
  if (cs && ui != 6) { /* the call screen: only its buttons, and only on release */
    t->down = 1; t->k = 0; t->text = 4; t->moved = t->big = 0; t->done = 1; t->gen = cgen; t->sp = cbtn(t->x, t->y); if (t->sp >= 0) drawcbtn(t->sp, 1); return; }
  if (ui) { t->down = 1; t->k = 0; t->text = t->moved = t->big = 0; t->done = 1; pintap(t->x, t->y); return; }
  for (int i = 0; i < 10; i++) if (T[i].down && &T[i] != t) commit(&T[i]);
  t->down = 1; t->text = t->moved = t->done = t->big = t->drop = 0; t->k = 0; t->sp = t->x; t->t = now();
  if (vfull && page == PG_APP) { t->k = 0; t->text = 2; t->sp = t->y; return; } /* full-screen picture: every touch is the player's */
  if (t->y < TOPY) { t->done = 1; if (bannert && on) opentexts(); else if (page != PG_HOME && t->x < 300) setpage(PG_HOME); else if (page == PG_APP && hidden) relayout(0); return; } /* the bar */
  if (page != PG_APP) { pgdown(t); return; }
  if (pshow) { t->k = 0; t->text = 5; t->done = 1; return; } /* on the photo: nothing reaches the terminal */
  if (vhit(t->x, t->y)) { t->k = 0; t->text = 2; t->sp = t->x; return; } /* on the picture: nothing reaches the terminal */
  if (selbar == 2 && !selon) barhide(); /* "Copied" goes with the next touch */
  if (selon || selbar) { int b = barbtn(t->x, t->y); if (b >= 0) { t->text = 8; t->sp = b; t->done = 1; bard = b; barpaint(); return; }
    if (selon == 1 && selbar == 1 && t->y < KBY && selgrab(t)) return;
    selclear(); t->drop = 1; } /* a tap beside the selection only drops it; a drag still scrolls, a long press selects again, a key still types */
  if (!(t->k = hit(t->x, t->y, &t->kx, &t->ky, &t->kw))) { t->text = 1; t->sp = t->y; return; }
  if (ischar(t->k)) { show(t); return; }
  t->done = 1; press(t->k); if (!t->k) return; /* the press opened another screen */
  int c = t->k->c; if (c != K_SYM && c != K_SYM2 && c != K_KBD && c != K_HIDE && c != K_SHIFT && c != K_CTRL && c != K_ALT && !ui && on && page == PG_APP) show(t); else t->gen = -1;
}
static void tmove(struct touch *t) {
  if (t->text >= 6) { if (t->text <= 7) selmove(t); return; } /* 6, 7: an end of the selection; 8: a bar button */
  if (t->text == 4 || t->text == 5) return;
  if (t->text == 3) { pgmove(t); return; }
  if (t->text == 2) { if (abs((vfull ? t->y : t->x) - t->sp) > 60) t->moved = 1; return; } /* full screen: along the turned picture */
  if (t->text) { /* drag on the text = scroll wheel */
    int d = (t->y - t->sp) / (CH * 2); if (abs(t->y - t->sp) > 24) t->moved = 1;
    if (d) { t->moved = 1; t->sp += d * CH * 2; int r = (t->y - TOPY) / CH, c = t->x / CW; vterm_mouse_move(vt, r < 0 ? 0 : r < ROWS ? r : ROWS - 1, c < COLS ? c : COLS - 1, 0);
      for (int q = abs(d); q; q--) vterm_mouse_button(vt, d > 0 ? 4 : 5, 1, 0); }
    return;
  }
  if (!t->k) return;
  if (t->k->c == ' ') {
    if (t->done && !t->moved) return; /* already sent by a second finger */
    int d = (t->x - t->sp) / SPACE_STEP; if (!d) return;
    t->done = t->moved = 1; t->sp += d * SPACE_STEP;
    for (int q = abs(d); q; q--) vterm_keyboard_key(vt, d > 0 ? VTERM_KEY_RIGHT : VTERM_KEY_LEFT, VTERM_MOD_NONE);
    return;
  }
  if (t->done) return;
  /* 14 px of slack around the key so a rolling fingertip does not switch keys */
  if (t->x >= t->kx - 14 && t->x < t->kx + t->kw + 14 && t->y >= t->ky - 14 && t->y < t->ky + rh(rowat(t->ky)) + 14) return;
  int kx, ky, kw; struct key *k = hit(t->x, t->y, &kx, &ky, &kw);
  if (!k || !ischar(k) || k->c == ' ' || k == t->k) return;
  unpop(t); t->k = k; t->kx = kx; t->ky = ky; t->kw = kw; t->t = now(); show(t);
}
/* Taps go to the program only while altos-texts holds its lock on TAP_FILE; the kernel drops the lock if it dies. */
static int wanttaps(void) { int d = open(TAP_FILE, O_RDONLY | O_CLOEXEC); if (d < 0) return 0; int held = flock(d, LOCK_SH | LOCK_NB) && errno == EWOULDBLOCK; close(d); return held; }
static void sendtap(struct touch *t) { if (t->y < TOPY || t->x < x0()) return; int r = (t->y - TOPY) / CH, c = (t->x - x0()) / CW; if (r >= ROWS || c >= COLS) return; vterm_mouse_move(vt, r, c, 0); vterm_mouse_button(vt, 1, 1, 0); vterm_mouse_button(vt, 1, 0, 0); }
static void tup(struct touch *t) {
  if (t->text >= 6) { if (t->text <= 7) barshow(); else if (t->text == 8) { int b = barbtn(t->x, t->y); bard = -1; if (b == t->sp && selvis()) baract(barb[b]); else barpaint(); }
    t->down = t->text = 0; t->k = 0; return; }
  if (t->text == 4) { callup(t); t->down = t->text = 0; t->k = 0; return; }
  if (t->text == 5) { if (pshow && !ui && on && !cs && page == PG_APP) phclose(); t->down = t->text = 0; t->k = 0; return; }
  if (t->text == 3) { pgup(t); t->down = t->text = 0; t->k = 0; return; }
  if (t->text == 2) {
    if (vfull && !ui && on) { if (t->moved) vsend(V_SEEK, 1000 + (t->y - t->sp) / 12); else if (t->x > W - 160 && t->y < (H - VHF) / 2 + 80) vsetfull(0); else vsend(V_TOGGLE, 0); }
    else if (vshow && !ui && on) { if (t->moved) vsend(V_SEEK, 1000 + (t->x - t->sp) / 12); else if (t->x > W - 84 && t->y < TOPY + 60) { vsend(V_STOP, 0); vhide(); } else if (t->x < 84 && t->y < TOPY + 60) vsetfull(1); else vsend(V_TOGGLE, 0); }
    t->down = t->text = 0; t->k = 0; return; }
  if (t->text && !t->moved && t->drop) ; /* it only dropped a selection */
  else if (t->text && !t->moved && !t->done && !hidden && on && !ui && wanttaps()) sendtap(t);
  else if (t->text && !t->moved && hidden) relayout(0);
  else if (t->k) { if (t->done) unpop(t); else commit(t); }
  t->down = t->text = 0; t->k = 0;
}
static int ttick(void) { /* long press and key repeat; returns the poll timeout */
  int to = seltick(); long n = now();
  for (int i = 0; i < 10; i++) { struct touch *t = &T[i]; if (!t->down || t->text != 1 || t->moved || t->done || tshown()) continue; /* a still finger on the text (not on Texts' picture) */
    if (to < 0 || to > 20) to = 20; if (n - t->t > LONG_MS) selstart(t); }
  for (int i = 0; i < 10; i++) { struct touch *t = &T[i]; if (!t->down || !t->k) continue;
    if (repeats(t->k)) { to = 20; if (n - t->t > REP_MS) { press(t->k); if (!t->k) continue; t->t = n - REP_MS + 50; } }
    else if (!t->done && t->k->alt) { to = 20; if (n - t->t > LONG_MS) { struct key a = {t->k->alt, 0, 2, 0}; int c = t->k->alt; t->done = 1; press(&a);
      t->gen = gen; drawkey(t->k, t->kx, t->ky, t->kw, rh(rowat(t->ky)), 1); popup(t, c); } } }
  return to;
}
static int bykey(const char *name) { char p[64], n[64]; for (int i = 0; i < 16; i++) { snprintf(p, 64, "/dev/input/event%d", i); int d = open(p, O_RDONLY | O_NONBLOCK | O_CLOEXEC); if (d < 0) continue; n[0] = 0; ioctl(d, EVIOCGNAME(63), n); if (!strcmp(n, name)) return d; close(d); } return -1; }
static void onsig(int s) { (void)s; quit = 1; }

int main(int argc, char **argv) {
  if (argc < 2) { fprintf(stderr, "usage: altos-term CMD [ARGS]\n"); return 2; }
  struct fb_fix_screeninfo f; fbd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
  if (fbd < 0 || ioctl(fbd, FBIOGET_VSCREENINFO, &v) || ioctl(fbd, FBIOGET_FSCREENINFO, &f)) { perror("fb0"); return 1; }
  W = v.xres; H = v.yres; ST = f.line_length; size_t n = (size_t)ST * H;
  npg = v.yres_virtual >= 2 * v.yres && f.smem_len >= 2 * n ? 2 : 1; /* the boot animation uses the same two pages */
  scr = mmap(0, n * npg, PROT_READ | PROT_WRITE, MAP_SHARED, fbd, 0); if (scr == MAP_FAILED) { perror("mmap"); return 1; }
  if (!(fb = malloc(n))) { fb = scr; npg = 1; } /* no memory to spare: draw on the screen as before */
  const char *fp[] = {"/usr/share/fonts/dejavu/DejaVuSansMono.ttf", "/usr/share/fonts/dejavu/DejaVuSans.ttf"};
  if (FT_Init_FreeType(&ftl)) return 1;
  for (int i = 0; i < 2; i++) if (!FT_New_Face(ftl, fp[i], 0, &face[nface])) { FT_Set_Pixel_Sizes(face[nface], 0, 29); nface++; }
  if (!nface) { fprintf(stderr, "no font\n"); return 1; }
  ifonts(); /* Inter for the home and lock screens */
  int asc = face[0]->size->metrics.ascender >> 6, desc = -(face[0]->size->metrics.descender >> 6); base = (CH - asc - desc) / 2 + asc;
  loadui(); KBY = H - kbh(); COLS = W / CW; ROWS = (KBY - TOPY) / CH;
  rect(0, 0, W, H, 20, 20, 19);
  vt = vterm_new(ROWS, COLS); vterm_set_utf8(vt, 1); vs = vterm_obtain_screen(vt);
  VTermColor fg, bg; vterm_color_rgb(&fg, 234, 230, 222); vterm_color_rgb(&bg, 20, 20, 19); vterm_state_set_default_colors(vterm_obtain_state(vt), &fg, &bg);
  vterm_screen_set_callbacks(vs, &cbs, 0); vterm_screen_enable_altscreen(vs, 1); vterm_screen_set_damage_merge(vs, TERM_DAMAGE); vterm_output_set_callback(vt, out, 0);
  struct winsize ws = {.ws_row = ROWS, .ws_col = COLS, .ws_xpixel = W, .ws_ypixel = KBY};
  int tfd = bykey("fts_ts"), pfd = bykey("qpnp_pon"), gfd = bykey("soc:gpio_keys"); /* power + volume down; volume up */
  if (tfd >= 0 && ioctl(tfd, EVIOCGRAB, 1)) perror("altos-term: touch grab failed, another process holds it");
  pid_t pid = forkpty(&pty_fd, 0, 0, &ws); if (pid < 0) { perror("forkpty"); return 1; }
  if (!pid) { setenv("TERM", "xterm-256color", 1); setenv("COLORTERM", "truecolor", 1); execvp(argv[1], argv + 1); perror("exec"); _exit(127); }
  fcntl(pty_fd, F_SETFL, O_NONBLOCK); fcntl(pty_fd, F_SETFD, FD_CLOEXEC); signal(SIGTERM, onsig); signal(SIGINT, onsig); signal(SIGPIPE, SIG_IGN);
  fprintf(stderr, "altos-term %dx%d cells, touch fd %d, power fd %d\n", COLS, ROWS, tfd, pfd);
  vterm_screen_reset(vs, 1);
  pino = inotify_init1(IN_NONBLOCK | IN_CLOEXEC); if (pino >= 0 && inotify_add_watch(pino, PHOTO_DIR, IN_MOVED_TO | IN_ONLYDIR) < 0) { close(pino); pino = -1; }
  tinit(); uload(0); UNREAD_INIT(); fails = rdint(FAIL_FILE, 0); if (fails < 0) fails = 99; penalty(); redraw(); lock(); /* start locked if a PIN is set */
  ioctl(fbd, FBIOBLANK, FB_BLANK_UNBLANK); light(bright); last_in = now(); long nextst = 0;
  int slot = 0, tid[10]; for (int i = 0; i < 10; i++) tid[i] = -1;
  while (!quit) {
    long wait = 16 - (now() - lastpres); /* at most one frame a refresh (60 Hz): a page is never written while it may still be shown */
    if (dirty && on && wait <= 0) present();
    phconnect(); ttell(); /* Texts learns whether its picture is on screen */
    mcheck(); /* the Maps helpers run only while its page is up */
    struct pollfd p[11] = {{pty_fd, POLLIN, 0}, {tfd, POLLIN, 0}, {pfd, POLLIN, 0}, {vsock, POLLIN, 0}, {gfd, POLLIN, 0}, {phfd, POLLIN, 0}, {pino, POLLIN, 0}, {tsrv, POLLIN, 0}, {tcl, POLLIN, 0}, {mtout, POLLIN, 0}, {mgout, POLLIN, 0}};
    int a = ttick(), b_ = idle(); if (a < 0 || b_ < a) a = b_;
    offtick(); if (offt && a > 200) a = 200;
    voltick(); if (volshow && (a < 0 || a > 100)) a = 100;
    bantick(); if (bannert && (a < 0 || a > 500)) a = 500;
    calltick(); if (conn_t && on && (a < 0 || a > 1000)) a = 1000;
    mtick(); if (msync_until && (a < 0 || a > 1000)) a = 1000;
    { int m_ = maptick(); if (m_ >= 0 && (a < 0 || a > m_)) a = m_; }
    if (dirty && on && (a < 0 || a > wait)) a = wait > 0 ? wait : 0;
    if (phfd < 0 && (a < 0 || a > 5000)) a = 5000;
    if (poll(p, 11, a) < 0) { if (errno != EINTR) break; continue; }
    if (tsrv >= 0 && p[7].revents) taccept();
    if (p[8].fd >= 0 && p[8].fd == tcl && p[8].revents) tread();
    if (on && now() >= nextst) { status(0); nextst = now() + 5000; }
    if (p[3].fd >= 0 && p[3].fd == vsock && p[3].revents) vread();
    if (p[5].fd >= 0 && p[5].fd == phfd && p[5].revents) phread();
    if (pino >= 0 && p[6].revents) pnotify();
    if (p[9].fd >= 0 && p[9].fd == mtout && p[9].revents) mtread();
    if (p[10].fd >= 0 && p[10].fd == mgout && p[10].revents) mgread();
    if (p[0].revents) {
      char b[16384]; ssize_t k; int tot = 0;
      while (tot < 131072 && (k = read(pty_fd, b, sizeof b)) > 0) { vterm_input_write(vt, b, k); tot += k; }
      vterm_screen_flush_damage(vs);
      if (!tot && (p[0].revents & (POLLHUP | POLLERR))) break;
    }
    struct input_event e;
    if (p[2].revents & POLLIN) while (read(pfd, &e, sizeof e) == sizeof e) if (e.type == EV_KEY && e.value >= 1) {
      if (e.code == KEY_POWER && e.value == 1) setpower(!on); else if (e.code == KEY_VOLUMEDOWN) volkey(0); }
    if (gfd >= 0 && (p[4].revents & POLLIN)) while (read(gfd, &e, sizeof e) == sizeof e) if (e.type == EV_KEY && e.value >= 1 && e.code == KEY_VOLUMEUP) volkey(1);
    if (tfd >= 0 && (p[1].revents & POLLIN)) while (read(tfd, &e, sizeof e) == sizeof e) {
      if (e.type == EV_ABS) {
        if (e.code == ABS_MT_SLOT) slot = e.value < 0 || e.value > 9 ? 0 : e.value;
        else if (e.code == ABS_MT_TRACKING_ID) tid[slot] = e.value;
        else if (e.code == ABS_MT_POSITION_X) T[slot].x = e.value;
        else if (e.code == ABS_MT_POSITION_Y) T[slot].y = e.value;
      } else if (e.type == EV_SYN && e.code == SYN_REPORT) for (int s = 0; s < 10; s++) {
        if (tid[s] >= 0 && !T[s].down) { if (on) { last_in = now(); tdown(&T[s]); } }
        else if (tid[s] < 0 && T[s].down) tup(&T[s]);
        else if (T[s].down) tmove(&T[s]);
      }
    }
  }
  vend(); mtstop(); mgstop(); int st = 0; waitpid(pid, &st, WNOHANG); return 0;
}
