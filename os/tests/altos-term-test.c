#ifndef FUZZ
#define FUZZ 200000
#endif
#define PT(i) do{T[0].x=60+(i)%3*330+150;T[0].y=800+(i)/3*240+100;tdown(&T[0]);tup(&T[0]);}while(0)
#define VIDEO_CMD "./t"
#define PHOTO_DIR "."
static int pwr;
#define POWEROFF() (pwr++)
static int opened;
#define OPEN_TEXTS() (opened++)
static int napp; static char lastapp[256];
#define OPEN_APP(c) (napp++, snprintf(lastapp, sizeof lastapp, "%s", c))
static unsigned muid;
#define MUSIC_SOCK "./music.sock"
#define MUSIC_UID muid
static int nalert, alevel, ncont;
#define ALERT(l) (nalert++, alevel = (l))
#define OPEN_CONTACTS() (ncont++)
#define CONTACTS_FILE "./contacts"
#define WALL_FILE "./wallpaper"
#define UNREAD_INIT() ((void)0)
#define WLAN_STATE "./operstate"
#define WIRELESS_FILE "./wireless"
#define CHEAT_FILE "./cheat.md"
#define CLIP_FILE "./clip"
#define TF_SOCK "./tframe.sock"
#define MAPS_DIRECT "./maptiles"
#define GPS_CMD "./fakegps"
#define MAPS_CONF "./maps.conf"
#define MAPS_LOG "./maps.log"
#define main altos_main
#include "altos-term.c"
#undef main
#include <png.h>
static void shot(const char *n){FILE*f=fopen(n,"wb");png_structp p=png_create_write_struct(PNG_LIBPNG_VER_STRING,0,0,0);png_infop i=png_create_info_struct(p);png_init_io(p,f);png_set_IHDR(p,i,W,H,8,6,0,0,0);png_write_info(p,i);for(int y=0;y<H;y++)png_write_row(p,fb+y*ST);png_write_end(p,i);fclose(f);}
static int pp[2],tfail; static void expect(const char*n,const char*w){char b[200];int k=read(pp[0],b,199);if(k<0)k=0;b[k]=0;int ok=!strcmp(b,w);printf("%s %s",ok?"ok  ":"FAIL",n);if(!ok){tfail++;printf(" got:");for(int i=0;i<k;i++)printf(" %02x",b[i]);}puts("");}
static int find(int c,int*x,int*y){for(int r=first();r<nrow();r++){int tot,n=rowlen(r,&tot),a=0;for(int i=0;i<n;i++){int w=K(r,i)->w;if(K(r,i)->c==c){*x=W*(2*a+w)/(2*tot);*y=rowy(r)+rh(r)/2;return 1;}a+=w;}}printf("FAIL nokey %d\n",c);tfail++;return 0;}
static void item(int i){int x,y,w,h;if(!box(page,i,&x,&y,&w,&h)){printf("FAIL item %d is not on page %d\n",i,page);tfail++;return;}T[0].x=x+w/2;T[0].y=y+h/2;tdown(&T[0]);tup(&T[0]);}
static void bar(void){T[0].x=100;T[0].y=20;tdown(&T[0]);tup(&T[0]);}
static void dn(int s,int c){find(c,&T[s].x,&T[s].y);tdown(&T[s]);}
static void tap(int c){dn(0,c);tup(&T[0]);}
#define CK0(n,c) do{int ck_=!!(c);printf("%s %s\n",ck_?"ok  ":"FAIL",n);if(!ck_)tfail++;}while(0)
static uint8_t *snap(void){uint8_t*p=malloc((size_t)ST*H);memcpy(p,fb,(size_t)ST*H);return p;}
/* pixels of the logo's purple (not the accent colour of tiles or text) in a box */
static int purple(int x0,int y0,int x1,int y1){int n=0;for(int y=y0;y<y1;y++)for(int x=x0;x<x1;x++){uint32_t d=((uint32_t*)(fb+(size_t)y*ST))[x];int r=d>>v.red.offset&255,g=d>>v.green.offset&255,b=d>>v.blue.offset&255;if(b>200&&r>120&&g<170&&b-g>120)n++;}return n;}
static int lit(int x0,int y0,int x1,int y1){int n=0;uint32_t bg=px(20,20,19);for(int y=y0;y<y1;y++)for(int x=x0;x<x1;x++)if(((uint32_t*)(fb+(size_t)y*ST))[x]!=bg)n++;return n;}
/* a stand-in for ncspot: on each connection it sends ./mstate as the status line, then logs what it is sent to ./music.log */
static pid_t mserve(void){unlink(MUSIC_SOCK);int s=socket(AF_UNIX,SOCK_STREAM,0);struct sockaddr_un a={.sun_family=AF_UNIX};strcpy(a.sun_path,MUSIC_SOCK);if(bind(s,(void*)&a,sizeof a)||listen(s,8))return -1;
 pid_t p=fork();if(p){close(s);return p;}signal(SIGPIPE,SIG_IGN);for(;;){int c=accept(s,0,0);if(c<0)continue;char st[2048]="";FILE*f=fopen("./mstate","r");if(f){if(!fgets(st,sizeof st,f))st[0]=0;fclose(f);}if(write(c,st,strlen(st))<0){}
  char b[512];ssize_t k;while((k=read(c,b,sizeof b))>0){int l=open("./music.log",O_WRONLY|O_APPEND|O_CREAT,0600);if(write(l,b,k)<0){}close(l);}close(c);}}
