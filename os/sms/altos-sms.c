// altos-sms: text messages over QMI WMS / QRTR.  altos-sms listen PORT | send PORT NUMBER (text on stdin) | list [N]
// A received message is written and fsynced BEFORE it is acknowledged, so the network resends anything not saved.
// Text from outside is untrusted: control characters never reach the screen, all decoding is bounds checked.
// Picture and group messages (MMS): a WAP push announces them; altos-mms downloads them into STORE/mms. Here they are only shown.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <signal.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <spawn.h>
#include <sys/wait.h>
extern char **environ;
#ifndef STORE
#define STORE "/var/lib/altos/sms"
#endif
#define MAXPDU 400
#ifndef MMSCMD
#define MMSCMD "/usr/sbin/altos-mms"
#endif
#ifndef UNREADCMD
#define UNREADCMD "/usr/bin/altos-texts"
#endif
#define WHOLEN 200
static const uint16_t gsm[128]={'@',0xA3,'$',0xA5,0xE8,0xE9,0xF9,0xEC,0xF2,0xC7,'\n',0xD8,0xF8,'\r',0xC5,0xE5,
 0x394,'_',0x3A6,0x393,0x39B,0x3A9,0x3A0,0x3A8,0x3A3,0x398,0x39E,0,0xC6,0xE6,0xDF,0xC9,
 ' ','!','"','#',0xA4,'%','&','\'','(',')','*','+',',','-','.','/','0','1','2','3','4','5','6','7','8','9',':',';','<','=','>','?',
 0xA1,'A','B','C','D','E','F','G','H','I','J','K','L','M','N','O','P','Q','R','S','T','U','V','W','X','Y','Z',0xC4,0xD6,0xD1,0xDC,0xA7,
 0xBF,'a','b','c','d','e','f','g','h','i','j','k','l','m','n','o','p','q','r','s','t','u','v','w','x','y','z',0xE4,0xF6,0xF1,0xFC,0xE0};
static const uint16_t ext[][2]={{0x0A,'\f'},{0x14,'^'},{0x28,'{'},{0x29,'}'},{0x2F,'\\'},{0x3C,'['},{0x3D,'~'},{0x3E,']'},{0x40,'|'},{0x65,0x20AC}};
#define NEXT ((int)(sizeof ext/sizeof *ext))
struct msg { int in; long t; char who[WHOLEN]; char text[1024]; int ref,total,seq,ok,push,binn; uint8_t bin[160]; char mms[40]; };
struct buf { char *p; int n,cap; };
// one code point, made safe for a terminal: no C0/C1 controls, no bidi or invisible format controls
static void put(struct buf *b,uint32_t c){
  if(c=='\n'||c=='\r') c=c=='\n'?'\n':' '; else if(c<32||(c>=0x7F&&c<0xA0)||c==0x61C||c==0x200E||c==0x200F||c==0x2028||c==0x2029||(c>=0x202A&&c<=0x202E)||(c>=0x2066&&c<=0x2069)||c==0xFEFF||(c>=0xD800&&c<0xE000)||c>0x10FFFF) c='?';
  char o[4]; int k;
  if(c<0x80){o[0]=c;k=1;} else if(c<0x800){o[0]=0xC0|c>>6;o[1]=0x80|(c&63);k=2;}
  else if(c<0x10000){o[0]=0xE0|c>>12;o[1]=0x80|(c>>6&63);o[2]=0x80|(c&63);k=3;}
  else {o[0]=0xF0|c>>18;o[1]=0x80|(c>>12&63);o[2]=0x80|(c>>6&63);o[3]=0x80|(c&63);k=4;}
  if(b->n+k+1>b->cap) return;
  memcpy(b->p+b->n,o,k); b->n+=k; b->p[b->n]=0; }
static int septet(const uint8_t *d,int len,int i){ int o=i*7,by=o/8,sh=o%8; if(by>=len) return -1; int v=d[by]>>sh; if(sh>1){ if(by+1>=len) return -1; v|=d[by+1]<<(8-sh);} return v&127; }
static void text7(struct buf *b,const uint8_t *d,int len,int from,int to){ int esc=0;
  for(int i=from;i<to;i++){ int s=septet(d,len,i); if(s<0) return; if(esc){ int c='?'; for(int k=0;k<NEXT;k++) if(ext[k][0]==s) c=ext[k][1]; put(b,c); esc=0; } else if(s==27) esc=1; else put(b,gsm[s]); } }
