// gcc -DTEST -DSTORE='"/tmp/smst"' test.c
#define TEST
#include "altos-sms.c"
static int nf; 
#define T(x) do{ if(!(x)){ nf++; printf("FAIL line %d: %s\n",__LINE__,#x);} }while(0)
// turn our own SUBMIT into the DELIVER the receiver would get
static int turn(uint8_t *p,int n,uint8_t *o){ int nd=p[3],ab=(nd+1)/2,k=0; o[k++]=p[1]&0x40; o[k++]=nd; o[k++]=p[4]; memcpy(o+k,p+5,ab); k+=ab; o[k++]=0; o[k++]=p[6+ab]; uint8_t ts[7]={0x62,0x21,0x10,0x90,0x92,0,0x0A}; memcpy(o+k,ts,7); k+=7; memcpy(o+k,p+7+ab,n-7-ab); return k+n-7-ab; }
static char all[9000];
static int trip(const char *t){ static uint8_t p[MAXPARTS][MAXPDU]; int l[MAXPARTS]; int np=encode("+12505550123",t,7,p,l); all[0]=0; for(int i=0;i<np;i++){ uint8_t o[MAXPDU]; struct msg m; int n=turn(p[i],l[i],o); if(decode(o,n,&m)) return -1; T(!strcmp(m.who,"+12505550123")); T(m.total==np&&m.seq==i+1); if(np>1) T(m.ref==7); T(n<=160+20); strcat(all,m.text);} return np; }
int main(){ struct msg m; uint8_t d[MAXPDU]; int n;
  // published example: SMS-DELIVER "hellohello" from +27838890001
  n=unhex("040b917238880900f10000993092516195800ae8329bfd4697d9ec37",d,MAXPDU); T(!decode(d,n,&m)); T(!strcmp(m.text,"hellohello")); T(!strcmp(m.who,"+27838890001"));
  { struct tm t={0}; t.tm_year=99;t.tm_mon=2;t.tm_mday=29;t.tm_hour=15;t.tm_min=16;t.tm_sec=59; (void)t; }
  // published SMS-SUBMIT "hellohello" to +46708251358
  { uint8_t p[MAXPARTS][MAXPDU]; int l[MAXPARTS]; T(encode("+46708251358","hellohello",0,p,l)==1); uint8_t w[60]; int k=unhex("0001000b916407281553f800000ae8329bfd4697d9ec37",w,60); T(l[0]==k&&!memcmp(p[0],w,k)); }
  T(trip("hi")==1&&!strcmp(all,"hi")); T(m.ok);
  const char *s="caf\xc3\xa9 [x] {y} \xe2\x82\xac ~ @\n"; T(trip(s)==1&&!strcmp(all,s));
  s="\xf0\x9f\x98\x80 \xd0\x9f\xd1\x80\xd0\xb8\xd0\xb2\xd0\xb5\xd1\x82"; T(trip(s)==1&&!strcmp(all,s));
  char b[4000]; for(int L=1;L<=1224;L++){ for(int i=0;i<L;i++) b[i]='a'+i%26; b[L]=0; int np=trip(b); T(np==(L<=160?1:(L+152)/153)); T(!strcmp(all,b)); }
  b[1224]='a'; b[1225]=0; T(trip(b)==-1);
  // an escape pair or an emoji on the part boundary must not be split
  for(int at=145;at<=160;at++){ memset(b,'a',200); b[at]='{'; b[200]=0; T(trip(b)==2&&!strcmp(all,b)); }
  for(int at=60;at<=70;at++){ memset(b,'a',100); memcpy(b+at,"\xf0\x9f\x98\x80",4); b[100]=0; T(trip(b)==2&&!strcmp(all,b)); }
  { uint8_t p[MAXPARTS][MAXPDU]; int l[MAXPARTS]; T(encode("12","x",0,p,l)<0); T(encode("+1250;rm","x",0,p,l)<0); T(encode("","x",0,p,l)<0); T(encode("+123456789012345678901","x",0,p,l)<0); T(encode("5551234","",0,p,l)<0); T(encode("5551234","\xff",0,p,l)<0); T(encode("5551234","\xed\xa0\x80",0,p,l)<0); }
  // timestamp with zone: 2026-12-01 09:29:00, -5h -> 14:29:00 UTC
  { uint8_t p[MAXPARTS][MAXPDU],o[MAXPDU]; int l[MAXPARTS]; encode("5551234","x",0,p,l); decode(o,turn(p[0],l[0],o),&m); T(m.t==1796135340L); }
  // terminal escapes and bidi controls must not survive, in any alphabet
  { const uint8_t h[]={0,4,0x81,0x21,0x43,0,8,0x62,0x21,0x10,0x90,0x92,0,0,14,0,0x1b,0,'[',0,'2',0,'J',0,0x9b,0x20,0x2e,0xd8,0x00}; T(!decode(h,sizeof h,&m)); T(!strcmp(m.text,"?[2J???")); }
  { const uint8_t h[]={0,4,0x81,0x21,0x43,0,4,0x62,0x21,0x10,0x90,0x92,0,0,4,0x1b,']','0',7}; T(!decode(h,sizeof h,&m)); T(!strcmp(m.text,"?]0?")); }
  // status report is not a text; truncated input
  d[0]=2; T(decode(d,30,&m)<0); d[0]=0; T(decode(d,0,&m)<0); T(decode(d,1,&m)<0);
  // fuzz on an exactly-sized heap block, with a guard
  srand(1); for(int i=0;i<3000000;i++){ int z=rand()%200; uint8_t *x=malloc(z+1); for(int j=0;j<z;j++) x[j]=rand(); if(z>0&&rand()%2) x[0]&=0x44; if(z>1) x[1]%=22; if(!decode(x,z,&m)){ T(strlen(m.text)<sizeof m.text); for(char *c=m.text;*c;c++) if((uint8_t)*c<32&&*c!='\n'){ T(0); break; } for(char *c=m.who;*c;c++) if((uint8_t)*c<32){ T(0); break; } } free(x); }
  // store: order, duplicates, parts arriving out of order, a missing part, a torn line, permissions
  system("rm -rf " STORE); { static uint8_t p[MAXPARTS][MAXPDU]; int l[MAXPARTS]; uint8_t o[MAXPDU]; memset(b,'a',153); memset(b+153,'b',60); b[213]=0; encode("5551234",b,9,p,l);
    n=turn(p[1],l[1],o); T(!save("in","",o,n)); T(!save("in","",o,n)); n=turn(p[0],l[0],o); T(!save("in","",o,n));
    encode("5559999",b,10,p,l); n=turn(p[1],l[1],o); T(!save("in","",o,n)); T(!save("out","+1250",(uint8_t*)"yo\x1b[2J",6));
    FILE *f=fopen(STORE "/messages","a"); fputs("in 5 00ff",f); fclose(f); T(!save("out","777",(uint8_t*)"after",5));
    static char r[9000]; f=fmemopen(r,sizeof r-1,"w"); list(20,f); fclose(f); b[153]=0; T(strstr(r,b)&&strstr(r,"abbb")); int c=0; for(char *x=r;(x=strstr(x,"from 5551234"));x++) c++; T(c==1); T(strstr(r,"[part missing]bbb")); T(strstr(r,"to 777\n  after")); T(strstr(r,"yo?[2J")&&!strchr(r,27)); T(strstr(r,"1 stored entries"));
    struct stat st; stat(STORE,&st); T((st.st_mode&0777)==0700); stat(STORE "/messages",&st); T((st.st_mode&0777)==0600); }
  printf(nf?"%d failures\n":"all tests passed\n",nf); return nf!=0; }
