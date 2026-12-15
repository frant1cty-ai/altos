// altos-mms: picture and group messages (MMS).
//   altos-mms fetch                          download every announced message that is not saved yet, then tell the network
//   altos-mms send NUMBERS [-m TEXT|-m -] [PHOTO...]   NUMBERS: one number or several, separated by commas
// MMS travels as HTTP over mobile data (rmnet_data0, the carrier's proxy), never over Wi-Fi. It does nothing while roaming.
// A message is announced by a WAP push text, which altos-sms saves first; this program never acknowledges anything
// that is not on disk. All of a message's content is untrusted: mms.h bounds checks it and file names are made here.
// Settings: /etc/altos/mms.conf (see os/sms/mms.conf). Off switch: touch /etc/altos/mms-off. Log: /var/log/altos-mms.log
#define TEST
#include "altos-sms.c"
#undef TEST
#include <dirent.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <net/if.h>
#ifndef MMSCONF
#define MMSCONF "/etc/altos/mms.conf"
#endif
#ifndef MMSOFF
#define MMSOFF "/etc/altos/mms-off"
#endif
#ifndef CURL
#define CURL "/usr/bin/curl"
#endif
#ifndef SMSCMD
#define SMSCMD "/usr/bin/sms"
#endif
#ifndef RETRY
#define RETRY 30
#endif
#define MD STORE "/mms"
static char mmsc[400]="http://aws.telus.com/mms/wapenc",proxy[100]="74.49.0.18:80",iface[32]="rmnet_data0",self[WHOLEN]="",
  uaprof[300]="http://www.google.com/oha/rdf/ua-profile-kila.xml",agent[100]="Android-Mms/2.0";
static long maxget=2000000,maxsend=600000;
static int safe(const char *s,const char *ok){ return *s&&strspn(s,ok)==strlen(s); }
#define URLCH "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~:/?#[]@!$&'()*+,;=%"
static void config(void){ FILE *f=fopen(MMSCONF,"re"); char l[600]; if(!f) return;
  while(fgets(l,sizeof l,f)){ l[strcspn(l,"\r\n")]=0; if(l[0]=='#') continue; char *v=strchr(l,' '); if(!v) continue; *v++=0; v+=strspn(v," ");
    if(!strcmp(l,"mmsc")&&(!strncmp(v,"http://",7)||!strncmp(v,"https://",8))&&safe(v,URLCH)) snprintf(mmsc,sizeof mmsc,"%s",v);
    else if(!strcmp(l,"proxy")&&safe(v,"0123456789abcdefghijklmnopqrstuvwxyz.-:[]")) snprintf(proxy,sizeof proxy,"%s",v);
    else if(!strcmp(l,"iface")&&safe(v,"abcdefghijklmnopqrstuvwxyz0123456789_")) snprintf(iface,sizeof iface,"%s",v);
    else if(!strcmp(l,"self")&&safe(v,"+0123456789")) snprintf(self,sizeof self,"%s",v);
    else if(!strcmp(l,"uaprof")&&(!strcmp(v,"none")||(!strncmp(v,"http",4)&&safe(v,URLCH)))) snprintf(uaprof,sizeof uaprof,"%s",v);
    else if(!strcmp(l,"agent")&&safe(v,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._/ ")) snprintf(agent,sizeof agent,"%s",v);
    else if(!strcmp(l,"maxget")&&atol(v)>=10000&&atol(v)<=20000000) maxget=atol(v);
    else if(!strcmp(l,"maxsend")&&atol(v)>=10000&&atol(v)<=5000000) maxsend=atol(v); }
  fclose(f);
  if(!self[0]){ f=fopen(MD "/self","re"); if(f){ if(fgets(l,sizeof l,f)){ l[strcspn(l,"\n")]=0; if(safe(l,"+0123456789")&&strlen(l)<40) snprintf(self,sizeof self,"%.40s",l); } fclose(f); } } }
// ---- small file helpers: everything that matters is fsynced before it is relied on ----
static int writeall(int fd,const void *d,long n){ const char *p=d; while(n>0){ ssize_t w=write(fd,p,n); if(w<0&&errno==EINTR) continue; if(w<=0) return -1; p+=w; n-=w; } return 0; }
static int putfile(const char *path,const void *d,long n){ int fd=open(path,O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC|O_NOFOLLOW,0600); if(fd<0) return -1; int bad=writeall(fd,d,n)||fsync(fd); if(close(fd)) bad=1; return bad?-1:0; }
static void syncdir(const char *p){ int d=open(p,O_RDONLY|O_DIRECTORY|O_CLOEXEC); if(d>=0){ fsync(d); close(d); } }
static char *slurp(const char *path,long max,long *n){ int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW); struct stat st; *n=0; if(fd<0) return 0;
  if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size>max){ close(fd); return 0; } char *b=malloc(st.st_size+1); long k=0;
  while(b&&k<st.st_size){ ssize_t r=read(fd,b+k,st.st_size-k); if(r<0&&errno==EINTR) continue; if(r<=0) break; k+=r; } close(fd); if(!b) return 0; b[k]=0; *n=k; return b; }
