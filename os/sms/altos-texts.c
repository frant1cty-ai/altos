// altos-texts: touch screen for text messages. Reads the store written by altos-sms, sends through /usr/bin/sms.
// It holds a lock on TAPFILE while it runs: altos-term passes taps on to programs only while that lock is held.
// Nothing is sent without a tap on Send (or Ctrl+S). Enter only makes a new line. Nothing is ever resent by itself.
#define _GNU_SOURCE
#define TEST
#include "altos-sms.c"
#undef TEST
#include <ctype.h>
#include <locale.h>
#include <wchar.h>
#include <termios.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#ifndef SMSCMD
#define SMSCMD "/usr/bin/sms"
#endif
#ifndef JAIL
#define JAIL "/usr/sbin/altos-jail"
#endif
#ifndef PHOTO_ROOT
#define PHOTO_ROOT "/opt/altos-photo" /* holds only the static decoder; it runs there as uid 5003 */
#endif
#ifndef PHOTO_DIR
#define PHOTO_DIR "/run" /* altos-term shows PHOTO_DIR/altos-photo when it appears */
#endif
#define PHOTO_W 1080
#define PHOTO_H 2026
#define STR_(x) #x
#define STR(x) STR_(x)
#define PHOTO_W_S STR(PHOTO_W)
#define PHOTO_H_S STR(PHOTO_H)
#ifndef TAPFILE
#define TAPFILE "/run/altos-tap"
#endif
#ifndef PHONECMD
#define PHONECMD "/usr/bin/phone"
#endif
#ifndef UNREAD_FILE
#define UNREAD_FILE PHOTO_DIR "/altos-unread" /* altos-term reads it for text alerts (see "unread summary") */
#endif
#include "../contacts.h"
#define MAXC 240
#define MAXR 120
#define MAXT 1224
enum { BG=0x141413, BAR=0x262523, KEY=0x3a3936, ACC=0xd97757, FG=0xeae6de, DIM=0x9a958a, RED=0xf06e5a, WHITE=0xffffff };
struct cell { uint32_t c[3]; int w,fg,bg,bold; };
static struct cell G[MAXR][MAXC]; static int R=36,C=60;
struct item { int in,line; long t; char who[WHOLEN]; char *text; char mms[40]; };
static struct item *M; static int NM;
struct thread { char key[WHOLEN],who[WHOLEN]; int last,unread,rd; };
static struct thread *H; static int NH;
struct draft { struct draft *next; char key[WHOLEN]; uint32_t t[MAXT+1]; int n,cur; char note[160]; int bad; };
static struct draft *drafts;
enum { LIST, THREAD, NEW, PEOPLE, PERSON, EDIT }; static int view=LIST; static char cur_key[WHOLEN];
static struct draft todr; static int focus_to; // the To field of a new text, and whether it has the keys
static int scroll_,maxscroll; static volatile sig_atomic_t stop_,resized=1;
static pid_t spid; static int sfd=-1; static struct draft *sdr; static char sto[WHOLEN];
static struct timespec sstat; static off_t ssize=-1; static ino_t sino; static char lmsg[160];
static long ms(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return t.tv_sec*1000L+t.tv_nsec/1000000; }

// ---- data ----
// +1 250 555 0123 and 250 555 0123 are the same conversation
static void mkkey(const char *who,char *o){ const char *d=who+(*who=='+'); size_t n=strlen(d); snprintf(o,WHOLEN,"%s",n>=10&&strspn(d,"0123456789")==n?d+n-10:who); }
// contacts (contacts.h): read again whenever the file changes; names replace numbers on screen
static struct contact CT[CT_MAX]; static int NCT; static struct timespec ctm; static off_t ctz=-1; static ino_t cti;
static int ctload(void){ struct stat st; if(stat(CONTACTS_FILE,&st)) memset(&st,0,sizeof st);
  if(st.st_size==ctz&&st.st_ino==cti&&st.st_mtim.tv_sec==ctm.tv_sec&&st.st_mtim.tv_nsec==ctm.tv_nsec) return 0; ctz=st.st_size; cti=st.st_ino; ctm=st.st_mtim; NCT=ct_load(CT,CT_MAX); return 1; }
static const char *disp(const char *who){ static char o[4][WHOLEN]; static int k; char *r=o[k=(k+1)%4],b[WHOLEN]; size_t z=0; r[0]=0;
  if(!strstr(who,", ")){ const char *n=ct_find(CT,NCT,who); snprintf(r,WHOLEN,"%s",n?n:who); return r; }
  snprintf(b,sizeof b,"%s",who); for(char *s=strtok(b,", ");s;s=strtok(0,", ")){ const char *n=ct_find(CT,NCT,s); int w=snprintf(r+z,WHOLEN-z,"%s%s",z?", ":"",n?n:s); if(w<0||(size_t)w>=WHOLEN-z) break; z+=w; } return r; }
static int dialable(const char *w){ w+=(*w=='+'); size_t n=strlen(w); return n>=3&&n<=20&&strspn(w,"0123456789")==n; }
static struct draft *draft(const char *key){ struct draft *d; for(d=drafts;d;d=d->next) if(!strcmp(d->key,key)) return d; d=calloc(1,sizeof *d); if(!d) exit(1); snprintf(d->key,WHOLEN,"%s",key); d->next=drafts; return drafts=d; }
static struct thread *thread(const char *key){ for(int i=0;i<NH;i++) if(!strcmp(H[i].key,key)) return &H[i]; return 0; }
static int readmark(const char *key){ FILE *f=fopen(STORE "/read","r"); int v=0,n; char l[WHOLEN+40]; if(!f) return 0; while(fgets(l,sizeof l,f)){ l[strcspn(l,"\n")]=0; char *e; n=strtol(l,&e,10); if(*e==' '&&!strcmp(e+1,key)) v=n; } fclose(f); return v; }
static void markread(const char *key){ struct thread *t=thread(key); if(!t||!t->unread) return; int top=0; for(int i=0;i<NM;i++){ char k[WHOLEN]; mkkey(M[i].who,k); if(!strcmp(k,key)&&M[i].line>top) top=M[i].line; }
  int fd=open(STORE "/read.new",O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC,0600); if(fd<0) return; FILE *o=fdopen(fd,"w"),*f=fopen(STORE "/read","r"); char l[WHOLEN+40];
  if(f){ while(fgets(l,sizeof l,f)){ char *e; strtol(l,&e,10); l[strcspn(l,"\n")]=0; if(*e==' '&&strcmp(e+1,key)) fprintf(o,"%s\n",l); } fclose(f); }
  fprintf(o,"%d %s\n",top,key); int bad=fflush(o)||fsync(fd); if(fclose(o)) bad=1; if(!bad&&!rename(STORE "/read.new",STORE "/read")){ t->unread=0; t->rd=top; } }
