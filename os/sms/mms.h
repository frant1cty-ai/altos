// mms.h: MMS messages (OMA MMS 1.2 encapsulation over WSP), decode and encode. No I/O here.
// Included by altos-sms.c after put(), textu() and struct buf. Everything decoded comes from outside: every read is
// bounds checked through struct rd, and text only leaves through put(), which drops terminal controls.
#define MMS_TXID 100
#define MMS_ADDR 64
#define MMS_MAXTO 20
#define MMS_MAXPARTS 24
// message types (X-Mms-Message-Type)
#define MMS_SEND_REQ 0x80
#define MMS_SEND_CONF 0x81
#define MMS_NOTIFICATION 0x82
#define MMS_NOTIFYRESP 0x83
#define MMS_RETRIEVE_CONF 0x84
#define MMS_PUSH_PORT 2948
struct rd { const uint8_t *p; int n,i,bad; };
static int rb(struct rd *r){ if(r->i<0||r->i>=r->n){ r->bad=1; return -1; } return r->p[r->i++]; }
static int pk(struct rd *r){ if(r->i<0||r->i>=r->n){ r->bad=1; return -1; } return r->p[r->i]; }
static void skip(struct rd *r,long k){ if(k<0||k>r->n-r->i){ r->bad=1; r->i=r->n; } else r->i+=k; }
static uint32_t uvar(struct rd *r){ uint32_t v=0; for(int k=0;k<5;k++){ int b=rb(r); if(b<0) return 0; v=v<<7|(b&127); if(!(b&128)) return v>0x7FFFFFF?(r->bad=1,0):v; } r->bad=1; return 0; }
static int vlen(struct rd *r){ int b=rb(r); if(b<0) return 0; if(b<=30) return b; if(b==31) return uvar(r); r->bad=1; return 0; }
// Text-string: raw bytes up to the NUL, at most max-1 kept. Returns how many were kept.
static int rtext(struct rd *r,char *o,int max){ int k=0; if(pk(r)==0x7F) r->i++; for(;;){ int b=rb(r); if(b<0){ if(max) o[k<max?k:max-1]=0; return k; } if(!b) break; if(k<max-1) o[k++]=b; } if(max) o[k]=0; return k; }
static long longint(struct rd *r){ int l=rb(r); if(l<0) return 0; if(l&0x80) return l&0x7F; if(l<1||l>8){ r->bad=1; return 0; } unsigned long v=0; for(int k=0;k<l;k++){ int b=rb(r); if(b<0) return 0; if(v>>55) r->bad=1; v=v<<8|b; } return r->bad?0:(long)(v&0x7FFFFFFFFFFFFFFFUL); }
static void skipval(struct rd *r){ int b=pk(r); if(b<0) return; if(b<=30){ r->i++; skip(r,b); } else if(b==31){ r->i++; skip(r,uvar(r)); } else if(b<128){ char t[1]; rtext(r,t,0); } else r->i++; }
// UTF-8 (or another charset) bytes to safe UTF-8
static void tou8(struct buf *b,const uint8_t *s,int n,int cs){
  if(cs==1000||cs==1015||cs==1013){ int le=0; if(n>=2&&s[0]==0xFF&&s[1]==0xFE){ le=1; s+=2; n-=2; } else if(n>=2&&s[0]==0xFE&&s[1]==0xFF){ s+=2; n-=2; }
    if(!le){ textu(b,s,n); return; } for(int i=0;i+1<n;i+=2) put(b,s[i]|s[i+1]<<8); return; }
  if(cs==4){ for(int i=0;i<n;i++) put(b,s[i]); return; }
  for(int i=0;i<n;){ uint32_t c=s[i]; int k=c<0x80?0:(c&0xE0)==0xC0?1:(c&0xF0)==0xE0?2:(c&0xF8)==0xF0?3:-1;
    if(!k){ put(b,c); i++; continue; }
    if(k<0||i+k>=n){ put(b,'?'); i++; continue; }
    int ok=1; uint32_t v=c&(0x3F>>k); for(int q=1;q<=k;q++){ if((s[i+q]&0xC0)!=0x80){ ok=0; break; } v=v<<6|(s[i+q]&63); }
    if(!ok||(k==1&&v<0x80)||(k==2&&v<0x800)||(k==3&&v<0x10000)){ put(b,'?'); i++; continue; } put(b,v); i+=k+1; } }