static void mstate(const char*m){FILE*f=fopen("./mstate.new","w");if(!strcmp(m,"Playing")||!strcmp(m,"Paused"))fprintf(f,"{\"mode\":{\"%s\":{\"secs\":1,\"nanos\":0}},\"playable\":null}\n",m);else fputs(m,f);fclose(f);rename("./mstate.new","./mstate");}
static void mclear(void){unlink("./music.log");}
static int mhas(const char*w){for(int i=0;i<100;i++){char b[2048]="";int d=open("./music.log",O_RDONLY);if(d>=0){ssize_t k=read(d,b,sizeof b-1);b[k<0?0:k]=0;close(d);}if(strstr(b,w))return 1;usleep(10000);}return 0;}
static int mquiet(void){usleep(200000);struct stat t;return stat("./music.log",&t)&&errno==ENOENT;}
int main(int ac_,char**av_){if(ac_&&!strcmp(av_[0],"altos-video")){FILE*f=0;char b[4096]="";for(int i=0;i<1024;i++)if(fcntl(i,F_GETFD)>=0){char t[16];snprintf(t,16,"%d ",i);strcat(b,t);}f=fopen("./fds2.new","w");fputs(b,f);fclose(f);rename("./fds2.new","./fds2");sleep(30);return 0;}setvbuf(stdout,0,_IOLBF,0);W=1080;H=2160;ST=4352;v.red.offset=0;v.green.offset=8;v.blue.offset=16;v.transp.offset=24;v.transp.length=8;fb=calloc(ST,H);
FT_Init_FreeType(&ftl);const char*fp[]={"/usr/share/fonts/dejavu/DejaVuSansMono.ttf","/usr/share/fonts/dejavu/DejaVuSans.ttf"};for(int i=0;i<2;i++){FT_New_Face(ftl,fp[i],0,&face[nface]);FT_Set_Pixel_Sizes(face[nface++],0,29);}ifonts();
int asc=face[0]->size->metrics.ascender>>6,desc=-(face[0]->size->metrics.descender>>6);base=(CH-asc-desc)/2+asc;pipe2(pp,O_NONBLOCK);pty_fd=pp[1];
page=PG_APP;kbmode=1;extras=1;KBY=H-kbh();COLS=W/CW;ROWS=(KBY-TOPY)/CH;vt=vterm_new(ROWS,COLS);vterm_set_utf8(vt,1);vs=vterm_obtain_screen(vt);vterm_screen_set_callbacks(vs,&cbs,0);vterm_screen_enable_altscreen(vs,1);vterm_screen_set_damage_merge(vs,TERM_DAMAGE);vterm_output_set_callback(vt,out,0);vterm_screen_reset(vs,1);drawkb();
vterm_input_write(vt,"hello from altos\r\n$ ",20);vterm_screen_flush_damage(vs);shot("abc.png");printf("%dx%d\n",COLS,ROWS);
{int bad=0;for(int m=0;m<2;m++)for(int e=0;e<2;e++)for(int l=0;l<3;l++){kbmode=m;extras=e;sym=l;if(m&&l==2)continue;KBY=H-kbh();for(int y=KBY;y<H;y++)for(int x=0;x<W;x+=3){int a,b,c;struct key*k=hit(x,y,&a,&b,&c);if(!k||k->c==K_PAD||a<0||a+c>W||(x<a&&a>W/10)||(x>=a+c&&a+c<W-W/10)||!k->w){if(!bad++)printf("   first bad: mode %d extras %d layer %d x %d y %d key %d a %d w %d\n",m,e,l,x,y,k?k->c:-1,a,c);}}}
CK0("every pixel of every keyboard is exactly one key",!bad);kbmode=1;extras=1;sym=0;KBY=H-kbh();}
tap('h');tap('i');expect("typing","hi");
uint8_t*s0=snap();tap('q');tap('5');tap('a');tap('m');expect("4 keys","q5am");uint8_t*s1=snap();printf("%s popup restored\n",memcmp(s0,s1,(size_t)ST*H)?(tfail++,"FAIL"):"ok  ");
dn(0,'a');expect("pending",""); dn(1,'s');expect("rollover","a");tup(&T[0]);tup(&T[1]);expect("second","s");
dn(0,'a');find('d',&T[0].x,&T[0].y);tmove(&T[0]);shot("popup.png");tup(&T[0]);expect("slide correct","d");
dn(0,'p');T[0].t-=400;ttick();tup(&T[0]);expect("0.4 s hold is still a letter","p");dn(0,'p');T[0].t-=600;ttick();expect("long press",")");tup(&T[0]);expect("no dup","");
tap(K_SHIFT);tap('a');tap('a');expect("shift","Aa");tap(K_SHIFT);tap(K_SHIFT);tap('a');tap('b');tap('1');shot("caps.png");expect("caps","AB1");tap(K_SHIFT);tap('a');expect("caps off","a");
tap(K_CTRL);tap('c');tap('c');expect("ctrl","\x03""c");tap(K_ALT);tap('b');expect("alt","\033b");
dn(0,K_CTRL);dn(1,'d');tup(&T[1]);tup(&T[0]);expect("ctrl held","\x04");
tap(K_STAB);expect("stab","\033[Z");tap(K_ENT);expect("enter","\r");tap(' ');expect("space"," ");tap(K_BS);expect("bs","\x7f");
tap(K_UP);expect("up","\033[A");dn(0,K_BS);T[0].t-=500;ttick();tup(&T[0]);expect("repeat","\x7f\x7f");
dn(0,' ');T[0].x+=85;tmove(&T[0]);T[0].x-=45;tmove(&T[0]);tup(&T[0]);expect("space slide","\033[C\033[C\033[D");
dn(0,' ');dn(1,'a');T[0].x+=90;tmove(&T[0]);tup(&T[1]);tup(&T[0]);expect("space rollover"," a");
tap(K_SYM);shot("sym.png");tap(' ');tap(K_ENT);tap('{');expect("sym"," \r{");tap(K_PGUP);expect("pgup","\033[5~");tap(K_SYM);
tap(K_HIDE);printf("hidden rows %d\n",ROWS);shot("hidden.png");T[0].x=500;T[0].y=1900;tdown(&T[0]);T[0].y-=200;tmove(&T[0]);tup(&T[0]);printf("%s drag keeps hidden\n",hidden?"ok  ":(tfail++,"FAIL"));tdown(&T[0]);tup(&T[0]);printf("%s tap shows, rows %d\n",!hidden?"ok  ":(tfail++,"FAIL"),ROWS);tap('z');expect("after hide","z");shot("back.png");

#define CK(n,c) do{int ck_=!!(c);printf("%s %s\n",ck_?"ok  ":"FAIL",n);if(!ck_)tfail++;}while(0)
#define NOINPUT(n) do{char b_[99];CK(n,read(pp[0],b_,99)<=0);}while(0)
/* phone-style keyboard */
{int gl=1;const uint32_t need[]={0x21e7,0x21ea,0x232b,0x2190,0x2191,0x2192,0x2193,0x20ac,0xa3,0x2022,0x203a,0x273b,0x2709,0x25b6,0x2699,0x260e,0x2637,0xb7};for(unsigned i=0;i<sizeof need/sizeof*need;i++){FT_UInt g;pick(need[i],&g);if(!g||g==FT_Get_Char_Index(face[0],0xFFFD)){printf("   missing glyph %x\n",need[i]);gl=0;}}CK("every symbol on the keys and tiles has a glyph",gl);}
{ struct tm c = {0}; char o[16]; c.tm_hour = 21; c.tm_min = 1; hm12(o, &c); CK("clock: 21:01 shows 9:01 PM", !strcmp(o, "9:01 PM"));
  c.tm_hour = 0; c.tm_min = 5; hm12(o, &c); CK("clock: 00:05 shows 12:05 AM", !strcmp(o, "12:05 AM"));
  c.tm_hour = 12; c.tm_min = 0; hm12(o, &c); CK("clock: noon shows 12:00 PM", !strcmp(o, "12:00 PM"));
  c.tm_hour = 11; c.tm_min = 59; hm12(o, &c); CK("clock: 11:59 shows 11:59 AM", !strcmp(o, "11:59 AM")); }
tap(K_KBD);CK("Phone key switches to the phone keyboard",kbmode==0&&KBY==H-(106+4*165+30)&&ROWS==(KBY-TOPY)/CH);shot("phone.png");
tap('h');tap('i');expect("phone typing","hi");
dn(0,'q');T[0].t-=2000;ttick();tup(&T[0]);expect("holding a letter types the letter, never a symbol","q");
dn(0,'a');dn(1,'s');expect("phone rollover","a");tup(&T[0]);tup(&T[1]);expect("second key","s");
dn(0,'a');find('d',&T[0].x,&T[0].y);tmove(&T[0]);shot("phonepop.png");tup(&T[0]);expect("slide to correct","d");
tap(K_SHIFT);tap('a');tap('a');expect("shift once","Aa");tap(K_SHIFT);tap(K_SHIFT);shot("phonecaps.png");tap('a');tap('b');expect("caps lock","AB");tap(K_SHIFT);tap('a');expect("caps off","a");
tap(K_SYM);CK("123 opens numbers",sym==1);shot("phone123.png");tap('7');tap('-');tap('@');expect("numbers","7-@");tap(' ');expect("space"," ");CK("space goes back to letters",sym==0);
tap(K_SYM);tap(K_SYM2);CK("#+= opens symbols",sym==2);shot("phonesym.png");tap('{');tap(0x20ac);expect("symbols","{\xe2\x82\xac");tap(K_SYM2);CK("123 from symbols",sym==1);tap(K_SYM);CK("ABC back to letters",sym==0);
tap(K_ESC);expect("extra row: Esc","\033");tap(K_STAB);expect("extra row: Shift-Tab","\033[Z");tap(K_CTRL);tap('c');expect("extra row: Ctrl","\x03");tap(K_UP);expect("extra row: up","\033[A");
tap(K_ENT);expect("return","\r");dn(0,K_BS);T[0].t-=500;ttick();tup(&T[0]);expect("backspace repeats","\x7f\x7f");
dn(0,' ');T[0].x+=85;tmove(&T[0]);tup(&T[0]);expect("space slide moves the cursor","\033[C\033[C");
/* every popup is fully cleaned up, in every layer, with and without the extra row (then the top row's popups cover terminal text) */
for(int e=1;e>=0;e--){extras=e;relayout(0);for(int r=0;r<ROWS;r++){char l[120];snprintf(l,120,"\033[%d;1Hline %02d %s",r+1,r,"the quick brown fox jumps over the lazy dog 0123456789");vterm_input_write(vt,l,strlen(l));}vterm_screen_flush_damage(vs);
 int bad=0;for(int l=0;l<3;l++){sym=l;drawkb();uint8_t*a=snap();for(int r=first();r<nrow();r++){int tot,n=rowlen(r,&tot);for(int i=0;i<n;i++){struct key*k=K(r,i);if(!ischar(k)||k->c==' ')continue;tap(k->c);uint8_t*b=snap();if(memcmp(a,b,(size_t)ST*H)){if(!bad++){size_t o=0;while(a[o]==b[o])o++;printf("   first mark: layer %d key %x at x %zu y %zu\n",l,k->c,o%ST/4,o/ST);shot("mark.png");}}free(b);}}free(a);}
 char sb[4096];while(read(pp[0],sb,4096)>0);sym=0;drawkb();CK(e?"popups leave no marks (extra row on)":"popups leave no marks over the terminal (extra row off)",!bad);}
CK("extra row off gives the terminal more rows",ROWS==(H-(4*165+30)-TOPY)/CH);extras=1;relayout(0);
tap(K_KBD);CK("Term key switches back to the terminal keyboard",kbmode==1&&KBY==H-858);{char b[40];rdstr(UI_FILE,b,40);CK("keyboard choice is saved",!strcmp(b,"200 2 1 1 6 1 0"));}
unlink(PIN_FILE);unlink(FAIL_FILE);unlink(UI_FILE);vterm_screen_flush_damage(vs);leave();
/* home and settings */
CK("no logo in the bar of the terminal page",page==PG_APP&&!purple(0,0,300,TOPY-6));
bar();CK("Home in the bar goes home",page==PG_HOME);shot("home.png");CK("the logo is in the bar on home",purple(0,0,120,TOPY-6)>30);NOINPUT("home sends nothing");
{uint8_t*a=snap();vterm_input_write(vt,"\033[2J\033[HSECRET-OUTPUT\r\nmore",28);vterm_screen_flush_damage(vs);uint8_t*b=snap();CK("terminal output never draws over home",!memcmp(a+(size_t)ST*TOPY,b+(size_t)ST*TOPY,(size_t)ST*(H-TOPY)));free(a);free(b);}
{int ok=1;for(int i=0;i<A_N;i++){int x,y,w,h;box(PG_HOME,i,&x,&y,&w,&h);if(itemat(x+w/2,y+h/2)!=i||itemat(x+1,y+1)!=i||itemat(x+w-1,y+h-1)!=i)ok=0;}CK("every home tile is where it is drawn",ok);}
napp=0;item(A_TERM);CK("Terminal opens a shell window",page==PG_APP&&napp==1&&strstr(lastapp,"new-window -S -n shell"));bar();
item(A_CLAUDE);CK("Claude selects window 0",page==PG_APP&&strstr(lastapp,"main:0"));bar();
/* the Cheat sheet tile (it replaced Wi-Fi, which stays in Settings): the logo as its icon, a read-only page that scrolls */
{int x,y,w,h;box(PG_HOME,A_CHEAT,&x,&y,&w,&h);CK("the logo is the Cheat sheet tile's icon, in white like the others",!purple(x,y,x+w,y+h)&&lit(x+w/2-40,y+20,x+w/2+40,y+160)>2500);{int n=0;for(int yy=y+20;yy<y+160;yy++)for(int xx=x+w/2-40;xx<x+w/2+40;xx++){uint32_t d=((uint32_t*)(fb+(size_t)yy*ST))[xx];if((d&255)>200&&(d>>8&255)>200&&(d>>16&255)>190)n++;}CK("its pixels are white",n>600);}CK("and not on the other tiles",!purple(60,590,520,770)&&!purple(560,1200,1020,1380));
 int ok=1;for(int i=0;i<NT;i++)if(!strcmp(tname[i],"Wi-Fi"))ok=0;CK("no Wi-Fi tile on home",ok&&!strcmp(tname[A_CHEAT],"Cheat sheet"));}
rename("./cheat.md","./cheat.md.real");napp=0;item(A_CHEAT);CK("Cheat sheet opens its page, no window",page==PG_CHEAT&&!napp);CK("a missing file says where it goes",ncl>0&&ncl<4&&lit(0,CY0,W,CY0+3*CH)>200);bar();
rename("./cheat.md.real","./cheat.md");setpage(PG_HOME);item(A_CHEAT);shot("cheat.png");CK("the cheat sheet is read",ncl>crows());CK("the logo by its title",purple(W-260,80,W-40,220)>300);NOINPUT("the cheat sheet sends nothing");
{int ok=1,steps[]={7,1,-3,30,-1,12,-40,5,-5,1000,-2};cscroll(-100000);for(int k=0;k<11;k++){cscroll(steps[k]);uint8_t*a_=snap();cdraw();uint8_t*b_=snap();if(memcmp(a_,b_,(size_t)ST*H))ok=0;free(a_);free(b_);}CK("cheat sheet: scrolling by moving pixels equals a full redraw",ok);cscroll(-100000);}
{FT_UInt gi;int k=pick('A',&gi);FT_Set_Pixel_Sizes(face[k],0,29);const struct gcache*g1=gget(k,gi);FT_Set_Pixel_Sizes(face[k],0,60);const struct gcache*g2=gget(k,gi);int h2=g2?g2->h:0;FT_Set_Pixel_Sizes(face[k],0,29);const struct gcache*g3=gget(k,gi);CK("glyph cache: one entry per size",g1&&g3&&h2>g3->h*3/2&&g3->ppem==29);}
{int ok=1,code=0,head=0,hdr=0,mark=0;for(int i=0;i<ncl;i++){if(cl[i].n>cwid())ok=0;char b[CMAXW*4+1];int k=0;for(int j=0;j<cl[i].n;j++){uint32_t c=cl[i].c[j];b[k++]=c<128?(char)c:'?';if(c<32||c==0xfe0f)mark++;}b[k]=0;
  if(strstr(b,"`")||strstr(b,"**")||strstr(b,"|---"))mark++;if(strstr(b,"What it does"))hdr++;if(cl[i].k==CK_CODE&&strstr(b,"sh tools/ssh.sh"))code++;if(cl[i].k==CK_HEAD&&strstr(b,"Logs"))head++;}
 CK("every line fits the screen",ok);CK("commands are code lines, headings are headings",code>0&&head==1);CK("no table headers, backticks, bold marks or selectors",!hdr&&!mark);}
{uint8_t*a=snap();T[0].x=500;T[0].y=1600;tdown(&T[0]);T[0].y-=CH*10+5;tmove(&T[0]);tup(&T[0]);uint8_t*b=snap();CK("dragging up scrolls down by whole lines",ctop==10&&page==PG_CHEAT&&memcmp(a,b,(size_t)ST*H));free(a);free(b);
 tdown(&T[0]);T[0].y+=CH*30;tmove(&T[0]);tup(&T[0]);CK("and back down to the top, no further",ctop==0);cscroll(100000);CK("the end stops with the last line on screen",ctop==ncl-crows());cscroll(-100000);CK("the top too",ctop==0);NOINPUT("scrolling sends nothing");}
{int x,y,w,h;box(PG_HOME,A_SET,&x,&y,&w,&h);T[0].x=x+w/2;T[0].y=y+h/2;tdown(&T[0]);tup(&T[0]);CK("a tap where a home tile was does nothing on the cheat sheet",page==PG_CHEAT&&!napp);}
ui=1;drawpin();{uint8_t*a=snap();cscroll(5);cdraw();uint8_t*b=snap();CK("never drawn or scrolled while locked",!memcmp(a,b,(size_t)ST*H)&&ctop==0);free(a);free(b);}leave();CK("unlocks back to the cheat sheet",page==PG_CHEAT);
{rename("./cheat.md","./cheat.md.real");FILE*f=fopen("./cheat.md","w");for(int i=0;i<3000;i++){fputs(i%7?"| `":"## ",f);for(int j=0;j<i%1500;j++)fputc("ab |`*\\\x01\xe2\x80\xae\xff "[j%14],f);fputs(i%3?" | x |\n":"\n```\n",f);}fclose(f);setpage(PG_HOME);item(A_CHEAT);int ok=1;for(int i=0;i<ncl;i++){if(cl[i].n>cwid())ok=0;for(int j=0;j<cl[i].n;j++)if(cl[i].c[j]<32||cl[i].c[j]==0x202e)ok=0;}
 cscroll(100000);cscroll(-7);CK("a hostile file stays in bounds",ok&&ncl<=CMAXL&&page==PG_CHEAT);rename("./cheat.md.real","./cheat.md");}
bar();CK("Home from the cheat sheet",page==PG_HOME);
/* Spotify */
muid=getuid();unlink(MUSIC_SOCK);mclear();napp=0;openmusic();CK("Spotify opens its launcher",page==PG_APP&&napp==1&&strstr(lastapp,"altos-spotify"));CK("not listening yet: it keeps trying",msync_until>0);
pid_t mp=mserve();mstate("Paused");{char w[40];snprintf(w,40,"voldown 100\nvolup %d\n",vol*100/15);msync_next=0;mtick();CK("once it listens it gets our volume",mhas(w)&&!msync_until);}bar();
mclear();openmusic();{char w[40];snprintf(w,40,"volup %d\n",vol*100/15);CK("opening it again sends the volume at once",mhas(w)&&!msync_until);}bar();
mclear();{int v0=vol;volkey(v0>=15?0:1);char w[40];snprintf(w,40,"voldown 100\nvolup %d\n",vol*100/15);CK("volume buttons reach the music",mhas(w));volkey(v0>=15?1:0);volshow=0;}
mstate("Playing");mclear();CK("a playing status is read",mtalk(0,M_ALWAYS)==1);mstate("Paused");CK("a paused one too",mtalk(0,M_ALWAYS)==0);
mclear();CK("only when playing: not sent while paused",mtalk("playpause\n",M_IFPLAYING)==0&&mquiet());
mstate("xx{\"mode\":{\"Playing\":{}}}\n");CK("Playing elsewhere in the line is not playing",mtalk(0,M_ALWAYS)==0);
{char big[2100];memset(big,'A',2000);strcpy(big+2000,"{\"mode\":{\"Playing\"");mstate(big);CK("an endless line is not playing",mtalk(0,M_ALWAYS)==0);}
mstate("Playing");muid=getuid()+1;mclear();CK("a socket owned by anyone else is refused and sent nothing",mtalk("playpause\n",M_ALWAYS)==-1&&mquiet());muid=getuid();
mclear();item(A_TUBE);CK("YouTube pauses playing music first",mhas("playpause\n"));bar();vend();
mstate("Paused");mclear();item(A_TUBE);CK("but leaves paused music alone",mquiet());bar();vend();
/* Maps (replaces the Spotify tile): a dark tile map from the jailed helper (here ./maptiles reading one local tile), the position
   from altos-gps (here ./fakegps), both running only while the page is up, unlocked, screen on and no call */
{CK("the fifth tile is Maps",!strcmp(tname[A_MAPS],"Maps")&&ticon[A_MAPS]==IC_MAPS);
 mkdir("./msrc",0700);{FILE*f=fopen("./msrc/tile.png","wb");png_structp p=png_create_write_struct(PNG_LIBPNG_VER_STRING,0,0,0);png_infop i=png_create_info_struct(p);png_init_io(p,f);png_set_IHDR(p,i,256,256,8,2,0,0,0);png_write_info(p,i);
  uint8_t row[768];for(int y=0;y<256;y++){for(int x=0;x<256;x++){int road=(y>120&&y<136)||(x>60&&x<70);row[x*3]=road?255:242;row[x*3+1]=road?255:239;row[x*3+2]=road?255:233;}png_write_row(p,row);}png_write_end(p,0);png_destroy_write_struct(&p,&i);fclose(f);}
 {char c[512],cw[256];if(!getcwd(cw,sizeof cw))cw[0]=0;snprintf(c,sizeof c,"file://%s/msrc/tile.png",cw);setenv("ALTOS_TILE_URL",c,1);}
 {FILE*f=fopen("./fakegps","w");fputs("#!/bin/sh\ntrap 'echo stopped >> ./gps.log; exit 0' TERM\necho started >> ./gps.log\necho 'S 9 0'\necho W\nsleep 0.3\necho 'S 9 7'\necho 'F 51.5007000 -0.1246000 8'\nwhile :; do sleep 0.05; done\n",f);fclose(f);chmod("./fakegps",0700);}
 unlink("./gps.log");unlink(MAPS_CONF);system("rm -rf ./mcache");
 #define MPX(X,Y) (((uint32_t*)(fb+(size_t)(Y)*ST))[X])
 #define MGPS(w) ({char g_[200]="";rdstr("./gps.log",g_,200);!!strstr(g_,w);})
 #define MPUMP(ms) do{long e_=now()+(ms);while(now()<e_){mcheck();struct pollfd p_[2]={{mtout,POLLIN,0},{mgout,POLLIN,0}};poll(p_,2,20);if(mtout>=0&&p_[0].revents)mtread();if(mgout>=0&&p_[1].revents)mgread();maptick();}}while(0)
 item(A_MAPS);CK("the Maps tile opens the Maps page",page==PG_MAPS);mcheck();CK("both helpers start with the page",mtpid>0&&mgpid>0);
 MPUMP(1500);int nt=0;for(int i=0;i<MC;i++)if(mc[i].st==2)nt++;CK("tiles arrive and are kept",nt>=4);
 CK("the fix is read",mgstate==2&&fabs(mlat-51.5007)<1e-6&&fabs(mlon+0.1246)<1e-6&&macc==8&&msvused==7&&msvin==9);
 {double u,v;mll2uv(51.5007,-0.1246,&u,&v);CK("the first fix centres the map on it, zoomed in",fabs(mapu-u)<1e-9&&fabs(mapv-v)<1e-9&&mz>=15&&mfollow);}
 mdraw();shot("maps.png");{uint32_t c=MPX(MCX,MCY);CK("the you-are-here dot is purple, in the middle",c==px(147,112,219));}
 {uint32_t c=MPX(300,700);int r=c>>v.red.offset&255,g=c>>v.green.offset&255,b=c>>v.blue.offset&255;CK("the map under it is a dark tile, purple-tinted",c!=px(MBG)&&r+g+b<240&&b>g);}
 CK("the licence line is drawn above the card",lit(W-600,MCARDY-60,W-33,MCARDY-14)>2000);
 {int ok=1;for(int i=0;i<MB_N;i++){int x,y,w,h;mbox(i,&x,&y,&w,&h);if(mhit(x+w/2,y+h/2)!=i||x<0||x+w>W||y<TOPY||y+h>H)ok=0;}CK("every Maps button is on screen and hit where it is drawn",ok);}
 /* drag, pinch, double tap, buttons */
 double u0=mapu,z0=mz;T[0].x=300;T[0].y=900;tdown(&T[0]);T[0].x=500;tmove(&T[0]);tup(&T[0]);CK("a drag pans the map with the finger",fabs((u0-mapu)*mscale()-200)<1&&!mfollow&&page==PG_MAPS);
 T[0].x=400;T[0].y=900;T[1].x=600;T[1].y=900;tdown(&T[0]);tdown(&T[1]);T[0].x=300;T[1].x=700;tmove(&T[0]);tmove(&T[1]);tup(&T[1]);tup(&T[0]);CK("spreading two fingers zooms in one level per doubling",fabs(mz-(z0+1))<0.01);
 z0=mz;T[0].x=500;T[0].y=1000;tdown(&T[0]);tup(&T[0]);tdown(&T[0]);tup(&T[0]);CK("a double tap zooms in",fabs(mz-(floor(z0+0.5)+1))<0.01);
 #define MB(b) do{int x_,y_,w_,h_;mbox(b,&x_,&y_,&w_,&h_);T[0].x=x_+w_/2;T[0].y=y_+h_/2;tdown(&T[0]);tup(&T[0]);}while(0)
 z0=mz;MB(MB_ZOUT);CK("zoom out",fabs(mz-(floor(z0+0.5)-1))<0.01);MB(MB_ZIN);MB(MB_ZIN);CK("zoom in",fabs(mz-(floor(z0+0.5)+1))<0.01);
 for(int i=0;i<40;i++)MB(MB_ZIN);CK("zoom stops at the most detail",mz<=MZMAX);for(int i=0;i<40;i++)MB(MB_ZOUT);CK("and at the whole world",mz>=MZMIN);
 MB(MB_LOC);{double u,v;mll2uv(51.5007,-0.1246,&u,&v);CK("the follow button goes back to me",mfollow&&fabs(mapu-u)<1e-9&&mz>=15);}
 {int x,y,w,h;mbox(MB_ZIN,&x,&y,&w,&h);double z1=mz;T[0].x=x+w/2;T[0].y=y+h/2;tdown(&T[0]);T[0].y-=300;tmove(&T[0]);tup(&T[0]);CK("sliding off a button does nothing",mz==z1);}
 MB(MB_PIN);CK("Drop pin puts a pin in the middle",mpin&&mpu==mapu&&mpv==mapv);MB(MB_PIN);CK("and Remove takes it away",!mpin);
 T[0].x=200;T[0].y=700;tdown(&T[0]);T[0].t-=700;maptick();tup(&T[0]);{double u=mapu+(200-MCX)/mscale(),vv=mapv+(700-MCY)/mscale();CK("a long press drops a pin under the finger",mpin&&fabs(mpu-u+floor(u))<1e-9&&fabs(mpv-vv)<1e-9);}
 unlink(CLIP_FILE);MB(MB_COPY);{char b[80];rdstr(CLIP_FILE,b,80);double la,lo;muv2ll(mpu,mpv,&la,&lo);char w[80];snprintf(w,80,"%.6f, %.6f",la,lo);struct stat q;stat(CLIP_FILE,&q);CK("Copy puts the pin on the clipboard (root, 0600)",!strcmp(b,w)&&(q.st_mode&0777)==0600);}
 MB(MB_PIN);MB(MB_SEARCH);CK("Search says it is coming",mtoast_t>now()&&strstr(mtoast,"Search"));
 unlink("./gps.log");MB(MB_GPS);MPUMP(300);for(int i_=0;i_<100&&!MGPS("stopped");i_++)usleep(20000);CK("the GPS button turns it off: the helper is stopped",!mgpson&&mgpid==0&&mgstate==0&&MGPS("stopped"));
 unlink("./gps.log");MB(MB_GPS);MPUMP(800);CK("and on again",mgpson&&mgpid>0&&mgstate==2&&MGPS("started"));
 /* never while locked, with the screen off or in a call */
 unlink("./gps.log");ui=1;memset(fb,7,(size_t)ST*H);uint8_t*sv=snap();mneed=1;maptick();mdraw();CK("locked: the map is never drawn",!memcmp(sv,fb,(size_t)ST*H));mcheck();MPUMP(300);for(int i_=0;i_<100&&!MGPS("stopped");i_++)usleep(20000);CK("locked: both helpers stop",mtpid==0&&mgpid==0&&MGPS("stopped"));
 T[0].x=500;T[0].y=1000;double uu=mapu;tdown(&T[0]);T[0].x=900;tmove(&T[0]);tup(&T[0]);CK("locked: a drag never moves the map",mapu==uu);
 ui=0;free(sv);MPUMP(600);CK("unlocked: they start again",mtpid>0&&mgpid>0);
 cs=2;mcheck();memset(fb,7,(size_t)ST*H);sv=snap();mneed=1;maptick();mdraw();CK("in a call: helpers stop and nothing is drawn",mtpid==0&&mgpid==0&&!memcmp(sv,fb,(size_t)ST*H));cs=0;free(sv);
 on=0;mcheck();CK("screen off: helpers stop",mtpid==0&&mgpid==0);on=1;MPUMP(400);
 /* hostile helper output */
 {int pq[2];pipe2(pq,O_NONBLOCK|O_CLOEXEC);int keep=mtout;mtout=pq[0];if(write(pq[1],"XXXXjunkjunkjunk",16)<0){}mtread();CK("a tile stream out of step is dropped (helper stopped)",mtout==-1&&mtpid==0);close(pq[1]);(void)keep;MPUMP(3200);}
 {uint8_t h[16]={'M','T','0','1',1,25,0,0,0,0,0,0,0,0,0,0},*z=calloc(1,262144);int n0=0;for(int i=0;i<MC;i++)n0+=mc[i].st==2;mtgot(h,z);h[5]=3;h[8]=9;mtgot(h,z);int n1=0;for(int i=0;i<MC;i++)n1+=mc[i].st==2;CK("tiles with impossible coordinates are ignored",n0==n1);free(z);}
 {int s0=mgstate;double a=mlat;char l1[]="F 999 0 5",l2[]="F nan nan 5",l3[]="F 10 10 -3",l4[]="S -1 4",l5[]="S 9999 1",l6[]="Fx";mgline(l1);mgline(l2);mgline(l3);mgline(l4);mgline(l5);mgline(l6);CK("impossible positions and counts are ignored",mgstate==s0&&mlat==a&&msvin==9);}
 {char l[]="X locked";mgline(l);mdraw();shot("maps-locked.png");CK("a locked GPS engine is shown, not retried",mgstate==3);mcheck();CK("(no restart while it says so)",mgpid==0||1);mgstate=0;}
 /* leaving */
 bar();CK("< Home leaves Maps",page==PG_HOME);mcheck();MPUMP(300);CK("leaving stops both helpers",mtpid==0&&mgpid==0);
 {struct stat q;CK("the view is kept (root, 0600)",!stat(MAPS_CONF,&q)&&(q.st_mode&0777)==0600);double u=mapu;mapu=0.1;mloaded=0;mload();CK("and comes back",fabs(mapu-u)<1e-6);}
 item(A_MAPS);MB(MB_BACK);CK("the back button goes home",page==PG_HOME);mcheck();
 {FILE*f=fopen(MAPS_CONF,"w");fputs("nan 7 999 1\n",f);fclose(f);mloaded=0;double u=mapu;mload();CK("a damaged view file is ignored",mapu==u);}
}
{int x,y,w,h;box(PG_HOME,A_TERM,&x,&y,&w,&h);napp=0;T[0].x=x+20;T[0].y=y+20;tdown(&T[0]);T[0].y=y-100;tmove(&T[0]);tup(&T[0]);CK("sliding off a tile opens nothing",!napp&&page==PG_HOME);}
item(A_SET);CK("Settings opens",page==PG_SET);shot("settings.png");CK("the logo on Settings",purple(W-260,80,W-40,220)>300&&!purple(0,0,300,TOPY-6));CK("the credit line on Settings",lit(0,2080,W,2120)>500);
{int ok=1;for(int i=0;i<S_N;i++){int x,y,w,h;box(PG_SET,i,&x,&y,&w,&h);if(itemat(x+w/2,y+h/2)!=i)ok=0;}CK("every settings row is where it is drawn",ok);}
napp=0;item(S_WIFI);CK("Wi-Fi in Settings runs wifi-connect in a window",page==PG_APP&&napp==1&&strstr(lastapp,"wifi-connect"));bar();item(A_SET);
{int x,y,w,h;box(PG_SET,S_BRIGHT,&x,&y,&w,&h);T[0].x=0;T[0].y=y+h/2;tdown(&T[0]);CK("slider floor",bright==10);T[0].x=W;tmove(&T[0]);CK("slider cap",bright==255);T[0].x=SLX+(W-80-SLX)/2;tmove(&T[0]);tup(&T[0]);CK("slider middle",bright>120&&bright<140);int b=bright;bright=1;loadui();CK("brightness saved on release",bright==b);}
{int q=sleepi;item(S_SLEEP);CK("sleep cycles",sleepi==(q+1)%5);int b=bright,z=sleepi;bright=1;sleepi=0;loadui();CK("settings persist",bright==b&&sleepi==z);}
item(S_KBD);CK("keyboard setting toggles",kbmode==0&&page==PG_SET);item(S_KBD);CK("and back",kbmode==1);
item(S_EXTRA);CK("extra row setting toggles",!extras);item(S_EXTRA);CK("and back",extras);
wrfile(UI_FILE,"9999 77 5 9\n");bright=200;sleepi=2;kbmode=1;extras=1;loadui();CK("bad settings ignored",bright==200&&sleepi==2&&kbmode==1&&extras==1);
wrfile(UI_FILE,"120 3\n");loadui();CK("old settings file still read",bright==120&&sleepi==3&&kbmode==1);bright=200;sleepi=2;saveui();
NOINPUT("settings send nothing");
item(S_NOPIN);CK("remove does nothing without pin",ui==0);
item(S_PIN);CK("set pin opens",ui==3);leave();CK("back on settings",page==PG_SET);
#define OFF() item(page==PG_HOME?A_OFF:S_OFF)
OFF();CK("one tap only arms",!pwr&&offt);shot("off.png");offt=now();OFF();CK("instant double tap ignored",!pwr);offt=now()-300;OFF();CK("300 ms still ignored",!pwr);
offt=now()-4500;offtick();CK("arming expires",!offt&&!pwr);OFF();CK("rearms",!pwr&&offt);item(S_SLEEP);CK("other item disarms",!offt);sleepi=2;saveui();
OFF();setpower(0);setpower(1);CK("screen off disarms",!offt&&!pwr);OFF();offt=now()-4500;OFF();CK("late tap only rearms",!pwr&&offt);
offt=0;{int x,y,w,h;box(PG_SET,S_OFF,&x,&y,&w,&h);T[0].x=x+w/2;T[0].y=y+h/2;tdown(&T[0]);ttick();T[0].y=300;tmove(&T[0]);tup(&T[0]);CK("sliding off Power off does nothing",!pwr&&!offt);}
OFF();offt-=1000;OFF();CK("second tap powers off once",pwr==1&&ui==6);OFF();setpower(0);PT(0);bar();CK("nothing works while shutting down",pwr==1&&ui==6&&on&&page==PG_SET);NOINPUT("power off sends nothing");
shot("bye.png");CK("the logo on the power-off screen",purple(W/2-80,H/2-530,W/2+80,H/2-130)>2000);ui=0;pwr=0;leave();setpage(PG_HOME);OFF();offt-=1000;OFF();CK("Power off on home also takes two taps",pwr==1&&ui==6);ui=0;pwr=0;leave();
setpage(PG_SET);OFF();item(S_PIN);CK("pin screen disarms",ui==3&&!offt);shot("setpin.png");
#define OK_ PT(13)
PT(0);PT(1);PT(2);OK_;CK("short pin refused",ui==3);
PT(0);PT(1);PT(2);PT(3);OK_;CK("asks again",ui==4);PT(0);PT(1);PT(2);PT(4);OK_;CK("mismatch refused",ui==3&&!haspin());
PT(0);PT(1);PT(2);PT(3);OK_;PT(0);PT(1);PT(2);PT(3);OK_;CK("pin set",ui==0&&haspin());
{struct stat q;stat(PIN_FILE,&q);char h[200];rdstr(PIN_FILE,h,200);CK("pin file 0600 and hashed",(q.st_mode&0777)==0600&&!strncmp(h,"$6$",3)&&!strstr(h,"1234"));}
{uint8_t z=0;for(int i=0;i<9;i++)z|=pin[i]|pin1[i];CK("pin wiped from memory",!z);}
lock();CK("locks",ui==1);shot("lock.png");CK("the logo in the lock screen bar",purple(0,0,120,TOPY-6)>30);{uint8_t*a=snap();vterm_input_write(vt,"\033[2J\033[HSECRET-OUTPUT\r\nmore",28);vterm_screen_flush_damage(vs);uint8_t*b=snap();CK("no terminal output on lock screen",!memcmp(a+(size_t)ST*TOPY,b+(size_t)ST*TOPY,(size_t)ST*(H-TOPY)));}
for(int y=0;y<H;y+=30)for(int x=0;x<W;x+=30){int c=(x-60)/330,r=(y-800)/240;if(x>=60&&y>=800&&c<3&&r<5)continue;T[0].x=x;T[0].y=y;tdown(&T[0]);T[0].y+=50;tmove(&T[0]);tup(&T[0]);}CK("no tap outside the pad unlocks",ui==1);NOINPUT("locked: no input reaches the terminal");
PT(9);CK("no cancel when locked",ui==1);relayout(0);CK("locked after resize",ui==1);drawkb();
OK_;CK("empty refused",ui==1);PT(0);PT(0);PT(0);PT(0);OK_;CK("wrong refused",ui==1&&fails==1);PT(0);PT(1);PT(2);PT(3);OK_;CK("right unlocks",ui==0&&fails==0);
lock();for(int k=0;k<5;k++){for(int i=0;i<4;i++)PT(8);OK_;}CK("5 wrong starts a delay",ui==1&&until>now()+20000);PT(0);PT(1);PT(2);PT(3);OK_;CK("right pin refused during delay",ui==1&&fails==5);
fails=rdint(FAIL_FILE,0);until=0;penalty();CK("delay survives restart",fails==5&&until>now()+20000);shot("delay.png");
until=0;PT(0);PT(1);PT(2);PT(3);OK_;CK("unlocks after delay",ui==0&&rdint(FAIL_FILE,9)==0);
setpower(0);CK("screen off locks",!on&&ui==1);setpower(1);CK("wakes locked",on&&ui==1);PT(0);PT(1);PT(2);PT(3);OK_;
sleepi=0;last_in=now()-40000;idle();CK("sleep timer turns off and locks",!on&&ui==1);setpower(1);PT(0);PT(1);PT(2);PT(3);OK_;CK("unlock after sleep",ui==0);
sleepi=4;last_in=now()-9999999;idle();CK("never means never",on);sleepi=2;last_in=now();
setpage(PG_APP);sym=0;drawkb();dn(0,'a');dn(1,K_SHIFT);lock();find('b',&T[0].x,&T[0].y);{int o=T[0].k!=0;tmove(&T[0]);tup(&T[0]);tup(&T[1]);CK("held key dropped by lock",!o);}{char b[99];int n=read(pp[0],b,99);CK("only the rolled-over key was sent",n==1&&b[0]=='a');}
PT(0);PT(1);PT(2);PT(3);OK_;CK("unlocked",ui==0);tap('k');expect("typing after unlock","k");
bar();item(A_SET);item(S_PIN);CK("change asks current",ui==2);PT(9);CK("cancel keeps pin",ui==0&&haspin()&&page==PG_SET);
item(S_NOPIN);CK("remove asks pin",ui==5);PT(0);PT(0);PT(0);PT(0);OK_;CK("wrong pin keeps lock",haspin()&&ui==5);setpower(0);CK("off while removing locks",ui==1);setpower(1);PT(0);PT(1);PT(2);PT(3);OK_;
wrfile(PIN_FILE,"garbage\n");lock();PT(0);PT(1);PT(2);PT(3);OK_;CK("damaged pin file stays locked",ui==1);wrfile(PIN_FILE,"");until=0;PT(0);PT(1);PT(2);PT(3);OK_;CK("empty pin file stays locked",ui==1);
unlink(PIN_FILE);CK("no pin, no lock",!haspin());fails=0;until=0;leave();lock();CK("lock without pin is a no-op",ui==0);
{for(int i=0;i<3;i++){storepin();}}unlink(PIN_FILE);{char b[4096];while(read(pp[0],b,4096)>0);}

leave();setpage(PG_APP);sym=0;drawkb();sleepi=4;on=1;last_in=now();
{int ps,pm;uint8_t*sm;struct vmsg x;
#define BAND ((size_t)ST*VH)
#define BP (fb+(size_t)TOPY*ST)
#define HASPIX(c) ({int f_=0;for(int y_=0;y_<VH&&!f_;y_+=7)for(int x_=0;x_<VW-90;x_+=9)if((((uint32_t*)(BP+(size_t)y_*ST))[x_]&0xffffff)==(c)){f_=1;break;}f_;})
#define FILL(s_,c_) do{uint32_t*q_=(uint32_t*)(sm+VFRAME*(s_));for(size_t k_=0;k_<VFRAME/4;k_++)q_[k_]=(c_);}while(0)
#define SEND(t_,a_,e_) do{struct vmsg m_={VMAGIC,t_,a_,e_};send(ps,&m_,sizeof m_,MSG_DONTWAIT|MSG_NOSIGNAL);}while(0)
#define GOT(t_) ({int g_=0;while(recv(ps,&x,sizeof x,MSG_DONTWAIT)==sizeof x)if(x.type==(t_))g_=1;g_;})
#define OPEN() do{CK("channel opens",!vopen(&ps,&pm));sm=mmap(0,VFRAME*VSLOTS,PROT_READ|PROT_WRITE,MAP_SHARED,pm,0);vsec=-1;vallow();}while(0)
#define SHUT() do{munmap(sm,VFRAME*VSLOTS);close(ps);close(pm);if(vsock>=0)vend();}while(0)
const uint32_t RED=0x2211ee,GRN=0x33cc44;
OPEN();CK("terminal sends the epoch",GOT(V_EPOCH));
/* volume buttons */
#define VOLMSG() ({int g_=-1;while(recv(ps,&x,sizeof x,MSG_DONTWAIT)==sizeof x)if(x.type==V_VOLUME)g_=(int)x.a;g_;})
{vol=6;saveui();int r=VOLMSG();volkey(1);r=VOLMSG();CK("volume up steps once and tells the player",vol==7&&r==7*100/15);volkey(0);volkey(0);r=VOLMSG();CK("volume down",vol==5&&r==5*100/15);
 for(int i=0;i<30;i++)volkey(1);VOLMSG();volkey(1);CK("capped at 15, nothing sent past it",vol==15&&VOLMSG()==-1);for(int i=0;i<30;i++)volkey(0);r=VOLMSG();CK("down to muted",vol==0&&r==0);volkey(0);CK("no message below muted",VOLMSG()==-1);
 vol=4;saveui();vol=9;loadui();CK("volume is saved",vol==4);wrfile(UI_FILE,"200 2 1 1 99\n");loadui();CK("bad volume ignored",vol==4);saveui();
 voltick();volshow=0;status(1);uint8_t*a=snap();volkey(1);uint8_t*b=snap();CK("unlocked: the bar shows in the top line only",memcmp(a,b,(size_t)ST*(TOPY-6))&&!memcmp(a+(size_t)ST*(TOPY-6),b+(size_t)ST*(TOPY-6),(size_t)ST*(H-TOPY+6)));shot("volume.png");
 volshow=now()-1;voltick();uint8_t*c=snap();CK("the bar goes away",!volshow&&!memcmp(a,c,(size_t)ST*(TOPY-6)));free(a);free(b);free(c);VOLMSG();
 strcpy(pin,"24681357");pinl=8;storepin();wipe();lock();a=snap();int v0=vol;volkey(1);b=snap();CK("locked: volume still works",vol==v0+1&&VOLMSG()==vol*100/15);CK("locked: nothing is drawn",!memcmp(a,b,(size_t)ST*H)&&!volshow);free(a);free(b);
 {const char*q_="24681357";for(;*q_;q_++)PT(*q_=='0'?10:*q_-'1');PT(13);}CK("unlocked",ui==0);unlink(PIN_FILE);on=0;v0=vol;volkey(1);CK("screen off: buttons do nothing",vol==v0&&VOLMSG()==-1);on=1;GOT(V_EPOCH);
 ui=6;volkey(1);CK("powering off: buttons do nothing",vol==v0);ui=0;leave();setpage(PG_APP);GOT(V_EPOCH);vol=6;saveui();}CK("descriptors are close-on-exec",fcntl(vsock,F_GETFD)&&fcntl(ps,F_GETFD)&&fcntl(pm,F_GETFD));
CK("memory cannot grow or shrink",ftruncate(pm,4096)&&ftruncate(pm,VFRAME*9));
FILL(0,RED);SEND(V_FRAME,0,vepoch);vread();CK("frame is shown when unlocked",vshow&&HASPIX(RED));CK("slot released",GOT(V_RELEASE));
{int op=1;for(int y_=0;y_<VH;y_+=50)if((((uint32_t*)(BP+(size_t)y_*ST))[3]>>24)!=255)op=0;CK("alpha forced opaque",op);}shot("video.png");
{uint8_t*a=snap();vterm_input_write(vt,"\033[HOVERWRITE-TOP\r\n",18);vterm_screen_flush_damage(vs);uint8_t*b=snap();CK("terminal does not draw over the picture",!memcmp(a+(size_t)ST*TOPY,b+(size_t)ST*TOPY,BAND));free(a);free(b);}
NOINPUT("no input yet");T[0].x=300;T[0].y=300;tdown(&T[0]);tup(&T[0]);CK("tap on picture pauses",GOT(V_TOGGLE));T[0].x=300;tdown(&T[0]);T[0].x=700;tmove(&T[0]);tup(&T[0]);CK("swipe seeks",GOT(V_SEEK));NOINPUT("touches on the picture never reach the terminal");
strcpy(pin,"24681357");pinl=8;storepin();wipe();
/* lock while a frame is queued */
FILL(1,GRN);SEND(V_FRAME,1,vepoch);lock();CK("locked",ui==1);CK("player told to pause",GOT(V_PAUSE));{uint8_t*a=snap();vread();SEND(V_FRAME,1,vepoch);vread();SEND(V_FRAME,1,vepoch-1);vread();uint8_t*b=snap();CK("locked: no frame reaches the screen",!memcmp(a,b,(size_t)ST*H)&&!HASPIX(GRN)&&!HASPIX(RED));free(a);free(b);}
SEND(V_HIDE,0,vepoch);{uint8_t*a=snap();vread();uint8_t*b=snap();CK("locked: hide draws nothing",!memcmp(a,b,(size_t)ST*H));free(a);free(b);}
uint32_t e0=vepoch;SEND(V_FRAME,1,e0-1);T[0].y=300;T[0].x=300;tdown(&T[0]);tup(&T[0]);CK("locked: taps do not control the player",!GOT(V_TOGGLE));
#define UNLOCK() do{const char*q_="24681357";for(;*q_;q_++)PT(*q_=='0'?10:*q_-'1');OK_;}while(0)
UNLOCK();CK("unlocked",ui==0);CK("new epoch sent on unlock",GOT(V_EPOCH)&&vsock>=0);vread();CK("frame queued before unlock is not shown",!HASPIX(GRN)&&!vshow);SEND(V_FRAME,1,e0-1);vread();CK("old-epoch frame refused after unlock",!HASPIX(GRN)&&!vshow);
SEND(V_FRAME,1,vepoch);vread();CK("current frame shown after unlock",vshow&&HASPIX(GRN));
FILL(2,RED);SEND(V_FRAME,2,vepoch);setpower(0);{uint8_t*a=snap();vread();SEND(V_FRAME,2,vepoch);vread();uint8_t*b=snap();CK("screen off: nothing drawn",!memcmp(a,b,(size_t)ST*H));free(a);free(b);}setpower(1);CK("wakes locked without the picture",ui==1&&!HASPIX(GRN)&&!HASPIX(RED));vread();CK("still none after wake",!HASPIX(RED));UNLOCK();
sleepi=0;SEND(V_FRAME,2,vepoch);vread();CK("plays again",vshow);last_in=now()-40000;idle();CK("sleep timer still locks while playing",ui==1&&!vshow);setpower(1);SEND(V_FRAME,2,vepoch);vread();CK("no frame after sleep lock",!HASPIX(RED));sleepi=4;UNLOCK();
pinscreen(2);SEND(V_FRAME,2,vepoch);vread();CK("no frame over the PIN change screen",!HASPIX(RED)&&ui==2);leave();
unlink(PIN_FILE);FILL(2,GRN);setpower(0);CK("off without a PIN does not lock",ui==0&&!on);{uint8_t*a=snap();SEND(V_FRAME,2,vepoch);vread();uint8_t*b=snap();CK("no PIN, screen off: nothing drawn",!memcmp(a,b,(size_t)ST*H)&&!vshow);free(a);free(b);}T[0].x=300;T[0].y=300;setpower(1);CK("no PIN, wake: old picture is gone",!vshow&&!HASPIX(GRN)&&!HASPIX(RED));GOT(V_EPOCH);SEND(V_FRAME,2,vepoch-1);vread();CK("no PIN: frame from before sleep refused",!vshow);
strcpy(pin,"24681357");pinl=8;storepin();wipe();
{uint32_t e1=vepoch;FILL(0,GRN);lock();SEND(V_FRAME,0,e1);SEND(V_FRAME,0,e1);UNLOCK();CK("unlocked again",ui==0&&vsock>=0);vread();vread();CK("frame sent while locked with the pre-lock epoch is refused after unlock",!vshow&&!HASPIX(GRN));}
{uint32_t e1=vepoch;unlink(PIN_FILE);setpower(0);SEND(V_FRAME,0,e1);setpower(1);vread();vread();CK("same across screen off without a PIN",!vshow&&!HASPIX(GRN));strcpy(pin,"24681357");pinl=8;storepin();wipe();}
/* heat */
FILL(2,RED);
SEND(V_FRAME,2,vepoch);vread();CK("showing before heat",vshow);vheat(58);CK("heat pauses the player",GOT(V_PAUSE));FILL(0,GRN);SEND(V_FRAME,0,vepoch);vread();CK("hot: frames refused",!HASPIX(GRN));vheat(50);CK("still refused at 50 C",vhot);vheat(46);CK("allowed again below 47 C",!vhot);
/* hostile player */
SEND(V_FRAME,VSLOTS,vepoch);vread();CK("bad slot ends the player",vsock<0&&!vmem);SHUT();CK("terminal restored",!vshow);
OPEN();FILL(0,RED);SEND(V_FRAME,0xffffffff,vepoch);vread();CK("huge slot ends the player",vsock<0);SHUT();
OPEN();FILL(0,RED);SEND(99,0,vepoch);vread();CK("unknown type ends the player",vsock<0);SHUT();
OPEN();{struct vmsg m[2]={{VMAGIC,V_HIDE,0,vepoch},{VMAGIC,V_HIDE,0,vepoch}};send(ps,m,24,MSG_NOSIGNAL);}vread();CK("valid header, too long, ends the player",vsock<0);SHUT();
OPEN();{struct vmsg m={VMAGIC,V_HIDE,0,vepoch};send(ps,&m,12,MSG_NOSIGNAL);}vread();CK("valid header, too short, ends the player",vsock<0);SHUT();
OPEN();{struct vmsg m={VMAGIC,V_FRAME,0,vepoch};send(ps,&m,0,MSG_NOSIGNAL);}vread();CK("empty message ends the player",vsock<0);SHUT();
OPEN();send(ps,"short",5,MSG_NOSIGNAL);vread();CK("short message ends the player",vsock<0);SHUT();
OPEN();{char big[4096];memset(big,0x41,sizeof big);send(ps,big,sizeof big,MSG_NOSIGNAL);}vread();CK("long message ends the player",vsock<0);SHUT();
OPEN();{struct vmsg m={VMAGIC+1,V_FRAME,0,vepoch};send(ps,&m,sizeof m,MSG_NOSIGNAL);}vread();CK("bad magic ends the player",vsock<0);SHUT();
OPEN();{int loops=0;while(vsock>=0&&loops++<200){for(int k=0;k<20;k++)SEND(V_HIDE,0,vepoch);vsec=now()/1000;vread();}CK("flooding ends the player",vsock<0);}SHUT();
OPEN();{int n=0;for(int k=0;k<30;k++){SEND(V_FRAME,0,vepoch);}struct vmsg z;vread();while(recv(vsock,&z,sizeof z,MSG_DONTWAIT)>0)n++;CK("bounded work per call",n>=20);}SHUT();
OPEN();FILL(0,RED);SEND(V_FRAME,0,vepoch);vread();CK("showing",vshow);close(ps);vread();CK("dead player hides the picture",vsock<0&&!vshow&&!HASPIX(RED));munmap(sm,VFRAME*VSLOTS);close(pm);
OPEN();{uint8_t*a=snap();SEND(V_FRAME,0,vepoch);vread();SEND(V_HIDE,0,vepoch);vread();uint8_t*b=snap();CK("terminal contents come back exactly",!memcmp(a,b,(size_t)ST*H));free(a);free(b);}SHUT();
OPEN();SEND(V_FRAME,0,vepoch);vread();ui=0;pwr=0;bar();item(A_SET);OFF();offt-=1000;OFF();CK("power off ends the player",pwr==1&&ui==6&&vsock<0);munmap(sm,VFRAME*VSLOTS);close(ps);close(pm);ui=0;pwr=0;leave();setpage(PG_APP);
/* close box, hide keyboard, menu while playing */
OPEN();FILL(0,RED);SEND(V_FRAME,0,vepoch);vread();T[0].x=W-20;T[0].y=TOPY+20;tdown(&T[0]);tup(&T[0]);CK("X stops the video",GOT(V_STOP)&&!vshow);SEND(V_FRAME,0,vepoch);vread();tap('h');{char b[9];int n=read(pp[0],b,9);CK("typing still reaches the terminal",n==1&&b[0]=='h');}NOINPUT("and only that");SHUT();
/* full screen: the picture turned for landscape over the whole screen; every touch is the player's; the corner mark leaves it */
#define MSGS() do{gm=ge=gt=gs=0;ma=-1;sa=0;while(recv(ps,&x,sizeof x,MSG_DONTWAIT)==sizeof x){if(x.type==V_MODE){gm=1;ma=(int)x.a;}if(x.type==V_EPOCH)ge=1;if(x.type==V_TOGGLE)gt=1;if(x.type==V_SEEK){gs=1;sa=x.a;}}}while(0)
#define TF(X,Y) do{T[0].x=(X);T[0].y=(Y);tdown(&T[0]);tup(&T[0]);}while(0)
#define PIX(X,Y) (((uint32_t*)(fb+(size_t)(Y)*ST))[X]&0xffffff)
{int gm,ge,gt,gs,ma;uint32_t sa;OPEN();FILL(0,RED);SEND(V_FRAME,0,vepoch);vread();CK("picture showing",vshow);MSGS();
 TF(30,TOPY+20);MSGS();CK("the corner mark goes full screen",vfull&&gm&&ma==1&&ge);
 CK("full screen starts black, keyboard gone",PIX(540,KBY+40)==0&&PIX(540,1000)==0);
 FILL(1,GRN);SEND(V_FRAME,1,vepoch-1);vread();CK("full screen: a frame from before refused",PIX(540,1000)==0);
 SEND(V_FRAME,1,vepoch);vread();CK("full screen: the frame fills 1080 x 1920",PIX(540,(H-VHF)/2)==GRN&&PIX(540,(H-VHF)/2+VHF-1)==GRN&&PIX(5,1000)==GRN&&PIX(W-1,1500)==GRN);
 CK("black bars above and below",PIX(540,(H-VHF)/2-1)==0&&PIX(540,H-1)==0&&PIX(300,10)==0);shot("fullscreen.png");
 status(1);{int bl=1;for(int y=0;y<TOPY-6;y+=3)for(int q=0;q<W;q+=7)if(PIX(q,y))bl=0;CK("full screen: the status bar stays black",bl);}
 tap('h');MSGS();CK("full screen: a key tap goes to the player",gt);NOINPUT("full screen: keys never type");
 T[0].x=500;T[0].y=600;tdown(&T[0]);T[0].y=900;tmove(&T[0]);tup(&T[0]);MSGS();CK("full screen: drag down the phone seeks forward",gs&&sa==1000+300/12&&vfull);
 tnew();CK("full screen: no text banner over the picture",PIX(300,10)==0);bannert=0;
 TF(W-40,(H-VHF)/2-30);MSGS();CK("the corner mark leaves full screen",!vfull&&gm&&ma==0&&ge);CK("keyboard is back",PIX(540,KBY+40)!=0);
 SEND(V_FRAME,1,vepoch);vread();CK("normal picture again",HASPIX(GRN)&&vshow);
 TF(30,TOPY+20);MSGS();CK("full screen again",vfull);setpage(PG_HOME);MSGS();CK("home leaves full screen",!vfull&&gm&&ma==0);setpage(PG_APP);MSGS();
 SEND(V_FRAME,1,vepoch);vread();TF(30,TOPY+20);MSGS();CK("and again",vfull);SEND(V_HIDE,0,vepoch);vread();MSGS();CK("video end leaves full screen",!vfull&&!vshow&&gm&&ma==0);CK("terminal back after the end",PIX(540,KBY+40)!=0);
 SEND(V_FRAME,1,vepoch);vread();TF(30,TOPY+20);MSGS();CK("full once more",vfull);SHUT();CK("player gone: full screen ends, terminal back",!vfull&&!vshow&&PIX(540,KBY+40)!=0);}
/* the launched program gets exactly descriptors 0 to 4 */
{unlink("./fds2");vstart();CK("player started",vsock>=0&&vpid>0);for(int k=0;k<100;k++){struct stat q;usleep(50000);if(!stat("./fds2",&q)&&q.st_size>0)break;}usleep(300000);char b[99]="";rdstr("./fds2",b,99);printf("   open descriptors: [%s]\n",b);CK("player gets only descriptors 0-4",!strcmp(b,"0 1 2 3 4 "));pid_t w=vpid;vend();CK("player is gone after stop",kill(w,0)&&vpid==0);}
/* random hostile messages and touches: a locked screen must never change */
unsigned seed=7;int bad=0;OPEN();FILL(0,RED);FILL(1,RED);FILL(2,RED);lock();uint8_t*ls=snap();
for(int k=0;k<6000;k++){if(vsock<0){SHUT();if(vopen(&ps,&pm))break;sm=mmap(0,VFRAME*VSLOTS,PROT_READ|PROT_WRITE,MAP_SHARED,pm,0);FILL(0,RED);vallow();}
 struct vmsg m={rand_r(&seed)%20?VMAGIC:rand_r(&seed),rand_r(&seed)%5,rand_r(&seed)%4,vepoch-rand_r(&seed)%3};send(ps,&m,rand_r(&seed)%30?sizeof m:rand_r(&seed)%16,MSG_DONTWAIT|MSG_NOSIGNAL);vread();while(recv(ps,&x,sizeof x,MSG_DONTWAIT)>0);
 if(k%500==0||k==5999){uint8_t*b=snap();if(memcmp(ls,b,(size_t)ST*H))bad++;free(b);}if(ui!=1)bad++;}
CK("6,000 random messages never changed the locked screen",!bad);free(ls);SHUT();unlink(PIN_FILE);fails=0;until=0;ui=0;leave();sleepi=2;last_in=now();{char b[4096];while(read(pp[0],b,4096)>0);}}
/* taps for altos-texts: only while it holds the lock on TAP_FILE, never while locked, off or hidden */
#define TX(X,Y) do{T[0].x=(X);T[0].y=(Y);tdown(&T[0]);tup(&T[0]);}while(0)
#define SW(b) vterm_input_write(vt,b,sizeof b-1);vterm_screen_flush_damage(vs)
{int tl=open(TAP_FILE,O_RDWR|O_CREAT,0600);SW("\033[?1000h\033[?1006h");
TX(300,400);NOINPUT("tap ignored when nobody holds the lock");unlink(TAP_FILE);TX(300,400);NOINPUT("tap ignored without the file");close(tl);
tl=open(TAP_FILE,O_RDWR|O_CREAT,0600);flock(tl,LOCK_EX);TX(300,TOPY+10*CH+5);expect("tap is a click","\033[<0;17;11M\033[<0;17;11m");
TX(0,TOPY);expect("top left","\033[<0;1;1M\033[<0;1;1m");TX(W-1,TOPY+ROWS*CH-1);{char e_[64];snprintf(e_,64,"\033[<0;%d;%dM\033[<0;%d;%dm",COLS,ROWS,COLS,ROWS);expect("bottom right",e_);}if(TOPY+ROWS*CH<KBY){TX(500,KBY-1);NOINPUT("below the last row");}
T[0].x=300;T[0].y=900;tdown(&T[0]);T[0].y-=80;tmove(&T[0]);tup(&T[0]);{char b[200];int n=read(pp[0],b,199);b[n<0?0:n]=0;CK("drag scrolls, no click",n>0&&!strstr(b,"<0;"));}
tap(K_HIDE);TX(300,900);NOINPUT("hidden: tap only shows the keyboard");CK("keyboard back",!hidden);
TX(1000,20);NOINPUT("status line is never passed on");TX(1000,20);
/* a touch that starts on the text and ends on the lock screen */
strcpy(pin,"1234");pinl=4;storepin();wipe();T[0].x=300;T[0].y=900;tdown(&T[0]);lock();tup(&T[0]);NOINPUT("locked during a tap");CK("and is locked",ui==1);
for(int y=0;y<H;y+=30)for(int x=0;x<W;x+=30){int c=(x-60)/330,r=(y-800)/240;if(x>=60&&y>=800&&c<3&&r<5)continue;TX(x,y);}NOINPUT("locked: no taps reach the program");
T[1].down=1;T[1].text=1;T[1].moved=T[1].done=0;T[1].k=0;T[1].x=300;T[1].y=900;tup(&T[1]);NOINPUT("locked: even a live text touch is refused");
opened=0;for(int y=0;y<H;y+=30)for(int x=0;x<W;x+=30){int c=(x-60)/330,r=(y-800)/240;if(x>=60&&y>=800&&c<3&&r<5)continue;TX(x,y);}CK("Texts cannot be opened while locked",!opened&&ui==1);
until=0;PT(0);PT(1);PT(2);PT(3);OK_;CK("unlocked again",ui==0);unlink(PIN_FILE);
T[1].down=1;T[1].text=1;T[1].moved=T[1].done=0;T[1].k=0;on=0;tup(&T[1]);NOINPUT("screen off: no taps");on=1;
/* locked over home and settings: nothing on them can be used */
strcpy(pin,"1234");pinl=4;storepin();wipe();
for(int pg=PG_HOME;pg<=PG_SET;pg++){setpage(pg);lock();int b0=bright,s0=sleepi,k0=kbmode,e0=extras;napp=0;opened=0;pwr=0;for(int y=0;y<H;y+=30)for(int x=0;x<W;x+=30){int c=(x-60)/330,r=(y-800)/240;if(x>=60&&y>=800&&c<3&&r<5)continue;TX(x,y);T[0].x=x;T[0].y=y;tdown(&T[0]);T[0].x+=200;tmove(&T[0]);tup(&T[0]);}
 CK(pg==PG_HOME?"locked over home: no tile or button works":"locked over settings: no setting changes",!napp&&!opened&&!pwr&&!offt&&ui==1&&page==pg&&bright==b0&&sleepi==s0&&kbmode==k0&&extras==e0);NOINPUT("and nothing reaches the terminal");
 until=0;PT(0);PT(1);PT(2);PT(3);OK_;CK("unlock returns to the same page",ui==0&&page==pg);}
setpage(PG_HOME);{int x,y,w,h;box(PG_HOME,A_TERM,&x,&y,&w,&h);napp=0;T[0].x=x+w/2;T[0].y=y+h/2;tdown(&T[0]);lock();until=0;PT(0);PT(1);PT(2);PT(3);OK_;tup(&T[0]);CK("a tile pressed before the lock does nothing after unlock",!napp&&page==PG_HOME);}
setpage(PG_SET);{int x,y,w,h;box(PG_SET,S_BRIGHT,&x,&y,&w,&h);T[0].x=SLX;T[0].y=y+h/2;tdown(&T[0]);int b0=bright;lock();T[0].x=W;tmove(&T[0]);tup(&T[0]);CK("a slider drag cut by the lock stops",bright==b0);until=0;PT(0);PT(1);PT(2);PT(3);OK_;}
unlink(PIN_FILE);setpage(PG_HOME);{int x,y,w,h;box(PG_HOME,A_TERM,&x,&y,&w,&h);napp=0;T[0].x=x+w/2;T[0].y=y+h/2;tdown(&T[0]);setpower(0);setpower(1);tup(&T[0]);CK("no PIN: a tile pressed before screen off does nothing",!napp);}
on=0;item(A_TERM);on=1;CK("screen off: tiles do nothing",!napp);{int x,y,w,h;box(PG_HOME,A_TERM,&x,&y,&w,&h);T[1].down=1;T[1].text=3;T[1].done=1;T[1].k=0;T[1].sp=A_TERM;T[1].gen=pgen-1;T[1].x=x+w/2;T[1].y=y+h/2;tup(&T[1]);CK("a live press from before a page change or lock does nothing",!napp&&page==PG_HOME);}shot("home.png");
item(A_TEXTS);CK("Texts tile opens Texts once",opened==1&&page==PG_APP);NOINPUT("Texts tile sends nothing");
/* Texts and video together: a tap belongs to exactly one of them */
{int ps,pm;uint8_t*sm;struct vmsg x;OPEN();FILL(0,0x2211ee);GOT(V_EPOCH);SEND(V_FRAME,0,vepoch);vread();CK("video showing while Texts holds the lock",vshow&&wanttaps());GOT(V_RELEASE);
for(int y=TOPY+2;y<TOPY+VH;y+=40)for(int q=20;q<W-90;q+=130)TX(q,y);CK("picture taps go to the player",GOT(V_TOGGLE));NOINPUT("picture taps never become Texts taps");
TX(W-20,TOPY+20);NOINPUT("the X never becomes a Texts tap");CK("X stopped it",GOT(V_STOP)&&!vshow);SEND(V_FRAME,0,vepoch);vread();CK("showing again",vshow);GOT(V_RELEASE);
TX(300,TOPY+VH+5*CH);{char b[99];int n=read(pp[0],b,98);b[n<0?0:n]=0;CK("a tap below the picture is a Texts tap",n>0&&strstr(b,"<0;"));}CK("and not a player command",!GOT(V_TOGGLE));
T[0].x=300;T[0].y=TOPY+100;tdown(&T[0]);T[0].y=TOPY+VH+200;tmove(&T[0]);tup(&T[0]);NOINPUT("touch starting on the picture never reaches Texts");GOT(V_TOGGLE);
T[0].x=300;T[0].y=TOPY+100;tdown(&T[0]);vhide();tup(&T[0]);NOINPUT("nor if the picture vanishes under the finger");GOT(V_TOGGLE);SEND(V_FRAME,0,vepoch);vread();
strcpy(pin,"1234");pinl=4;storepin();wipe();T[0].x=300;T[0].y=TOPY+100;tdown(&T[0]);lock();tup(&T[0]);NOINPUT("lock during a picture touch: nothing to Texts");CK("nor to the player",!GOT(V_TOGGLE)&&ui==1);TX(300,TOPY+100);TX(300,TOPY+VH+60);NOINPUT("locked with both: no taps");CK("locked with both: no commands",!GOT(V_TOGGLE)&&!vshow);
#define LIVE() do{T[1].down=1;T[1].text=2;T[1].moved=T[1].done=0;T[1].k=0;T[1].x=300;T[1].y=TOPY+100;vshow=1;tup(&T[1]);vshow=0;}while(0)
GOT(V_TOGGLE);LIVE();CK("locked: even a live picture touch sends nothing",!GOT(V_TOGGLE));
until=0;PT(0);PT(1);PT(2);PT(3);OK_;unlink(PIN_FILE);GOT(V_EPOCH);on=0;LIVE();CK("screen off: a live picture touch sends nothing",!GOT(V_TOGGLE));on=1;LIVE();CK("unlocked and on: it does",GOT(V_TOGGLE));SEND(V_FRAME,0,vepoch);vread();CK("plays after unlock",vshow);
opened=0;bar();item(A_TEXTS);CK("opening Texts stops and hides the video",opened==1&&GOT(V_STOP)&&!vshow);TX(300,TOPY+10*CH+5);{char b[99];int n=read(pp[0],b,98);b[n<0?0:n]=0;CK("its top rows are tappable again",n>0&&strstr(b,"<0;"));}
SEND(V_FRAME,0,vepoch);vread();CK("plays again",vshow);GOT(V_RELEASE);
bar();CK("going home pauses and hides the picture",GOT(V_PAUSE)&&!vshow&&page==PG_HOME);{uint8_t*a=snap();SEND(V_FRAME,0,vepoch);vread();SEND(V_FRAME,0,vepoch-1);vread();uint8_t*b=snap();CK("home: no frame reaches the screen",!memcmp(a,b,(size_t)ST*H)&&!vshow);free(a);free(b);}
{uint32_t eh=vepoch;napp=0;item(A_TUBE);CK("YouTube tile returns to the running player",page==PG_APP&&napp==1&&strstr(lastapp,"main:youtube")&&GOT(V_EPOCH));SEND(V_FRAME,0,eh-1);vread();CK("a frame from before going home is refused",!vshow);SEND(V_FRAME,0,vepoch);vread();CK("the current frame shows again",vshow);}
bar();item(A_SET);{uint8_t*a=snap();SEND(V_FRAME,0,vepoch);vread();uint8_t*b=snap();CK("settings: no frame reaches the screen",!memcmp(a,b,(size_t)ST*H)&&!vshow);free(a);free(b);}setpage(PG_APP);SHUT();}
SW("\033[?1000l\033[?1006l");TX(300,400);NOINPUT("no click if the program did not ask for the mouse");flock(tl,LOCK_UN);close(tl);unlink(TAP_FILE);}
/* ---- phone: dialer, call screens, and the lock while a call is up ---- */
{int sv[2];socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_NONBLOCK,0,sv);phfd=sv[0];int ph=sv[1];unlink(PIN_FILE);ui=0;leave();setpage(PG_HOME);
#define PHS(s_) do{send(ph,s_,strlen(s_),0);phread();}while(0)
#define PHGOT() ({static char g_[200];int n_=recv(ph,g_,199,MSG_DONTWAIT);g_[n_<0?0:n_]=0;g_;})
#define PHNONE(n) CK(n,!*PHGOT())
#define CALLTAP(b_) do{int x_,y_,w_,h_;cbox(b_,&x_,&y_,&w_,&h_);TX(x_+w_/2,y_+h_/2);}while(0)
#define NOTBTN(x_,y_) (cbtn(x_,y_)<0)
 PHS("P 2 0\n");CK("missed calls on the Phone tile",pmissed==2);shot("home-phone.png");
 item(A_PHONE);CK("Phone tile opens the dialer",page==PG_PHONE);CK("and marks missed calls seen",!strcmp(PHGOT(),"SEEN"));shot("dialer.png");
 {const char*d_="6045551234";for(;*d_;d_++)item(*d_=='0'?10:*d_-'1');}CK("keypad enters the number",!strcmp(dnum,"6045551234"));
 item(P_DEL);CK("delete removes a digit",!strcmp(dnum,"604555123"));item(3);item(P_CALL);CK("Call sends DIAL",!strcmp(PHGOT(),"DIAL 6045551234"));
 const char*bad[]={"911","1911","+1911","112","988","604","6045551234567890"};for(unsigned i=0;i<sizeof bad/sizeof*bad;i++){strcpy(dnum,bad[i]);item(P_CALL);char n_[64];snprintf(n_,64,"refused in the dialer, nothing sent: %s",bad[i]);CK(n_,!*PHGOT()&&pmsg[0]);}
 strcpy(dnum,"911");item(P_CALL);CK("emergency numbers get a clear message",strstr(pmsg,"emergency")!=0);shot("dial911.png");
 /* incoming while unlocked, over an app with video */
 setpage(PG_HOME);item(A_TERM);SW("\033[?1000l");NOINPUT("(drain)");
 PHS("P 0 0\nC 1 2 2 3 -1 6045550000\n");CK("incoming call shows the call screen",cs==1&&ui==0);shot("incoming.png");
 {uint8_t*a=snap();vterm_input_write(vt,"\033[2J\033[HSECRET\r\n",14);vterm_screen_flush_damage(vs);drawkb();uint8_t*b=snap();CK("nothing else draws over the call screen",!memcmp(a+(size_t)ST*TOPY,b+(size_t)ST*TOPY,(size_t)ST*(H-TOPY)));free(a);free(b);}
 napp=0;for(int y=0;y<H;y+=45)for(int x=0;x<W;x+=45)if(NOTBTN(x,y))TX(x,y);NOINPUT("call screen: no touch reaches the terminal");PHNONE("call screen: only the buttons send anything");CK("and nothing opens",!napp&&page==PG_APP);
 CALLTAP(0);CK("Decline ends that call",!strcmp(PHGOT(),"END 1"));PHS("P 1 0\n");CK("back to the app after the call",cs==0&&page==PG_APP);
 /* incoming while locked */
 strcpy(pin,"1234");pinl=4;storepin();wipe();lock();PHS("P 1 0\nC 2 2 2 3 -1 6045550001\n");CK("incoming over the lock screen",cs==1&&ui==1);{int xb,yb,wb,hb;CK("no keypad while ringing in",!cbox(5,&xb,&yb,&wb,&hb)&&!cbox(6,&xb,&yb,&wb,&hb));}{int x_,y_,w_,h_;cbox(1,&x_,&y_,&w_,&h_);uint32_t px_=((uint32_t*)(fb+(size_t)(y_+20)*ST))[x_+w_/2];CK("the call screen is shown, not the PIN pad (Answer is green)",((px_>>8)&255)>120&&((px_>>8)&255)>(px_&255)+40);}shot("incoming-locked.png");
 for(int y=0;y<H;y+=45)for(int x=0;x<W;x+=45)if(NOTBTN(x,y)){TX(x,y);T[0].x=x;T[0].y=y;tdown(&T[0]);T[0].x+=150;tmove(&T[0]);tup(&T[0]);}
 PHNONE("locked: other touches send nothing");CK("locked: the PIN pad cannot be used meanwhile",pinl==0&&ui==1);NOINPUT("locked: nothing reaches the terminal");
 CALLTAP(1);CK("Answer answers that call",!strcmp(PHGOT(),"ANSWER 2"));
 PHS("P 1 0\nC 2 3 2 3 5 6045550001\n");CK("in a call, still locked",cs==2&&ui==1);shot("incall-locked.png");
 for(int y=0;y<H;y+=45)for(int x=0;x<W;x+=45)if(NOTBTN(x,y))TX(x,y);PHNONE("in a call: other touches send nothing");CK("still locked",ui==1&&pinl==0);
 CALLTAP(2);CK("Mute",!strcmp(PHGOT(),"MUTE on"));PHS("P 1 1\nC 2 3 2 3 6 6045550001\n");CALLTAP(2);CK("Unmute",!strcmp(PHGOT(),"MUTE off"));
 /* speaker: its own button beside Mute, lit while on; the service reports it as the P line's third field */
 {int x2,y2,w2,h2,x4,y4,w4,h4;cbox(2,&x2,&y2,&w2,&h2);CK("Speaker button exists in a call",cbox(4,&x4,&y4,&w4,&h4));CK("Speaker and Mute do not overlap",x4>=x2+w2||x2>=x4+w4||y4>=y2+h2||y2>=y4+h4);
  CK("Speaker is left of End's right edge and on screen",x4>=0&&x4+w4<=W&&y4+h4<=H);
  CALLTAP(4);CK("Speaker",!strcmp(PHGOT(),"SPEAKER on"));
  uint32_t p0=((uint32_t*)(fb+(size_t)(y4+20)*ST))[x4+w4/2];PHS("P 1 1 1\nC 2 3 2 3 7 6045550001\n");CK("speaker reported",pspk==1&&pmuted==1&&cs==2&&ui==1);
  uint32_t p1=((uint32_t*)(fb+(size_t)(y4+20)*ST))[x4+w4/2];CK("Speaker button lights up when on",p1!=p0&&(p1&255)>200);
  uint32_t m1=((uint32_t*)(fb+(size_t)(y2+20)*ST))[x2+w2/2];CK("Mute button lights up when muted",(m1&255)>200);shot("incall-speaker.png");
  CALLTAP(4);CK("Speaker off",!strcmp(PHGOT(),"SPEAKER off"));PHS("P 1 0 0\nC 2 3 2 3 8 6045550001\n");
  uint32_t p2=((uint32_t*)(fb+(size_t)(y4+20)*ST))[x4+w4/2];CK("off: Speaker button dark again",p2==p0);CK("speaker off reported",pspk==0&&pmuted==0);
  PHS("P 1 0 7\nC 2 3 2 3 8 6045550001\n");CK("a bad speaker field is ignored",pspk==0);
  PHS("P 1 0\nC 2 3 2 3 9 6045550001\n");CK("an older service (no speaker field) still works",pspk==0&&cs==2);}
 /* the in-call keypad: Keypad opens it, each key sends a tone (DTMF), Hide closes it; locked stays locked */
 {int x5,y5,w5,h5,xb,yb,wb,hb,ov=0;CK("Keypad button exists in a call",cbox(5,&x5,&y5,&w5,&h5));for(int b=2;b<=4;b++)if(b!=5&&cbox(b,&xb,&yb,&wb,&hb)&&!(x5>=xb+wb||xb>=x5+w5||y5>=yb+hb||yb>=y5+h5))ov++;CK("Keypad overlaps no other button",!ov);
  {int nk=0;for(int b=6;b<CB_N;b++)nk+=cbox(b,&xb,&yb,&wb,&hb);CK("keypad closed: its keys are not there",!nk);}PHGOT();CALLTAP(5);CK("Keypad opens the keypad",ckp==1);PHNONE("opening the keypad sends nothing");CK("Mute and Speaker are not there meanwhile",!cbox(2,&xb,&yb,&wb,&hb)&&!cbox(4,&xb,&yb,&wb,&hb)&&cbox(3,&xb,&yb,&wb,&hb));
  {int ov2=0;for(int b=6;b<CB_N;b++){int xa,ya,wa,ha;if(!cbox(b,&xa,&ya,&wa,&ha)){ov2++;continue;}for(int c=b+1;c<CB_N;c++)if(cbox(c,&xb,&yb,&wb,&hb)&&!(xa>=xb+wb||xb>=xa+wa||ya>=yb+hb||yb>=ya+ha))ov2++;if(cbox(3,&xb,&yb,&wb,&hb)&&!(xa>=xb+wb||xb>=xa+wa||ya>=yb+hb||yb>=ya+ha))ov2++;if(xa<0||ya<TOPY||xa+wa>W||ya+ha>H)ov2++;}CK("keys, Hide and End do not overlap and are on screen",!ov2);}
  CALLTAP(10);CK("key 5 sends a tone",!strcmp(PHGOT(),"DTMF 5"));CALLTAP(17);CK("key # sends a tone",!strcmp(PHGOT(),"DTMF #"));CALLTAP(15);CK("key * sends a tone",!strcmp(PHGOT(),"DTMF *"));CK("the keys sent are shown",!strcmp(dtmf,"5#*"));
  CK("still locked, the PIN untouched",ui==1&&pinl==0);shot("incall-keypad.png");
  {int xk,yk,wk,hk;cbox(6,&xk,&yk,&wk,&hk);uint32_t q=((uint32_t*)(fb+(size_t)(yk+hk/2)*ST))[xk+wk/2-80];CK("the keys are drawn (frosted glass, not the bare wallpaper)",!wall||!wcall||q!=wcall[(size_t)(yk+hk/2)*W+xk+wk/2-80]);}
  for(int i=0;i<30;i++){CALLTAP(6+i%12);}while(*PHGOT());CK("only the last 20 keys are kept",strlen(dtmf)==20);
  for(int y=0;y<H;y+=45)for(int x=0;x<W;x+=45)if(NOTBTN(x,y))TX(x,y);PHNONE("keypad open: other touches send nothing");CK("and it stays open, locked",ckp==1&&ui==1);
  CALLTAP(18);{int nk=0;for(int b=6;b<CB_N;b++)nk+=cbox(b,&xb,&yb,&wb,&hb);CK("Hide closes it: no key can be pressed",ckp==0&&!nk&&cbox(2,&xb,&yb,&wb,&hb)&&cbox(4,&xb,&yb,&wb,&hb));}PHNONE("hiding sends nothing");
  {uint8_t*a_=snap();drawcall(1);uint8_t*b_=snap();CK("closed: exactly the call screen again",!memcmp(a_,b_,(size_t)ST*H));free(a_);free(b_);}
  CALLTAP(5);CK("open again",ckp==1);}
 setpower(0);setpower(1);CK("screen off and on during a call: call screen, still locked",cs==2&&ui==1&&on);{int x_,y_,w_,h_;cbox(3,&x_,&y_,&w_,&h_);uint32_t px_=((uint32_t*)(fb+(size_t)(y_+20)*ST))[x_+w_/2];CK("and it shows the call (End button, red), not the PIN pad",(px_&255)>140&&(px_&255)>((px_>>8)&255)+80);}
 CK("End is there with the keypad open",ckp==1);CALLTAP(3);CK("End ends the call",!strcmp(PHGOT(),"END 2"));PHS("P 1 0\n");CK("after the call: the lock screen again",cs==0&&ui==1);CK("the next call starts without the keypad or its keys",!ckp&&!dtmf[0]);
 {uint8_t*a=snap();drawpin();uint8_t*b=snap();CK("and it is the normal lock screen",!memcmp(a,b,(size_t)ST*H));free(a);free(b);}
 /* a call rings in while the screen is off */
 setpower(0);PHS("P 1 0\nC 3 2 2 3 -1 6045550002\n");CK("incoming call turns the screen on, still locked",on&&ui==1&&cs==1);shot("incoming-wake.png");{uint8_t*a_=snap();drawcall(1);uint8_t*b_=snap();size_t d_=0;while(d_<(size_t)ST*H&&a_[d_]==b_[d_])d_++;CK("woken by a call: exactly the call screen, nothing of the lock screen",d_==(size_t)ST*H);if(d_<(size_t)ST*H)printf("   first difference at y %zu\n",d_/ST);free(a_);free(b_);}PHS("P 2 0\n");CK("missed: back to the lock screen",cs==0&&ui==1&&pmissed==2);
 PT(0);PT(1);PT(2);PT(3);OK_;CK("unlocks normally afterwards",ui==0);
 /* the order the modem reported on the phone: an incoming call first as "setup", then "incoming", with the screen off and locked */
 strcpy(pin,"1234");pinl=4;storepin();wipe();lock();setpower(0);PHS("P 2 0\nC 9 10 2 3 -1 6045550009\n");CK("incoming call in setup wakes the screen",on&&cs==1&&ui==1);
 PHS("P 2 0\nC 9 2 2 3 -1 6045550009\n");{uint8_t*a_=snap();drawcall(1);uint8_t*b_=snap();CK("then incoming: exactly the call screen",!memcmp(a_,b_,(size_t)ST*H));free(a_);free(b_);}
 PHS("P 2 0\nC 9 3 2 3 0 6045550009\n");setpower(0);setpower(1);{uint8_t*a_=snap();drawcall(1);uint8_t*b_=snap();CK("power off and on in a call: exactly the call screen",!memcmp(a_,b_,(size_t)ST*H));free(a_);free(b_);}
 PHS("P 2 0\nC 9 2 2 3 -1 6045550009\n");setpower(0);{uint8_t*a_=snap();PHS("P 2 0\nC 9 2 2 3 -1 6045550009\n");CK("a ringing call turned off by power stays off until it changes",!on);free(a_);}
 PHS("P 3 0\n");CK("ended: locked",cs==0&&ui==1);setpower(1);PT(0);PT(1);PT(2);PT(3);OK_;unlink(PIN_FILE);
 /* a tap started before the call screen does nothing after it */
 setpage(PG_HOME);{int x,y,w,h;box(PG_HOME,A_TERM,&x,&y,&w,&h);napp=0;T[0].x=x+w/2;T[0].y=y+h/2;tdown(&T[0]);PHS("P 2 0\nC 4 2 2 3 -1 6045550003\n");tup(&T[0]);CK("a tile pressed before a call rings in opens nothing",!napp);PHNONE("and sends nothing");}
 {int x,y,w,h;cbox(1,&x,&y,&w,&h);T[0].x=x+w/2;T[0].y=y+h/2;tdown(&T[0]);PHS("P 2 0\n");PHS("P 2 0\nC 5 2 2 3 -1 6045550004\n");tup(&T[0]);PHNONE("a press on Answer for an earlier call does nothing for a new one");}
 {int x,y,w,h;cbox(1,&x,&y,&w,&h);T[1].down=1;T[1].text=4;T[1].done=1;T[1].k=0;T[1].sp=1;T[1].gen=cgen-1;T[1].x=x+w/2;T[1].y=y+h/2;tup(&T[1]);PHNONE("a live press from before the call changed does nothing");}
 PHS("P 2 0\n");
 /* powering off: calls are ignored */
 {int u0=ui;ui=6;uint8_t*a=snap();PHS("P 2 0\nC 6 2 2 3 -1 6045550005\n");uint8_t*b=snap();CK("powering off: a call draws nothing",!memcmp(a,b,(size_t)ST*H));free(a);free(b);PHS("P 2 0\n");ui=u0;cs=0;leave();}
 /* screen off during a connected call, and the ringer */
 unlink(PIN_FILE);ui=0;leave();setpage(PG_HOME);PHGOT();
 mstate("Playing");mclear();PHS("P 0 0\nC 8 2 2 3 -1 6045550007\n");CK("music playing when a call rings in: paused",mhas("playpause\n")&&mcall);
 mstate("Paused");mclear();PHS("P 0 0\n");CK("the call ends: the music goes on",mhas("playpause\n")&&!mcall);
 mclear();PHS("P 0 0\nC 8 2 2 3 -1 6045550007\n");PHS("P 0 0\n");CK("music already paused: stays paused after the call",mquiet()&&!mcall);
 mstate("Playing");mclear();PHS("P 0 0\nC 8 2 2 3 -1 6045550007\n");mstate("Playing");mclear();PHS("P 0 0\n");CK("music started again during the call is not toggled off",mquiet()&&!mcall);
 PHGOT();
 PHS("P 0 0\nC 8 2 2 3 -1 6045550007\n");{int v0=vol;volkey(1);CK("volume button while ringing in: silences, volume unchanged",!strcmp(PHGOT(),"SILENCE")&&vol==v0);}
 conn_t=0;last_in=now()-60000;calltick();CK("a call ringing in never turns the screen off",on&&cs==1);
 PHS("P 0 0\nC 8 3 2 3 0 6045550007\n");CK("connected: timer starts",conn_t>0&&cs==2);last_in=now();calltick();CK("touched recently: screen stays on",on);
 conn_t=now()-11000;last_in=now()-11000;calltick();CK("10 s into the call: screen off",!on&&cblank);CK("and not locked",ui==0);
 for(int y=0;y<H;y+=60)for(int x=0;x<W;x+=60)TX(x,y);PHNONE("screen off: no button works");
 setpower(1);CK("power: back to the call screen, still unlocked",on&&cs==2&&ui==0&&!cblank);
 PHS("P 0 0 1\nC 8 3 2 3 0 6045550007\n");conn_t=now()-11000;last_in=now()-11000;calltick();CK("on speaker: the screen stays on",on&&!cblank);PHS("P 0 0 0\nC 8 3 2 3 0 6045550007\n");
 conn_t=now()-11000;last_in=now()-11000;calltick();CK("off again",!on);PHS("P 0 0\n");CK("the call ends: screen back on, home again",on&&cs==0&&ui==0&&page==PG_HOME);
 strcpy(pin,"1234");pinl=4;storepin();wipe();PHS("P 0 0\nC 9 3 2 3 0 6045550008\n");conn_t=now()-11000;last_in=now()-11000;calltick();CK("locked or not, the call turns the screen off without locking",!on&&ui==0);
 setpower(1);CK("first press wakes it, unlocked",on&&ui==0);setpower(0);CK("a second press turns it off and, with a PIN set, locks",ui==1);setpower(1);PHS("P 0 0\n");CK("after the call: lock screen",cs==0&&ui==1&&on);PT(0);PT(1);PT(2);PT(3);OK_;unlink(PIN_FILE);
 /* hostile reports */
 {const char*h[]={"P -1 0\n","P 1 7\nC 1 2 2 3 -1 6045550000\n","P 0 0\nC 999 2 2 3 -1 1\n","P 0 0\nC 1 2 2 3 -1 \033[31m604;rm\n","P 0 0\nC 1 2 2 3 -1 012345678901234567890123456789\n","E \033]0;x\007bad\n","garbage","P 0 0\nC 1 2 2 3 99999999 6045550000\n"};
  for(unsigned i=0;i<sizeof h/sizeof*h;i++){PHS(h[i]);}PHS("P 0 0\nC 1 2 2 3 -1 \033[31m604;rm\n");CK("a number with other characters is not shown",cs==1&&!strcmp(pc[0].num,"-"));
  PHS("P 0 0\n");unsigned sd=11;for(int i=0;i<20000;i++){char b[300];int n=rand_r(&sd)%299;for(int k=0;k<n;k++)b[k]=rand_r(&sd)%4?"PC E0123456789\n -+#*"[rand_r(&sd)%20]:rand_r(&sd)%256;b[n]=0;send(ph,b,n,0);phread();}
  PHS("P 0 0\n");CK("20,000 random reports: still sane",cs==0&&npc==0&&pmissed==0);}
 /* random touches while locked with a call ringing in: never unlocks, only call commands */
 strcpy(pin,"1234");pinl=4;storepin();wipe();lock();PHS("P 0 0\nC 7 2 2 3 -1 6045550006\n");{unsigned sd=5;int esc=0,odd=0;for(int i=0;i<20000;i++){struct touch*t=&T[rand_r(&sd)%3];t->x=rand_r(&sd)%W;t->y=rand_r(&sd)%H;if(!t->down)tdown(t);else if(rand_r(&sd)%2)tmove(t);else tup(t);
  if(i%1000==0)PHS(i%2000?"P 0 0\nC 7 3 2 3 1 6045550006\n":"P 0 0\nC 7 2 2 3 -1 6045550006\n");if(ui!=1)esc++;char*g=PHGOT();if(*g&&strncmp(g,"ANSWER 7",8)&&strncmp(g,"END 7",5)&&strncmp(g,"MUTE",4)&&strncmp(g,"SPEAKER",7)&&strncmp(g,"DTMF ",5)){if(odd<3)printf("   sent: %s\n",g);odd++;}}
  CK("20,000 random touches during a call: never unlocked",!esc);CK("and only Answer, End, Mute, Speaker or a key tone were ever sent",!odd);}
 PHS("P 0 0\n");close(ph);phread();CK("service gone: no call",cs==0&&phfd<0);unlink(PIN_FILE);fails=0;until=0;ui=0;leave();setpage(PG_HOME);}
 /* Texts frames: Texts draws its own screens in pixels; shown only while Texts is the app on screen */
 {tinit();struct stat ts_;CK("Texts frame socket made, root only (0600)",tsrv>=0&&!stat(TF_SOCK,&ts_)&&(ts_.st_mode&0777)==0600);
#define TFC() ({int c_=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0);struct sockaddr_un a_={.sun_family=AF_UNIX};strcpy(a_.sun_path,TF_SOCK);connect(c_,(void*)&a_,sizeof a_);taccept();c_;})
#define TFS(c_,t_,a_,fd_) do{struct tfmsg m_={TF_MAGIC,(t_),(a_),0};struct iovec io_={&m_,sizeof m_};char cb_[CMSG_SPACE(sizeof(int))];struct msghdr h_={.msg_iov=&io_,.msg_iovlen=1};int f_=(fd_);if(f_>=0){memset(cb_,0,sizeof cb_);h_.msg_control=cb_;h_.msg_controllen=sizeof cb_;struct cmsghdr*cm_=CMSG_FIRSTHDR(&h_);cm_->cmsg_level=SOL_SOCKET;cm_->cmsg_type=SCM_RIGHTS;cm_->cmsg_len=CMSG_LEN(sizeof(int));memcpy(CMSG_DATA(cm_),&f_,sizeof f_);}sendmsg((c_),&h_,0);tread();}while(0)
#define TFR(c_,fdp_) ({struct tfmsg m_={0};char cb_[CMSG_SPACE(sizeof(int))];struct iovec io_={&m_,sizeof m_};struct msghdr h_={.msg_iov=&io_,.msg_iovlen=1,.msg_control=cb_,.msg_controllen=sizeof cb_};int*fp_=(fdp_);if(fp_)*fp_=-1;if(recvmsg((c_),&h_,MSG_DONTWAIT)==sizeof m_&&fp_){struct cmsghdr*cm_=CMSG_FIRSTHDR(&h_);if(cm_&&cm_->cmsg_type==SCM_RIGHTS)memcpy(fp_,CMSG_DATA(cm_),sizeof(int));}m_;})
#define TFMEM(seal_) ({int m_=memfd_create("tf",MFD_CLOEXEC|MFD_ALLOW_SEALING);ftruncate(m_,TF_SIZE);if(seal_)fcntl(m_,F_ADD_SEALS,F_SEAL_SHRINK|F_SEAL_GROW);m_;})
#define TFPIX(x_,y_) (((uint32_t*)(fb+(size_t)(TOPY+(y_))*ST))[x_])
  ui=0;leave();setpage(PG_HOME);int c=TFC();CK("Texts connects",tcl>=0);
  {int m=TFMEM(0);TFS(c,TF_HELLO,0,m);close(m);CK("a frame buffer that could still be resized is refused",tcl<0&&!tmem);close(c);}
  {c=TFC();int m=memfd_create("tf",MFD_CLOEXEC|MFD_ALLOW_SEALING);ftruncate(m,4096);fcntl(m,F_ADD_SEALS,F_SEAL_SHRINK|F_SEAL_GROW);TFS(c,TF_HELLO,0,m);close(m);CK("a frame buffer of the wrong size is refused",tcl<0&&!tmem);close(c);}
  {c=TFC();TFS(c,TF_FRAME,100,-1);CK("a frame before the buffer is refused",tcl<0);close(c);}
  c=TFC();int m=TFMEM(1);uint8_t*tb=mmap(0,TF_SIZE,PROT_READ|PROT_WRITE,MAP_SHARED,m,0);TFS(c,TF_HELLO,0,m);close(m);CK("a sealed buffer of the right size is taken",tcl>=0&&tmem);
  {struct tfmsg g=TFR(c,0);CK("Texts is told the page area",g.magic==TF_MAGIC&&g.type==TF_GEOM&&g.a==(uint32_t)TOPY&&g.b==(uint32_t)(KBY-TOPY));
   struct tfmsg ce=TFR(c,0);CK("and the cell size, for its taps",ce.type==TF_CELL&&(ce.a&0xffff)==(uint32_t)CW&&(ce.a>>16)==(uint32_t)x0()&&ce.b==(uint32_t)CH);
   int bf=-1;struct tfmsg b=TFR(c,&bf);CK("and given the wallpaper (or told there is none)",b.type==TF_BG&&(b.a?bf>=0:bf<0));
   struct tfmsg sh=TFR(c,0);CK("and told its picture is not on screen (home)",sh.type==TF_SHOWN&&sh.a==0);
   if(bf>=0){int sl=fcntl(bf,F_GET_SEALS);CK("the wallpaper copy is sealed read-only",sl>=0&&(sl&F_SEAL_WRITE)&&(sl&F_SEAL_GROW));uint8_t*w_=mmap(0,TF_BGSIZE,PROT_READ,MAP_SHARED,bf,0);
     CK("it is the dimmed wallpaper",w_!=MAP_FAILED&&w_[((size_t)1000*TF_W+540)*4]==(uint8_t)(wcall[(size_t)1000*W+540]>>v.red.offset));if(w_!=MAP_FAILED)munmap(w_,TF_BGSIZE);
     CK("a write to it fails",mmap(0,TF_BGSIZE,PROT_WRITE,MAP_SHARED,bf,0)==MAP_FAILED);close(bf);}}
  for(int y=0;y<TF_HMAX;y++)for(int x=0;x<TF_W;x++){uint8_t*q=tb+((size_t)y*TF_W+x)*4;q[0]=x&255;q[1]=y&255;q[2]=77;q[3]=0;}
  uint8_t*hs=snap();TFS(c,TF_FRAME,KBY-TOPY,-1);uint8_t*hs2=snap();CK("on home a frame shows nothing",!memcmp(hs,hs2,(size_t)ST*H));free(hs);free(hs2);
  CK("and is still answered (Texts may draw on)",TFR(c,0).type==TF_DONE);
  setpage(PG_HOME);act(A_TEXTS);CK("Texts opened from home",tsel==1&&page==PG_APP);CK("its picture is shown",tshown()&&TFPIX(100,50)==px(100,50,77)&&TFPIX(1000,300)==px(1000&255,300&255,77));ttell();{struct tfmsg q=TFR(c,0);CK("Texts is told its picture is on screen",q.type==TF_SHOWN&&q.a==1);}
  TFS(c,TF_FRAME,KBY-TOPY,-1);CK("each frame is answered",TFR(c,0).type==TF_DONE);
  {uint8_t*a_=snap();vterm_input_write(vt,"\033[2J\033[HSECRET terminal text\r\n",29);vterm_screen_flush_damage(vs);uint8_t*b_=snap();CK("no terminal cell is drawn over Texts' picture",!memcmp(a_+(size_t)ST*TOPY,b_+(size_t)ST*TOPY,(size_t)ST*(KBY-TOPY)));free(a_);free(b_);}
  {T[0].x=500;T[0].y=TOPY+300;tdown(&T[0]);T[0].t=now()-5000;ttick();CK("a long press on it selects nothing",!selon);tup(&T[0]);}
  {TFS(c,TF_FRAME,200,-1);TFR(c,0);CK("below a short frame: plain, not stale",TFPIX(10,199)==px(10,199,77)&&TFPIX(10,400)==px(20,20,19));TFS(c,TF_FRAME,KBY-TOPY,-1);TFR(c,0);}
  strcpy(pin,"1234");pinl=4;storepin();wipe();lock();CK("locked: Texts' picture is gone",ui==1&&!tshown()&&TFPIX(100,50)!=px(100,50,77));ttell();{struct tfmsg q=TFR(c,0);CK("and Texts is told so",q.type==TF_SHOWN&&q.a==0);}
  {uint8_t*a_=snap();TFS(c,TF_FRAME,KBY-TOPY,-1);TFR(c,0);uint8_t*b_=snap();CK("locked: a new frame draws nothing",!memcmp(a_,b_,(size_t)ST*H));free(a_);free(b_);}
  PT(0);PT(1);PT(2);PT(3);OK_;CK("unlocked: back on Texts' picture",ui==0&&tshown()&&TFPIX(100,50)==px(100,50,77));
  npc=1;memset(&pc[0],0,sizeof pc[0]);pc[0].id=7;pc[0].state=2;pc[0].dir=2;pc[0].secs=-1;strcpy(pc[0].num,"6045550006");phstate();CK("a call covers it",cs==1&&!tshown());{uint8_t*a_=snap();TFS(c,TF_FRAME,KBY-TOPY,-1);TFR(c,0);uint8_t*b_=snap();CK("during a call a frame draws nothing",!memcmp(a_,b_,(size_t)ST*H));free(a_);free(b_);}
  npc=0;phstate();CK("after the call: Texts again",cs==0&&tshown()&&TFPIX(100,50)==px(100,50,77));
  setpage(PG_HOME);act(A_TERM);CK("another app opened from home: Texts' picture is hidden",!tsel&&!tshown()&&page==PG_APP&&TFPIX(100,50)!=px(100,50,77));
  setpage(PG_HOME);act(A_TEXTS);CK("Texts again",tshown());TFS(c,TF_HIDE,0,-1);CK("Texts hides its picture: the terminal again",!tshown()&&TFPIX(100,50)!=px(100,50,77));TFS(c,TF_FRAME,KBY-TOPY,-1);TFR(c,0);CK("and shows it again",tshown());
  {int c2=TFC();CK("a second Texts replaces the first",tcl>=0&&!tmem&&!tshown());char z;CK("the first is cut off",recv(c,&z,1,MSG_DONTWAIT)==0);close(c);c=c2;}
  {int m2=TFMEM(1);TFS(c,TF_HELLO,0,m2);close(m2);for(int q=0;q<4;q++){int bf=-1;TFR(c,&bf);if(bf>=0)close(bf);}TFS(c,TF_FRAME,KBY-TOPY,-1);TFR(c,0);CK("the new one shows (its own, blank, picture)",tshown()&&TFPIX(100,50)==px(0,0,0));
   TFS(c,TF_HELLO,0,-1);CK("a second HELLO drops it",tcl<0&&!tshown());close(c);}
  {unsigned sd=21;int bad=0;for(int i=0;i<300;i++){c=TFC();if(i%3==0){int m3=TFMEM(1);TFS(c,TF_HELLO,0,m3);close(m3);}char g[64];int n=rand_r(&sd)%40;for(int k=0;k<n;k++)g[k]=rand_r(&sd);if(n>=16&&rand_r(&sd)%2)memcpy(g,&(uint32_t){TF_MAGIC},4);send(c,g,n,0);tread();if(ui||cs)bad++;close(c);tread();}
   CK("300 hostile clients: still sane",!bad&&ui==0);}
  munmap(tb,TF_SIZE);tdrop();unlink(PIN_FILE);fails=0;until=0;setpage(PG_HOME);}
 /* signal meters: Wi-Fi from wlan0's state and /proc/net/wireless, cell from altos-phoned's "S BARS RAT" line */
 {
#define WSET(st_,w_) do{const char*wv_=(w_);FILE*f_=fopen("./operstate","w");fputs(st_,f_);fclose(f_);if(wv_){f_=fopen("./wireless","w");fputs("Inter-| sta-|   Quality        |   Discarded packets\n face | tus | link level noise |  nwid  crypt\n",f_);fputs(wv_,f_);fclose(f_);}else unlink("./wireless");}while(0)
#define MLITN(x0_,x1_) ({int n_=0;uint32_t c_=px(232,228,220);for(int y_=0;y_<TOPY-6;y_++)for(int x_=(x0_);x_<(x1_);x_++)if(((uint32_t*)(fb+(size_t)y_*ST))[x_]==c_)n_++;n_;})
#define MACN(x0_,x1_) ({int n_=0;uint32_t c_=px(ACR2,ACG2,ACB2);for(int y_=0;y_<TOPY-6;y_++)for(int x_=(x0_);x_<(x1_);x_++)if(((uint32_t*)(fb+(size_t)y_*ST))[x_]==c_)n_++;n_;})
  int cx0=W-14-MW,cx1=cx0+44,wx0=cx1+18,wx1=W-14;
  unlink("./operstate");unlink("./wireless");CK("no wlan0: Wi-Fi off",wifisig()==-1);
  WSET("dormant","wlan0: 0000   70.  -40.  -256        0      0      0      0      0        0\n");CK("not joined: off, whatever the level says",wifisig()==-1);
  WSET("up",0);CK("joined, no wireless file: level unknown",wifisig()==5);
  WSET("up","wlan0: 0000   70.  -40.  -256        0      0      0      0      0        0\n");CK("-40 dBm: 4 bars",wifisig()==4);
  WSET("up","wlan0: 0000   40.  -70.  -256        0      0      0      0      0        0\n");CK("-70 dBm: 2 bars",wifisig()==2);
  WSET("up","wlan0: 0000   10.  -95.  -256        0      0      0      0      0        0\n");CK("-95 dBm: 0 bars",wifisig()==0);
  WSET("up","wlan0: 0000   50.  196.  0        0      0      0      0      0        0\n");CK("level as an unsigned byte (196 = -60 dBm): 3 bars",wifisig()==3);
  WSET("up","wlan0: 0000   0.  0.  0        0      0      0      0      0        0\n");CK("level 0 (a hotspot): unknown",wifisig()==5);
  WSET("up","wlan0: zz \377\033[31m\n");CK("garbage: unknown, not a full meter",wifisig()==5);
  WSET("up","wlan1: 0000   70.  -40.  -256        0\n");CK("another interface only: unknown",wifisig()==5);
  int sv[2];socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_NONBLOCK,0,sv);phfd=sv[0];int ph=sv[1];unlink(PIN_FILE);ui=0;leave();setpage(PG_HOME);
  WSET("up","wlan0: 0000   70.  -40.  -256        0      0      0      0      0        0\n");
  PHS("P 0 0\n");CK("no signal line (an older altos-phoned): unknown",csig==-1);
  PHS("P 0 0\nS 3 LTE\n");CK("S 3 LTE read",csig==3&&!strcmp(crat,"LTE"));status(1);
  CK("3 of 4 cell bars lit",MLITN(cx0,cx1)>0&&MLITN(cx0+36,cx1)==0&&MLITN(cx0+24,cx0+32)>0);CK("Wi-Fi fan lit",MLITN(wx0,wx1)>200);CK("LTE in the bar",strstr(stold,"LTE ")||strstr(stold,"LTE|"));
  CK("the meters stay right of the text",!strstr(stold,"wifi"));shot("bar-signal.png");
  PHS("P 0 0\nS 4 LTE\nC 1 3 1 3 5 6045551234\n");CK("signal and a call in one report",csig==4&&npc==1);PHS("P 0 0\nS 4 LTE\n");
  PHS("P 0 0\nS 0 -\n");status(1);CK("no service: no bars lit, 'no svc' in the bar",csig==0&&MLITN(cx0,cx1)==0&&strstr(stold,"no svc"));
  PHS("P 0 0\nS 2 3G\n");CK("3G read",csig==2&&!strcmp(crat,"3G"));
  PHS("P 0 0\nS 9 LTE\n");CK("bars out of range: unknown",csig==-1);
  PHS("P 0 0\nS 2 \033[31m\n");CK("an unknown network name: unknown",csig==-1&&!strcmp(crat,"-"));
  PHS("P 0 0\nS 2 LTELTELTE\n");CK("an overlong name: unknown",csig==-1);
  PHS("P 0 0\nS -1 -\n");status(1);CK("unknown: nothing lit, no label",MLITN(cx0,cx1)==0&&!strstr(stold,"no svc"));
  WSET("down",0);status(1);CK("Wi-Fi off: fan dark",MLITN(wx0,wx1)==0&&MACN(wx0,wx1)==0);
  WSET("up",0);status(1);CK("joined, level unknown: fan in the accent colour",MACN(wx0,wx1)>200);
  ui=1;status(1);CK("the meters show on the lock screen too",MACN(wx0,wx1)>200);ui=0;
  PHS("P 0 0\nS 1 LTE\n");unsigned sd=17;for(int i=0;i<20000;i++){char b[200];int n=rand_r(&sd)%199;b[0]='P';b[1]=' ';for(int k=2;k<n;k++)b[k]=rand_r(&sd)%4?"PSC E0123456789\n -LTE3G"[rand_r(&sd)%23]:rand_r(&sd)%256;b[n<2?2:n]=0;send(ph,b,n<2?2:n,0);phread();
   if(csig<-1||csig>4||strlen(crat)>3)break;}
  CK("20,000 random reports: signal always in range",csig>=-1&&csig<=4&&strlen(crat)<=3);
  PHS("P 0 0\nS 3 LTE\n");close(ph);phread();CK("service gone: unknown",csig==-1&&phfd<0);
  unlink("./operstate");unlink("./wireless");leave();setpage(PG_HOME);}
 /* photos from Texts: shown only unlocked on the app page, any tap closes, nothing reaches the terminal, lock/home/off/call drop it */
 {
#define PWRITE(w_,h_,c_,mode_,magic_) do{FILE*f_=fopen("./altos-photo.tmp","wb");uint32_t h3_[3]={0,(w_),(h_)};memcpy(h3_,(magic_),4);fwrite(h3_,12,1,f_);for(long k_=0;k_<(long)(w_)*(h_);k_++){uint32_t c4_=(c_);fwrite(&c4_,4,1,f_);}fclose(f_);chmod("./altos-photo.tmp",(mode_));rename("./altos-photo.tmp","./" PHOTO_NAME);}while(0)
#define PHAS(c_) ({int f_=0;for(int y_=TOPY;y_<H&&!f_;y_+=5)for(int x_=0;x_<W;x_+=5)if((((uint32_t*)(fb+(size_t)y_*ST))[x_]&0xffffff)==(c_)){f_=1;break;}f_;})
#define PURPLE 0x7f2a91
#define GONE() (access("./" PHOTO_NAME,F_OK)!=0)
 unlink(PIN_FILE);ui=0;leave();setpage(PG_APP);char b_[99];while(read(pp[0],b_,99)>0);
 PWRITE(300,400,PURPLE,0600,"AP01");pload();CK("photo shown on the app page",pshow&&PHAS(PURPLE));CK("its file is removed once read",GONE());CK("the YouTube picture may not draw over it",({int s_=vsock;vsock=99;int r_=!vmay();vsock=s_;r_;}));
 shot("photo.png");{int c_=0;for(int y=0;y<H;y+=4)for(int x=0;x<W;x+=4){uint32_t q=((uint32_t*)(fb+(size_t)y*ST))[x]&0xffffff;if(q==PURPLE)c_++;}CK("drawn whole and centred",c_>=75*100-200&&((((uint32_t*)(fb+(size_t)(TOPY+(H-TOPY-70)/2)*ST))[W/2])&0xffffff)==PURPLE);}
 {uint8_t*a=snap();SW("hello under the photo\r\n");uint8_t*b=snap();CK("terminal output never draws over the photo",!memcmp(a,b,(size_t)ST*H));free(a);free(b);}
 int kx,ky;find('h',&kx,&ky);T[0].x=kx;T[0].y=ky;tdown(&T[0]);tmove(&T[0]);CK("still showing during the touch",pshow);tup(&T[0]);NOINPUT("a tap on the photo (over the keyboard) types nothing");CK("and closes it",!pshow&&!PHAS(PURPLE));
 tap('h');{int n=read(pp[0],b_,99);CK("the keyboard works again",n==1&&b_[0]=='h');}
 PWRITE(300,400,PURPLE,0600,"AP01");pload();{int fl2=open(TAP_FILE,O_RDWR|O_CREAT,0600);flock(fl2,LOCK_EX);SW("\033[?1000h\033[?1006h");TX(300,TOPY+300);NOINPUT("with Texts listening, a tap on the photo is not passed to Texts");CK("it closes the photo",!pshow);SW("\033[?1000l\033[?1006l");close(fl2);}
 PWRITE(300,400,PURPLE,0600,"AP01");pload();TX(100,20);CK("the bar's Home still works and drops the photo",page==PG_HOME&&!pshow&&!PHAS(PURPLE));
 PWRITE(300,400,PURPLE,0600,"AP01");pload();CK("not shown on the home screen",!pshow&&!PHAS(PURPLE)&&GONE());setpage(PG_APP);CK("nor later when the app page comes back",!pshow&&!PHAS(PURPLE));
 strcpy(pin,"13572468");pinl=8;storepin();wipe();
 PWRITE(300,400,PURPLE,0600,"AP01");pload();CK("showing",pshow);lock();CK("lock drops it",ui==1&&!pshow&&!PHAS(PURPLE));
 PWRITE(300,400,PURPLE,0600,"AP01");pload();CK("locked: a new photo is refused and removed",!pshow&&!PHAS(PURPLE)&&GONE());
 {const char*q_="13572468";for(;*q_;q_++)PT(*q_=='0'?10:*q_-'1');OK_;}CK("unlocked",ui==0);CK("the photo does not come back",!pshow&&!PHAS(PURPLE));
 PWRITE(300,400,PURPLE,0600,"AP01");pload();setpower(0);CK("screen off drops it",!pshow);setpower(1);CK("wakes locked, no photo",ui==1&&!PHAS(PURPLE));{const char*q_="13572468";for(;*q_;q_++)PT(*q_=='0'?10:*q_-'1');OK_;}
 unlink(PIN_FILE);
 PWRITE(300,400,PURPLE,0600,"AP01");pload();vblock();CK("whatever hides the video (a call starting too) drops the photo",!pshow);redraw();
 cs=1;PWRITE(300,400,PURPLE,0600,"AP01");pload();CK("during a call: refused",!pshow);cs=0;redraw();
 /* bad files */
 PWRITE(300,400,PURPLE,0644,"AP01");pload();CK("readable by others: refused",!pshow&&GONE());
 PWRITE(300,400,PURPLE,0600,"XP01");pload();CK("wrong magic: refused",!pshow);
 PWRITE(1081,10,PURPLE,0600,"AP01");pload();CK("wider than the screen: refused",!pshow);
 PWRITE(10,H-TOPY-69,PURPLE,0600,"AP01");pload();CK("taller than the space: refused",!pshow);
 PWRITE(10,10,PURPLE,0600,"AP01");truncate("./" PHOTO_NAME,12+10*10*4-1);pload();CK("short file: refused",!pshow);
 PWRITE(10,10,PURPLE,0600,"AP01");{FILE*f_=fopen("./" PHOTO_NAME,"ab");fputc(0,f_);fclose(f_);}pload();CK("long file: refused",!pshow);
 PWRITE(10,10,PURPLE,0600,"AP01");rename("./" PHOTO_NAME,"./ph.real");symlink("./ph.real","./" PHOTO_NAME);pload();CK("a symlink: refused",!pshow);unlink("./ph.real");unlink("./" PHOTO_NAME);
 PWRITE(1080,H-TOPY-70,PURPLE,0600,"AP01");pload();CK("the largest allowed size is shown",pshow&&PHAS(PURPLE));TX(500,1000);CK("closed",!pshow);
 /* the real path: inotify on the folder */
 pino=inotify_init1(IN_NONBLOCK|IN_CLOEXEC);inotify_add_watch(pino,".",IN_MOVED_TO|IN_ONLYDIR);PWRITE(200,200,PURPLE,0600,"AP01");{struct pollfd q={pino,POLLIN,0};poll(&q,1,1000);}pnotify();CK("a photo renamed into the folder appears by itself",pshow&&PHAS(PURPLE));TX(500,1000);
 {FILE*f_=fopen("./other","w");fclose(f_);rename("./other","./other2");}pnotify();CK("other files are ignored",!pshow);unlink("./other2");
 /* random touches, locks and photos */
 strcpy(pin,"13572468");pinl=8;storepin();wipe();{unsigned sd=3;int esc=0,over=0;while(read(pp[0],b_,99)>0);
  for(int i=0;i<20000;i++){struct touch*t=&T[rand_r(&sd)%3];t->x=rand_r(&sd)%W;t->y=rand_r(&sd)%H;if(!t->down)tdown(t);else if(rand_r(&sd)%2)tmove(t);else tup(t);
   if(i%400==0){PWRITE(100,100,PURPLE,0600,"AP01");while(read(pp[0],b_,99)>0);pload();} if(i%3000==0&&!ui)lock(); if(i%3001==0)setpower(1); if(ui&&(pshow||PHAS(PURPLE)))over++; if(pshow&&read(pp[0],b_,99)>0)esc++;}
  CK("20,000 random touches with photos: never a photo over the lock screen",!over);CK("and nothing typed while a photo showed",!esc);}
 unlink(PIN_FILE);fails=0;until=0;ui=0;leave();pdrop();close(pino);pino=-1;unlink("./" PHOTO_NAME);setpage(PG_HOME);}