static int newest(const void *a,const void *b){ return ((const struct thread*)b)->last-((const struct thread*)a)->last; }
static int load(void){ // 1 if anything changed. Same rules as "altos-sms list": duplicates dropped, parts joined
  struct stat st; if(stat(STORE "/messages",&st)) memset(&st,0,sizeof st);
  if(st.st_size==ssize&&st.st_ino==sino&&st.st_mtim.tv_sec==sstat.tv_sec&&st.st_mtim.tv_nsec==sstat.tv_nsec) return 0;
  ssize=st.st_size; sino=st.st_ino; sstat=st.st_mtim;
  for(int i=0;i<NM;i++) free(M[i].text); free(M); free(H); M=0; H=0; NM=NH=0;
  FILE *f=fopen(STORE "/messages","re"); if(!f) return 1; flock(fileno(f),LOCK_SH);
  struct msg *a=0; char **raw=0,*l=0; int *ln=0,n=0,cap=0,line=0; size_t z=0;
  while(getline(&l,&z,f)>0){ line++; char *cp=strdup(l); if(n==cap){ cap=cap?cap*2:64; a=realloc(a,cap*sizeof *a); raw=realloc(raw,cap*sizeof *raw); ln=realloc(ln,cap*sizeof *ln); } if(!cp||!a||!raw||!ln) exit(1);
    if(parse(l,&a[n])){ free(cp); continue; }
    int dup=0; char *pa=strchr(cp+3,' '); if(a[n].in&&pa) for(int i=n-1;i>=0&&i>n-200&&!dup;i--) if(a[i].in){ char *pb=strchr(raw[i]+3,' '); dup=pb&&!strcmp(pa,pb); }
    if(dup){ free(cp); continue; } ln[n]=line; raw[n++]=cp; }
  free(l); fclose(f); char *used=calloc(n+1,1); M=calloc(n+1,sizeof *M); H=calloc(n+1,sizeof *H); if(!used||!M||!H) exit(1);
  for(int i=0;i<n;i++){ if(used[i]) continue;
    // a picture message announcement: hidden once altos-mms has saved the message, otherwise a note in its sender's thread
    if(a[i].push){ static char pw[WHOLEN],pt[1024]; int last=ln[i]; for(int j=i+1;j<n;j++) if(SAME(i,j)){ used[j]=1; if(ln[j]>last) last=ln[j]; }
      if(pushview(a,n,i,pw,pt,sizeof pt)) continue; struct item *m=&M[NM++]; m->in=1; m->t=a[i].t; m->line=last; snprintf(m->who,WHOLEN,"%s",pw); m->text=strdup(pt); if(!m->text) exit(1); continue; }
    struct item *m=&M[NM++]; m->in=a[i].in; m->t=a[i].t; m->line=ln[i]; snprintf(m->who,WHOLEN,"%s",a[i].who); snprintf(m->mms,sizeof m->mms,"%s",a[i].mms);
    char *b=malloc((size_t)a[i].total*1030+1); if(!b) exit(1); int k=0;
    for(int q=1;q<=a[i].total;q++){ int hit=-1; if(a[i].total==1) hit=i; else for(int j=i;j<n;j++) if(SAME(i,j)&&a[j].seq==q){ if(hit<0) hit=j; used[j]=1; if(ln[j]>m->line) m->line=ln[j]; }
      k+=sprintf(b+k,"%s",hit<0?"[part missing]":a[hit].text); } m->text=b; }
  for(int i=0;i<n;i++) free(raw[i]); free(raw); free(ln); free(a); free(used);
  for(int i=0;i<NM;i++){ char k[WHOLEN]; mkkey(M[i].who,k); struct thread *t=thread(k); if(!t){ t=&H[NH++]; strcpy(t->key,k); } strcpy(t->who,M[i].who); t->last=i; }
  for(int i=0;i<NH;i++){ int r=H[i].rd=readmark(H[i].key); for(int j=0;j<NM;j++){ char k[WHOLEN]; mkkey(M[j].who,k); if(M[j].in&&M[j].line>r&&!strcmp(k,H[i].key)) H[i].unread++; } }
  qsort(H,NH,sizeof *H,newest); return 1; }

// ---- unread summary for altos-term's text alerts: "U UNREAD NEWEST KEY NEW". UNREAD: texts not read yet; NEWEST: the
// store line of the newest received text; KEY: who sent the newest unread one (its last 10 digits), "-" for a group or a
// sender with no number; NEW: 1 only when altos-sms or altos-mms just saved one. No message text goes in it. ----
static void unread(int fresh){ static char last[96]; int u=0,nw=0,best=-1; char line[96],key[CT_KEY]="-",tmp[300];
  for(int i=0;i<NH;i++) u+=H[i].unread;
  for(int i=0;i<NM;i++){ if(!M[i].in) continue; if(M[i].line>nw) nw=M[i].line; char k[WHOLEN]; mkkey(M[i].who,k); struct thread *t=thread(k); if(t&&M[i].line>t->rd&&(best<0||M[i].line>M[best].line)) best=i; }
  if(best<0||strstr(M[best].who,", ")||!ct_key(M[best].who,key)) strcpy(key,"-");
  snprintf(line,sizeof line,"U %d %d %s %d\n",u,nw,key,fresh); if(!fresh&&!strcmp(line,last)) return;
  snprintf(tmp,sizeof tmp,"%s.%d",UNREAD_FILE,(int)getpid()); int fd=open(tmp,O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC|O_NOFOLLOW,0600); if(fd<0) return;
  int n=strlen(line),bad=write(fd,line,n)!=n; if(close(fd)) bad=1; if(bad||rename(tmp,UNREAD_FILE)) unlink(tmp); else strcpy(last,line); }

// ---- drawing: everything goes into G, then out in one write ----
struct zone { int r0,r1,c0,c1,act,arg; }; static struct zone Z[MAXR+8]; static int NZ;
enum { A_NONE, A_CLOSE, A_NEW, A_OPEN, A_BACK, A_SEND, A_TO, A_TEXT, A_PHOTO, A_PEOPLE, A_ADD, A_PERSON, A_INFO, A_PTEXT, A_PCALL, A_PEDIT, A_PDEL, A_FNAME, A_FNUM, A_SAVE, A_PICK };
static void zone(int r0,int r1,int c0,int c1,int act,int arg){ if(NZ<MAXR+8) Z[NZ++]=(struct zone){r0,r1,c0,c1,act,arg}; }
static void fill(int r0,int r1,int c0,int c1,int bg){ for(int r=r0<0?0:r0;r<r1&&r<R;r++) for(int c=c0<0?0:c0;c<c1&&c<C;c++) G[r][c]=(struct cell){{' ',0,0},1,FG,bg,0}; }
static void band(int r,int c0,int c1,uint32_t ch,int fg,int bg){ if(r>=0&&r<R) for(int c=c0<0?0:c0;c<c1&&c<C;c++) G[r][c]=(struct cell){{ch,0,0},1,fg,bg,0}; }
static void box(int r0,int r1,int c0,int c1,int col,int bg){ band(r0,c0,c1,0x2584,col,bg); fill(r0+1,r1-1,c0,c1,col); band(r1-1,c0,c1,0x2580,col,bg); }
static int width(uint32_t c){ int w=wcwidth(c); return w<0?1:w; }
static int putc_(int r,int c,int end,uint32_t ch,int fg,int bold){ int w=width(ch); if(r<0||r>=R) return w;
  if(!w){ if(c>0&&c<=C){ struct cell *p=&G[r][c-1]; if(!p->w&&c>1) p--; if(!p->c[1]) p->c[1]=ch; else if(!p->c[2]) p->c[2]=ch; } return 0; }
  if(c<0||c+w>end||c+w>C) return w; G[r][c].c[0]=ch; G[r][c].c[1]=G[r][c].c[2]=0; G[r][c].w=w; G[r][c].fg=fg; G[r][c].bold=bold; if(w==2) G[r][c+1].w=0; return w; }