// a line on the end of a file shared with altos-sms (same lock, same rules as save())
static int append(const char *path,const char *line){ int fd=open(path,O_RDWR|O_APPEND|O_CREAT|O_CLOEXEC,0600); if(fd<0) return -1; flock(fd,LOCK_EX);
  off_t end=lseek(fd,0,SEEK_END); char last='\n'; int bad=0; if(end>0&&pread(fd,&last,1,end-1)==1&&last!='\n') bad=writeall(fd,"\n",1);
  if(!bad) bad=writeall(fd,line,strlen(line)); if(!bad) bad=fsync(fd); if(close(fd)) bad=1; return bad?-1:0; }
static void state(const char *txid,const char *st){ char l[700]; snprintf(l,sizeof l,"%s %s\n",txid,st); for(char *c=l;c[1];c++) if(*c=='\n'||(uint8_t)*c<32) *c=' '; if(append(MD "/index",l)) puts("could not record the state"); }
// ---- programs ----
static int run(char *const a[],int quiet){ pid_t p; posix_spawn_file_actions_t fa; posix_spawn_file_actions_init(&fa); posix_spawn_file_actions_addopen(&fa,0,"/dev/null",O_RDONLY,0);
  if(quiet) posix_spawn_file_actions_addopen(&fa,1,"/dev/null",O_WRONLY,0);
  int e=posix_spawn(&p,a[0],&fa,0,a,environ); posix_spawn_file_actions_destroy(&fa); if(e) return -1; int st; while(waitpid(p,&st,0)<0) if(errno!=EINTR) return -1; return WIFEXITED(st)?WEXITSTATUS(st):-1; }
// registered on the home network, and the mobile data link has an address. 0 if MMS can go now, otherwise why not.
static const char *ready(void){ char *h[]={SMSCMD,"home",0}; if(run(h,1)) return "not on the home network (no MMS while roaming or without service)";
  if(!strcmp(iface,"none")) return 0; struct ifaddrs *ia,*i; int up=0; if(getifaddrs(&ia)) return "mobile data is off";
  for(i=ia;i;i=i->ifa_next) if(i->ifa_addr&&i->ifa_addr->sa_family==AF_INET&&!strcmp(i->ifa_name,iface)&&(i->ifa_flags&IFF_UP)) up=1; freeifaddrs(ia);
  return up?0:"mobile data is not connected"; }