// Encoded-string-value into safe UTF-8
static void encstr(struct rd *r,char *o,int max){ struct buf b={o,0,max}; o[0]=0; int x=pk(r); if(x<0) return;
  static char raw[1200]; int cs=106,n;
  if(x<=31){ int l=vlen(r),end=r->i+l; if(r->bad||l<1||end>r->n){ r->bad=1; return; } int c=pk(r); if(c&0x80){ cs=c&0x7F; r->i++; } else { struct rd s={r->p,end,r->i,0}; cs=(int)longint(&s); r->i=s.i; if(s.bad){ r->bad=1; return; } }
    if(r->i<end&&r->p[r->i]==0x7F) r->i++; n=end-r->i; if(n>0&&r->p[end-1]==0) n--; if(n<0) n=0; if(n>(int)sizeof raw) n=sizeof raw; memcpy(raw,r->p+r->i,n); r->i=end; }
  else n=rtext(r,raw,sizeof raw);
  tou8(&b,(const uint8_t*)raw,n,cs); }
// an address as it is written in MMS: "+12505550123/TYPE=PLMN" becomes "+12505550123"
static void addr(const char *s,char *o){ struct buf b={o,0,MMS_ADDR}; o[0]=0; const char *e=strstr(s,"/TYPE="); if(!e) e=strstr(s,"/type="); int n=e?(int)(e-s):(int)strlen(s);
  for(int i=0;i<n;i++){ uint8_t c=s[i]; if(c=='\n'||c==' '||c==',') continue; put(&b,c); } }
static const char *wellknown(int c){ switch(c){ case 0x01: return "text/*"; case 0x02: return "text/html"; case 0x03: return "text/plain"; case 0x07: return "text/x-vcard";
  case 0x0C: return "multipart/mixed"; case 0x0F: return "multipart/alternative"; case 0x1C: return "image/*"; case 0x1D: return "image/gif"; case 0x1E: return "image/jpeg"; case 0x1F: return "image/tiff";
  case 0x20: return "image/png"; case 0x21: return "image/vnd.wap.wbmp"; case 0x23: return "application/vnd.wap.multipart.mixed"; case 0x26: return "application/vnd.wap.multipart.alternative";
  case 0x2E: return "application/vnd.wap.sic"; case 0x30: return "application/vnd.wap.slc"; case 0x33: return "application/vnd.wap.multipart.related"; case 0x3E: return "application/vnd.wap.mms-message"; }
  return "application/octet-stream"; }
// Content-type value: media type (lower case, only [a-z0-9.+/-]) and the charset parameter if there is one
static void ctype(struct rd *r,char *o,int max,int *cs,char *name,int nmax){ char t[100]; int b=pk(r),end=-1; o[0]=0; *cs=0; if(name&&nmax) name[0]=0; if(b<0) return;
  if(b<=31){ int l=vlen(r); end=r->i+l; if(r->bad||end>r->n){ r->bad=1; return; } b=pk(r); }
  if(b>=0x80){ r->i++; snprintf(t,sizeof t,"%s",wellknown(b&0x7F)); } else if(b>=0x20){ rtext(r,t,sizeof t); } else { struct rd s={r->p,end<0?r->n:end,r->i,0}; long c=longint(&s); r->i=s.i; snprintf(t,sizeof t,"%s",wellknown(c>0&&c<128?(int)c:0)); }
  int k=0; for(char *c=t;*c&&k<max-1;c++){ char x=*c>='A'&&*c<='Z'?*c+32:*c; if((x>='a'&&x<='z')||(x>='0'&&x<='9')||strchr(".+/-",x)) o[k++]=x; } o[k]=0;
  if(end<0) return;
  while(r->i<end&&!r->bad){ int p=pk(r); struct rd s={r->p,end,r->i,0};
    if(p>=0x80){ s.i++; int code=p&0x7F; if(code==0x01){ int c=pk(&s); if(c>=0x80){ *cs=c&0x7F; s.i++; } else *cs=(int)longint(&s); }
      else if((code==0x05||code==0x17)&&name&&nmax){ char raw[200]; rtext(&s,raw,sizeof raw); struct buf w={name,0,nmax}; tou8(&w,(uint8_t*)raw,strlen(raw),106); } else skipval(&s); }
    else { char tok[40]; rtext(&s,tok,sizeof tok); if(!strcasecmp(tok,"charset")&&pk(&s)>=0x20&&pk(&s)<0x80){ char v[40]; rtext(&s,v,sizeof v); *cs=!strcasecmp(v,"utf-8")?106:!strcasecmp(v,"us-ascii")?3:0; } else skipval(&s); }
    if(s.bad||s.i<=r->i){ r->bad=1; break; } r->i=s.i; }
  r->i=end; }
