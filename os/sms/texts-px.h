// ---- AltOS 2.0: Texts draws its own screens in pixels (the "Texts and calls" mockups) and hands each frame to altos-term
// through ../altos-tframe.h. Without altos-term's frame socket (an older altos-term, or a plain terminal) Texts draws in
// terminal cells as before. The pixel screens use the same actions as the cell screens: their touch zones are in pixels,
// and a tap (a mouse report in cells) is turned into the pixel at the middle of its cell. Scrolling is in pixels too.
#include <sys/socket.h>
#include <sys/un.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include "../altos-tframe.h"
#ifndef TEXTS_FONT_DIR
#define TEXTS_FONT_DIR "/usr/share/fonts/dejavu"
#endif
static uint8_t *fb; static int ST = TF_W * 4, pxw_ = TF_W, pxh_; // the frame: altos-term's page area, TF_W wide
static struct { struct { int offset; } red, green, blue; } v = {{0}, {8}, {16}}; // R, G, B, X bytes, as altos-tframe.h says
static uint32_t px(int r, int g, int b) { return (uint32_t)r | (uint32_t)g << 8 | (uint32_t)b << 16; }
static FT_Library ftl; static FT_Face face[2]; static int nface;
static int pick(uint32_t ch, FT_UInt *gi) { *gi = FT_Get_Char_Index(face[0], ch); return 0; }
#define W pxw_
#define H pxh_
#include "../altos-gfx.h"
#undef W
#undef H
static int tf = -1, pxon, pxwait, pxdirty, ptop, pcw = 18, pch = 44, pcx; // tf: the socket; pxon: our picture is on screen
static uint32_t *pbg, *pblur; static uint8_t *pbgmem; // the dimmed wallpaper and its blur, from altos-term (read-only), or none
static void tfsend(uint32_t type, uint32_t a, int fd) {
  struct tfmsg m = {TF_MAGIC, type, a, 0}; struct iovec io = {&m, sizeof m}; char cb[CMSG_SPACE(sizeof(int))]; struct msghdr h = {.msg_iov = &io, .msg_iovlen = 1};
  if (fd >= 0) { memset(cb, 0, sizeof cb); h.msg_control = cb; h.msg_controllen = sizeof cb; struct cmsghdr *c = CMSG_FIRSTHDR(&h); c->cmsg_level = SOL_SOCKET; c->cmsg_type = SCM_RIGHTS; c->cmsg_len = CMSG_LEN(sizeof(int)); memcpy(CMSG_DATA(c), &fd, sizeof fd); }
  if (tf >= 0 && sendmsg(tf, &h, MSG_NOSIGNAL) < 0) { close(tf); tf = -1; pxon = 0; } }
static void tfopen(void) { // at start: connect, hand over a sealed frame buffer; any failure leaves the cell screens
  FT_Init_FreeType(&ftl); static const char *fn[] = {TEXTS_FONT_DIR "/DejaVuSansMono.ttf", TEXTS_FONT_DIR "/DejaVuSans.ttf"};
  for (int i = 0; i < 2; i++) if (!FT_New_Face(ftl, fn[i], 0, &face[nface])) nface++;
  ifonts(); if (!nface || !ifc[IF_REG]) return; // no fonts: stay in cells
  int s = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0); struct sockaddr_un a = {.sun_family = AF_UNIX}; snprintf(a.sun_path, sizeof a.sun_path, "%s", TF_SOCK);
  if (s < 0 || connect(s, (void *)&a, sizeof a)) { if (s >= 0) close(s); return; }
  int m = memfd_create("altos-texts", MFD_CLOEXEC | MFD_ALLOW_SEALING); uint8_t *p = MAP_FAILED;
  if (m >= 0 && !ftruncate(m, TF_SIZE) && !fcntl(m, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_SEAL)) p = mmap(0, TF_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, m, 0);
  if (p == MAP_FAILED) { if (m >= 0) close(m); close(s); return; }
  fb = p; tf = s; tfsend(TF_HELLO, 0, m); close(m); }
