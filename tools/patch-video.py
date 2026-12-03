p='os/altos-term.c';s=open(p).read()
def rep(a,b):
    global s
    assert s.count(a)==1,(s.count(a),a); s=s.replace(a,b)
rep('#include <sys/stat.h>\n','#include <sys/stat.h>\n#include <sys/socket.h>\n#include "altos-video.h"\n')
rep('#ifndef PIN_ROUNDS','#ifndef VIDEO_CMD\n#define VIDEO_CMD "/usr/bin/altos-video"\n#endif\n#ifndef PIN_ROUNDS')
rep('static void cell(int row, int col) {\n','''/* ---- video: the player never touches the screen; frames are drawn here and only when vmay() ---- */
static int vsock = -1, vshow, vrate, vhot, drawing; static pid_t vpid; static uint8_t *vmem; static uint32_t vepoch; static long vsec;
static int vmay(void) { return vsock >= 0 && ui == 0 && on && !drawing; }
static void cell(int row, int col) {
  if (vshow && TOPY + row * CH < TOPY + VH) return; /* under the picture */
''')
rep('K_OFF, K_PAD }','K_OFF, K_VID, K_PAD }')
rep('   {{K_SYM,"Close",1,0}}}};','   {{K_VID,0,1,0},{K_SYM,"Close",1,0}}}};')
rep('  if (k->c == K_SETPIN) s =','  if (k->c == K_VID) s = vsock >= 0 ? "Stop YouTube" : "Start YouTube";\n  if (k->c == K_SETPIN) s =')
rep('static void poweroff_tap(void) {','''static void vsend(uint32_t type, uint32_t a) { struct vmsg m = {VMAGIC, type, a, vepoch}; if (vsock >= 0) send(vsock, &m, sizeof m, MSG_DONTWAIT | MSG_NOSIGNAL); }
static void vredraw(void) { if (ui || !on) return; rect(0, TOPY - 6, W, VH + 12, 20, 20, 19); status(1); VTermRect r = {0, ROWS, 0, COLS}; vterm_screen_flush_damage(vs); damage(r, 0); }
static void vhide(void) { if (vshow) { vshow = 0; vredraw(); } }
static void vdrain(void) { char b[64]; for (int i = 0; i < 256 && vsock >= 0 && recv(vsock, b, sizeof b, MSG_DONTWAIT | MSG_TRUNC) > 0; i++); }
/* Called whenever the picture must vanish (lock, screen off, power off). Old frames carry an old epoch and are dropped. */
static void vblock(void) { if (vsock < 0) return; vshow = 0; vepoch++; vsend(V_PAUSE, 0); vdrain(); }
static void vallow(void) { if (vmay()) vsend(V_EPOCH, 0); }
static void vend(void) {
  if (vsock < 0) return;
  vsend(V_STOP, 0); close(vsock); vsock = -1; vepoch++; if (vmem) munmap(vmem, VFRAME * VSLOTS); vmem = 0;
  if (vpid > 0) { kill(-vpid, SIGTERM); for (int i = 0; i < 10 && waitpid(vpid, 0, WNOHANG) == 0; i++) usleep(20000); if (waitpid(vpid, 0, WNOHANG) == 0) { kill(-vpid, SIGKILL); waitpid(vpid, 0, 0); } }
  vpid = 0; vhide(); if (!ui && sym == 2) drawkb();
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
  close(s); close(m); if (p < 0) { vend(); return; } setpgid(p, p); vpid = p; vallow();
}
static void vframe(uint32_t slot) {
  const uint32_t *f = (const uint32_t *)(vmem + VFRAME * slot); uint32_t al = v.transp.length ? 255u << v.transp.offset : 0;
  for (int y = 0; y < VH; y++) { uint32_t *d = (uint32_t *)(fb + (size_t)(TOPY + y) * ST); const uint32_t *q = f + (size_t)y * VW; for (int x = 0; x < VW && x < W; x++) d[x] = (q[x] & 0xffffff) | al; }
  rect(W - 84, TOPY, 84, 60, 20, 20, 19); text("X", W - 52, TOPY + 10, 240, 238, 230); dirty = 1;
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
static void vheat(int hot) { if (vsock < 0) return; if (hot >= 57 && !vhot) { vhot = 1; vsend(V_PAUSE, 0); } else if (hot >= 0 && hot < 47) vhot = 0; }
static void poweroff_tap(void) {''')
rep('static void status(int force);\n','static void status(int force);\nstatic void vheat(int hot), vblock(void), vallow(void), vend(void), vredraw(void);\n')
rep("  int cap = rdint(\"/sys/class/power_supply/battery/capacity\"","  vheat(hot);\n  int cap = rdint(\"/sys/class/power_supply/battery/capacity\"")
rep('static void pinscreen(int m) { ui = m; offt = 0;','static void pinscreen(int m) { vblock(); ui = m; offt = 0;')
rep('damage(all, 0); drawkb(); }\nstatic void lock','damage(all, 0); drawkb(); vallow(); }\nstatic void lock')
rep('  offt = 0; on = o; if (on) {','  if (!o) vblock();\n  offt = 0; on = o; if (on) {')
rep('ioctl(fbd, FBIOPAN_DISPLAY, &v); light(bright); }\n  else','ioctl(fbd, FBIOPAN_DISPLAY, &v); light(bright); vallow(); }\n  else')
rep('  offt = 0; saveui(); dropt(); ui = 6;','  offt = 0; saveui(); dropt(); vblock(); vend(); ui = 6;')
rep('    case K_OFF: poweroff_tap(); return;','    case K_OFF: poweroff_tap(); return;\n    case K_VID: if (vsock >= 0) vend(); else vstart(); if (!ui) drawkb(); return;')
rep('&& t->k->c != K_OFF && !ui','&& t->k->c != K_OFF && t->k->c != K_VID && !ui')
rep("  if (!(t->k = hit(t->x, t->y, &t->kx","""  if (vhit(t->x, t->y)) { t->k = 0; t->text = 2; t->sp = t->x; return; } /* on the picture: nothing reaches the terminal */
  if (!(t->k = hit(t->x, t->y, &t->kx""")