// HTTP through curl: GET when body is 0, else POST of that file. Returns curl's exit code (0 is a 2xx answer).
static int http(const char *url,const char *body,const char *out,long max){ char *a[48]; int k=0; char mx[32],px[120],xp[340],ag[120];
  snprintf(mx,sizeof mx,"%ld",max); a[k++]=CURL; a[k++]="-q"; a[k++]="-sS"; a[k++]="--fail"; a[k++]="--proto"; a[k++]="=http,https"; a[k++]="--max-time"; a[k++]="180"; a[k++]="--connect-timeout"; a[k++]="30";
  a[k++]="--max-filesize"; a[k++]=mx; a[k++]="-H"; a[k++]="Accept: */*, application/vnd.wap.mms-message, application/vnd.wap.sic"; snprintf(ag,sizeof ag,"User-Agent: %s",agent); a[k++]="-H"; a[k++]=ag;
  if(strcmp(uaprof,"none")){ snprintf(xp,sizeof xp,"x-wap-profile: %s",uaprof); a[k++]="-H"; a[k++]=xp; }
  if(strcmp(iface,"none")){ a[k++]="--interface"; a[k++]=iface; }
  if(strcmp(proxy,"none")){ snprintf(px,sizeof px,"http://%s",proxy); a[k++]="--proxy"; a[k++]=px; } else { a[k++]="--noproxy"; a[k++]="*"; }
  char db[300]; if(body){ snprintf(db,sizeof db,"@%s",body); a[k++]="--data-binary"; a[k++]=db; a[k++]="-H"; a[k++]="Content-Type: application/vnd.wap.mms-message"; }
  a[k++]="-o"; a[k++]=(char*)out; a[k++]="--url"; a[k++]=(char*)url; a[k]=0; return run(a,0); }
// ---- numbers and who a conversation is with ----
// the same rule as the Texts app: the last 10 digits name a North American number
static void norm(const char *a,char *o){ const char *d=a+(*a=='+'); size_t n=strlen(d); snprintf(o,MMS_ADDR,"%s",n>=10&&strspn(d,"0123456789")==n?d+n-10:a); }
static int dialable(const char *w){ w+=(*w=='+'); size_t n=strlen(w); return n>=3&&n<=20&&strspn(w,"0123456789")==n; }
static int cmpa(const void *a,const void *b){ return strcmp(a,b); }
// everyone in the conversation except this phone, sorted, as "2505550123, 6045550188"
static void group(char all[][MMS_ADDR],int n,const char *fallback,char *who){ char v[MMS_MAXTO+1][MMS_ADDR]; int k=0;
  for(int i=0;i<n;i++){ if(!all[i][0]||(self[0]&&samenum(all[i],self))) continue; char x[MMS_ADDR]; norm(all[i],x); int dup=0; for(int j=0;j<k;j++) if(!strcmp(v[j],x)) dup=1; if(!dup&&k<MMS_MAXTO) strcpy(v[k++],x); }
  if(k==0){ snprintf(who,WHOLEN,"%s",fallback); return; }
  if(k==1){ for(int i=0;i<n;i++){ char x[MMS_ADDR]; norm(all[i],x); if(!strcmp(x,v[0])){ snprintf(who,WHOLEN,"%s",all[i]); return; } } }
  qsort(v,k,MMS_ADDR,cmpa); who[0]=0; for(int i=0;i<k&&strlen(who)+strlen(v[i])+3<WHOLEN;i++){ if(i) strcat(who,", "); strcat(who,v[i]); } }
static const char *fext(const char *t){ static const char *m[][2]={{"image/jpeg","jpg"},{"image/jpg","jpg"},{"image/png","png"},{"image/gif","gif"},{"image/webp","webp"},{"image/heic","heic"},{"image/bmp","bmp"},
  {"video/mp4","mp4"},{"video/3gpp","3gp"},{"audio/amr","amr"},{"audio/mp4","m4a"},{"audio/mpeg","mp3"},{"text/x-vcard","vcf"},{"text/vcard","vcf"},{0,0}};
  for(int i=0;m[i][0];i++) if(!strcmp(t,m[i][0])) return m[i][1]; return "bin"; }