static void tfread(void) { // TF_GEOM, TF_CELL, TF_BG, TF_SHOWN and TF_DONE from altos-term
  for (int i = 0; i < 16 && tf >= 0; i++) {
    struct tfmsg m; char cb[CMSG_SPACE(sizeof(int) * 4)]; struct iovec io = {&m, sizeof m}; struct msghdr h = {.msg_iov = &io, .msg_iovlen = 1, .msg_control = cb, .msg_controllen = sizeof cb};
    ssize_t n = recvmsg(tf, &h, MSG_DONTWAIT | MSG_CMSG_CLOEXEC); int fd = -1;
    if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
    for (struct cmsghdr *c = CMSG_FIRSTHDR(&h); n > 0 && c; c = CMSG_NXTHDR(&h, c)) if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS)
      for (size_t k = 0; k < (c->cmsg_len - CMSG_LEN(0)) / sizeof(int); k++) { int f; memcpy(&f, CMSG_DATA(c) + k * sizeof(int), sizeof f); if (fd < 0) fd = f; else close(f); }
    if (n != sizeof m || m.magic != TF_MAGIC) { if (fd >= 0) close(fd); close(tf); tf = -1; if (pxon) { pxon = 0; resized = 1; } return; }
    if (m.type == TF_GEOM && m.a < TF_HMAX && m.b >= 200 && m.a + m.b <= TF_HMAX) { ptop = m.a; pxh_ = m.b; pxdirty = 1; }
    else if (m.type == TF_CELL && (m.a & 0xffff) >= 4 && (m.a & 0xffff) <= 200 && m.b >= 8 && m.b <= 400) { pcw = m.a & 0xffff; pcx = m.a >> 16 & 0xffff; pch = m.b; }
    else if (m.type == TF_BG) { if (pbgmem) munmap(pbgmem, TF_BGSIZE); pbgmem = 0; pbg = pblur = 0; struct stat st; int sl = fd >= 0 ? fcntl(fd, F_GET_SEALS) : -1;
      if (m.a && fd >= 0 && !fstat(fd, &st) && st.st_size == (off_t)TF_BGSIZE && sl >= 0 && (sl & (F_SEAL_WRITE | F_SEAL_SHRINK)) == (F_SEAL_WRITE | F_SEAL_SHRINK)) {
        uint8_t *p = mmap(0, TF_BGSIZE, PROT_READ, MAP_SHARED, fd, 0); if (p != MAP_FAILED) { pbgmem = p; pbg = (uint32_t *)p; pblur = (uint32_t *)(p + TF_SIZE); } }
      pxdirty = 1; }
    else if (m.type == TF_SHOWN) { int was = pxon; pxon = m.a == 1; if (pxon != was) { scroll_ = 0; resized = 1; pxdirty = 1; } }
    else if (m.type == TF_DONE) pxwait = 0;
    if (fd >= 0) close(fd); }
}
// ---- drawing helpers. Colours: text #F4F1FA, accent #9370DB / #C9B6F2, red #FFB0B0, glass = white over the blurred wallpaper
#define TXT 244, 241, 250
#define LAV 201, 182, 242
static int ptx, pty_; // the caret, -1 when none
static void pbgfill(int x, int y, int w, int h) { if (x < 0) { w += x; x = 0; } if (y < 0) { h += y; y = 0; } if (x + w > pxw_) w = pxw_ - x; if (y + h > pxh_) h = pxh_ - y; if (w <= 0) return;
  for (int j = 0; j < h; j++) { uint32_t *d = (uint32_t *)(fb + (size_t)(y + j) * ST) + x; if (pbg) memcpy(d, pbg + (size_t)(ptop + y + j) * TF_W + x, (size_t)w * 4); else for (int i = 0; i < w; i++) d[i] = px(20, 20, 19); } }
static void pglass(int x, int y, int w, int h, int R, int a, int edge) { struct gpaint p = gsolid(255, 255, 255, a); if (pblur) p.src = pblur + (size_t)ptop * TF_W; else p.flat = (int)px(20, 20, 19);
  rrpaint(x, y, w, h, R, &p); rrstroke(x, y, w, h, R, 3, 255, 255, 255, edge * 7 / 4, edge * 2 / 3); }
