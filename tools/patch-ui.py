p='os/altos-term.c';s=open(p).read()
def rep(a,b,n=1):
    global s
    assert s.count(a)==n,(s.count(a),a); s=s.replace(a,b)
rep('#include <time.h>\n','#include <time.h>\n#include <crypt.h>\n#include <sys/random.h>\n#include <sys/stat.h>\n')
rep('#include FT_FREETYPE_H\n','''#include FT_FREETYPE_H

#ifndef PIN_FILE
#define PIN_FILE "/etc/altos/pin"
#define FAIL_FILE "/var/lib/altos/pin-fails"
#define UI_FILE "/var/lib/altos/ui.conf"
#endif
#ifndef PIN_ROUNDS
#define PIN_ROUNDS 100000
#endif
''')
rep('TOPY = 8, KBY','TOPY = 52, KBY')
rep('shift, ctrl, alt, sym, hidden;','shift, ctrl, alt, sym, hidden, ui; /* ui: 0 terminal, else a PIN screen */\nstatic int bright = 200, sleepi = 2; static const int sleeps[] = {30, 60, 120, 300, 0}; static long last_in;')
rep('static void cell(int row, int col) {\n','static void cell(int row, int col) {\n  if (ui) return; /* nothing from the terminal may show on the lock screen */\n')
rep('O_WRONLY); if (d >= 0) { dprintf(d, "%d", n)','O_WRONLY | O_CLOEXEC); if (d >= 0) { dprintf(d, "%d", n)')
rep('K_PGUP, K_PGDN, K_DEL, K_PAD }','K_PGUP, K_PGDN, K_DEL, K_DIM, K_BRI, K_SLEEP, K_LOCK, K_SETPIN, K_NOPIN, K_PAD }')
rep('static struct key rows[2][KROWS][11]','static struct key rows[3][KROWS][11]')
rep('   BOTTOM("abc")}};','''   BOTTOM("abc")},
  /* settings page, opened by tapping the status line */
  {{{K_DIM,"Dimmer",1,0},{K_BRI,"Brighter",1,0}},
   {{K_SLEEP,0,1,0}},
   {{K_LOCK,"Lock now",1,0}},
   {{K_SETPIN,0,1,0}},
   {{K_NOPIN,"Remove PIN",1,0}},
   {{K_SYM,"Close",1,0}}}};''')
rep('''  if (k->c == K_SHIFT && shift == 2) s = "CAPS";
  uint32_t cp[8]; int n = 0; for (const uint8_t *p = (const uint8_t *)s; *p && n < 8;)''','''  if (k->c == K_SHIFT && shift == 2) s = "CAPS";
  char lb[32]; if (k->c == K_SLEEP) { int q = sleeps[sleepi]; if (!q) snprintf(lb, 32, "Screen off: never"); else snprintf(lb, 32, q < 60 ? "Screen off: %d sec" : "Screen off: %d min", q < 60 ? q : q / 60); s = lb; }
  if (k->c == K_SETPIN) s = haspin() ? "Change PIN" : "Set PIN";
  if (k->c == K_LOCK && !haspin()) s = "Screen off (no PIN set)";
  uint32_t cp[32]; int n = 0; for (const uint8_t *p = (const uint8_t *)s; *p && n < 32;)''')