static void newname(char *o){ static unsigned n; uint32_t r=0; int fd=open("/dev/urandom",O_RDONLY|O_CLOEXEC); if(fd>=0){ if(read(fd,&r,4)!=4) r=0; close(fd); } snprintf(o,40,"%lx-%x-%x",(long)time(0),(unsigned)getpid()^r,n++); }
static void metaline(FILE *f,const char *k,const char *v){ fprintf(f,"%s ",k); for(const char *c=v;*c;c++) fputc(*c=='\n'||*c=='\r'?' ':*c,f); fputc('\n',f); }
// a message, saved as STORE/mms/NAME/{meta,text,N.ext} and announced by an "mms" line in STORE/messages
struct keep { const char *type; const uint8_t *d; long n; };
static int store(int in,long t,const char *who,const char *from,char to[][MMS_ADDR],int nto,const char *subj,const char *txid,const char *text,const struct keep *p,int np,char *name){
  char tmp[200],fin[200],path[300]; newname(name); snprintf(tmp,sizeof tmp,MD "/.new-%s",name); snprintf(fin,sizeof fin,MD "/%s",name); if(mkdir(tmp,0700)) return -1;
  snprintf(path,sizeof path,"%s/meta.new",tmp); int fd=open(path,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600); FILE *f=fd<0?0:fdopen(fd,"w"); if(!f) return -1;
  metaline(f,"dir",in?"in":"out"); metaline(f,"who",who); if(from) metaline(f,"from",from); for(int i=0;i<nto;i++) metaline(f,"to",to[i]); if(subj&&*subj) metaline(f,"subject",subj); if(txid) metaline(f,"txid",txid);
  int bad=0; for(int i=0;i<np&&!bad;i++){ char pn[300]; snprintf(pn,sizeof pn,"%s/%d.%s",tmp,i+1,fext(p[i].type)); bad=putfile(pn,p[i].d,p[i].n); fprintf(f,"part %d.%s %s %ld\n",i+1,fext(p[i].type),p[i].type,p[i].n); }
  if(fflush(f)||fsync(fileno(f))) bad=1; if(fclose(f)) bad=1; if(!bad&&text&&*text){ snprintf(path,sizeof path,"%s/text",tmp); bad=putfile(path,text,strlen(text)); }
  char mp[300]; snprintf(mp,sizeof mp,"%s/meta",tmp); snprintf(path,sizeof path,"%s/meta.new",tmp); if(!bad) bad=rename(path,mp); syncdir(tmp);
  if(bad||rename(tmp,fin)){ puts("could not save the message"); return -1; } syncdir(MD);
  char l[200]; snprintf(l,sizeof l,"mms %ld %s\n",t,name); return append(STORE "/messages",l); }
// ---- receiving ----
struct pend { char txid[MMS_TXID],loc[512],from[MMS_ADDR]; long expiry,t; int exprel; };
static int pending(struct pend **out){ FILE *f=fopen(STORE "/messages","re"); *out=0; if(!f) return 0; flock(fileno(f),LOCK_SH);
  struct msg *a=0; int n=0,cap=0,np=0; char *l=0; size_t z=0;
  while(getline(&l,&z,f)>0){ if(strncmp(l,"in ",3)) continue; if(n==cap){ cap=cap?cap*2:64; a=realloc(a,cap*sizeof *a); if(!a) exit(1); } if(!parse(l,&a[n])&&a[n].push) n++; }
  free(l); fclose(f); struct pend *p=calloc(n+1,sizeof *p); if(!p) exit(1);
  for(int i=0;i<n;i++){ int seen=0; for(int j=0;j<i;j++) if(SAME(i,j)) seen=1; if(seen) continue;
    static uint8_t d[8*160]; int k=0,ok=1; for(int q=1;q<=a[i].total&&ok;q++){ int hit=-1; if(a[i].total==1) hit=i; else for(int j=i;j<n;j++) if(SAME(i,j)&&a[j].seq==q){ hit=j; break; } if(hit<0||k+a[hit].binn>(int)sizeof d) ok=0; else { memcpy(d+k,a[hit].bin,a[hit].binn); k+=a[hit].binn; } }
    const uint8_t *b; int bn; static struct mms m; if(!ok||wappush(d,k,&b,&bn)||mmsdecode(b,bn,&m)||m.type!=MMS_NOTIFICATION||!m.txid[0]||!m.loc[0]) continue;
    if(strncmp(m.loc,"http://",7)&&strncmp(m.loc,"https://",8)) continue;
    int dup=0; for(int j=0;j<np;j++) if(!strcmp(p[j].txid,m.txid)) dup=1; if(dup) continue;
    struct pend *e=&p[np++]; snprintf(e->txid,sizeof e->txid,"%s",m.txid); snprintf(e->loc,sizeof e->loc,"%s",m.loc); snprintf(e->from,sizeof e->from,"%s",m.from); e->expiry=m.expiry; e->exprel=m.exprel; e->t=a[i].t; }
  free(a); *out=p; return np; }