static void pzone(int x, int y, int w, int h, int act, int arg) { if (y < 0) { h += y; y = 0; } if (y + h > pxh_) h = pxh_ - y; if (h > 0) zone(y, y + h, x, x + w, act, arg); }
static const unsigned char avc[6][6] = {{111, 178, 255, 58, 115, 217}, {246, 195, 107, 217, 145, 43}, {255, 122, 107, 216, 57, 43}, {95, 209, 139, 46, 158, 94}, {167, 132, 236, 118, 82, 196}, {154, 163, 181, 92, 100, 120}};
static void pinit(const char *nm, char *o) { int k = 0, st = 1; for (const char *c = nm; *c && k < 2; c++) { int al = (*c >= 'A' && *c <= 'Z') || (*c >= 'a' && *c <= 'z');
    if (al && st) o[k++] = *c >= 'a' ? *c - 32 : *c; st = *c == ' ' || *c == ','; } if (!k) o[k++] = '#'; o[k] = 0; }
static void pavatar(int x, int y, int D, const char *who, const char *name) { // initials on a colour picked by the number, grey for a number with no name
  unsigned hsh = 5381; const char *dg = who + strlen(who); for (int k = 0; dg > who && k < 10; ) if (isdigit((uint8_t)*--dg)) k++; for (const char *c = dg; *c; c++) if (isdigit((uint8_t)*c)) hsh = hsh * 33 + (uint8_t)*c; const unsigned char *c = avc[name ? hsh % 5 : 5]; char in[4]; pinit(name ? name : "", in);
  rrgrad(x, y, D, D, D / 2, c[0], c[1], c[2], c[3], c[4], c[5], 256); rrstroke(x, y, D, D, D / 2, 2, 255, 255, 255, 60, 0); itext(in, x + D / 2, y + D / 2, D * 36 / 100, IF_SEMI, 255, 255, 255, 256, 0); }
// text that fits a width: cut with an ellipsis
static int ptextw(const uint32_t *u, int n, int size, int wt) { int w = 0; for (int i = 0; i < n; i++) w += iadv(u[i], wt, size); return w; }
static int pfit(const char *s, int x, int cy, int maxw, int size, int wt, int r, int g, int b, int a, int align) {
  uint32_t u[300]; int n = dec(s, u, 300); for (int i = 0; i < n; i++) if (u[i] == '\n' || u[i] == '\t') u[i] = ' ';
  if (ptextw(u, n, size, wt) > maxw) { int e = iadv(0x2026, wt, size); while (n > 0 && ptextw(u, n, size, wt) + e > maxw) n--; u[n++] = 0x2026; }
  return itext32(u, n, x, cy, size, wt, r, g, b, a, align); }
// one line of wrapped text from i, at most w pixels: returns its end, *nx where the next starts (like wrap())
static int pwrap(const uint32_t *u, int n, int i, int w, int size, int wt, int *nx) { int x = 0, sp = -1;
  for (int j = i; j < n; j++) { if (u[j] == '\n') { *nx = j + 1; return j; } int k = iadv(u[j], wt, size);
    if (x + k > w && j > i) { if (u[j] == ' ') { *nx = j + 1; return j; } if (sp > i) { *nx = sp + 1; return sp; } *nx = j; return j; } x += k; if (u[j] == ' ') sp = j; }
  *nx = n; return n; }
static void ppill(int x, int y, int w, int h, const char *s, int ic, int purple, int act) { // a button in the bar
  if (purple) { rrfill(x, y, w, h, h / 2, 147, 112, 219, 220); rrstroke(x, y, w, h, h / 2, 3, 255, 255, 255, 64, 30); } else pglass(x, y, w, h, h / 2, 22, 34);
  int tw = s ? itextw(s, 38, IF_MED) : 0, iw = ic >= 0 ? icon_tab[ic].w : 0, gap = s && ic >= 0 ? 16 : 0, sx = x + w / 2 - (tw + iw + gap) / 2;
  if (ic >= 0) giconc(ic, sx + iw / 2, y + h / 2, 255, 255, 255, 256); if (s) itext(s, sx + iw + gap, y + h / 2, 38, IF_MED, 255, 255, 255, 256, 1); pzone(x, y, w, h, act, 0); }
