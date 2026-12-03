p='os/altos-term.c';s=open(p).read()
def rep(a,b):
    global s
    assert s.count(a)==1,(s.count(a),a); s=s.replace(a,b)
rep('#ifndef PIN_ROUNDS','''#ifndef POWEROFF
#define POWEROFF() (sync(), kill(1, SIGUSR2)) /* busybox init: stop everything, unmount, power off */
#endif
#ifndef PIN_ROUNDS''')
rep('K_NOPIN, K_PAD }','K_NOPIN, K_OFF, K_PAD }')
rep('''   {{K_SETPIN,0,1,0}},
   {{K_NOPIN,"Remove PIN",1,0}},
''','''   {{K_SETPIN,0,1,0},{K_NOPIN,"Remove PIN",1,0}},
   {{K_OFF,0,1,0}},
''')
rep('static int haspin(void) {','''static long offt; /* when Power off was first tapped, 0 if not armed */
static int plugged(void);
static int haspin(void) {''')
rep('  if (k->c == K_SETPIN) s =','''  if (k->c == K_OFF) s = !offt ? "Power off" : plugged() ? "Plugged in: may restart. Tap" : "Tap again to power off";
  if (k->c == K_SETPIN) s =''')
rep('static void saveui(void)','static int plugged(void) { return rdint("/sys/class/power_supply/usb/online", 0) > 0; }\nstatic void saveui(void)')
rep('static void pinscreen(int m) { ui = m;','static void pinscreen(int m) { ui = m; offt = 0;')
rep('  on = o; if (on) {','  offt = 0; on = o; if (on) {')
rep('static void press(struct key *k) {\n','''static void poweroff_tap(void) { /* two separate taps, 0.4 to 4 s apart */
  long d = now() - offt; if (offt && d < 400) return;
  if (!offt || d > 4000) { offt = now(); drawkb(); return; }
  offt = 0; saveui(); dropt(); ui = 6; rect(0, 0, W, H, 20, 20, 19); ctext("Powering off...", H / 2, 48, 234, 230, 222); dirty = 1; v.yoffset = 0; ioctl(fbd, FBIOPAN_DISPLAY, &v); POWEROFF();
}
static void offtick(void) { if (offt && now() - offt > 4000) { offt = 0; if (!ui && sym == 2) drawkb(); } }
static void press(struct key *k) {
  if (k->c != K_OFF && offt) { offt = 0; if (sym == 2) drawkb(); }
''')
rep('    case K_SETPIN: msg','    case K_OFF: poweroff_tap(); return;\n    case K_SETPIN: msg')
rep('static void pintap(int x, int y) {\n','static void pintap(int x, int y) {\n  if (ui == 6) return; /* shutting down */\n')
rep('static void status(int force) {\n','static void status(int force) {\n  if (ui == 6) return;\n')
rep('    if (dirty && on) a = 0;','    offtick(); if (offt && a > 200) a = 200;\n    if (dirty && on) a = 0;')
rep('static void setpower(int o) {\n','static void setpower(int o) {\n  if (ui == 6) return;\n')
rep('&& !ui && on) show(t);','&& t->k->c != K_OFF && !ui && on) show(t);')
open(p,'w').write(s)
p='os/tests/altos-term-test.c';s=open(p).read()
rep('#define main altos_main','static int pwr;\n#define POWEROFF() (pwr++)\n#define main altos_main')
rep('CK("set pin opens",ui==3)','''CK("set pin opens",ui==3);leave();
sym=2;drawkb();tap(K_OFF);CK("one tap only arms",!pwr&&offt);shot("off.png");tap(K_OFF);CK("instant double tap ignored",!pwr);
offt=now()-4500;offtick();CK("arming expires",!offt&&!pwr);tap(K_OFF);CK("rearms",!pwr&&offt);tap(K_BRI);CK("other key disarms",!offt);
tap(K_OFF);setpower(0);setpower(1);CK("screen off disarms",!offt&&!pwr);sym=2;drawkb();tap(K_OFF);offt=now()-4500;tap(K_OFF);CK("late tap only rearms",!pwr&&offt);
dn(0,K_OFF);offt=now()-1000;ttick();tup(&T[0]);CK("holding does not power off",!pwr);offt=0;drawkb();
tap(K_OFF);offt-=1000;tap(K_OFF);CK("second tap powers off once",pwr==1&&ui==6);tap(K_OFF);setpower(0);PT(0);CK("nothing works while shutting down",pwr==1&&ui==6&&on);NOINPUT("power off sends nothing");
shot("bye.png");ui=0;leave();sym=2;drawkb();offt=0;tap(K_OFF);T[0].x=1000;T[0].y=20;tdown(&T[0]);tup(&T[0]);offt=0;sym=2;drawkb();tap(K_SETPIN);CK("pin screen disarms",ui==3&&!offt)''')
# PT is needed earlier now
d='#define PT(i) do{T[0].x=60+(i)%3*330+150;T[0].y=800+(i)/3*240+100;tdown(&T[0]);tup(&T[0]);}while(0)\n'
assert s.count(d)==1;s=s.replace(d,'').replace('static int pwr;',d+'static int pwr;',1)
s=s.replace('if(!haspin())esc++;','if(!haspin())esc++;if(pwr>1)pwr=1;if(ui==6){ui=1;drawpin();}')
open(p,'w').write(s)