// the index keeps the newest state of every message: done NAME, acked NAME, fail REASON, expired
static int known(const char *txid,char *name){ FILE *f=fopen(MD "/index","re"); int r=0; char l[700]; name[0]=0; if(!f) return 0;
  while(fgets(l,sizeof l,f)){ l[strcspn(l,"\n")]=0; char *s=strchr(l,' '); if(!s) continue; *s++=0; if(strcmp(l,txid)) continue; char *v=strchr(s,' '); if(v) *v++=0;
    r=!strcmp(s,"acked")?2:!strcmp(s,"done")?1:!strcmp(s,"expired")?3:0; if(r==1||r==2) snprintf(name,40,"%s",v?v:""); } fclose(f); return r; }
static int ack(const char *txid,const char *name){ uint8_t o[300]; int n=notifyresp(o,sizeof o,txid,0x81); if(n<0) return -1;
  if(putfile(MD "/.resp",o,n)) return -1; int e=http(mmsc,MD "/.resp",MD "/.ackout",100000); if(e){ printf("telling the network failed (curl %d); will try again\n",e); return -1; }
  char st[100]; snprintf(st,sizeof st,"acked %s",name); state(txid,st); return 0; }
// 0 saved, 1 try again later, 2 give up on this one
static int get(struct pend *e){ printf("%ld downloading %s\n",(long)time(0),e->txid);
  int c=http(e->loc,0,MD "/.dl",maxget); if(c){ char st[120]; snprintf(st,sizeof st,"fail could not download it yet (curl %d)",c); state(e->txid,st); printf("download failed: curl %d\n",c); return c==63?2:1; }
  long n; uint8_t *d=(uint8_t*)slurp(MD "/.dl",maxget,&n); if(!d){ state(e->txid,"fail the download was empty or too big"); return 1; }
  static struct mms m; if(mmsdecode(d,n,&m)||m.type!=MMS_RETRIEVE_CONF){ printf("not a readable message (type 0x%x, %ld bytes)\n",m.type,n); free(d); state(e->txid,"fail the network sent something unreadable"); return 2; }
  // people: the sender plus everyone it went to. With one recipient, that recipient is this phone.
  if(!self[0]&&m.nto==1&&dialable(m.to[0]+(m.to[0][0]=='+'))){ snprintf(self,sizeof self,"%s",m.to[0]); char s[WHOLEN+2]; snprintf(s,sizeof s,"%s\n",self); putfile(MD "/self",s,strlen(s)); }
  char all[MMS_MAXTO+1][MMS_ADDR]; int na=0; char from[MMS_ADDR]; snprintf(from,sizeof from,"%s",m.from[0]?m.from:e->from); if(from[0]) strcpy(all[na++],from); for(int i=0;i<m.nto;i++) strcpy(all[na++],m.to[i]);
  char who[WHOLEN]; group(all,na,from[0]?from:"unknown",who);
  static char text[8000]; struct buf tb={text,0,sizeof text}; text[0]=0; struct keep k[MMS_MAXPARTS]; int nk=0;
  for(int i=0;i<m.nparts;i++){ struct mmspart *p=&m.part[i]; if(!strcmp(p->type,"application/smil")) continue;
    if(!strcmp(p->type,"text/plain")){ if(tb.n) put(&tb,'\n'); tou8(&tb,p->d,p->n,p->cs?p->cs:106); continue; }
    k[nk++]=(struct keep){p->type,p->d,p->n}; }
  long t=m.date>1000000000L&&labs(m.date-time(0))<366L*86400?m.date:time(0); char name[40];
  if(store(1,t,who,from,m.to,m.nto,m.subject,e->txid,text,k,nk,name)){ free(d); state(e->txid,"fail could not save it on the phone"); return 1; }
  free(d); char st[100]; snprintf(st,sizeof st,"done %s",name); state(e->txid,st); printf("saved %s: %d attachment%s, %d bytes of text\n",name,nk,nk==1?"":"s",tb.n);
  char *a[]={"/usr/bin/tmux","display-message","-d","8000","New picture message. Open Texts to see it",0}; if(tell()&&!access(a[0],X_OK)) run(a,1);
  ack(e->txid,name); return 0; }