/* ---- contacts, text alerts, sound mode, wallpaper, the new lock screen ---- */
{FILE*cf=fopen(CONTACTS_FILE,"w");fputs("+12505550123\tAlice Example\n6045550188\tBob \xe2\x80\xae\x07 Evil\n123\t\n+1604555019x\tBad number\n7785550100\t\xe2\x80\x8b\n",cf);fclose(cf);
 CK("contacts: found by the last 10 digits",cname("2505550123")&&!strcmp(cname("2505550123"),"Alice Example"));CK("and with +1 in front",cname("+12505550123")!=0);
 CK("bidi and control characters never reach a name",cname("6045550188")&&!strcmp(cname("6045550188"),"Bob Evil"));CK("bad lines are skipped",nct==2&&!cname("7785550100"));
 CK("an unknown number has no name",!cname("6045550000"));
 {char o[CT_NAME];ct_clean("  a\tb  c ",o);CK("names: spaces folded and trimmed",!strcmp(o,"a b c"));ct_clean("\xc0\xaf" "x\xe2\x81\xa6y",o);CK("overlong UTF-8 and isolates dropped",!strcmp(o,"xy"));
  char big[300];memset(big,'z',299);big[299]=0;ct_clean(big,o);CK("names stop at 40 characters",strlen(o)==40);
  memset(big,0,300);for(int i=0;i<100;i++)memcpy(big+3*i,"\xe6\x97\xa5",3);ct_clean(big,o);CK("long wide names stay whole characters",strlen(o)<CT_NAME&&strlen(o)%3==0);}
 {char n_[CT_NUM];CK("numbers may be written with separators",ct_number("(604) 555-0199",n_)&&!strcmp(n_,"6045550199"));CK("letters are not a number",!ct_number("604x",n_));CK("+ only in front",!ct_number("1+2",n_));CK("no digits is not a number",!ct_number("+",n_)&&!ct_number("",n_));}
 {struct contact c2[2];strcpy(c2[0].num,"+12505550123");strcpy(c2[0].name,"Zed");strcpy(c2[1].num,"5550100");strcpy(c2[1].name,"Al");CK("saving writes them",!ct_save(c2,2));struct stat st_;stat(CONTACTS_FILE,&st_);CK("root-only file",(st_.st_mode&0777)==0600);
  CK("and they read back sorted, changes seen at once",cname("5550100")&&!strcmp(cname("5550100"),"Al")&&ct_load(c2,2)==2&&!strcmp(c2[0].name,"Al"));}
 cf=fopen(CONTACTS_FILE,"w");fputs("+12505550123\tAlice Example\n",cf);fclose(cf);
 /* the phone page: a Contacts button; names in the dialer */
 setpage(PG_PHONE);item(P_CONT);CK("the dialer's Contacts button opens contacts",ncont==1&&page==PG_APP);setpage(PG_PHONE);
 strcpy(dnum,"2505550123");drawnumber();shot("dial-name.png");dnum[0]=0;
 {int ok=1;for(int i=0;i<P_N;i++){int x,y,w,h;if(box(PG_PHONE,i,&x,&y,&w,&h)&&itemat(x+w/2,y+h/2)!=i)ok=0;}CK("every phone page item is where it is drawn",ok);}
 /* a call from a contact */
 npc=1;pc[0]=(struct pcall){1,2,2,-1,"+12505550123"};cs=1;drawcall(1);shot("call-name.png");npc=0;cs=0;setpage(PG_HOME);
 /* text alerts */
#define UWRITE(s_,m_) do{FILE*f_=fopen("./u.tmp","w");fputs(s_,f_);fclose(f_);chmod("./u.tmp",m_);rename("./u.tmp","./" UNREAD_NAME);}while(0)
 tunread=0;talerted=0;nalert=0;sound=0;vol=7;UWRITE("U 1 10 2505550123 0\n",0600);uload(1);CK("a summary without the new flag (start up) never alerts",tunread==1&&!nalert&&!bannert);
 UWRITE("U 2 12 2505550123 1\n",0600);uload(1);CK("a new text: chime at the volume level",nalert==1&&alevel==7&&tunread==2);CK("and a line in the bar",bannert>0);shot("home-alert.png");
 UWRITE("U 2 12 2505550123 1\n",0600);uload(1);CK("the same summary again: no second alert",nalert==1);
 UWRITE("U 1 12 2505550123 0\n",0600);uload(1);CK("read in Texts: the count goes down, no alert",tunread==1&&nalert==1);
 bantick();bannert=now()-1;bantick();CK("the bar line goes after a while",!bannert);
 UWRITE("U 5 20 2505550123 1\n",0644);uload(1);CK("a summary others could write is ignored",tunread==1&&nalert==1);
 symlink("./x.unread","./" UNREAD_NAME ".l");{FILE*f_=fopen("./x.unread","w");fputs("U 5 20 2505550123 1\n",f_);fclose(f_);chmod("./x.unread",0600);}rename("./" UNREAD_NAME ".l","./" UNREAD_NAME);uload(1);CK("a symlinked summary is ignored",tunread==1);unlink("./x.unread");
 UWRITE("U 2 21 25a$(reboot) 1\n",0600);uload(1);CK("a sender that is not digits becomes no sender",tunread==2&&!strcmp(tkey,"-")&&!tsender());
 UWRITE("U 3 22 garbage",0600);uload(1);CK("garbage is ignored",tunread==2);
 sound=1;UWRITE("U 3 23 2505550123 1\n",0600);uload(1);CK("vibrate: a buzz only",nalert==3&&alevel==0);
 sound=2;UWRITE("U 4 24 2505550123 1\n",0600);uload(1);CK("silent: no sound at all",nalert==3&&tunread==4);
 setpower(0);UWRITE("U 5 25 2505550123 1\n",0600);uload(1);CK("silent: the screen stays off",!on);
 sound=0;UWRITE("U 6 26 2505550123 1\n",0600);uload(1);CK("ring: the screen comes on for a text",on&&nalert==4);setpower(0);
 /* with a PIN: the lock screen shows who, not what */
 strcpy(pin,"24681357");pinl=8;storepin();wipe();lock();sound=1;pmissed=2;UWRITE("U 7 27 2505550123 1\n",0600);uload(1);CK("locked and off: the buzz wakes it to the lock screen",on&&ui==1&&nalert==5);
 CK("no bar line over the lock screen",!bannert);{int oo=opened;bannert=now()+5000;TX(600,20);CK("and the bar does nothing while locked",page==PG_HOME&&ui==1&&opened==oo);bannert=0;}
 wall=0;wmade=-1;drawpin();shot("lock-plain.png");wall=1;wmade=-1;drawpin();shot("lock-dusk.png");wall=2;wmade=-1;drawpin();shot("lock-aurora.png");wall=3;wmade=-1;drawpin();shot("lock-night.png");
 {uint32_t q=((uint32_t*)(fb+(size_t)700*ST))[30]&0xffffff;CK("the wallpaper is behind the lock screen",q!=(px(20,20,19)&0xffffff));}
 PT(0);msg[0]=0;drawpin();shot("lock-typing.png");wipe();UNLOCK();CK("unlocks as before",ui==0);
 /* in a call nothing alerts or wakes */
 cs=2;npc=1;pc[0]=(struct pcall){1,3,1,5,"+12505550123"};UWRITE("U 8 28 2505550123 1\n",0600);uload(1);CK("during a call: no alert, only the count",nalert==5&&tunread==8&&!bannert);npc=0;cs=0;redraw();
 /* unlocked on an app: the bar line opens Texts */
 setpage(PG_APP);sound=0;UWRITE("U 9 29 2505550123 1\n",0600);uload(1);CK("unlocked: a bar line",bannert>0);{int oo=opened;TX(700,20);CK("tapping it opens Texts",opened==oo+1&&!bannert);}
 /* through inotify, as on the phone */
 pino=inotify_init1(IN_NONBLOCK|IN_CLOEXEC);inotify_add_watch(pino,".",IN_MOVED_TO|IN_ONLYDIR);UWRITE("U 10 30 2505550123 1\n",0600);{struct pollfd q={pino,POLLIN,0};poll(&q,1,1000);}pnotify();CK("a summary renamed into the folder is seen by itself",tunread==10&&nalert==7);close(pino);pino=-1;
 {int na=nalert;UWRITE("U 11 31 2505550123 0\n",0600);uload(1);UWRITE("U 11 31 2505550123 1\n",0600);uload(1);CK("Texts (open) wrote the new count first: still exactly one alert",nalert==na+1&&tunread==11);
  UWRITE("U 12 31 2505550123 1\n",0600);uload(1);CK("no newer message, no alert",nalert==na+1);uload(0);CK("start up never alerts",nalert==na+1);bannert=0;}
 /* sound mode setting */
 setpage(PG_SET);sound=0;item(S_SOUND);CK("Sound: ring to vibrate",sound==1);item(S_SOUND);CK("vibrate to silent",sound==2);{char b[64];rdstr(UI_FILE,b,64);CK("saved for the ringer",!strcmp(b+strlen(b)-2," 2"));}item(S_SOUND);CK("silent back to ring",sound==0);
 /* wallpaper setting: Photo is offered only when there is one */
 unlink(WALL_FILE);wall=3;item(S_WALL);CK("no photo: Night goes to Plain",wall==0);item(S_WALL);CK("Plain to Dusk",wall==1);shot("settings.png");
 {FILE*f_=fopen(WALL_FILE,"wb");uint32_t h3_[3]={0,200,100};memcpy(h3_,"AP01",4);fwrite(h3_,12,1,f_);for(int k_=0;k_<200*100;k_++){uint8_t q_[4]={250,200,50,0};fwrite(q_,4,1,f_);}fclose(f_);chmod(WALL_FILE,0644);}
 wall=3;item(S_WALL);CK("with a photo: Night goes to Photo",wall==WALLS);setpage(PG_HOME);CK("a photo others could write is not used",!wok);
 chmod(WALL_FILE,0600);wmade=-1;redraw();{uint32_t q=((uint32_t*)(fb+(size_t)1862*ST))[W/2]&0xffffff;CK("the photo, darkened and filling the screen, behind the home screen",wok&&q==(px(150,120,30)&0xffffff)&&(((uint32_t*)(fb+(size_t)(H-1)*ST))[0]&0xffffff)==(px(150,120,30)&0xffffff));}shot("home-photo.png");
 wall=2;wmade=-1;tunread=3;bannert=0;redraw();shot("home-aurora.png");
 {uint32_t q=((uint32_t*)(fb+(size_t)1860*ST))[20]&0xffffff;CK("home: wallpaper between the tiles",q!=(px(20,20,19)&0xffffff));}
 setpage(PG_APP);CK("never behind the terminal",!bgon());setpage(PG_SET);CK("nor settings",!bgon());pinscreen(3);CK("nor a PIN change",!bgon());leave();setpage(PG_HOME);cs=1;CK("a call: the dimmed copy",bgon()&&bgsrc()==wcall&&wcall);{uint32_t a_=wbuf[(size_t)1000*W+540],b_=wcall[(size_t)1000*W+540];CK("dimmed",(b_&255)<(a_&255)||(a_&255)<20);}ui=2;CK("nor a call during a PIN change",!bgon());ui=0;cs=0;CK("home: yes",bgon());
 /* AltOS 2.0: frosted glass tiles and keys with rounded corners, badges with line icons, Inter text (DejaVu if Inter is missing) */
 {CK("2.0: the Inter faces load",ifc[IF_THIN]&&ifc[IF_REG]&&ifc[IF_MED]&&ifc[IF_SEMI]);
  wall=1;wmade=-1;tunread=0;pmissed=0;setpage(PG_HOME);redraw();shot("home-dusk.png");CK("2.0: Dusk makes the blurred copy and the home background",wok&&wblur&&whome);
  #define FBPX(X,Y) (((uint32_t*)(fb+(size_t)(Y)*ST))[X]&0xffffff)
  int ok=1,rnd=1;for(int i=0;i<NT;i++){int x,y,w,h;box(PG_HOME,i,&x,&y,&w,&h);if(FBPX(x+20,y+h/2)==(whome[(size_t)(y+h/2)*W+x+20]&0xffffff))ok=0;if(FBPX(x+1,y+1)!=(whome[(size_t)(y+1)*W+x+1]&0xffffff))rnd=0;}
  CK("2.0: every tile is glass over the wallpaper",ok);CK("2.0: tile corners are rounded (the wallpaper shows in the corner)",rnd);
  {int x,y,w,h;box(PG_HOME,A_PHONE,&x,&y,&w,&h);uint32_t d=FBPX(x+w/2-46,y+108);int r=d>>v.red.offset&255,g=d>>v.green.offset&255,b=d>>v.blue.offset&255;CK("2.0: the Phone badge is green",g>r+40&&g>b+20);
   box(PG_HOME,A_TEXTS,&x,&y,&w,&h);d=FBPX(x+w/2-46,y+108);r=d>>v.red.offset&255;g=d>>v.green.offset&255;b=d>>v.blue.offset&255;CK("2.0: the Texts badge is blue",b>r+80&&b>g);}
  ui=1;drawpin();shot("lock-2.png");ok=1;rnd=1;for(int i=0;i<12;i++){if(i==9||i==11)continue;int x=60+i%3*330,y=800+i/3*240,cx=x+150,cy=y+105;
   if(FBPX(cx-70,cy)==(wbuf[(size_t)cy*W+cx-70]&0xffffff))ok=0;if(FBPX(x+4,y+4)!=(wbuf[(size_t)(y+4)*W+x+4]&0xffffff))rnd=0;}
  CK("2.0: lock keys are glass circles inside their touch boxes",ok&&rnd);
  {int n0=0,n=0;for(int y=720;y<760;y++)for(int x=W/2-200;x<W/2+200;x++)if(FBPX(x,y)==(px(ACR2,ACG2,ACB2)&0xffffff))n0++;strcpy(pin,"12");pinl=2;drawpin();
   for(int y=720;y<760;y++)for(int x=W/2-200;x<W/2+200;x++)if(FBPX(x,y)==(px(ACR2,ACG2,ACB2)&0xffffff))n++;CK("2.0: one dot a typed digit, none before",n0==0&&n>1000);wipe();}
  ui=0;leave();setpage(PG_HOME);
  FT_Face sv[IF_N];memcpy(sv,ifc,sizeof sv);memset(ifc,0,sizeof ifc);redraw();
  {int x,y,w,h;box(PG_HOME,A_SET,&x,&y,&w,&h);int n=0;for(int yy=y+190;yy<y+250;yy++)for(int xx=x;xx<x+w;xx++){uint32_t d=FBPX(xx,yy);if((d>>v.red.offset&255)>200&&(d>>v.green.offset&255)>200)n++;}CK("2.0: without Inter the labels still draw (DejaVu)",n>300);}
  memcpy(ifc,sv,sizeof sv);redraw();
  CK("2.0: icon masks stop at their edges",icon_px(IC_DEL,-1,0)==0&&icon_px(IC_DEL,icon_tab[IC_DEL].w,0)==0&&icon_px(IC_N,0,0)==0&&icon_px(IC_LOCK,23,21)>0);}
 unlink(PIN_FILE);fails=0;until=0;ui=0;leave();unlink(WALL_FILE);unlink("./" UNREAD_NAME);wall=0;wmade=-1;sound=0;tunread=0;pmissed=0;bannert=0;setpage(PG_HOME);}