struct mmspart { char type[64],name[80]; int cs; const uint8_t *d; int n; };
struct mms { int type,version,status,nto,nparts,bad; long size,expiry,date; int exprel;
  char txid[MMS_TXID],loc[512],msgid[MMS_TXID],from[MMS_ADDR],subject[200],ctype[64],to[MMS_MAXTO][MMS_ADDR]; struct mmspart part[MMS_MAXPARTS]; };
static void mmsbody(struct rd *r,struct mms *m){ m->nparts=0; uint32_t n=uvar(r); if(r->bad) return; if(n>200){ r->bad=1; return; }
  for(uint32_t k=0;k<n&&!r->bad;k++){ uint32_t hl=uvar(r),dl=uvar(r); if(r->bad) return; long hs=r->i; if((long)hl>r->n-hs||(long)dl>r->n-hs-(long)hl){ r->bad=1; return; }
    struct mmspart p; memset(&p,0,sizeof p); struct rd h={r->p,(int)(hs+hl),r->i,0}; ctype(&h,p.type,sizeof p.type,&p.cs,p.name,sizeof p.name);
    while(!h.bad&&h.i<h.n){ int f=rb(&h); if(f==0x8E||f==0xC0){ char raw[200]; rtext(&h,raw,sizeof raw); if(f==0x8E||!p.name[0]){ struct buf w={p.name,0,sizeof p.name}; p.name[0]=0; tou8(&w,(uint8_t*)raw,strlen(raw),106); } }
      else if(f>=0x80) skipval(&h); else { h.i--; char t[1]; rtext(&h,t,0); skipval(&h); } }
    p.d=r->p+hs+hl; p.n=dl; r->i=hs+hl+dl; if(m->nparts<MMS_MAXPARTS) m->part[m->nparts++]=p; } }