static char gu[64][MMS_TXID]; static int ngu; // given up on in this run: tried again only at the next start
static int fetch(void){ mkdir(STORE,0700); mkdir(MD,0700); int lk=open(MD "/.lock",O_RDWR|O_CREAT|O_CLOEXEC,0600); if(lk<0||flock(lk,LOCK_EX)) return 1;
  if(!access(MMSOFF,F_OK)){ puts("off (" MMSOFF ")"); return 0; }
  for(int round=0,wait=RETRY;round<5;round++,wait*=2){ struct pend *p; int n=pending(&p),later=0;
    for(int i=0;i<n;i++){ char name[40]; int s=known(p[i].txid,name); if(s==2||s==3) continue; int skip=0; for(int j=0;j<ngu;j++) if(!strcmp(gu[j],p[i].txid)) skip=1; if(skip) continue;
      long exp=p[i].exprel?p[i].t+p[i].expiry:p[i].expiry; if(p[i].expiry>0&&exp<time(0)){ state(p[i].txid,"expired the network no longer has it"); continue; }
      const char *why=ready(); if(why){ char st[200]; snprintf(st,sizeof st,"wait %s",why); if(s!=1) state(p[i].txid,st); printf("waiting: %s\n",why); free(p); return 0; }
      if(s==1){ if(ack(p[i].txid,name)) later=1; continue; }
      int r=get(&p[i]); if(r==1) later=1; else if(r==2&&ngu<64) snprintf(gu[ngu++],MMS_TXID,"%s",p[i].txid); }
    free(p); if(!later) return 0; printf("trying again in %d s\n",wait); sleep(wait); }
  return 0; }