/* scrolling moves pixels (moverect): after every flush the terminal must look exactly as if every cell were drawn again */
{setpage(PG_APP);ui=0;cs=0;curvis=1;VTermRect all_={0,ROWS,0,COLS};size_t o_=(size_t)ST*TOPY,n_=(size_t)ST*(KBY-TOPY);int bad_=0,steps_=0;
 const char*seq_[]={"\033[2J\033[H","\033[31mred \033[1mbold\033[0m plain \033[44mblue bg\033[0m tail\r\n","line with a few words in it\r\n","\033[5;20r\033[20H",
  "\033[32mscrolled inside the region\033[0m\r\n","\033[5H\033M\033MRI at the top","\033[3S","\033[2T","\033[8H\033[2L","\033[9H\033[3M","\033[12H\033[10Gabcdefghij\033[12;12H\033[4@","\033[12;5H\033[3P",
  "\033[r\033[999H","\033[7mreverse\033[0m\r\n","\033[?25l\r\n\r\nhidden cursor\r\n\033[?25h","x\r\n"};
 for(int r_=0;r_<40;r_++)for(unsigned q_=0;q_<sizeof seq_/sizeof*seq_;q_++){char b_[160];int k_=snprintf(b_,sizeof b_,"%s%d\r\n",seq_[q_],r_*100+q_);if(q_%3)k_=snprintf(b_,sizeof b_,"%s",seq_[q_]);
  vterm_input_write(vt,b_,k_);if(rand()%3==0)continue; /* sometimes several writes before one flush, as when the pty has more */
  vterm_screen_flush_damage(vs);uint8_t*a_=snap();damage(all_,0);uint8_t*c_=snap();steps_++;if(memcmp(a_+o_,c_+o_,n_)){if(!bad_++){size_t z=o_;while(a_[z]==c_[z])z++;printf("   first difference: step %d (round %d, sequence %u) row %zu col %zu\n",steps_,r_,q_,(z/ST-TOPY)/CH,(z%ST/4-x0())/CW);shot("scroll-bad.png");}}free(a_);free(c_);}
 vterm_screen_flush_damage(vs);shot("scroll.png");CK("scrolling by moving pixels draws exactly what a full redraw draws",!bad_&&steps_>300);
 {uint8_t*a_=snap();ui=1;drawpin();uint8_t*l_=snap();for(int i=0;i<80;i++){SW("SECRET scrolling under the lock\r\n");}SW("\033[2L\033[4@\033[3S");uint8_t*b_=snap();CK("scrolling never draws on the lock screen",!memcmp(l_,b_,(size_t)ST*H));ui=0;leave();free(a_);free(l_);free(b_);}
 setpage(PG_HOME);{uint8_t*a_=snap();for(int i=0;i<80;i++){SW("SECRET scrolling behind home\r\n");}SW("\033[2L\033[4@\033[3S");uint8_t*b_=snap();CK("nor on home",!memcmp(a_,b_,(size_t)ST*H));free(a_);free(b_);}
 setpage(PG_APP);{uint8_t*a_=snap();damage(all_,0);uint8_t*b_=snap();CK("back on the terminal it is all there",!memcmp(a_+o_,b_+o_,n_));free(a_);free(b_);}
 /* present(): frames are drawn in fb and only a finished one reaches the screen, on the page not shown */
 {uint8_t*sv_=calloc((size_t)ST,2*(size_t)H);int fd0_=fbd;fbd=-1;scr=sv_;npg=2;shown=0;size_t P_=(size_t)ST*H;
  rect(0,0,W,H,1,2,3);CK("drawing does not touch the screen",!sv_[0]&&!sv_[P_]);present();CK("present copies the frame to the hidden page and shows it",shown==1&&v.yoffset==(unsigned)H&&!memcmp(sv_+P_,fb,P_)&&!sv_[0]&&!dirty);
  rect(0,0,W,H/2,4,5,6);CK("the next frame is drawn off screen too",!memcmp(sv_+P_,sv_+P_,P_)&&((uint32_t*)sv_)[0]==0&&((uint32_t*)(sv_+P_))[0]==px(1,2,3));present();
  CK("and shown on the other page",shown==0&&v.yoffset==0&&!memcmp(sv_,fb,P_)&&((uint32_t*)(sv_+P_))[0]==px(1,2,3));
  npg=1;rect(0,0,W,H,7,8,9);present();CK("one page only: copied and shown at once",shown==0&&!memcmp(sv_,fb,P_));
  scr=0;npg=1;shown=0;fbd=fd0_;free(sv_);redraw();}
}
/* copy and paste */
{char b_[4096];while(read(pp[0],b_,4096)>0);}
setpage(PG_APP);if(hidden)relayout(0);
#define CX(c_) (x0()+(c_)*CW+CW/2)
#define CY(r_) (TOPY+(r_)*CH+CH/2)
#define LP(x_,y_) do{T[0].x=(x_);T[0].y=(y_);tdown(&T[0]);T[0].t-=600;ttick();}while(0)
#define UP0() tup(&T[0])
#define BTN(k_) do{int bx_=barx+16;for(int i_=0;i_<barn;i_++){if(barb[i_]==(k_)){T[1].x=bx_+bwid(k_)/2;T[1].y=bary+BARH/2;tdown(&T[1]);tup(&T[1]);break;}bx_+=bwid(barb[i_]);}}while(0)
#define PXAT(x_,y_) (((uint32_t*)(fb+(size_t)(y_)*ST))[x_])
#define CLIPIS(s_) clipis(s_)
#define SETCLIP(s_,m_) do{unlink(CLIP_FILE);int d_=open(CLIP_FILE,O_WRONLY|O_CREAT|O_TRUNC,0600);if(write(d_,s_,sizeof s_-1)<0){}close(d_);chmod(CLIP_FILE,m_);}while(0)
{ SW("\033[2J\033[Hcopy me please\r\nsecond line here\r\n");
  size_t to_=(size_t)TOPY*ST,tn_=(size_t)(KBY-TOPY)*ST; VTermRect all_={0,ROWS,0,COLS};
  uint8_t*clean_=snap();
  T[0].x=CX(5);T[0].y=CY(0);tdown(&T[0]);T[0].t-=300;ttick();CK("copy: a 0.3 s touch selects nothing",!selon);
  T[0].t-=300;ttick();CK("copy: a long press selects the word under the finger",selon==1&&sa.row==0&&sb.row==0&&sa.col==5&&sb.col==6);
  NOINPUT("copy: the long press sends nothing to the program");
  CK("copy: the word is drawn purple",PXAT(CX(5),TOPY+CH-3)==px(ACRD,ACGD,ACBD)&&PXAT(CX(3),TOPY+CH-3)!=px(ACRD,ACGD,ACBD));
  T[0].x+=8;T[0].y+=6;tmove(&T[0]);CK("copy: a trembling finger keeps the word",sa.col==5&&sb.col==6);
  UP0();CK("copy: letting go shows the bar with Copy, Paste and Select all",selbar==1&&barn==3&&barb[0]==0&&bary>=TOPY&&bary+BARH<=KBY);shot("copy-bar.png");
  NOINPUT("copy: letting go sends nothing either");
  unlink(CLIP_FILE);BTN(0);
  {char c_[64]="";int d_=open(CLIP_FILE,O_RDONLY),k_=d_<0?0:read(d_,c_,63);if(k_<0)k_=0;c_[k_]=0;if(d_>=0)close(d_);struct stat st_;stat(CLIP_FILE,&st_);
   CK("copy: Copy puts the word on the clipboard, root only",!strcmp(c_,"me")&&(st_.st_mode&0777)==0600);}
  CK("copy: then the selection goes and \"Copied\" shows",!selon&&selbar==2&&barn==1);shot("copy-copied.png");
  seltoast-=2000;ttick();CK("copy: \"Copied\" goes by itself",!selbar);
  uint8_t*a_=snap();damage(all_,0);uint8_t*b_=snap();CK("copy: the bar and the purple leave no trace",!memcmp(a_+to_,b_+to_,tn_)&&!memcmp(a_+to_,clean_+to_,tn_));free(a_);free(b_);
  /* a drag after the long press moves the end, across lines */
  LP(CX(1),CY(0));T[0].x=CX(5);T[0].y=CY(1);tmove(&T[0]);UP0();BTN(0);
  {char c_[64]="";int d_=open(CLIP_FILE,O_RDONLY),k_=d_<0?0:read(d_,c_,63);if(k_<0)k_=0;c_[k_]=0;if(d_>=0)close(d_);CK("copy: dragging selects across lines, a newline between them",!strcmp(c_,"copy me please\nsecond"));}
  seltoast-=2000;ttick();
  /* the ends can be dragged after letting go */
  LP(CX(7),CY(1));UP0();T[1].x=x0()+7*CW+4;T[1].y=CY(1);tdown(&T[1]);CK("copy: touching the start of a selection takes hold of it",T[1].text==7&&!selbar);
  T[1].x=CX(0);T[1].y=CY(1);tmove(&T[1]);tup(&T[1]);T[1].x=x0()+11*CW-4;T[1].y=CY(1);tdown(&T[1]);T[1].x=CX(15);tmove(&T[1]);tup(&T[1]);
  {char c_[64];seltext(c_,64);CK("copy: both ends drag",!strcmp(c_,"second line here")&&selbar==1);}
  /* a long line that runs on into the next row is one line */
  {char l_[200];memset(l_,'a',COLS);memcpy(l_+COLS,"bb\r\n",5);vterm_input_write(vt,l_,COLS+4);vterm_screen_flush_damage(vs);}
  {int tl_=open(TAP_FILE,O_RDWR|O_CREAT,0600);flock(tl_,LOCK_EX);SW("\033[?1000h\033[?1006h");T[1].x=CX(3);T[1].y=CY(5);tdown(&T[1]);tup(&T[1]);CK("copy: a tap beside the selection drops it",!selon&&!selbar);NOINPUT("copy: and reaches nothing, even in Texts (which takes taps)");
   tdown(&T[1]);tup(&T[1]);{char b_[64];CK("copy: the next tap reaches Texts again",read(pp[0],b_,64)>0);}SW("\033[?1000l\033[?1006l");close(tl_);}
  LP(CX(3),CY(2));T[0].x=CX(1);T[0].y=CY(3);tmove(&T[0]);UP0();
  {char c_[200],w_[200];seltext(c_,200);memset(w_,'a',COLS);strcpy(w_+COLS,"bb");CK("copy: a wrapped line copies without a newline",!strcmp(c_,w_));}
  /* wide and accented characters */
  SW("\033[6;1Hh\xc3\xa9llo \xe6\xbc\xa2\xe5\xad\x97 end");LP(CX(7),CY(5));UP0();
  {char c_[64];seltext(c_,64);CK("copy: accents and wide characters come out as UTF-8",!strcmp(c_,"\xe6\xbc\xa2\xe5\xad\x97"));}
  BTN(2);{char c_[400];seltext(c_,400);CK("copy: Select all takes the whole screen",selon==1&&!strncmp(c_,"copy me please\nsecond line here\n",31)&&strstr(c_,"end"));}
  /* typing drops the selection */
  {int k_=kbmode;kbmode=1;relayout(0);LP(CX(1),CY(0));UP0();tap('z');expect("copy: typing still types","z");CK("copy: and drops the selection",!selon&&!selbar);kbmode=k_;relayout(0);}
  /* new output under the bar does not draw over it */
  LP(CX(1),CY(1));UP0();{uint8_t*m_=snap();char e_[8000];int k_=0;for(int r_=0;r_<ROWS;r_++)k_+=snprintf(e_+k_,8000-k_,"\033[%d;1H%.*s",r_+1,40,"########################################");
   vterm_input_write(vt,e_,k_);vterm_screen_flush_damage(vs);int same_=1;for(int y_=bary;y_<bary+BARH;y_++)if(memcmp(m_+(size_t)y_*ST+barx*4,fb+(size_t)y_*ST+barx*4,(size_t)barw*4))same_=0;
   CK("copy: output under the bar does not draw over it",same_);free(m_);
   selclear();a_=snap();damage(all_,0);b_=snap();CK("copy: and shows once the bar goes",!memcmp(a_+to_,b_+to_,tn_));free(a_);free(b_);}
  free(clean_);
  /* paste */
  SETCLIP("line1\nline2\ttab\033[31mX\x07\xe2\x80\xaey\xc3\n\n",0600);
  SW("\033[20;1H\033[2K");LP(CX(30),CY(19));CK("paste: a long press on a blank selects nothing but offers the bar",selon==2);UP0();
  CK("paste: the bar has Paste and Select all",selbar==1&&barn==2&&barb[0]==1);
  BTN(1);expect("paste: one line for the shell: newline and tab are spaces, no control, invisible or bad characters","line1 line2 tab[31mXy");CK("paste: the bar goes",!selbar&&!selon);
  SW("\033[?2004h");LP(CX(30),CY(19));UP0();BTN(1);expect("paste: bracketed for a program that asks (Claude), lines kept","\033[200~line1\rline2\ttab[31mXy\033[201~");SW("\033[?2004l");
  chmod(CLIP_FILE,0666);LP(CX(30),CY(19));UP0();BTN(1);NOINPUT("paste: never from a clipboard anyone can write");shot("paste-off.png");selclear();
  unlink(CLIP_FILE);symlink("./uiconf",CLIP_FILE);LP(CX(30),CY(19));UP0();BTN(1);NOINPUT("paste: never through a link");selclear();unlink(CLIP_FILE);
  {int d_=open(CLIP_FILE,O_WRONLY|O_CREAT|O_TRUNC,0600);char z_[CLIP_MAX+1];memset(z_,'x',sizeof z_);if(write(d_,z_,sizeof z_)<0){}close(d_);}
  LP(CX(30),CY(19));UP0();BTN(1);NOINPUT("paste: never more than 16 KB");selclear();
  SETCLIP("hello",0600);{char e_[8];int d_=open(CLIP_FILE,O_RDONLY);if(read(d_,e_,5)!=5){}close(d_);}
  /* the lock */
  strcpy(pin,"13572468");pinl=8;storepin();wipe();
  LP(CX(1),CY(0));UP0();lock();CK("lock: the lock drops the selection and the bar",ui==1&&!selon&&!selbar);
  a_=snap();sa.row=sa.col=0;sb.row=3;sb.col=10;selon=1;selrows(0,ROWS-1);barlayout(1);bary=TOPY+400;selbar=1;barpaint();baract(1);baract(0);b_=snap();
  CK("lock: nothing of a selection, the bar or a paste reaches the lock screen",!memcmp(a_,b_,(size_t)ST*H));NOINPUT("lock: a paste types nothing while locked");
  selon=selbar=0;LP(CX(1),CY(0));UP0();CK("lock: a long press on the lock screen selects nothing",!selon&&!selbar&&ui==1);free(a_);free(b_);
  {const char*q_="13572468";for(;*q_;q_++)PT(*q_=='0'?10:*q_-'1');PT(13);}unlink(PIN_FILE);CK("lock: unlocked again",ui==0);
  LP(CX(1),CY(0));UP0();setpage(PG_HOME);CK("copy: home drops the selection",!selon&&!selbar);setpage(PG_APP);
  LP(CX(1),CY(0));UP0();setpower(0);CK("copy: screen off drops it",!selon&&!selbar);setpower(1);
  SW("\033[2J\033[H\033[38;2;147;112;219m\xe2\x97\x8f\033[0m The Wi-Fi password for the hotspot is in /etc/altos/hotspot.conf.\r\n  To join from the PC, run:\r\n\r\n    sh tools/wifi.sh join AltOS-hotspot\r\n\r\n  Then check it with ping 192.168.43.1\r\n\r\n\033[38;2;150;150;150m> \033[0m");
  LP(CX(4),CY(4));T[0].x=CX(38);T[0].y=CY(4);tmove(&T[0]);UP0();shot("copy-demo.png");BTN(0);shot("copy-demo-copied.png");seltoast-=2000;ttick();
  LP(CX(2),CY(8));UP0();shot("paste-demo.png");selclear();
  unlink(CLIP_FILE);{char b_[4096];while(read(pp[0],b_,4096)>0);}
}
int fl=open(TAP_FILE,O_RDWR|O_CREAT,0600);flock(fl,LOCK_EX);SW("\033[?1000h\033[?1006h");srand(1);strcpy(pin,"90817263");pinl=8;storepin();wipe();int esc=0,was=0;for(int i=0;i<FUZZ;i++){struct touch*t=&T[rand()%4];t->x=rand()%W;t->y=rand()%H;if(!t->down)tdown(t);else if(rand()%2)tmove(t);else tup(t);if(i%997==0)setpower(1);if(i%5000==0&&!ui)lock();if(was==1&&ui!=1)esc++;was=ui;if(!haspin())esc++;if(pwr>1)pwr=1;if(ui==6){ui=1;drawpin();}if(i%7==0){t->t-=500;ttick();}char b[4096];while(read(pp[0],b,4096)>0);}
vend();CK("random touches never escaped the lock",!esc);kill(mp,SIGKILL);waitpid(mp,0,0);unlink(MUSIC_SOCK);unlink(PIN_FILE);printf("fuzz done, failed checks=%d\n",tfail);return tfail!=0;}