static void textu(struct buf *b,const uint8_t *d,int n){ for(int i=0;i+1<n;i+=2){ uint32_t c=d[i]<<8|d[i+1]; if(c>=0xD800&&c<0xDC00&&i+3<n){ uint32_t l=d[i+2]<<8|d[i+3]; if(l>=0xDC00&&l<0xE000){ c=0x10000+((c-0xD800)<<10)+(l-0xDC00); i+=2; } } put(b,c); } }
#include "mms.h"
static int bcd(uint8_t x){ return (x&15)*10+(x>>4); }
// SMS-DELIVER without the service centre address. 0 if it is a readable message.
static int decode(const uint8_t *d,int n,struct msg *m){
  memset(m,0,sizeof *m); m->in=1; m->total=m->seq=1; if(n<2||(d[0]&3)!=0) return -1;
  int al=d[1],ab=(al+1)/2,p=3+ab; if(al>20||n<p+10) return -1;
  struct buf w={m->who,0,sizeof m->who};
  if((d[2]&0x70)==0x50) text7(&w,d+3,ab,0,al*4/7);
  else { if((d[2]&0x70)==0x10) put(&w,'+'); for(int i=0;i<al;i++) put(&w,"0123456789*#abc?"[(i&1)?d[3+i/2]>>4:d[3+i/2]&15]); }
  for(char *c=m->who;*c;c++) if(*c=='\n') *c=' ';
  int dcs=d[p+1]; const uint8_t *s=d+p+2; struct tm t; memset(&t,0,sizeof t);
  t.tm_year=100+bcd(s[0]); t.tm_mon=bcd(s[1])-1; t.tm_mday=bcd(s[2]); t.tm_hour=bcd(s[3]); t.tm_min=bcd(s[4]); t.tm_sec=bcd(s[5]);
  int tz=(s[6]&7)*10+(s[6]>>4); if(s[6]&8) tz=-tz; m->t=(long)timegm(&t)-tz*900L;
  int udl=d[p+9]; const uint8_t *u=d+p+10; int ul=n-p-10,h=0;
  int kind; if((dcs&0x80)==0){ if(dcs&0x20) return -1; kind=(dcs>>2)&3; } else if((dcs&0xF0)==0xF0) kind=(dcs&4)?1:0; else if((dcs&0xF0)==0xE0) kind=2; else kind=0;
  if(d[0]&0x40){ if(ul<1||u[0]+1>ul) return -1; h=u[0]+1;
    for(int i=1;i+2<=h;){ int id=u[i],l=u[i+1]; if(i+2+l>h) break;
      if(id==0&&l==3){ m->ref=u[i+2]; m->total=u[i+3]; m->seq=u[i+4]; } if(id==8&&l==4){ m->ref=256+(u[i+2]<<8|u[i+3]); m->total=u[i+4]; m->seq=u[i+5]; } if(id==5&&l==4&&(u[i+2]<<8|u[i+3])==MMS_PUSH_PORT) m->push=1; i+=2+l; }
    if(m->total<1||m->seq<1||m->seq>m->total) m->total=m->seq=1; }
  struct buf b={m->text,0,sizeof m->text};
  if(kind==0) text7(&b,u,ul,(h*8+6)/7,udl);
  else { int e=udl<ul?udl:ul; if(kind==2) textu(&b,u+h,e-h); else if(m->push){ int k=e-h; if(k>(int)sizeof m->bin) k=sizeof m->bin; if(k>0){ memcpy(m->bin,u+h,k); m->binn=k; } } else if(e>h) for(int i=h;i<e;i++) put(&b,u[i]<128?u[i]:'?'); }
  if(m->push&&kind!=1) m->push=0;
  m->ok=1; return 0; }