#define PHB 150 // the bar: buttons and the title, at the top of the page
static void pheader(const char *l, int lact, const char *t, const char *rr, int ract) {
  pbgfill(0, 0, pxw_, PHB); int lw = itextw(l, 38, IF_MED) + 90; pglass(30, 18, lw, 116, 58, 22, 34); itext("\xe2\x80\xb9", 66, 72, 64, IF_MED, TXT, 256, 0);
  itext(l, 96, 76, 38, IF_MED, TXT, 256, 1); pzone(0, 0, 30 + lw + 10, PHB, lact, 0);
  int rw = rr ? itextw(rr, 38, IF_MED) + 90 : 0, tx = 30 + lw + 30; pfit(t, tx, 76, pxw_ - tx - (rr ? rw + 60 : 30), 56, IF_SEMI, TXT, 256, 1);
  if (rr) ppill(pxw_ - 30 - rw, 18, rw, 116, rr, -1, ract == A_NEW || ract == A_ADD, ract); }
// the message being typed: a glass field with the text wrapped, the Send button beside it; returns its top
static int pcomposer(struct draft *d, const char *why) {
  int fx = 30, fw = pxw_ - 30 - 30 - 150, tw = fw - 80, size = 40, lh = 54, nx, e, line[MAXT + 2], end[MAXT + 2], k = 0, cl = 0;
  for (int i = 0;;) { e = pwrap(d->t, d->n, i, tw, size, IF_REG, &nx); line[k] = i; end[k++] = e; if (nx >= d->n && !(nx == d->n && d->n && d->t[d->n - 1] == '\n' && e < d->n)) break; i = nx; if (i >= d->n) { line[k] = end[k] = d->n; k++; break; } }
  for (int i = 0; i < k; i++) if (line[i] <= d->cur) cl = i;
  int max = (pxh_ - 600) / lh; if (max > 6) max = 6; if (max < 1) max = 1; int h = k < max ? k : max, first = cl >= h ? cl - h + 1 : 0, fh = h * lh + 56, top = pxh_ - fh - 30 - 56;
  pbgfill(0, top - 10, pxw_, pxh_ - top + 10);
  char s[160]; int np = parts(d); if (spid && sdr == d) snprintf(s, 160, "Sending to %s\xe2\x80\xa6", sto); else if (d->note[0]) snprintf(s, 160, "%s", d->note); else if (why) snprintf(s, 160, "%s", why); else if (np < 0) snprintf(s, 160, "Too long to send"); else if (np > 1) snprintf(s, 160, "%d of %d characters, %d parts", d->n, MAXT, np); else s[0] = 0;
  int bad = (d->note[0] && d->bad) || np < 0; if (s[0]) pfit(s, 50, top + 22, pxw_ - 100, 30, IF_REG, bad ? 255 : 244, bad ? 176 : 241, bad ? 176 : 250, bad ? 256 : 170, 1);
  int fy = top + 56; pglass(fx, fy, fw, fh, fh < 140 ? fh / 2 : 56, 24, 36);
  for (int i = 0; i < h && first + i < k; i++) itext32(d->t + line[first + i], end[first + i] - line[first + i], fx + 40, fy + 28 + i * lh + lh / 2, size, IF_REG, TXT, 256, 1);
  if (!d->n) itext(why ? "" : "Text message", fx + 40, fy + 28 + lh / 2, size, IF_REG, TXT, 120, 1);
  pzone(0, top, fx + fw, pxh_ - top, A_TEXT, 0);
  int can = !spid && !why && np > 0, bx = pxw_ - 30 - 130, by = fy + fh - 130;
  if (can) { rrgrad(bx, by, 130, 130, 65, 167, 132, 236, 118, 82, 196, 256); rrstroke(bx, by, 130, 130, 65, 3, 255, 255, 255, 70, 0); } else pglass(bx, by, 130, 130, 65, 16, 26);
  itext("\xe2\x86\x91", bx + 65, by + 65, 60, IF_SEMI, 255, 255, 255, can ? 256 : 110, 0); pzone(fx + fw, top, pxw_ - fx - fw, pxh_ - top, A_SEND, 0);
  if (!focus_to && !why && !(spid && sdr == d)) { int cx = ptextw(d->t + line[cl], d->cur - line[cl], size, IF_REG); if (cx > tw) cx = tw; ptx = fx + 40 + cx; pty_ = fy + 28 + (cl - first) * lh + lh / 2; }
  return top; }