// ---- sending ----
static struct keep k[MMS_MAXPARTS]; static int nk; // photos being sent, freed by main
static int sendmms(int c,char **v){ char to[MMS_MAXTO][MMS_ADDR]; int nto=0; const char *text=0; static char tbuf[6000]; long total=0;
  char nums[WHOLEN*2]; snprintf(nums,sizeof nums,"%s",v[0]); for(char *s=strtok(nums,", ");s;s=strtok(0,", ")){ if(!dialable(s)||strlen(s)>=MMS_ADDR){ puts("not sent: bad number"); return 1; } if(nto==10){ puts("not sent: at most 10 people"); return 1; } int dup=0; for(int i=0;i<nto;i++) if(samenum(to[i],s)) dup=1; if(!dup) strcpy(to[nto++],s); }
  if(!nto){ puts("not sent: no number"); return 1; }
  for(int i=1;i<c;i++){ if(!strcmp(v[i],"-m")&&i+1<c){ text=v[++i]; if(!strcmp(text,"-")){ int n=fread(tbuf,1,sizeof tbuf-1,stdin); if(n>0&&tbuf[n-1]=='\n') n--; tbuf[n<0?0:n]=0; if((int)strlen(tbuf)!=n){ puts("not sent: not text"); return 1; } text=tbuf; } continue; }
    long n; uint8_t *d=(uint8_t*)slurp(v[i],maxsend,&n); if(!d){ printf("not sent: cannot read %s, or it is bigger than %ld KB\n",v[i],maxsend/1024); return 1; }
    const char *t=n>3&&d[0]==0xFF&&d[1]==0xD8&&d[2]==0xFF?"image/jpeg":n>8&&!memcmp(d,"\x89PNG\r\n\x1a\n",8)?"image/png":n>6&&!memcmp(d,"GIF8",4)?"image/gif":0;
    if(!t){ printf("not sent: %s is not a JPEG, PNG or GIF photo\n",v[i]); return 1; } if(nk==8){ puts("not sent: at most 8 photos"); return 1; } total+=n; k[nk++]=(struct keep){t,d,n}; }
  uint32_t cp[6000]; if(text&&*text&&utf8(text,cp,6000)<0){ puts("not sent: the text is not UTF-8"); return 1; }
  if(!nk&&!(text&&*text)){ puts("not sent: nothing to send"); return 1; }
  if(total+(long)(text?strlen(text):0)>maxsend){ printf("not sent: bigger than %ld KB in all\n",maxsend/1024); return 1; }
  if(!access(MMSOFF,F_OK)){ puts("not sent: picture messages are off (" MMSOFF ")"); return 1; }
  const char *why=ready(); if(why){ printf("not sent: %s\n",why); return 1; }
  struct mmsout o[MMS_MAXPARTS+1]; int no=0; char names[MMS_MAXPARTS][24];
  for(int i=0;i<nk;i++){ snprintf(names[i],24,"image%d.%s",i+1,fext(k[i].type)); o[no++]=(struct mmsout){k[i].type,names[i],k[i].d,(int)k[i].n}; }
  if(text&&*text) o[no++]=(struct mmsout){"text/plain","text1.txt",(const uint8_t*)text,(int)strlen(text)};
  char txid[40]; newname(txid); for(char *x=txid;*x;x++) if(*x=='-') *x='T'; long cap=total+20000+(text?strlen(text):0); uint8_t *pdu=malloc(cap); int n=pdu?sendreq(pdu,cap,txid,to,nto,o,no):-1;
  mkdir(STORE,0700); mkdir(MD,0700); if(n<0||putfile(MD "/.send",pdu,n)){ free(pdu); puts("not sent: could not build the message"); return 1; } free(pdu);
  int e=http(mmsc,MD "/.send",MD "/.sendout",100000);
  if(e){ if(e==28||e==52||e==55||e==56) puts("no answer from the picture message server: it may or may not have been sent. Not retrying."); else printf("not sent: could not reach the picture message server (curl %d)\n",e); return 1; }
  long rn; uint8_t *r=(uint8_t*)slurp(MD "/.sendout",100000,&rn); static struct mms m; if(!r||mmsdecode(r,rn,&m)||m.type!=MMS_SEND_CONF){ puts("no readable answer from the network: it may or may not have been sent. Not retrying."); free(r); return 1; } free(r);
  if(m.status!=0x80){ printf("not sent: the network refused it (status 0x%02x)\n",m.status); return 1; }
  char who[WHOLEN]; group(to,nto,to[0],who); char name[40]; static char tx[6000]; struct buf tb={tx,0,sizeof tx}; tx[0]=0; if(text) tou8(&tb,(const uint8_t*)text,strlen(text),106);
  printf("sent (picture message to %d %s)\n",nto,nto==1?"person":"people");
  if(store(0,time(0),who,0,to,nto,0,0,tx,k,nk,name)) puts("warning: sent, but the copy could not be saved"); return 0; }
int main(int c,char **v){ setvbuf(stdout,0,_IOLBF,0); umask(077); signal(SIGPIPE,SIG_IGN); config();
  if(c==2&&!strcmp(v[1],"fetch")) return fetch();
  if(c>=3&&!strcmp(v[1],"send")){ int r=sendmms(c-2,v+2); for(int i=0;i<nk;i++) free((void*)k[i].d); return r; }
  puts("use: altos-mms fetch | altos-mms send NUMBER[,NUMBER...] [-m TEXT|-m -] [PHOTO...]"); return 2; }