// UTF-8 in, -1 on bad input
static int utf8(const char *s,uint32_t *o,int max){ int n=0; const uint8_t *p=(const void*)s;
  while(*p){ uint32_t c=*p++; int k=c<0x80?0:(c&0xE0)==0xC0?1:(c&0xF0)==0xE0?2:(c&0xF8)==0xF0?3:-1; if(k<0) return -1; if(k) c&=0x3F>>k; while(k--){ if((*p&0xC0)!=0x80) return -1; c=c<<6|(*p++&63);} if(c>0x10FFFF||(c>=0xD800&&c<0xE000)||n>=max) return -1; o[n++]=c; } return n; }
static int to7(uint32_t c,int *a,int *b){ for(int i=0;i<128;i++) if(i!=27&&gsm[i]==c){*a=i;*b=-1;return 1;} for(int k=0;k<NEXT;k++) if(ext[k][1]==c){*a=27;*b=ext[k][0];return 2;} return 0; }
#define MAXPARTS 8
// SMS-SUBMIT PDUs with an empty service centre address in front. Returns the number of parts, or -1.
static int encode(const char *num,const char *txt,uint8_t ref,uint8_t pdu[][MAXPDU],int *len){
  uint32_t c[1300]; int n=utf8(txt,c,1300); if(n<1) return -1;
  int plus=num[0]=='+'; const char *d=num+plus; int nd=strlen(d); if(nd<3||nd>20||strspn(d,"0123456789")!=(size_t)nd) return -1;
  // units: septets or UTF-16 words; g[] marks where a character starts, so none is split between parts
  static uint16_t u[2700]; static uint8_t g[2701]; int k=0,seven=1; for(int i=0;i<n&&seven;i++){ int a,b; if(!to7(c[i],&a,&b)) seven=0; }
  for(int i=0;i<n;i++){ int a,b=-1; g[k]=1; if(seven){ to7(c[i],&a,&b); } else if(c[i]>0xFFFF){ a=0xD800+((c[i]-0x10000)>>10); b=0xDC00+((c[i]-0x10000)&1023); } else a=c[i]; u[k++]=a; if(b>=0){ g[k]=0; u[k++]=b; } } g[k]=1;
  int one=seven?160:70,many=seven?153:67,st[MAXPARTS+1],np=0; st[0]=0;
  if(k<=one){ np=1; st[1]=k; } else while(st[np]<k){ if(np==MAXPARTS) return -1; int e=st[np]+many; if(e>k) e=k; while(!g[e]) e--; st[++np]=e; }
  for(int q=0;q<np;q++){ uint8_t *p=pdu[q]; memset(p,0,MAXPDU); int i=0; p[i++]=0; p[i++]=np>1?0x41:0x01; p[i++]=0; p[i++]=nd; p[i++]=plus?0x91:0x81;
    for(int j=0;j<nd;j+=2) p[i++]=(d[j]-'0')|((j+1<nd?d[j+1]-'0':15)<<4);
    p[i++]=0; p[i++]=seven?0:8; uint8_t *l=p+i++,*b=p+i; int h=0; if(np>1){ uint8_t x[6]={5,0,3,ref,np,q+1}; memcpy(b,x,6); h=6; }
    int m=st[q+1]-st[q]; if(seven){ int o=(h*8+6)/7; for(int j=0;j<m;j++){ int bit=(o+j)*7,v=u[st[q]+j]<<(bit%8); b[bit/8]|=v; b[bit/8+1]|=v>>8; } *l=o+m; i+=((o+m)*7+7)/8; }
    else { for(int j=0;j<m;j++){ b[h+2*j]=u[st[q]+j]>>8; b[h+2*j+1]=u[st[q]+j]; } *l=h+2*m; i+=h+2*m; } len[q]=i; }
  return np; }
