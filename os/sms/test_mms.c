// Fuzz and round-trip tests for mms.h and the picture message parts of altos-sms.c. Built and run by test_mms.py.
#define TEST
#include "altos-sms.c"
static int nf;
#define T(x) do{ if(!(x)){ nf++; printf("FAIL line %d: %s\n",__LINE__,#x);} }while(0)
static int clean(const char *s){ for(;*s;s++) if((uint8_t)*s<32&&*s!='\n') return 0; return 1; }
static void check(struct mms *m){ T(clean(m->from)&&clean(m->subject)&&clean(m->txid)&&clean(m->msgid)); T(strlen(m->txid)<sizeof m->txid&&strlen(m->loc)<sizeof m->loc); T(m->nto<=MMS_MAXTO&&m->nparts<=MMS_MAXPARTS);
  for(int i=0;i<m->nto;i++) T(clean(m->to[i])&&!strchr(m->to[i],',')); for(char *c=m->loc;*c;c++) if((uint8_t)*c<=' '||(uint8_t)*c>=0x7F){ T(0); break; } for(char *c=m->txid;*c;c++) if(*c==' '){ T(0); break; } }
int main(int c,char **v){ int rounds=c>1?atoi(v[1]):300000; static uint8_t o[200000]; static struct mms m;
  // round trip: what we send must read back the same through our own decoder
  char to[3][MMS_ADDR]={"2505550123","+16045550188","7785550100"}; static uint8_t img[5000]; for(int i=0;i<(int)sizeof img;i++) img[i]=i*7; img[0]=0xFF; img[1]=0xD8; img[2]=0xFF;
  struct mmsout p[2]={{"image/jpeg","image1.jpg",img,sizeof img},{"text/plain","text1.txt",(const uint8_t*)"h\xc3\xa9llo \xf0\x9f\x98\x80",11}};
  int n=sendreq(o,sizeof o,"T1",to,3,p,2); T(n>0); T(!mmsdecode(o,n,&m)); T(m.type==MMS_SEND_REQ&&m.nto==3&&!strcmp(m.to[1],"+16045550188")&&!strcmp(m.txid,"T1")); T(!strcmp(m.ctype,"application/vnd.wap.multipart.related"));
  T(m.nparts==3&&!strcmp(m.part[0].type,"application/smil")&&!strcmp(m.part[1].type,"image/jpeg")&&m.part[1].n==(int)sizeof img&&!memcmp(m.part[1].d,img,sizeof img)&&!strcmp(m.part[1].name,"image1.jpg"));
  T(!strcmp(m.part[2].type,"text/plain")&&m.part[2].cs==106&&m.part[2].n==11&&!memcmp(m.part[2].d,"h\xc3\xa9llo",6));
  T(sendreq(o,100,"T1",to,3,p,2)<0); // too small a buffer fails cleanly
  n=notifyresp(o,sizeof o,"abc",0x81); T(n>0&&!mmsdecode(o,n,&m)&&m.type==MMS_NOTIFYRESP&&!strcmp(m.txid,"abc")&&m.status==0x81);
  // text conversion: invalid UTF-8, overlongs and controls become '?', UTF-16 with a BOM is read
  { char b[100]; struct buf w={b,0,sizeof b}; b[0]=0; tou8(&w,(const uint8_t*)"a\xc0\xafz\x1b[2J\xe2\x82",10,106); T(!strcmp(b,"a??z?[2J??"));
    w=(struct buf){b,0,sizeof b}; b[0]=0; tou8(&w,(const uint8_t*)"\xff\xfeh\0i\0",6,1015); T(!strcmp(b,"hi")); w=(struct buf){b,0,sizeof b}; b[0]=0; tou8(&w,(const uint8_t*)"\xe9t\xe9",3,4); T(!strcmp(b,"\xc3\xa9t\xc3\xa9")); }
  { char a[MMS_ADDR]; addr("+12505550123/TYPE=PLMN",a); T(!strcmp(a,"+12505550123")); addr("a, b\nc",a); T(!strcmp(a,"abc")); }
  // uintvar limits
  { const uint8_t x[]={0x8F,0xFF,0xFF,0xFF,0x7F}; struct rd r={x,5,0,0}; uvar(&r); T(r.bad); const uint8_t y[]={0x81,0x80,0x00}; r=(struct rd){y,3,0,0}; T(uvar(&r)==16384&&!r.bad); }
  // fuzz: mutations of a real send request and of random bytes, on exactly sized heap blocks
  uint8_t seed[3000]; int sn=sendreq(seed,sizeof seed,"Tx",to,2,(struct mmsout[]){{"image/png","a.png",img,800},{"text/plain","t.txt",(const uint8_t*)"hey",3}},2); T(sn>0);
  srand(7); for(int i=0;i<rounds;i++){ int z=i%3?sn:rand()%400; uint8_t *x=malloc(z+1); if(i%3) { memcpy(x,seed,z); for(int k=rand()%6;k>=0;k--) x[rand()%z]=rand(); if(rand()%4==0) z=rand()%(z+1); } else for(int j=0;j<z;j++) x[j]=rand();
    if(z>0&&rand()%2) x[0]=0x8C; mmsdecode(x,z,&m); check(&m);
    const uint8_t *b; int bn; if(!wappush(x,z,&b,&bn)){ T(b>=x&&b+bn==x+z); mmsdecode(b,bn,&m); check(&m); }
    for(int k=0;k<m.nparts;k++) T(m.part[k].d>=x&&m.part[k].d+m.part[k].n<=x+z&&m.part[k].n>=0);
    free(x); }
  printf(nf?"%d failures\n":"codec tests passed\n",nf); return nf!=0; }