// One MMS PDU (headers, then the body if it has one). 0 if it was read through without a fault.
static int mmsdecode(const uint8_t *d,int n,struct mms *m){ memset(m,0,sizeof *m); struct rd r={d,n,0,0}; int first=1;
  while(r.i<r.n&&!r.bad){ int f=rb(&r);
    if(first&&f!=0x8C){ m->bad=1; return -1; } first=0;
    if(f<0x80){ r.i--; char t[1]; rtext(&r,t,0); skipval(&r); continue; }
    switch(f&0x7F){
      case 0x0C: m->type=rb(&r); break;
      case 0x18: { char raw[MMS_TXID]; rtext(&r,raw,sizeof raw); struct buf b={m->txid,0,sizeof m->txid}; for(char *c=raw;*c;c++) put(&b,(uint8_t)*c>' '&&(uint8_t)*c<0x7F?(uint8_t)*c:'_'); } break;
      case 0x0B: { char raw[MMS_TXID]; rtext(&r,raw,sizeof raw); struct buf b={m->msgid,0,sizeof m->msgid}; for(char *c=raw;*c;c++) put(&b,(uint8_t)*c>' '&&(uint8_t)*c<0x7F?(uint8_t)*c:'_'); } break;
      case 0x0D: m->version=rb(&r); break;
      case 0x03: { char raw[512]; int k=rtext(&r,raw,sizeof raw); int ok=k>0; for(int i=0;i<k;i++) if((uint8_t)raw[i]<=' '||(uint8_t)raw[i]>=0x7F) ok=0; if(ok) memcpy(m->loc,raw,k+1); } break;
      case 0x09: { int l=vlen(&r),end=r.i+l; if(r.bad||end>r.n){ r.bad=1; break; } if(l>=1&&pk(&r)==0x80){ r.i++; struct rd s={d,end,r.i,0}; char a[MMS_ADDR*2]; encstr(&s,a,sizeof a); addr(a,m->from); } r.i=end; } break;
      case 0x17: case 0x02: { char a[MMS_ADDR*2],o[MMS_ADDR]; encstr(&r,a,sizeof a); addr(a,o); if(o[0]&&m->nto<MMS_MAXTO) strcpy(m->to[m->nto++],o); } break;
      case 0x16: encstr(&r,m->subject,sizeof m->subject); break;
      case 0x05: m->date=longint(&r); break;
      case 0x0E: m->size=longint(&r); break;
      case 0x08: { int l=vlen(&r),end=r.i+l; if(r.bad||end>r.n){ r.bad=1; break; } int t=rb(&r); struct rd s={d,end,r.i,0}; m->expiry=longint(&s); m->exprel=t==0x81; r.i=end; } break;
      case 0x12: case 0x15: m->status=rb(&r); break;
      case 0x04: { int cs; ctype(&r,m->ctype,sizeof m->ctype,&cs,0,0); if(r.bad) break;
        if(strstr(m->ctype,"multipart")) mmsbody(&r,m);
        else if(m->nparts<MMS_MAXPARTS){ struct mmspart *p=&m->part[m->nparts++]; memset(p,0,sizeof *p); snprintf(p->type,sizeof p->type,"%s",m->ctype); p->cs=cs; p->d=d+r.i; p->n=r.n-r.i; }
        r.i=r.n; } break;
      default: skipval(&r); } }
  m->bad=r.bad; return r.bad?-1:0; }
// A WAP push (WSP connectionless: TID, type, headers). Points *body at the MMS PDU when the push holds one.
static int wappush(const uint8_t *d,int n,const uint8_t **body,int *bn){ struct rd r={d,n,0,0}; rb(&r); int t=rb(&r); if(r.bad||(t!=6&&t!=7)) return -1;
  uint32_t hl=uvar(&r); if(r.bad||(long)hl>r.n-r.i) return -1; int end=r.i+hl; struct rd h={d,end,r.i,0}; char ct[64]; int cs; ctype(&h,ct,sizeof ct,&cs,0,0);
  if(h.bad||strcmp(ct,"application/vnd.wap.mms-message")) return -1; *body=d+end; *bn=n-end; return 0; }