static void pcaret(void) { if (ptx >= 0 && pty_ > 0) rrfill(ptx - 2, pty_ - 26, 4, 52, 2, 177, 150, 240, 256); }
static void pdrawlist(void) {
  int top = PHB + 20, rh = 194, ph_ = pxh_ - top - 30; int tot = NH * rh, maxs = tot > ph_ ? tot - ph_ : 0; if (scroll_ > maxs) scroll_ = maxs; if (scroll_ < 0) scroll_ = 0; maxscroll = maxs;
  pbgfill(0, 0, pxw_, pxh_);
  if (!NH) itext("No texts yet", pxw_ / 2, pxh_ / 2, 40, IF_REG, TXT, 150, 0);
  else { int panelh = tot < ph_ ? tot : tot - scroll_ < ph_ ? tot - scroll_ : ph_ + 60; pglass(30, scroll_ ? top - 60 : top, pxw_ - 60, panelh + (scroll_ ? 60 : 0), 60, 18, 30); }
  for (int i = 0; i < NH; i++) { int y = top - scroll_ + i * rh; if (y + rh < top - 60 || y > pxh_) continue;
    struct thread *t = &H[i]; struct item *m = &M[t->last]; char w[40], p[700]; when(m->t, w, 0); const char *nm = ct_find(CT, NCT, t->who), *dn = disp(t->who);
    if (t->unread) rrfill(44, y + rh / 2 - 10, 20, 20, 10, 177, 150, 240, 256);
    pavatar(76, y + (rh - 116) / 2, 116, t->who, nm ? nm : (strchr(t->who, ',') ? dn : 0));
    int tw_ = itextw(w, 30, IF_MED); itext(w, pxw_ - 70, y + 66, 30, IF_MED, t->unread ? 201 : 244, t->unread ? 182 : 241, t->unread ? 242 : 250, t->unread ? 256 : 160, 2);
    pfit(dn, 226, y + 68, pxw_ - 70 - tw_ - 30 - 226, 42, t->unread ? IF_SEMI : IF_MED, TXT, 256, 1);
    struct draft *d = draft(t->key); if (d->n) { snprintf(p, sizeof p, "Draft: "); utf8out(d->t, d->n < 80 ? d->n : 80, p + 7, 600); } else snprintf(p, sizeof p, "%s%.600s", m->in ? "" : "You: ", m->text);
    char cnt[16] = ""; int cw_ = 0; if (t->unread) { snprintf(cnt, 16, "%d", t->unread > 99 ? 99 : t->unread); cw_ = itextw(cnt, 30, IF_SEMI) + 34; if (cw_ < 56) cw_ = 56;
      rrfill(pxw_ - 70 - cw_, y + 128 - 28, cw_, 56, 28, 147, 112, 219, 256); itext(cnt, pxw_ - 70 - cw_ / 2, y + 128, 30, IF_SEMI, 255, 255, 255, 256, 0); }
    pfit(p, 226, y + 128, pxw_ - 70 - cw_ - 20 - 226, 36, IF_REG, d->n ? 201 : 244, d->n ? 182 : 241, d->n ? 242 : 250, d->n || t->unread ? 236 : 170, 1);
    if (i < NH - 1) rrfill(226, y + rh - 1, pxw_ - 226 - 60, 2, 1, 255, 255, 255, 18);
    pzone(30, y, pxw_ - 60, rh, A_OPEN, i); }
  pheader("Close", A_CLOSE, "Texts", "New", A_NEW); { int nw = itextw("New", 38, IF_MED) + 90; ppill(pxw_ - 30 - nw - 20 - 116, 18, 116, 116, 0, IC_CONT, 0, A_PEOPLE); }
  if (lmsg[0]) { pbgfill(0, pxh_ - 70, pxw_, 70); pfit(lmsg, pxw_ / 2, pxh_ - 36, pxw_ - 60, 32, IF_REG, 255, 176, 176, 256, 0); } }