static int unhex(const char *s,uint8_t *o,int max){ int n=0; for(;;){ int v=0; for(int k=0;k<2;k++){ char c=s[k]; int x=c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1; if(x<0) return k==0?n:-1; v=v<<4|x; } if(n>=max) return -1; o[n++]=v; s+=2; } }
// one line per message part: "in TIME HEX" or "out TIME NUMBER HEX-OF-TEXT". Returns 0 only when it is on disk.
static int save(const char *kind,const char *num,const uint8_t *d,int n){
  char line[6000]; int k=snprintf(line,sizeof line,"%s %ld %s%s",kind,(long)time(0),num,*num?" ":""); if(k<0||k+2*n+2>(int)sizeof line) return -1;
  for(int i=0;i<n;i++) k+=sprintf(line+k,"%02x",d[i]); line[k++]='\n';
  mkdir(STORE,0700); int fd=open(STORE "/messages",O_RDWR|O_APPEND|O_CREAT|O_CLOEXEC,0600); if(fd<0) return -1; flock(fd,LOCK_EX);
  off_t end=lseek(fd,0,SEEK_END); int bad=0; char last='\n';
  if(end>0&&pread(fd,&last,1,end-1)==1&&last!='\n') bad=write(fd,"\n",1)!=1;
  if(!bad) bad=write(fd,line,k)!=k; if(!bad) bad=fsync(fd)!=0; if(close(fd)) bad=1;
  int dd=open(STORE,O_RDONLY|O_DIRECTORY|O_CLOEXEC); if(dd>=0){ if(fsync(dd)) bad=1; close(dd); } return bad?-1:0; }
// ---- picture messages ----
static int mmsname(const char *n){ size_t k=strlen(n); return k>0&&k<40&&strspn(n,"0123456789abcdef-")==k; }
__attribute__((unused)) static int samenum(const char *a,const char *b){ char x[WHOLEN],y[WHOLEN]; const char *p=a+(*a=='+'),*q=b+(*b=='+'); size_t m=strlen(p),n=strlen(q);
  snprintf(x,sizeof x,"%s",m>=10&&strspn(p,"0123456789")==m?p+m-10:a); snprintf(y,sizeof y,"%s",n>=10&&strspn(q,"0123456789")==n?q+n-10:b); return !strcmp(x,y); }
// what altos-mms wrote: STORE/mms/NAME/meta (one "key value" per line) and STORE/mms/NAME/text
static int mmsload(const char *name,struct msg *m){ char p[200],l[600]; if(!mmsname(name)) return -1; snprintf(p,sizeof p,STORE "/mms/%s/meta",name); FILE *f=fopen(p,"re"); if(!f) return -1;
  char from[WHOLEN]="",subj[200]="",att[600]=""; int ak=0,photos=0,dir=-1; m->total=m->seq=1; snprintf(m->mms,sizeof m->mms,"%s",name);
  while(fgets(l,sizeof l,f)){ l[strcspn(l,"\n")]=0; char *v=strchr(l,' '); if(!v) continue; *v++=0; struct buf w={0,0,0};
    if(!strcmp(l,"dir")) dir=!strcmp(v,"in")?1:!strcmp(v,"out")?0:-1;
    else if(!strcmp(l,"who")){ w=(struct buf){m->who,0,WHOLEN}; m->who[0]=0; tou8(&w,(uint8_t*)v,strlen(v),106); }
    else if(!strcmp(l,"from")){ w=(struct buf){from,0,WHOLEN}; from[0]=0; tou8(&w,(uint8_t*)v,strlen(v),106); }
    else if(!strcmp(l,"subject")){ w=(struct buf){subj,0,sizeof subj}; subj[0]=0; tou8(&w,(uint8_t*)v,strlen(v),106); }
    else if(!strcmp(l,"part")){ char file[80],type[64]; long z; if(sscanf(v,"%79s %63s %ld",file,type,&z)!=3) continue;
      if(!strncmp(type,"image/",6)){ photos++; if(ak<500) ak+=snprintf(att+ak,sizeof att-ak,"\n[Photo, %ld KB]",(z+1023)/1024); }
      else if(strcmp(type,"text/plain")&&strcmp(type,"application/smil")&&ak<500){ char t[64]; struct buf tb={t,0,sizeof t}; t[0]=0; tou8(&tb,(uint8_t*)type,strlen(type),106); ak+=snprintf(att+ak,sizeof att-ak,"\n[Attachment %s, %ld KB]",t,(z+1023)/1024); } } }
  fclose(f); if(dir<0||!m->who[0]) return -1; m->in=dir; (void)photos;
  struct buf b={m->text,0,sizeof m->text-sizeof att}; m->text[0]=0;
  if(m->in&&strchr(m->who,',')&&from[0]){ for(char *c=from;*c;c++) put(&b,(uint8_t)*c); put(&b,':'); put(&b,'\n'); }
  if(subj[0]){ for(char *c=subj;*c;c++) put(&b,(uint8_t)*c); put(&b,'\n'); }
  snprintf(p,sizeof p,STORE "/mms/%s/text",name); f=fopen(p,"re"); if(f){ static char t[900]; int n=fread(t,1,sizeof t,f); fclose(f); tou8(&b,(uint8_t*)t,n,106); }
  while(b.n&&m->text[b.n-1]=='\n') m->text[--b.n]=0;
  snprintf(m->text+b.n,sizeof m->text-b.n,"%s",b.n?att:att+(*att=='\n')); m->ok=1; return 0; }