static int dec(const char *s,uint32_t *o,int max){ int n=0; const uint8_t *p=(const void*)s; while(*p&&n<max){ uint32_t c=*p++; int k=c<0x80?0:c<0xE0?1:c<0xF0?2:3; if(k) c&=0x3F>>k; while(k--&&(*p&0xC0)==0x80) c=c<<6|(*p++&63); o[n++]=c; } return n; }
static int puts_(int r,int c,int end,const char *s,int fg,int bold){ uint32_t u[600]; int n=dec(s,u,600),i; for(i=0;i<n;i++){ if(u[i]=='\n') u[i]=' '; if(c+width(u[i])>end){ if(c>0) putc_(r,c-1,end,0x2026,fg,bold); break; } c+=putc_(r,c,end,u[i],fg,bold); } return c; }
static void button(int r,int c0,int c1,const char *s,int col,int fg,int bg,int act){ box(r,r+3,c0,c1,col,bg); puts_(r+1,c0+(c1-c0-(int)strlen(s))/2,c1,s,fg,1); zone(r,r+3,c0,c1,act,0); }
// next line of wrapped text: returns its end; *nx is where the following line starts. Never 0 progress.
static int wrap(const uint32_t *u,int n,int i,int w,int *nx){ int x=0,sp=-1; for(int j=i;j<n;j++){ if(u[j]=='\n'){ *nx=j+1; return j; } int k=width(u[j]); if(x+k>w&&j>i){ if(u[j]==' '){ *nx=j+1; return j; } if(sp>i){ *nx=sp+1; return sp; } *nx=j; return j; } x+=k; if(u[j]==' ') sp=j; } *nx=n; return n; }
static void when(long t,char *o,int full){ time_t a=t,b=time(0); struct tm x,y; *o=0; if(!localtime_r(&a,&x)||!localtime_r(&b,&y)) return; int today=x.tm_year==y.tm_year&&x.tm_yday==y.tm_yday;
  char hm[16]; int h=x.tm_hour%12; snprintf(hm,sizeof hm,"%d:%02d %s",h?h:12,x.tm_min%60,x.tm_hour<12?"AM":"PM"); /* 9:01 PM */
  if(today){ snprintf(o,32,"%s",hm); return; }
  char d[24]; strftime(d,sizeof d,full?(x.tm_year==y.tm_year?"%b %e":"%b %e %Y"):(x.tm_year==y.tm_year?"%b %e":"%b %Y"),&x); { char *q=strstr(d,"  "); if(q) memmove(q,q+1,strlen(q)); } if(full) snprintf(o,32,"%s %s",d,hm); else snprintf(o,32,"%s",d); }
static int utf8out(const uint32_t *u,int n,char *o,int max){ struct buf b={o,0,max}; o[0]=0; for(int i=0;i<n;i++) put(&b,u[i]); return b.n; }
static int curr=-1,curc;
static void header(const char *l,int lact,const char *t,const char *rr,int ract){ fill(0,4,0,C,BAR); button(0,1,10,l,KEY,FG,BAR,lact); puts_(1,12,C-11,t,WHITE,1); if(rr) button(0,C-10,C-1,rr,ACC,WHITE,BAR,ract); band(3,0,C,0x2584,BG,BAR); }
static void drawlist(void){ int top=4,per=4,vis=(R-top)/per; header("Close",A_CLOSE,"Texts","New",A_NEW); button(0,C-24,C-12,"Contacts",KEY,FG,BAR,A_PEOPLE); maxscroll=NH>vis?NH-vis:0; if(scroll_>maxscroll) scroll_=maxscroll;
  if(!NH) puts_(R/2,(C-12)/2,C,"No texts yet",DIM,0);
  for(int i=0;scroll_+i<NH&&top+i*per<R;i++){ struct thread *t=&H[scroll_+i]; struct item *m=&M[t->last]; int r=top+i*per; char w[40],p[700]; when(m->t,w,0);
    if(t->unread) putc_(r+1,1,C,0x25CF,ACC,0);
    puts_(r+1,3,C-14,disp(t->who),t->unread?WHITE:FG,1); puts_(r+1,C-2-(int)strlen(w),C,w,t->unread?ACC:DIM,0);
    struct draft *d=draft(t->key); if(d->n){ snprintf(p,sizeof p,"Draft: "); utf8out(d->t,d->n<80?d->n:80,p+7,600); } else snprintf(p,sizeof p,"%s%.600s",m->in?"":"You: ",m->text);
    char cnt[16]=""; if(t->unread>1) snprintf(cnt,16,"%d new",t->unread); puts_(r+2,3,C-3-(int)strlen(cnt),p,d->n?ACC:t->unread?FG:DIM,0); puts_(r+2,C-2-(int)strlen(cnt),C,cnt,ACC,1);
    band(r+3,2,C-2,0x2500,KEY,BG); zone(r,r+per,0,C,A_OPEN,scroll_+i); }
  if(lmsg[0]){ fill(R-1,R,0,C,BAR); puts_(R-1,2,C,lmsg,RED,0); } }