static void pdrawthread(void) {
  struct thread *t = thread(cur_key); const char *who = t ? t->who : cur_key; int bot, top = PHB, size = 40, lh = 54, bw = 760;
  pbgfill(0, 0, pxw_, pxh_); ptx = -1; bot = pcomposer(draft(cur_key), cantsend(who)); int ptx_ = ptx, pty0 = pty_; ptx = -1;
  int y = bot - 20 + scroll_, total = 0; long nextt = 0;
  for (int i = NM - 1; i >= 0; i--) { char k[WHOLEN]; mkkey(M[i].who, k); if (strcmp(k, cur_key)) continue; struct item *m = &M[i]; size_t z = strlen(m->text) + 1; uint32_t *u = malloc(z * sizeof *u); if (!u) return;
    int n = dec(m->text, u, z), nl = 0, wide = 0, nx;
    for (int j = 0;; j = nx) { int e = pwrap(u, n, j, bw - 76, size, IF_REG, &nx), x = ptextw(u + j, e - j, size, IF_REG); if (m->mms[0] && e - j >= 8 && u[j] == '[' && u[j + 1] == 'P' && u[j + 2] == 'h') x += itextw("  tap to view", 30, IF_MED); if (x > wide) wide = x; nl++; if (nx >= n) break; }
    int tm = !nextt || nextt - m->t > 300 || m->t - nextt > 300; nextt = m->t; int bh = nl * lh + 40, h = bh + 22 + (tm ? 56 : 0); y -= h; total += h;
    if (y < bot && y + h > top - 100) { int bx = m->in ? 40 : pxw_ - 40 - wide - 76, w = wide + 76;
      if (m->in) pglass(bx, y, w, bh, 44, 26, 34); else { rrgrad(bx, y, w, bh, 44, 160, 124, 232, 122, 88, 204, 256); rrstroke(bx, y, w, bh, 44, 2, 255, 255, 255, 60, 0); }
      int pk = 0, ly = y + 20 + lh / 2; for (int j = 0, q = 0; q < nl; q++, ly += lh, j = nx) { int e = pwrap(u, n, j, bw - 76, size, IF_REG, &nx);
        int ph = m->mms[0] && e - j >= 8 && u[j] == '[' && u[j + 1] == 'P' && u[j + 2] == 'h' && u[j + 3] == 'o' && u[j + 4] == 't' && u[j + 5] == 'o' && u[j + 6] == ',';
        int x = bx + 38 + itext32(u + j, e - j, bx + 38, ly, size, ph ? IF_SEMI : IF_REG, 255, 255, 255, 256, 1);
        if (ph) { itext("  tap to view", x, ly, 30, IF_MED, 255, 255, 255, 190, 1); if (ly - lh / 2 >= top && ly + lh / 2 <= bot) pzone(bx, ly - lh / 2, w, lh, A_PHOTO, i * 64 + (pk < 63 ? pk : 63)); pk++; } }
      if (tm) { char s[40]; when(m->t, s, 1); itext(s, m->in ? 60 : pxw_ - 60, y + bh + 22 + 28, 28, IF_REG, TXT, 150, m->in ? 1 : 2); } }
    free(u); }
  int vis = bot - 20 - top - 20; maxscroll = total > vis ? total - vis : 0; if (scroll_ > maxscroll) scroll_ = maxscroll;
  pbgfill(0, bot - 10, pxw_, 10); pcomposer(draft(cur_key), cantsend(who)); ptx = ptx_; pty_ = pty0;
  pheader("Back", A_BACK, disp(who), dialable(who) ? "Info" : 0, A_INFO); pcaret(); }