// the newest state altos-mms recorded for a message: 1 saved, 2 not yet (why in st), 0 nothing yet
static int mmsstate(const char *txid,char *st,int max){ FILE *f=fopen(STORE "/mms/index","re"); int r=0; char l[400]; st[0]=0; if(!f) return 0;
  while(fgets(l,sizeof l,f)){ l[strcspn(l,"\n")]=0; char *a=strchr(l,' '); if(!a) continue; *a++=0; if(strcmp(l,txid)) continue; char *b=strchr(a,' '); if(b) *b++=0;
    if(!strcmp(a,"done")||!strcmp(a,"acked")) r=1; else { r=2; struct buf w={st,0,max}; st[0]=0; tou8(&w,(uint8_t*)(b?b:a),strlen(b?b:a),106); } }
  fclose(f); return r; }
#define SAME(i,j) (a[i].in&&a[j].in&&a[i].total>1&&a[i].total==a[j].total&&a[i].ref==a[j].ref&&!strcmp(a[i].who,a[j].who)&&labs(a[i].t-a[j].t)<86400)
// a WAP push, all its parts joined: hidden once the picture message it announces is saved, otherwise a short note
static int pushview(struct msg *a,int n,int i,char *who,char *text,int tmax){ static uint8_t d[8*160]; int k=0;
  snprintf(who,WHOLEN,"%s",a[i].who);
  for(int q=1;q<=a[i].total;q++){ int hit=-1; if(a[i].total==1) hit=i; else for(int j=i;j<n;j++) if(SAME(i,j)&&a[j].seq==q){ hit=j; break; }
    if(hit<0||k+a[hit].binn>(int)sizeof d){ snprintf(text,tmax,"Picture message (part missing)"); return 0; } memcpy(d+k,a[hit].bin,a[hit].binn); k+=a[hit].binn; }
  const uint8_t *b; int bn; static struct mms m;
  if(wappush(d,k,&b,&bn)||mmsdecode(b,bn,&m)||m.type!=MMS_NOTIFICATION||!m.txid[0]){ snprintf(text,tmax,"[a service message that cannot be shown]"); return 0; }
  if(m.from[0]) snprintf(who,WHOLEN,"%s",m.from);
  char st[200]; int s=mmsstate(m.txid,st,sizeof st); if(s==1) return 1;
  char z[32]=""; if(m.size>0) snprintf(z,sizeof z," (%ld KB)",(m.size+1023)/1024);
  snprintf(text,tmax,"Picture message%s: %s",z,s==2?st:"waiting to download"); return 0; }
static int parse(char *l,struct msg *m){ memset(m,0,sizeof *m); uint8_t d[4000]; char *e; l[strcspn(l,"\n")]=0;
  if(!strncmp(l,"in ",3)){ strtol(l+3,&e,10); if(*e!=' ') return -1; int n=unhex(e+1,d,MAXPDU); return n<0?-1:decode(d,n,m); }
  if(!strncmp(l,"out ",4)){ m->t=strtol(l+4,&e,10); if(*e!=' ') return -1; char *h=strchr(++e,' '); if(!h) return -1; *h++=0; struct buf w={m->who,0,sizeof m->who}; for(char *c=e;*c;c++) put(&w,(uint8_t)*c); int n=unhex(h,d,sizeof d-1); if(n<0) return -1; d[n]=0; uint32_t c[1300]; int k=utf8((char*)d,c,1300); struct buf b={m->text,0,sizeof m->text}; for(int i=0;i<k;i++) put(&b,c[i]); m->total=m->seq=1; m->ok=1; return 0; }
  if(!strncmp(l,"mms ",4)){ m->t=strtol(l+4,&e,10); if(*e!=' ') return -1; return mmsload(e+1,m); }
  return -1; }