static int parts(struct draft *d){ static uint8_t p[MAXPARTS][MAXPDU]; int l[MAXPARTS]; static char b[5300]; utf8out(d->t,d->n,b,sizeof b); return d->n?encode("5551234",b,0,p,l):0; }
static int composer(struct draft *d,const char *why){ // draws at the bottom, returns its first row
  int w=C-16,nx,e,line[MAXT+2],end[MAXT+2],k=0,cl=0,cx=0; for(int i=0;;){ e=wrap(d->t,d->n,i,w,&nx); line[k]=i; end[k++]=e; if(nx>=d->n&&!(nx==d->n&&d->n&&d->t[d->n-1]=='\n'&&e<d->n)) break; i=nx; if(i>=d->n){ line[k]=end[k]=d->n; k++; break; } }
  for(int i=0;i<k;i++) if(line[i]<=d->cur) cl=i;
  for(int i=line[cl];i<d->cur&&i<end[cl];i++) cx+=width(d->t[i]);
  if(cx>w) cx=w;
  int max=(R-14)/2; if(max>6) max=6; if(max<1) max=1; int h=k<max?k:max,first=cl>=h?cl-h+1:0,top=R-h-3; fill(top,R,0,C,BAR);
  char s[160]; int np=parts(d); if(spid&&sdr==d) snprintf(s,160,"Sending to %s...",sto); else if(d->note[0]) snprintf(s,160,"%s",d->note); else if(why) snprintf(s,160,"%s",why); else if(np<0) snprintf(s,160,"Too long to send"); else if(np>1) snprintf(s,160,"%d of %d characters, %d parts",d->n,MAXT,np); else s[0]=0;
  puts_(top,2,C,s,(d->note[0]&&d->bad)||np<0?RED:DIM,0);
  box(top+1,R,1,C-12,KEY,BAR); for(int i=0;i<h&&first+i<k;i++){ int x=2; for(int j=line[first+i];j<end[first+i];j++) x+=putc_(top+2+i,x,C-12,d->t[j],FG,0); }
  if(!d->n) puts_(top+2,2,C-12,why?"":"Text message",DIM,0);
  zone(top,R,0,C-12,A_TEXT,0); int can=!spid&&!why&&np>0; int rr=top+1; button(rr,C-11,C-1,"Send",can?ACC:KEY,can?WHITE:DIM,BAR,A_SEND); if(h>1) zone(rr+3,R,C-11,C-1,A_SEND,0);
  if(!focus_to&&!why&&!(spid&&sdr==d)){ curr=top+2+cl-first; curc=2+cx; } return top; }
// a group conversation is "2505550123, 6045550188": it can be answered when every member has a number
static int dialables(const char *who){ char b[WHOLEN]; int n=0; snprintf(b,sizeof b,"%s",who); for(char *s=strtok(b,", ");s;s=strtok(0,", ")){ if(!dialable(s)) return 0; n++; } return n; }
static const char *cantsend(const char *who){ return dialables(who)?0:"This sender has no number to reply to"; }
static void drawthread(void){ struct thread *t=thread(cur_key); const char *who=t?t->who:cur_key; header("Back",A_BACK,disp(who),dialable(who)?"Info":0,A_INFO); int bot=composer(draft(cur_key),cantsend(who)),top=4;
  // rows of the conversation, counted from the bottom up, so only what is near the screen is laid out
  int y=bot+scroll_,total=0; long nextt=0; 
  for(int i=NM-1;i>=0;i--){ char k[WHOLEN]; mkkey(M[i].who,k); if(strcmp(k,cur_key)) continue; struct item *m=&M[i]; size_t z=strlen(m->text)+1; uint32_t *u=malloc(z*sizeof *u); if(!u) return; int n=dec(m->text,u,z),w=C-14,nl=0,wide=1,nx;
    for(int j=0;;j=nx){ int e=wrap(u,n,j,w,&nx),x=0; for(int q=j;q<e;q++) x+=width(u[q]); if(m->mms[0]&&e-j>=8&&u[j]=='['&&u[j+1]=='P'&&u[j+2]=='h') x+=12; if(x>wide) wide=x; nl++; if(nx>=n) break; }
    int tm=!nextt||nextt-m->t>300||m->t-nextt>300; nextt=m->t; int h=nl+2+tm; y-=h; total+=h;
    if(y<bot&&y+h>top){ int c0=m->in?1:C-wide-3,c1=c0+wide+2,col=m->in?KEY:ACC; // clip by drawing row by row
      if(y>=top&&y<bot) band(y,c0,c1,0x2584,col,BG);
      int r=y+1,pk=0; for(int j=0,q=0;q<nl;q++,r++,j=nx){ int e=wrap(u,n,j,w,&nx); int ph=m->mms[0]&&e-j>=8&&u[j]=='['&&u[j+1]=='P'&&u[j+2]=='h'&&u[j+3]=='o'&&u[j+4]=='t'&&u[j+5]=='o'&&u[j+6]==',';
        if(r>=top&&r<bot){ fill(r,r+1,c0,c1,col); int x=c0+1; for(int g=j;g<e;g++) x+=putc_(r,x,c1,u[g],m->in?FG:WHITE,ph); if(ph){ zone(r,r+1,c0,c1,A_PHOTO,i*64+(pk<63?pk:63)); x+=putc_(r,x,c1,' ',FG,0); for(const char *t="tap to view";*t;t++) x+=putc_(r,x,C,(uint8_t)*t,m->in?DIM:WHITE,0); } }
        if(ph) pk++; }
      if(r>=top&&r<bot) band(r,c0,c1,0x2580,col,BG); r++;
      if(tm&&r>=top&&r<bot){ char s[40]; when(m->t,s,1); puts_(r,m->in?2:C-2-(int)strlen(s),C,s,DIM,0); } }
    free(u); }
  maxscroll=total>bot-top?total-(bot-top):0; }
// a contact matches what was typed in To: part of its number, or part of its name (any case); everything when empty
static int matches(const char *q,const struct contact *c){ char d[CT_NUM]; if(!*q) return 1; if(ct_number(q,d)) return strstr(c->num,d+(*d=='+'))!=0; return strcasestr(c->name,q)!=0; }
static void drawnew(void){ header("Back",A_BACK,"New text",0,0); puts_(6,2,C,"To",DIM,1); box(5,8,6,C-1,KEY,BG); int x=7; for(int i=0;i<todr.n;i++) x+=putc_(6,x,C-1,todr.t[i],FG,0); if(!todr.n) puts_(6,7,C-1,NCT?"Phone number or name":"Phone number",DIM,0);
  zone(4,9,0,C,A_TO,0); int top=composer(draft(""),0); char q[200]; utf8out(todr.t,todr.n,q,sizeof q);
  for(int i=0,r=10;i<NCT&&r+2<top;i++) if(matches(q,&CT[i])){ puts_(r,3,C-2,CT[i].name,WHITE,1); puts_(r+1,3,C-2,CT[i].num,DIM,0); zone(r,r+2,0,C,A_PICK,i); r+=2; }
  if(focus_to){ int w=0; for(int i=0;i<todr.cur;i++) w+=width(todr.t[i]); curr=6; curc=7+w; } maxscroll=0; }