static void pdrawnew(void) {
  pbgfill(0, 0, pxw_, pxh_); ptx = -1; int top = pcomposer(draft(""), 0), cx = ptx, cy = pty_;
  pheader("Back", A_BACK, "New text", 0, 0); pglass(30, PHB + 20, pxw_ - 60, 124, 62, 24, 36); itext("To", 80, PHB + 82, 36, IF_MED, LAV, 256, 1);
  if (todr.n) itext32(todr.t, todr.n, 160, PHB + 82, 40, IF_REG, TXT, 256, 1); else itext(NCT ? "Phone number or name" : "Phone number", 160, PHB + 82, 40, IF_REG, TXT, 120, 1);
  pzone(0, PHB, pxw_, 164, A_TO, 0);
  char q[200]; utf8out(todr.t, todr.n, q, sizeof q);
  for (int i = 0, y = PHB + 180; i < NCT && y + 150 < top; i++) if (matches(q, &CT[i])) { pglass(30, y, pxw_ - 60, 140, 50, 16, 26); pavatar(56, y + 22, 96, CT[i].num, CT[i].name);
      pfit(CT[i].name, 180, y + 50, pxw_ - 260, 40, IF_MED, TXT, 256, 1); itext(CT[i].num, 180, y + 98, 30, IF_REG, TXT, 160, 1); pzone(30, y, pxw_ - 60, 140, A_PICK, i); y += 156; }
  if (focus_to) { ptx = 160 + ptextw(todr.t, todr.cur, 40, IF_REG); pty_ = PHB + 82; } else { ptx = cx; pty_ = cy; } pcaret(); maxscroll = 0; }
static void pdrawpeople(void) {
  int top = PHB + 20, rh = 160, ph_ = pxh_ - top - 30, tot = NCT * rh, maxs = tot > ph_ ? tot - ph_ : 0; if (scroll_ > maxs) scroll_ = maxs; if (scroll_ < 0) scroll_ = 0; maxscroll = maxs;
  pbgfill(0, 0, pxw_, pxh_);
  if (!NCT) { itext("No contacts yet", pxw_ / 2, pxh_ / 2 - 40, 42, IF_MED, TXT, 200, 0); itext("Tap Add, or Info in a conversation", pxw_ / 2, pxh_ / 2 + 30, 32, IF_REG, TXT, 150, 0); }
  else pglass(30, top - scroll_ > top - 60 ? top - scroll_ : top - 60, pxw_ - 60, tot - scroll_ < ph_ ? tot - (scroll_ > 60 ? scroll_ - 60 : 0) : ph_ + 60, 60, 18, 30);
  for (int i = 0; i < NCT; i++) { int y = top - scroll_ + i * rh; if (y + rh < top - 60 || y > pxh_) continue; struct contact *c = &CT[i];
    pavatar(66, y + 26, 108, c->num, c->name); pfit(c->name, 210, y + 58, pxw_ - 290, 42, IF_MED, TXT, 256, 1); itext(c->num, 210, y + 110, 30, IF_REG, TXT, 160, 1);
    if (i < NCT - 1) rrfill(210, y + rh - 1, pxw_ - 270, 2, 1, 255, 255, 255, 18); pzone(30, y, pxw_ - 60, rh, A_PERSON, i); }
  pheader("Back", A_BACK, "Contacts", "Add", A_ADD); }