// ---- encoding ----
struct wb { uint8_t *p; int n,cap,bad; };
static void wbyte(struct wb *w,int b){ if(w->n>=w->cap){ w->bad=1; return; } w->p[w->n++]=b; }
static void wbytes(struct wb *w,const void *s,int n){ if(n<0||n>w->cap-w->n){ w->bad=1; return; } memcpy(w->p+w->n,s,n); w->n+=n; }
static void wtext(struct wb *w,const char *s){ if((uint8_t)*s>=0x80) wbyte(w,0x7F); wbytes(w,s,strlen(s)+1); }
static void wuvar(struct wb *w,uint32_t v){ uint8_t t[5]; int k=0; do { t[k++]=v&127; v>>=7; } while(v&&k<5); while(k--) wbyte(w,t[k]|(k?128:0)); }
static void wvlen(struct wb *w,uint32_t l){ if(l<=30) wbyte(w,l); else { wbyte(w,31); wuvar(w,l); } }
static void wtxid(struct wb *w,int type,const char *txid){ wbyte(w,0x8C); wbyte(w,type); wbyte(w,0x98); wtext(w,txid); wbyte(w,0x8D); wbyte(w,0x92); }
// M-NotifyResp.ind: tells the network we have the message (status 0x81 retrieved, 0x83 rejected, 0x86 deferred)
__attribute__((unused)) static int notifyresp(uint8_t *o,int cap,const char *txid,int status){ struct wb w={o,0,cap,0}; wtxid(&w,MMS_NOTIFYRESP,txid); wbyte(&w,0x95); wbyte(&w,status); wbyte(&w,0x91); wbyte(&w,0x81); return w.bad?-1:w.n; }
struct mmsout { const char *type,*name; const uint8_t *d; int n; };
// M-Send.req, multipart/related with a small SMIL layout first, like phones send. to[] are numbers.
__attribute__((unused)) static int sendreq(uint8_t *o,int cap,const char *txid,char to[][MMS_ADDR],int nto,const struct mmsout *p,int np){ struct wb w={o,0,cap,0};
  wtxid(&w,MMS_SEND_REQ,txid); wbyte(&w,0x89); wbyte(&w,1); wbyte(&w,0x81);
  for(int i=0;i<nto;i++){ char a[MMS_ADDR+16]; snprintf(a,sizeof a,"%s/TYPE=PLMN",to[i]); wbyte(&w,0x97); wtext(&w,a); }
  wbyte(&w,0x84); uint8_t ct[64]; struct wb c={ct,0,sizeof ct,0}; wbyte(&c,0xB3); wbyte(&c,0x8A); wtext(&c,"<smil>"); wbyte(&c,0x89); wtext(&c,"application/smil"); wvlen(&w,c.n); wbytes(&w,ct,c.n);
  static char smil[4096]; int k=snprintf(smil,sizeof smil,"<smil><head><layout><root-layout/><region id=\"Image\" fit=\"meet\" top=\"0\" left=\"0\" height=\"80%%\" width=\"100%%\"/>"
    "<region id=\"Text\" top=\"80%%\" left=\"0\" height=\"20%%\" width=\"100%%\"/></layout></head><body>");
  for(int i=0;i<np&&k<(int)sizeof smil-200;i++){ k+=snprintf(smil+k,sizeof smil-k,"<par dur=\"5000ms\"><%s src=\"%s\" region=\"%s\"/></par>",!strncmp(p[i].type,"image/",6)?"img":"text",p[i].name,!strncmp(p[i].type,"image/",6)?"Image":"Text"); }
  k+=snprintf(smil+k,sizeof smil-k,"</body></smil>"); if(k>=(int)sizeof smil) return -1;
  wuvar(&w,np+1);
  for(int i=-1;i<np;i++){ const char *type=i<0?"application/smil":p[i].type,*name=i<0?"smil.xml":p[i].name; const uint8_t *d=i<0?(uint8_t*)smil:p[i].d; int n=i<0?k:p[i].n;
    uint8_t h[300]; struct wb hw={h,0,sizeof h,0}; uint8_t v[200]; struct wb vw={v,0,sizeof v,0};
    int known=!strcmp(type,"text/plain")?0x83:!strcmp(type,"image/jpeg")?0x9E:!strcmp(type,"image/png")?0xA0:!strcmp(type,"image/gif")?0x9D:0;
    if(known) wbyte(&vw,known); else wtext(&vw,type); if(!strcmp(type,"text/plain")){ wbyte(&vw,0x81); wbyte(&vw,0xEA); } wbyte(&vw,0x85); wtext(&vw,name);
    wvlen(&hw,vw.n); wbytes(&hw,v,vw.n); char cid[100]; snprintf(cid,sizeof cid,"<%s>",name); wbyte(&hw,0xC0); wtext(&hw,cid); wbyte(&hw,0x8E); wtext(&hw,name);
    if(vw.bad||hw.bad) return -1; wuvar(&w,hw.n); wuvar(&w,n); wbytes(&w,h,hw.n); wbytes(&w,d,n); }
  return w.bad?-1:w.n; }