// ---- contacts: the list, one contact, and adding or changing one. Only this program writes the contacts file. ----
static char pnum[CT_NUM]; static int pdel; static char pnote[120]; static pid_t cpid; // pnum: the contact (or number) shown
static struct draft ename,enumb; static int efocus; static char eold[CT_KEY],enote[120];
static void drawpeople(void){ int top=5,per=3,vis=(R-top)/per; header("Back",A_BACK,"Contacts","Add",A_ADD); maxscroll=NCT>vis?NCT-vis:0; if(scroll_>maxscroll) scroll_=maxscroll;
  if(!NCT){ puts_(R/2-1,(C-15)/2,C,"No contacts yet",DIM,1); puts_(R/2+1,(C-38)/2,C,"Tap Add, or Info in a conversation",DIM,0); }
  for(int i=0;scroll_+i<NCT&&top+i*per+1<R;i++){ struct contact *c=&CT[scroll_+i]; int r=top+i*per; puts_(r,3,C-2,c->name,WHITE,1); puts_(r+1,3,C-2,c->num,DIM,0); band(r+2,2,C-2,0x2500,KEY,BG); zone(r,r+per,0,C,A_PERSON,scroll_+i); } }
static void drawperson(void){ const char *n=ct_find(CT,NCT,pnum); int h=C/2; header("Back",A_BACK,n?n:pnum,0,0); maxscroll=0;
  puts_(6,3,C-2,n?n:"Not in your contacts",n?WHITE:DIM,1); puts_(7,3,C-2,pnum,DIM,0);
  button(10,1,h-1,"Text",ACC,WHITE,BG,A_PTEXT); button(10,h+1,C-1,"Call",KEY,FG,BG,A_PCALL);
  button(14,1,h-1,n?"Edit":"Save contact",KEY,FG,BG,A_PEDIT); if(n) button(14,h+1,C-1,pdel?"Tap again to delete":"Delete",pdel?RED:KEY,pdel?WHITE:FG,BG,A_PDEL);
  if(pnote[0]) puts_(18,3,C-2,pnote,DIM,0); }
static void field(int r,const char *label,struct draft *d,int on,int act,const char *hint){ int x=3,w=0; puts_(r,2,C,label,on?ACC:DIM,1); box(r+1,r+4,1,C-1,KEY,BG);
  for(int i=0;i<d->n;i++) x+=putc_(r+2,x,C-2,d->t[i],FG,0); if(!d->n) puts_(r+2,3,C-2,hint,DIM,0); zone(r,r+4,0,C,act,0);
  if(on){ for(int i=0;i<d->cur;i++) w+=width(d->t[i]); curr=r+2; curc=3+w; } }
static void drawedit(void){ header("Back",A_BACK,eold[0]?"Edit contact":"New contact",0,0); maxscroll=0;
  field(5,"Name",&ename,!efocus,A_FNAME,"Their name"); field(10,"Number",&enumb,efocus,A_FNUM,"Phone number, with the area code");
  button(16,1,C-1,"Save",ACC,WHITE,BG,A_SAVE); if(enote[0]) puts_(20,3,C-2,enote,RED,0); }
static void setd(struct draft *d,const char *s){ uint32_t u[CT_NAME]; int n=dec(s,u,CT_NAME); memcpy(d->t,u,n*4); d->n=d->cur=n; d->note[0]=0; }
static int esave(void){ // 0 when saved
  char nm[CT_NAME*2],raw[CT_NAME*2],num[CT_NUM]; struct contact x; utf8out(ename.t,ename.n,raw,sizeof raw); utf8out(enumb.t,enumb.n,nm,sizeof nm);
  if(!ct_clean(raw,x.name)){ snprintf(enote,sizeof enote,"Enter a name"); efocus=0; return -1; }
  if(!ct_number(nm,num)||!ct_key(num,x.key)||strlen(num+(*num=='+'))<3){ snprintf(enote,sizeof enote,"Enter a phone number: digits, a + in front if needed"); efocus=1; return -1; }
  snprintf(x.num,CT_NUM,"%s",num); struct contact *c=malloc(sizeof *c*(CT_MAX+1)); if(!c){ snprintf(enote,sizeof enote,"Out of memory"); return -1; }
  int n=ct_load(c,CT_MAX),k=0; for(int i=0;i<n;i++) if(strcmp(c[i].key,x.key)&&strcmp(c[i].key,eold)) c[k++]=c[i];
  if(k>=CT_MAX){ free(c); snprintf(enote,sizeof enote,"The contacts are full (%d)",CT_MAX); return -1; } c[k++]=x;
  int bad=ct_save(c,k); free(c); if(bad){ snprintf(enote,sizeof enote,"Could not save. Nothing changed"); return -1; }
  ctz=-1; ctload(); enote[0]=0; snprintf(pnum,CT_NUM,"%s",num); return 0; }
static int edel(void){ struct contact *c=malloc(sizeof *c*(CT_MAX+1)); char k[CT_KEY]; if(!c||!ct_key(pnum,k)){ free(c); return -1; }
  int n=ct_load(c,CT_MAX),m=0; for(int i=0;i<n;i++) if(strcmp(c[i].key,k)) c[m++]=c[i]; int bad=ct_save(c,m); free(c); ctz=-1; ctload(); return bad; }
static void call(void){ char d[CT_NUM]; pdel=0; // through altos-phoned, which refuses emergency and short numbers itself too
  if(!ct_number(pnum,d)){ snprintf(pnote,sizeof pnote,"This is not a number that can be called"); return; } size_t l=strlen(d+(*d=='+'));
  if(l<10||l>15){ snprintf(pnote,sizeof pnote,"Calls need the full number, with the area code"); return; } if(cpid) return;
  pid_t p=fork(); if(!p){ setsid(); int z=open("/dev/null",O_RDWR); dup2(z,0); dup2(z,1); dup2(z,2); execl(PHONECMD,"phone","dial",d,(char*)0); _exit(127); }
  if(p<0){ snprintf(pnote,sizeof pnote,"Could not start the call"); return; } cpid=p; snprintf(pnote,sizeof pnote,"Calling %s\xe2\x80\xa6",d); }