static void pbutton(int x, int y, int w, int h, const char *s, int kind, int act) { // kind 0 glass, 1 purple, 2 green, 3 red
  static const unsigned char k[4][6] = {{0}, {167, 132, 236, 118, 82, 196}, {95, 209, 139, 46, 158, 94}, {255, 122, 107, 216, 57, 43}};
  if (!kind) pglass(x, y, w, h, h / 2, 22, 34); else { rrgrad(x, y, w, h, h / 2, k[kind][0], k[kind][1], k[kind][2], k[kind][3], k[kind][4], k[kind][5], 256); rrstroke(x, y, w, h, h / 2, 3, 255, 255, 255, 64, 0); }
  pfit(s, x + w / 2, y + h / 2, w - 40, 40, IF_MED, 255, 255, 255, 256, 0); pzone(x, y, w, h, act, 0); }
static void pdrawperson(void) {
  const char *n = ct_find(CT, NCT, pnum); int hw = (pxw_ - 90) / 2; maxscroll = 0; pbgfill(0, 0, pxw_, pxh_); pheader("Back", A_BACK, n ? n : pnum, 0, 0);
  pavatar(pxw_ / 2 - 120, PHB + 40, 240, pnum, n); pfit(n ? n : "Not in your contacts", pxw_ / 2, PHB + 360, pxw_ - 80, n ? 64 : 44, n ? IF_LIGHT : IF_REG, TXT, n ? 256 : 170, 0);
  itext(pnum, pxw_ / 2, PHB + 440, 36, IF_REG, TXT, 180, 0);
  int y = PHB + 520; pbutton(30, y, hw, 140, "Text", 1, A_PTEXT); pbutton(60 + hw, y, hw, 140, "Call", 2, A_PCALL);
  pbutton(30, y + 170, hw, 140, n ? "Edit" : "Save contact", 0, A_PEDIT); if (n) pbutton(60 + hw, y + 170, hw, 140, pdel ? "Tap again to delete" : "Delete", pdel ? 3 : 0, A_PDEL);
  if (pnote[0]) pfit(pnote, pxw_ / 2, y + 380, pxw_ - 80, 32, IF_REG, TXT, 190, 0); }
static void pfield(int y, const char *label, struct draft *d, int on, int act, const char *hint) {
  itext(label, 50, y + 24, 32, IF_MED, on ? 201 : 244, on ? 182 : 241, on ? 242 : 250, on ? 256 : 170, 1); pglass(30, y + 56, pxw_ - 60, 124, 62, on ? 32 : 20, on ? 48 : 30);
  if (d->n) itext32(d->t, d->n, 80, y + 118, 40, IF_REG, TXT, 256, 1); else itext(hint, 80, y + 118, 40, IF_REG, TXT, 110, 1); pzone(0, y, pxw_, 190, act, 0);
  if (on) { ptx = 80 + ptextw(d->t, d->cur, 40, IF_REG); pty_ = y + 118; } }
static void pdrawedit(void) {
  maxscroll = 0; pbgfill(0, 0, pxw_, pxh_); pheader("Back", A_BACK, eold[0] ? "Edit contact" : "New contact", 0, 0); ptx = -1;
  pfield(PHB + 30, "Name", &ename, !efocus, A_FNAME, "Their name"); pfield(PHB + 250, "Number", &enumb, efocus, A_FNUM, "Phone number, with the area code");
  pbutton(30, PHB + 500, pxw_ - 60, 140, "Save", 1, A_SAVE); if (enote[0]) pfit(enote, pxw_ / 2, PHB + 700, pxw_ - 80, 32, IF_REG, 255, 176, 176, 256, 0); pcaret(); }
static void pxdraw(void) { // one frame, when altos-term has taken the last one
  if (tf < 0 || !fb || pxh_ <= 0) return; if (pxwait) { pxdirty = 1; return; }
  for (int again = 0; again < 2; again++) { NZ = 0; ptx = -1; int s = scroll_;
    if (view == LIST) pdrawlist(); else if (view == THREAD) pdrawthread(); else if (view == NEW) pdrawnew(); else if (view == PEOPLE) pdrawpeople(); else if (view == PERSON) pdrawperson(); else pdrawedit();
    if (s == scroll_) break; }
  pxdirty = 0; pxwait = 1; tfsend(TF_FRAME, pxh_, -1); }