static int list(int want,FILE *o){ FILE *f=fopen(STORE "/messages","r"); if(!f){ fputs("no messages\n",o); return 0; }
  struct msg *a=0; int n=0,cap=0,bad=0; char *l=0; size_t z=0; char **raw=0;
  while(getline(&l,&z,f)>0){ char *copy=strdup(l); if(n==cap){ cap=cap?cap*2:64; a=realloc(a,cap*sizeof *a); raw=realloc(raw,cap*sizeof *raw); } if(!copy||!a||!raw) return 1;
    if(parse(l,&a[n])){ bad++; free(copy); continue; }
    // the network resends a message whose acknowledgement was lost
    int dup=0; char *pa=strchr(copy+3,' '); if(a[n].in) for(int i=n-1;i>=0&&i>n-200;i--) if(a[i].in&&pa&&strchr(raw[i]+3,' ')&&!strcmp(strchr(raw[i]+3,' '),pa)) dup=1;
    if(dup){ free(copy); continue; } raw[n++]=copy; }
  fclose(f); int *first=calloc(n+1,sizeof *first),k=0; if(!first) return 1;
  for(int i=0;i<n;i++){ int seen=0; for(int j=0;j<i;j++) if(SAME(i,j)) seen=1; if(!seen) first[k++]=i; }
  for(int x=k>want?k-want:0;x<k;x++){ int i=first[x]; time_t t=a[i].t; struct tm tm; char ts[32]=""; if(localtime_r(&t,&tm)){ char d[16]; int h=tm.tm_hour%12; strftime(d,sizeof d,"%b %d",&tm); snprintf(ts,sizeof ts,"%s %d:%02d %s",d,h?h:12,tm.tm_min%60,tm.tm_hour<12?"AM":"PM"); }
    if(a[i].push){ static char pw[WHOLEN],pt[1024]; if(pushview(a,n,i,pw,pt,sizeof pt)) continue; fprintf(o,"%s from %s\n  %s\n",ts,pw,pt); continue; }
    fprintf(o,"%s %s %s\n  ",ts,a[i].in?"from":"to",a[i].who);
    for(int q=1;q<=a[i].total;q++){ int hit=-1; if(a[i].total==1) hit=i; else for(int j=i;j<n;j++) if(SAME(i,j)&&a[j].seq==q){ hit=j; break; }
      if(hit<0) fputs("[part missing]",o); else for(char *c=a[hit].text;*c;c++){ fputc(*c,o); if(*c=='\n') fputs("  ",o); } } fputc('\n',o);
    if(a[i].mms[0]){ char p[200],l[600]; snprintf(p,sizeof p,STORE "/mms/%s/meta",a[i].mms); FILE *f=fopen(p,"re"); if(f){ while(fgets(l,sizeof l,f)){ char file[80],type[64]; if(sscanf(l,"part %79s %63s",file,type)==2&&strcmp(type,"application/smil")&&mmsname(a[i].mms)&&strspn(file,"0123456789abcdefghijklmnopqrstuvwxyz.")==strlen(file)) fprintf(o,"  file: " STORE "/mms/%s/%s\n",a[i].mms,file); } fclose(f); } } }
  if(!k) fputs("no messages\n",o);
  if(bad) fprintf(o,"(%d stored entries are not readable texts)\n",bad); return 0; }
// a text arrived and is saved: altos-texts refreshes the unread summary that altos-term turns into an alert.
// 0 when it did; otherwise the caller falls back to a note in tmux. Waits for it (it only reads the store).
__attribute__((unused)) static int tell(void){ posix_spawn_file_actions_t fa; pid_t p; int st=1; char *a[]={UNREADCMD,"--unread","new",0};
  if(access(UNREADCMD,X_OK)) return -1; posix_spawn_file_actions_init(&fa); posix_spawn_file_actions_addopen(&fa,0,"/dev/null",O_RDONLY,0);
  posix_spawn_file_actions_addopen(&fa,1,"/dev/null",O_WRONLY,0); posix_spawn_file_actions_adddup2(&fa,1,2);
  int bad=posix_spawn(&p,UNREADCMD,&fa,0,a,environ); posix_spawn_file_actions_destroy(&fa); if(bad) return -1;
  while(waitpid(p,&st,0)<0&&errno==EINTR); return WIFEXITED(st)&&!WEXITSTATUS(st)?0:-1; }