static int creap(void){ int st; if(!cpid||waitpid(cpid,&st,WNOHANG)!=cpid) return 0; cpid=0; if(!WIFEXITED(st)||WEXITSTATUS(st)) snprintf(pnote,sizeof pnote,"The call did not start: is the phone service running?"); return 1; }
#include "texts-px.h"
static void draw(void){ if(pxon){ pxdirty=1; pxdraw(); return; } for(int again=0;again<2;again++){ NZ=0; curr=-1; fill(0,R,0,C,BG); int s=scroll_; if(view==LIST) drawlist(); else if(view==THREAD) drawthread(); else if(view==NEW) drawnew(); else if(view==PEOPLE) drawpeople(); else if(view==PERSON) drawperson(); else drawedit(); if(scroll_>maxscroll) scroll_=maxscroll; if(s==scroll_) break; }
  static char *o; static size_t cap; size_t need=(size_t)R*C*60+4096; if(need>cap){ o=realloc(o,cap=need); if(!o) exit(1); } size_t k=sprintf(o,"\033[?2026h\033[?25l"); int fg=-1,bg=-1,bd=-1;
  for(int r=0;r<R;r++){ k+=sprintf(o+k,"\033[%d;1H",r+1); for(int c=0;c<C;c++){ struct cell *p=&G[r][c]; if(!p->w) continue;
    if(p->bold!=bd) k+=sprintf(o+k,"\033[%dm",(bd=p->bold)?1:22); if(p->fg!=fg){ fg=p->fg; k+=sprintf(o+k,"\033[38;2;%d;%d;%dm",fg>>16,fg>>8&255,fg&255); } if(p->bg!=bg){ bg=p->bg; k+=sprintf(o+k,"\033[48;2;%d;%d;%dm",bg>>16,bg>>8&255,bg&255); }
    struct buf b={o+k,0,16}; for(int i=0;i<3&&p->c[i];i++) put(&b,p->c[i]); k+=b.n; if((p->w==2||p->c[1])&&c+p->w<C) k+=sprintf(o+k,"\033[%d;%dH",r+1,c+p->w+1); } }
  if(curr>=0) k+=sprintf(o+k,"\033[%d;%dH\033[?25h",curr+1,curc+1); k+=sprintf(o+k,"\033[?2026l");
  for(size_t i=0;i<k;){ ssize_t w=write(1,o+i,k-i); if(w<=0){ if(errno==EINTR) continue; stop_=1; break; } i+=w; } }

// ---- sending ----
static void note_(struct draft *d,int bad,const char *s){ snprintf(d->note,sizeof d->note,"%s",s); d->bad=bad; }
static void send_now(void){ if(spid||view==LIST) return; char num[WHOLEN]; struct draft *d=draft(view==NEW?"":cur_key);
  if(view==NEW){ char q[200]; utf8out(todr.t,todr.n,q,sizeof q); num[0]=0;
    if(!ct_number(q,num)){ int hit=-1,k=0; for(int i=0;i<NCT;i++){ if(!strcasecmp(CT[i].name,q)){ hit=i; k=1; break; } if(*q&&matches(q,&CT[i])){ hit=i; k++; } } if(k==1) snprintf(num,WHOLEN,"%s",CT[hit].num); }
    if(!dialable(num)){ note_(d,1,NCT?"Enter a phone number, or pick a contact":"Enter a phone number first"); focus_to=1; return; } }
  else { struct thread *t=thread(cur_key); snprintf(num,WHOLEN,"%s",t?t->who:cur_key); if(cantsend(num)) return; }
  if(parts(d)<=0) return;
  static char b[5300]; int n=utf8out(d->t,d->n,b,sizeof b); int in=memfd_create("text",MFD_CLOEXEC),out=memfd_create("result",MFD_CLOEXEC);
  if(in<0||out<0||write(in,b,n)!=n||lseek(in,0,SEEK_SET)){ if(in>=0) close(in); if(out>=0) close(out); note_(d,1,"Not sent: out of memory"); return; }
  // its own session and output file: closing this screen cannot interrupt a message half way
  pid_t p=fork(); if(!p){ setsid(); signal(SIGHUP,SIG_IGN); dup2(in,0); dup2(out,1); dup2(out,2); execl(SMSCMD,"sms","send",num,(char*)0); _exit(127); }
  close(in); if(p<0){ close(out); note_(d,1,"Not sent: could not start"); return; } spid=p; sfd=out; sdr=d; strcpy(sto,num); d->note[0]=0; }
static int reap(void){ if(!spid) return 0; int st; pid_t p=waitpid(spid,&st,WNOHANG); if(p==0) return 0; char b[160]; int n=pread(sfd,b,159,0); if(n<0) n=0; b[n]=0; close(sfd); sfd=-1; spid=0; struct draft *d=sdr; sdr=0;
  int warn=strstr(b,"warning")!=0; for(char *c=b;*c;c++) if((uint8_t)*c<32||(uint8_t)*c>126) *c=' '; for(n=strlen(b);n&&b[n-1]==' ';) b[--n]=0;
  if(p>0&&WIFEXITED(st)&&!WEXITSTATUS(st)){ d->n=d->cur=0; d->note[0]=0; load();
    char sk[WHOLEN]; mkkey(sto,sk); if(!*d->key){ todr.n=todr.cur=0; if(view==NEW){ strcpy(cur_key,sk); view=THREAD; focus_to=0; scroll_=0; } }
    if(warn){ note_(draft(sk),1,b); } else if(view==THREAD&&!strcmp(d->key,cur_key)) scroll_=0; }
  else { note_(d,1,*b?b:"Not sent: the send command stopped. It may or may not have gone out."); snprintf(lmsg,160,"A text to %s was not confirmed sent",sto); }
  return 1; }

// ---- photos: decoded by altos-photo in a jail (it sees only the picture on stdin), shown by altos-term ----
static void photo(int item,int k){ if(item<0||item>=NM||!M[item].mms[0]||!mmsname(M[item].mms)) return; struct draft *d=draft(cur_key);
  char p[300],l[600],file[80]="",f2[80],type[64]; int n=0; snprintf(p,sizeof p,STORE "/mms/%s/meta",M[item].mms); FILE *f=fopen(p,"re");
  if(f){ while(fgets(l,sizeof l,f)) if(sscanf(l,"part %79s %63s",f2,type)==2&&!strncmp(type,"image/",6)&&n++==k){ snprintf(file,sizeof file,"%s",f2); break; } fclose(f); }
  if(!file[0]||strspn(file,"0123456789abcdefghijklmnopqrstuvwxyz.")!=strlen(file)||file[0]=='.'){ note_(d,1,"This photo is not on the phone"); return; }
  snprintf(p,sizeof p,STORE "/mms/%s/%s",M[item].mms,file); int in=open(p,O_RDONLY|O_CLOEXEC|O_NOFOLLOW),out=-1,ok=0;
  if(in>=0){ unlink(PHOTO_DIR "/altos-photo.new"); out=open(PHOTO_DIR "/altos-photo.new",O_RDWR|O_CREAT|O_EXCL|O_CLOEXEC|O_NOFOLLOW,0600); }
  if(in>=0&&out>=0){ pid_t c=fork();
    if(!c){ int nul=open("/dev/null",O_RDWR); dup2(in,0); dup2(out,1); dup2(nul,2); setsid(); execl(JAIL,"altos-jail","5003",PHOTO_ROOT,"/altos-photo",PHOTO_W_S,PHOTO_H_S,(char*)0); _exit(127); }
    if(c>0){ int st=0; long end=ms()+15000; pid_t w=0; while((w=waitpid(c,&st,WNOHANG))==0&&ms()<end) usleep(20000); if(!w){ kill(c,SIGKILL); waitpid(c,&st,0); }
      struct stat t; ok=w==c&&WIFEXITED(st)&&!WEXITSTATUS(st)&&!fstat(out,&t)&&t.st_size>12; } }
  if(in>=0) close(in); if(out>=0) close(out);
  if(ok&&!rename(PHOTO_DIR "/altos-photo.new",PHOTO_DIR "/altos-photo")) d->note[0]=0; else { unlink(PHOTO_DIR "/altos-photo.new"); note_(d,1,"Could not open this photo"); } }