rep("static void tmove(struct touch *t) {\n","static void tmove(struct touch *t) {\n  if (t->text == 2) { if (abs(t->x - t->sp) > 60) t->moved = 1; return; }\n")
rep("static void tup(struct touch *t) {\n","""static void tup(struct touch *t) {
  if (t->text == 2) { if (vshow && !ui && on) { if (t->moved) vsend(V_SEEK, 1000 + (t->x - t->sp) / 12); else if (t->x > W - 84 && t->y < TOPY + 60) { vsend(V_STOP, 0); vhide(); } else vsend(V_TOGGLE, 0); } t->down = t->text = 0; t->k = 0; return; }
""")
rep("rect(0, 0, W, H, 20, 20, 19); status(1); vterm_set_size","vshow = 0; rect(0, 0, W, H, 20, 20, 19); status(1); vterm_set_size")
rep("struct pollfd p[3] = {{pty_fd, POLLIN, 0}, {tfd, POLLIN, 0}, {pfd, POLLIN, 0}};","struct pollfd p[4] = {{pty_fd, POLLIN, 0}, {tfd, POLLIN, 0}, {pfd, POLLIN, 0}, {vsock, POLLIN, 0}};")
rep("poll(p, 3, a)","poll(p, 4, a)")
rep("    if (p[0].revents) {","    if (p[3].fd >= 0 && p[3].fd == vsock && p[3].revents) vread();\n    if (p[0].revents) {")
rep("fcntl(pty_fd, F_SETFL, O_NONBLOCK);","fcntl(pty_fd, F_SETFL, O_NONBLOCK); fcntl(pty_fd, F_SETFD, FD_CLOEXEC);")
rep("  int st = 0; waitpid(pid","  vend(); int st = 0; waitpid(pid")
s=s.replace("static int vsock = -1, vshow, vrate, vhot, drawing;","static int vsock = -1, vshow, vrate, vhot;").replace("ui == 0 && on && !drawing;","ui == 0 && on;")
open(p,'w').write(s)