#ifndef TEST
struct sq { uint16_t fam; uint32_t node, port; };
static int s; static struct sq to; static uint16_t txn; static uint8_t rx[8192]; static int rn; static volatile sig_atomic_t quit_;
static uint8_t q[700]; static int qn;
static void tlv(uint8_t t,const void *d,int n){ q[qn]=t; q[qn+1]=n; q[qn+2]=n>>8; memcpy(q+qn+3,d,n); qn+=3+n; }
static uint8_t *get(uint8_t t,int *len){ int i=7; while(i+3<=rn){ int n=rx[i+1]|rx[i+2]<<8; if(i+3+n>rn) break; if(rx[i]==t){*len=n;return rx+i+3;} i+=3+n; } return 0; }
static void on(int x){ (void)x; quit_=1; }
static int post(uint16_t id){ uint8_t m[720]; txn++; m[0]=0;m[1]=txn;m[2]=txn>>8;m[3]=id;m[4]=id>>8;m[5]=qn;m[6]=qn>>8; memcpy(m+7,q,qn); int r=sendto(s,m,7+qn,0,(void*)&to,sizeof to); qn=0; return r<0?-1:0; }
// receive one packet that really came from the modem's messaging service
static int pkt(int ms){ struct pollfd p={s,POLLIN,0}; if(poll(&p,1,ms)<=0) return 0; struct sq f; socklen_t l=sizeof f; rn=recvfrom(s,rx,sizeof rx,0,(void*)&f,&l); if(rn<7||l<sizeof f||f.node!=to.node||f.port!=to.port) return 0; return 1; }
static int failed(void){ int n; uint8_t *r=get(2,&n); if(!r||n<4) return -1; return (r[0]|r[1]<<8)?(r[2]|r[3]<<8):0; }
static int reply(uint16_t id,int ms){ for(int i=0;i<ms/500&&!quit_;i++) if(pkt(500)&&rx[0]==2&&(rx[1]|rx[2]<<8)==txn&&(rx[3]|rx[4]<<8)==id) return failed(); return -2; }
static void note(const char *what){ char *a[]={"tmux","display-message","-d","8000",(char*)what,0}; pid_t p; if(!posix_spawnp(&p,"tmux",0,0,a,environ)) waitpid(p,0,0); }
// altos-mms downloads it in its own session; its output goes to the log
static void fetch(void){ posix_spawn_file_actions_t fa; posix_spawnattr_t at; pid_t p; char *a[]={MMSCMD,"fetch",0};
  if(access(MMSCMD,X_OK)) return; posix_spawn_file_actions_init(&fa); posix_spawnattr_init(&at); posix_spawnattr_setflags(&at,POSIX_SPAWN_SETSID);
  posix_spawn_file_actions_addopen(&fa,0,"/dev/null",O_RDONLY,0); posix_spawn_file_actions_addopen(&fa,1,"/var/log/altos-mms.log",O_WRONLY|O_APPEND|O_CREAT,0600); posix_spawn_file_actions_adddup2(&fa,1,2);
  if(posix_spawn(&p,MMSCMD,&fa,&at,a,environ)) puts("could not start altos-mms"); posix_spawn_file_actions_destroy(&fa); posix_spawnattr_destroy(&at); }