// ---- input ----
static void ins(struct draft *d,uint32_t c,int max){ if(d->n>=max) return; memmove(d->t+d->cur+1,d->t+d->cur,(d->n-d->cur)*4); d->t[d->cur++]=c; d->n++; d->note[0]=0; }
static void del(struct draft *d){ if(!d->cur) return; memmove(d->t+d->cur-1,d->t+d->cur,(d->n-d->cur)*4); d->cur--; d->n--; d->note[0]=0; }
static struct draft *target(void){ if(view==EDIT) return efocus?&enumb:&ename; if(view==LIST||view==PEOPLE||view==PERSON) return 0; if(view==NEW&&focus_to) return spid&&sdr==draft("")?0:&todr; struct draft *d=draft(view==NEW?"":cur_key); if(spid&&sdr==d) return 0; if(view==THREAD){ struct thread *t=thread(cur_key); if(cantsend(t?t->who:cur_key)) return 0; } return d; }
static int vstack[8],vn; // where Back goes
static void go(int v){ if(vn<8) vstack[vn++]=view; view=v; scroll_=0; focus_to=v==NEW; lmsg[0]=0; pdel=0; pnote[0]=0; enote[0]=0; }
static void back(void){ if(view!=LIST){ view=vn?vstack[--vn]:LIST; scroll_=0; focus_to=0; pdel=0; pnote[0]=0; return; } if(spid) snprintf(lmsg,160,"Still sending, one moment"); else stop_=1; }
static void act(int a,int arg){ switch(a){ case A_CLOSE: case A_BACK: back(); break; case A_NEW: go(NEW); break;
  case A_OPEN: if(arg<NH){ snprintf(cur_key,WHOLEN,"%s",H[arg].key); go(THREAD); markread(cur_key); } break;
  case A_SEND: send_now(); break; case A_TO: focus_to=1; break; case A_TEXT: focus_to=0; break; case A_PHOTO: if(view==THREAD) photo(arg/64,arg%64); break;
  case A_PEOPLE: go(PEOPLE); break;
  case A_ADD: setd(&ename,""); setd(&enumb,""); eold[0]=0; efocus=0; go(EDIT); break;
  case A_PERSON: if(arg<NCT){ snprintf(pnum,CT_NUM,"%s",CT[arg].num); go(PERSON); } break;
  case A_INFO: { struct thread *t=thread(cur_key); const char *w=t?t->who:cur_key; char d[CT_NUM]; if(dialable(w)&&ct_number(w,d)){ snprintf(pnum,CT_NUM,"%s",d); go(PERSON); } break; }
  case A_PTEXT: { char k[WHOLEN]; mkkey(pnum,k); snprintf(cur_key,WHOLEN,"%s",k); go(THREAD); markread(cur_key); break; }
  case A_PCALL: call(); break;
  case A_PEDIT: { const char *n=ct_find(CT,NCT,pnum); setd(&ename,n?n:""); setd(&enumb,pnum); if(!n||!ct_key(pnum,eold)) eold[0]=0; efocus=0; go(EDIT); break; }
  case A_PDEL: if(!pdel){ pdel=1; break; } pdel=0; if(edel()) snprintf(pnote,sizeof pnote,"Could not delete it"); else back(); break;
  case A_FNAME: efocus=0; break; case A_FNUM: efocus=1; break;
  case A_SAVE: if(!esave()){ if(eold[0]) back(); else view=PERSON; } break;
  case A_PICK: if(arg<NCT){ setd(&todr,CT[arg].num); focus_to=0; draft("")->note[0]=0; } break; } }
static void mouse(int b,int x,int y,int press){ static long last; static int lv=-1; if(pxon){ x=pcx+x*pcw+pcw/2; y=y*pch+pch/2; } // pixel screens: the middle of the cell
  if(b==64||b==65){ if(pxon){ int k=2*pch; if(view==LIST||view==PEOPLE) scroll_+=b==65?k:-k; else scroll_+=b==64?k:-k; } else if(view==LIST) scroll_+=b==65?1:-1; else scroll_+=b==64?2:-2; if(scroll_>maxscroll) scroll_=maxscroll; if(scroll_<0) scroll_=0; return; }
  if(b||!press) return;
  if(lv!=view&&ms()-last<350) return; // the second half of a double tap must not hit the next screen
  for(int i=NZ-1;i>=0;i--) if(y>=Z[i].r0&&y<Z[i].r1&&x>=Z[i].c0&&x<Z[i].c1){ int v=view; act(Z[i].act,Z[i].arg); if(view!=v) lv=v; else lv=view; last=ms(); return; } }
static void key(uint32_t c){ struct draft *d=target(); if(c==19){ send_now(); return; } if(c==3){ back(); return; } if(!d) return;
  if(c==127||c==8){ del(d); return; } if(c==9){ if(view==NEW) focus_to=!focus_to; else if(view==EDIT) efocus=!efocus; return; }
  if(c=='\r'||c=='\n'){ if(d==&todr) focus_to=0; else if(d==&ename) efocus=1; else if(d==&enumb) act(A_SAVE,0); else ins(d,'\n',MAXT); return; }
  if(c<32||(c>=0x7F&&c<0xA0)) return;
  if(d==&todr){ ins(d,c,40); draft("")->note[0]=0; } // a number, or part of a contact's name
  else if(d==&ename){ ins(d,c,CT_CHARS); enote[0]=0; } else if(d==&enumb){ if(c<128&&((c>='0'&&c<='9')||strchr("+()-. ",(int)c))){ ins(d,c,CT_NUM-2); enote[0]=0; } }
  else ins(d,c,MAXT); }
static void csi(const char *s,int n){ char f=s[n-1]; int a,b,c; struct draft *d=target();
  if(s[0]=='<'){ if(sscanf(s,"<%d;%d;%d",&a,&b,&c)==3) mouse(a,b-1,c-1,f=='M'); return; }
  if(f=='A') mouse(64,0,0,1); else if(f=='B') mouse(65,0,0,1); else if(f=='~'&&(*s=='5'||*s=='6')) for(int i=0;i<6;i++) mouse(*s=='5'?64:65,0,0,1);
  else if(d){ if(f=='C'&&d->cur<d->n) d->cur++; else if(f=='D'&&d->cur) d->cur--; else if(f=='H'||(f=='~'&&*s=='1')) d->cur=0; else if(f=='F'||(f=='~'&&*s=='4')) d->cur=d->n; else if(f=='~'&&*s=='3'&&d->cur<d->n){ d->cur++; del(d); } } }