rep('static void drawkey(struct key *k','''static int haspin(void) { struct stat t; return !(stat(PIN_FILE, &t) && errno == ENOENT); } /* unreadable counts as set: fail closed */
static void drawkey(struct key *k''')
rep('gen++; dirty = 1; if (hidden) return;','gen++; dirty = 1; if (hidden || ui) return;')
rep('static void popup(struct touch *t, int c) {\n','static void popup(struct touch *t, int c) {\n  if (ui) return;\n')
rep('if (t->gen != gen || !t->k || hidden)','if (t->gen != gen || !t->k || hidden || ui)')
rep('static void press(struct key *k) {\n','''/* ---- settings, status line, sleep and PIN lock ---- */
static int rdint(const char *f, int def) { char b[32]; int d = open(f, O_RDONLY | O_CLOEXEC), n; if (d < 0) return def; n = read(d, b, 31); close(d); if (n <= 0) return def; b[n] = 0; return atoi(b); }
static int rdstr(const char *f, char *b, int z) { int d = open(f, O_RDONLY | O_CLOEXEC), n = -1; b[0] = 0; if (d < 0) return -1; n = read(d, b, z - 1); close(d); if (n < 0) n = 0; b[n] = 0; b[strcspn(b, "\\n")] = 0; return n; }
static int wrfile(const char *f, const char *t) { /* atomic, root-only */
  char n[128]; snprintf(n, 128, "%s.new", f); int d = open(n, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600), l = strlen(t); if (d < 0) return -1;
  int ok = write(d, t, l) == l && !fsync(d); close(d); if (!ok) { unlink(n); return -1; } return rename(n, f); }
static void saveui(void) { char b[32]; snprintf(b, 32, "%d %d\\n", bright, sleepi); wrfile(UI_FILE, b); }
static void loadui(void) { char b[32]; int x, y; if (rdstr(UI_FILE, b, 32) > 0 && sscanf(b, "%d %d", &x, &y) == 2) { if (x >= 10 && x <= 255) bright = x; if (y >= 0 && y < 5) sleepi = y; } }
static void text(const char *t, int x, int y, int r, int g, int b) { for (; *t; t++, x += CW) glyph((uint8_t)*t, x, y, CW, base, r, g, b, 38, 37, 35); }
static int ncpu = -1, cpuz[24]; static char stold[96];
static void status(int force) {
  char p[80], t[96], bs[24], w[16];
  if (ncpu < 0) { ncpu = 0; for (int i = 0; i < 64 && ncpu < 24; i++) { snprintf(p, 80, "/sys/class/thermal/thermal_zone%d/type", i); if (rdstr(p, t, 40) > 0 && !strncmp(t, "cpu", 3) && strstr(t, "-usr")) cpuz[ncpu++] = i; } }
  int hot = -1; for (int i = 0; i < ncpu; i++) { snprintf(p, 80, "/sys/class/thermal/thermal_zone%d/temp", cpuz[i]); int q = rdint(p, -1) / 1000; if (q > hot) hot = q; }
  int cap = rdint("/sys/class/power_supply/battery/capacity", -1), bt = rdint("/sys/class/power_supply/battery/temp", -10000) / 10;
  rdstr("/sys/class/power_supply/battery/status", bs, 24); rdstr("/sys/class/net/wlan0/operstate", w, 16);
  int chg = !strcmp(bs, "Charging") || !strcmp(bs, "Full"), wifi = !strcmp(w, "up");
  snprintf(t, 96, "%d%%%s  batt %dC  cpu %dC  wifi %s", cap, chg ? "+" : "", bt, hot, wifi ? "on" : "off");
  if (!force && !strcmp(t, stold)) return;
  strcpy(stold, t); rect(0, 0, W, TOPY - 6, 38, 37, 35);
  int bad = (cap >= 0 && cap <= 15 && !chg) || hot >= 70 || bt >= 45;
  text(t, 14, 5, bad ? 240 : 200, bad ? 110 : 196, bad ? 90 : 186); if (!ui) text("Menu", W - 14 - 4 * CW, 5, 217, 119, 87);
  dirty = 1;
}
static char pin[9], pin1[9], msg[48]; static int pinl, fails; static long until; /* until: end of the wrong-PIN delay */
static void wipe(void) { explicit_bzero(pin, sizeof pin); pinl = 0; }
static void ctext(const char *t, int y, int size, int r, int g, int b) { uint32_t cp[48]; int n = 0; while (t[n] && n < 48) { cp[n] = (uint8_t)t[n]; n++; } label(cp, n, W / 2, y, size, r, g, b, 20, 20, 19); }
static void padkey(int i, const char *l) { uint32_t cp[8]; int n = 0, x = 60 + i % 3 * 330, y = 800 + i / 3 * 240; if (!*l) return; rrect(x, y, 300, 210, 58, 57, 54); while (l[n]) { cp[n] = (uint8_t)l[n]; n++; } label(cp, n, x + 150, y + 105, n == 1 ? 72 : 40, 240, 238, 230, 58, 57, 54); }
static void drawpin(void) {
  static const char *title[] = {"", "AltOS is locked", "Enter current PIN", "New PIN, 4 to 8 digits", "Enter it again", "PIN to remove lock"};
  static const char *d[] = {"1","2","3","4","5","6","7","8","9","","0","Del","","OK",""};
  rect(0, 0, W, H, 20, 20, 19); status(1); ctext(title[ui], 360, 48, 234, 230, 222); ctext(msg, 480, 32, 217, 119, 87);
  for (int i = 0; i < pinl; i++) rrect(W / 2 - pinl * 30 + i * 60 + 16, 590, 28, 28, 217, 119, 87);
  for (int i = 0; i < 15; i++) padkey(i, i == 9 && ui != 1 ? "Cancel" : d[i]);
  dirty = 1;
}
static void dropt(void) { for (int i = 0; i < 10; i++) { T[i].k = 0; T[i].text = 0; T[i].done = 1; } gen++; }
static void pinscreen(int m) { ui = m; wipe(); dropt(); shift = ctrl = alt = 0; drawpin(); }
static void leave(void) { wipe(); explicit_bzero(pin1, sizeof pin1); msg[0] = 0; dropt(); ui = 0; sym = 0; rect(0, 0, W, H, 20, 20, 19); status(1); VTermRect all = {0, ROWS, 0, COLS}; vterm_screen_flush_damage(vs); damage(all, 0); drawkb(); }
static void lock(void) { if (!haspin()) return; explicit_bzero(pin1, sizeof pin1); msg[0] = 0; pinscreen(1); }
static int same(const char *a, const char *b) { size_t n = strlen(a), x = n ^ strlen(b); for (size_t i = 0; i < n && b[i]; i++) x |= (unsigned char)(a[i] ^ b[i]); return !x; }
static int checkpin(void) { char h[160]; if (rdstr(PIN_FILE, h, 160) < 20 || strncmp(h, "$6$", 3)) return 0; char *c = crypt(pin, h); return c && same(c, h); }
static int storepin(void) {
  static const char a[] = "./0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"; unsigned char r[16]; char s[64], h[160];
  if (getrandom(r, 16, 0) != 16) return -1;
  int n = snprintf(s, 64, "$6$rounds=%d$", PIN_ROUNDS); for (int i = 0; i < 16; i++) s[n++] = a[r[i] & 63]; s[n] = 0;
  char *c = crypt(pin, s); if (!c || strncmp(c, "$6$", 3) || strlen(c) > 150) return -1; snprintf(h, 160, "%s\\n", c); return wrfile(PIN_FILE, h); }
static void penalty(void) { int d = fails < 5 ? 0 : fails < 8 ? 30 : fails < 12 ? 300 : 1800; until = d ? now() + d * 1000L : 0; }
static void setfails(int n) { char b[16]; fails = n; snprintf(b, 16, "%d\\n", n); wrfile(FAIL_FILE, b); penalty(); }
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
  int c = (x - 60) / 330, r = (y - 800) / 240; if (x < 60 || y < 800 || c > 2 || r > 4 || (x - 60) % 330 >= 300 || (y - 800) % 240 >= 210) return;
  int i = r * 3 + c; if (i == 13) { pinok(); return; }
  if (i == 9 && ui != 1) { leave(); return; }
  if (i == 11) { if (pinl) pin[--pinl] = 0; } else if (i <= 8 || i == 10) { if (pinl < 8) { pin[pinl++] = i == 10 ? '0' : '1' + i; pin[pinl] = 0; } } else return;
  drawpin();
}
static void setpower(int o) {
  last_in = now(); if (o == on) return;
  on = o; if (on) { ioctl(fbd, FBIOBLANK, FB_BLANK_UNBLANK); status(1); dirty = 1; ioctl(fbd, FBIOPAN_DISPLAY, &v); light(bright); }
  else { light(0); if (ui != 1) { if (haspin()) lock(); else if (ui) leave(); else dropt(); } else { wipe(); drawpin(); } ioctl(fbd, FBIOPAN_DISPLAY, &v); ioctl(fbd, FBIOBLANK, FB_BLANK_POWERDOWN); }
}
static int idle(void) { /* sleep timer; returns the longest the poll may wait */
  if (!on || !sleeps[sleepi]) return 5000;
  for (int i = 0; i < 10; i++) if (T[i].down) { last_in = now(); break; }
  long left = last_in + sleeps[sleepi] * 1000L - now(); static int dimmed;
  if (left <= 0) { dimmed = 0; setpower(0); return 5000; }
  if (left <= 8000) { if (!dimmed) { light(bright < 20 ? bright : bright / 4 > 10 ? bright / 4 : 10); dimmed = 1; } } else if (dimmed) { light(bright); dimmed = 0; }
  long w = left > 8000 ? left - 8000 : left; return w < 5000 ? (w < 20 ? 20 : (int)w) : 5000;
}
static void press(struct key *k) {
''')
rep('    case K_SYM: sym = !sym; drawkb(); return;\n','''    case K_SYM: sym = !sym; if (sym && k >= &rows[2][0][0]) sym = 0; drawkb(); return;
    case K_DIM: bright = bright > 130 ? bright - 40 : bright > 30 ? bright - 20 : 10; light(bright); saveui(); return;
    case K_BRI: bright = bright < 30 ? bright + 20 : bright < 110 ? bright + 20 : bright + 40; if (bright > 255) bright = 255; light(bright); saveui(); return;
    case K_SLEEP: sleepi = (sleepi + 1) % 5; saveui(); drawkb(); return;
    case K_LOCK: setpower(0); return;
    case K_SETPIN: msg[0] = 0; pinscreen(haspin() ? 2 : 3); return;
    case K_NOPIN: if (haspin()) { msg[0] = 0; pinscreen(5); } return;
''')
rep('static void tdown(struct touch *t) {\n','''static void tdown(struct touch *t) {
  if (ui) { t->down = 1; t->k = 0; t->text = t->moved = t->big = 0; t->done = 1; pintap(t->x, t->y); return; }
  if (t->y < TOPY) { for (int i = 0; i < 10; i++) if (T[i].down && &T[i] != t) commit(&T[i]); t->down = 1; t->k = 0; t->text = t->moved = t->big = 0; t->done = 1; sym = sym == 2 ? 0 : 2; if (hidden) sethidden(0); else drawkb(); return; }
''')
rep("t->k->c != K_CTRL && t->k->c != K_ALT) show(t);","t->k->c != K_CTRL && t->k->c != K_ALT && t->k->c != K_SLEEP && !ui && on) show(t);")
rep("  t->done = 1; press(t->k);\n  if (t->k->c","  t->done = 1; press(t->k); if (!t->k) return; /* the press opened another screen */\n  if (t->k->c")
rep("if (n - t->t > REP_MS) { press(t->k); t->t","if (n - t->t > REP_MS) { press(t->k); if (!t->k) continue; t->t")
rep("rect(0, 0, W, H, 20, 20, 19); vterm_set_size(vt, ROWS, COLS);","rect(0, 0, W, H, 20, 20, 19); status(1); vterm_set_size(vt, ROWS, COLS);")
rep('  ioctl(fbd, FBIOBLANK, FB_BLANK_UNBLANK); light(200);\n  int slot','''  loadui(); fails = rdint(FAIL_FILE, 0); if (fails < 0) fails = 99; penalty(); status(1); lock(); /* start locked if a PIN is set */
  ioctl(fbd, FBIOBLANK, FB_BLANK_UNBLANK); light(bright); last_in = now(); long nextst = 0;
  int slot''')
rep('if (poll(p, 3, ttick()) < 0 && errno != EINTR) break;','''int a = ttick(), b_ = idle(); if (a < 0 || b_ < a) a = b_;
    if (dirty && on) a = 0;
    if (poll(p, 3, a) < 0) { if (errno != EINTR) break; continue; }
    if (on && now() >= nextst) { status(0); nextst = now() + 5000; }''')
rep('''{
      on = !on; if (on) { ioctl(fbd, FBIOBLANK, FB_BLANK_UNBLANK); light(200); dirty = 1; } else { light(0); ioctl(fbd, FBIOBLANK, FB_BLANK_POWERDOWN); } }''','setpower(!on);')
rep('if (tid[s] >= 0 && !T[s].down) { if (on) tdown(&T[s]); }','if (tid[s] >= 0 && !T[s].down) { if (on) { last_in = now(); tdown(&T[s]); } }')
open(p,'w').write(s)