static int event(void){ int n; uint8_t *d=get(0x11,&n);
  if(!d){ if(get(0x10,&n)) puts("a message was stored on the SIM (class 2); not read"); return 0; }
  if(n<8) return 0;
  int len=d[6]|d[7]<<8; if(8+len>n) return 0; uint8_t tid[4]; memcpy(tid,d+1,4); int noack=d[0],fmt=d[5]; uint8_t pdu[MAXPDU]; int big=len>MAXPDU; if(!big) memcpy(pdu,d+8,len);
  uint8_t ims=0; int m; uint8_t *i=get(0x16,&m); if(i&&m>=1) ims=i[0];
  // anything not saved is left unacknowledged, so the network keeps it and tries again
  if(big||save("in","",pdu,len)){ puts("could not save a message; not acknowledged"); return 1; }
  printf("saved a message, format %d, %d bytes, ims %d\n",fmt,len,ims);
  if(!noack){ uint8_t a[6]; memcpy(a,tid,4); a[4]=1; a[5]=1; tlv(1,a,6); if(i) tlv(0x12,&ims,1); if(post(0x0037)) puts("acknowledge failed"); }
  struct msg x; int ok=fmt==6&&!decode(pdu,len,&x);
  if(ok&&x.push){ note("New picture message. Downloading it over mobile data"); fetch(); tell(); } else if((fmt!=6||ok)&&tell()) note("New text message. Type: sms");
  return 0; }
static int listen_(void){ uint8_t one=1; tlv(0x10,&one,1); if(post(1)||reply(1,10000)){ puts("could not turn on reports"); return 1; }
  uint8_t want=1; (void)want; puts("listening"); time_t last=time(0); int miss=0; struct timespec a; clock_gettime(CLOCK_MONOTONIC,&a); last=a.tv_sec;
  while(!quit_){ while(waitpid(-1,0,WNOHANG)>0){} if(pkt(30000)){ int id=rx[3]|rx[4]<<8; if(rx[0]==4&&id==1) event(); else if(rx[0]==2&&id==0x37){ int e=failed(); if(e) printf("acknowledge error %d\n",e); } else if(rx[0]==2&&id==0x33) miss=0; }
    // is the modem service still there?
    clock_gettime(CLOCK_MONOTONIC,&a); if(a.tv_sec-last>=300){ last=a.tv_sec; if(miss>=1){ puts("modem stopped answering"); return 1; } miss++; if(post(0x33)){ puts("modem service is gone"); return 1; } } }
  return 0; }
static int send_(const char *num){ static char txt[5300]; int n=fread(txt,1,sizeof txt-1,stdin); if(n>0&&txt[n-1]=='\n') n--; txt[n]=0;
  if((int)strlen(txt)!=n||n>2600){ puts("not sent: text too long or not text"); return 1; }
  static uint8_t pdu[MAXPARTS][MAXPDU]; int len[MAXPARTS]; uint8_t ref=time(0); int np=encode(num,txt,ref,pdu,len);
  if(np<0){ puts("not sent: bad number, empty text, or longer than 8 parts"); return 1; }
  for(int i=0;i<np;i++){ uint8_t b[MAXPDU+3]; b[0]=6; b[1]=len[i]; b[2]=len[i]>>8; memcpy(b+3,pdu[i],len[i]); tlv(1,b,3+len[i]);
    int e=post(0x20)?-1:reply(0x20,60000);
    if(e){ int m; uint8_t *c=get(0x11,&m); if(e==-2) printf("part %d of %d: no answer, it may or may not have been sent. Not retrying.\n",i+1,np); else { printf("part %d of %d not sent: modem error %d",i+1,np,e); if(c&&m>=2) printf(", network cause %d",c[0]|c[1]<<8); puts(""); } return 1; } }
  printf("sent (%d part%s)\n",np,np>1?"s":""); if(save("out",num,(uint8_t*)txt,n)) puts("warning: sent, but the copy could not be saved"); return 0; }
int main(int c,char **v){ setvbuf(stdout,0,_IOLBF,0); umask(077);
  if(c>=2&&!strcmp(v[1],"list")) return list(c>2?atoi(v[2]):20,stdout);
  if(c<3) return 2; struct sigaction sa; memset(&sa,0,sizeof sa); sa.sa_handler=on; sigaction(SIGTERM,&sa,0); sigaction(SIGINT,&sa,0); signal(SIGHUP,SIG_IGN);
  s=socket(42,SOCK_DGRAM|SOCK_CLOEXEC,0); if(s<0){ perror("qrtr"); return 1; } to.fam=42; to.node=0; to.port=atoi(v[2]);
  if(!strcmp(v[1],"listen")) return listen_(); if(!strcmp(v[1],"send")&&c==4) return send_(v[3]); return 2; }
#endif