static uint8_t ib[8192]; static int in_;
static void input(int flush){ int i=0; while(i<in_&&!stop_){ uint8_t c=ib[i];
  if(c==27){ if(i+1>=in_){ if(!flush) break; back(); i++; continue; }
    if(ib[i+1]=='['||ib[i+1]=='O'){ int j=i+2; while(j<in_&&!(ib[j]>=0x40&&ib[j]<0x7F)) j++; if(j>=in_){ if(!flush&&j-i<40) break; i=j; continue; } int n=j-i-1; char s[64]; if(n<64){ memcpy(s,ib+i+2,n); s[n]=0; csi(s,n); } i=j+1; continue; }
    i+=2; continue; }
  int k=c<0x80?0:(c&0xE0)==0xC0?1:(c&0xF0)==0xE0?2:(c&0xF8)==0xF0?3:-1; if(k<0){ i++; continue; } if(i+k>=in_){ if(!flush) break; i=in_; break; }
  uint32_t u=k?c&(0x3F>>k):c; int ok=1; for(int q=1;q<=k;q++){ if((ib[i+q]&0xC0)!=0x80) ok=0; u=u<<6|(ib[i+q]&63); } if(!ok){ i++; continue; } i+=k+1;
  if(u>0x10FFFF||(u>=0xD800&&u<0xE000)) continue; char t[8]; struct buf b={t,0,8}; if(u>127){ put(&b,u); if(t[0]=='?') continue; } key(u); }
  memmove(ib,ib+i,in_-i); in_-=i; }
static struct termios old; static void onstop(int x){ (void)x; stop_=1; } static void onsize(int x){ (void)x; resized=1; }
static void restore(void){ const char *s="\033[?1006l\033[?1000l\033[0m\033[?25h\033[?1049l"; if(write(1,s,strlen(s))<0){} tcsetattr(0,TCSANOW,&old); }
// altos-texts contacts [add NUMBER NAME... | del NUMBER]: the same contacts from a shell (for Claude, or an import)
static int cli(int c,char **v){ struct contact *ct=calloc(CT_MAX+1,sizeof *ct); if(!ct) return 1; int n=ct_load(ct,CT_MAX),r=0;
  if(c==2){ for(int i=0;i<n;i++) printf("%s\t%s\n",ct[i].num,ct[i].name); }
  else if(c>=5&&!strcmp(v[2],"add")){ struct contact x; char nm[400]=""; for(int i=4;i<c;i++){ if(i>4) strncat(nm," ",sizeof nm-strlen(nm)-1); strncat(nm,v[i],sizeof nm-strlen(nm)-1); }
    if(!ct_number(v[3],x.num)||!ct_key(x.num,x.key)||!ct_clean(nm,x.name)){ fputs("use: altos-texts contacts add NUMBER NAME\n",stderr); r=2; }
    else { int k=0; for(int i=0;i<n;i++) if(strcmp(ct[i].key,x.key)) ct[k++]=ct[i]; if(k>=CT_MAX){ fputs("contacts are full\n",stderr); r=1; } else { ct[k++]=x; if(ct_save(ct,k)){ perror("saving contacts"); r=1; } } } }
  else if(c==4&&!strcmp(v[2],"del")){ char k_[CT_KEY]; int k=0; if(!ct_key(v[3],k_)){ fputs("not a number\n",stderr); r=2; } else { for(int i=0;i<n;i++) if(strcmp(ct[i].key,k_)) ct[k++]=ct[i]; if(k==n){ fputs("no such contact\n",stderr); r=1; } else if(ct_save(ct,k)){ perror("saving contacts"); r=1; } } }
  else { fputs("use: altos-texts contacts [add NUMBER NAME | del NUMBER]\n",stderr); r=2; }
  free(ct); return r; }
int main(int argc,char **argv){ umask(077); setlocale(LC_ALL,"C.UTF-8");
  if(argc>=2&&!strcmp(argv[1],"--unread")){ ctload(); load(); unread(argc>=3&&!strcmp(argv[2],"new")); return 0; } // after a text is saved, and at start up
  if(argc>=2&&!strcmp(argv[1],"contacts")) return cli(argc,argv);
  if(argc>=2&&!strcmp(argv[1],"--contacts")) view=PEOPLE; // opened from the phone's dialer
  if(!isatty(0)||tcgetattr(0,&old)){ fputs("altos-texts needs a terminal\n",stderr); return 2; }
  int lk=open(TAPFILE,O_RDWR|O_CREAT|O_CLOEXEC,0600); if(lk<0||flock(lk,LOCK_EX|LOCK_NB)){ fputs("Texts is already open in another window\n",stderr); return 1; }
  struct termios t=old; cfmakeraw(&t); tcsetattr(0,TCSANOW,&t); atexit(restore); struct sigaction sa; memset(&sa,0,sizeof sa); sa.sa_handler=onstop; sigaction(SIGTERM,&sa,0); sigaction(SIGHUP,&sa,0); sa.sa_handler=onsize; sigaction(SIGWINCH,&sa,0); signal(SIGPIPE,SIG_IGN);
  const char *s="\033[?1049h\033[?1000h\033[?1006h"; if(write(1,s,strlen(s))<0) return 1; ctload(); load(); unread(0); int dirty=1; tfopen(); tfread();
  while(!stop_){ if(tf>=0){ int was=pxon; tfread(); if(pxdirty||pxon!=was) dirty=1; } if(resized){ resized=0; struct winsize w; if(!ioctl(1,TIOCGWINSZ,&w)&&w.ws_row&&w.ws_col){ R=w.ws_row>MAXR?MAXR:w.ws_row; C=w.ws_col>MAXC?MAXC:w.ws_col; } dirty=1; }
    if(!pxon&&(R<20||C<40)){ if(dirty&&write(1,"\033[H\033[2JToo small",16)<0) break; } else if(dirty) draw();
    dirty=0; struct pollfd pp[2]={{0,POLLIN,0},{tf,POLLIN,0}},p; int k=poll(pp,tf>=0?2:1,in_?40:spid?200:1000); p=pp[0]; if(k>0&&!(p.revents&(POLLIN|POLLHUP|POLLERR))) k=0; if(tf>=0&&pp[1].revents){ tfread(); if(pxdirty) dirty=1; }
    if(k<0&&errno!=EINTR) break;
    if(k>0&&(p.revents&POLLIN)){ int n=read(0,ib+in_,sizeof ib-in_); if(n<=0&&!(n<0&&errno==EINTR)) break; if(n>0) in_+=n; input(0); if(in_==(int)sizeof ib) in_=0; if(view==THREAD) markread(cur_key); dirty=1; }
    else if(k>0) break;
    else if(!k&&in_){ input(1); dirty=1; }
    if(load()) dirty=1;
    if(ctload()) dirty=1;
    if(reap()) dirty=1;
    if(creap()) dirty=1;
    unread(0); } // only written when it changed
  return 0; }
