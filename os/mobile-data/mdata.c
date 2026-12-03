// mdata: mobile data session over QMI/QRTR. usage: mdata setup WDAport | mdata start WDSport [APN]
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>
#include <signal.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <net/if.h>
struct sq { uint16_t fam; uint32_t node, port; };
static int s; static struct sq to; static uint16_t txn;
static uint8_t rx[4096]; static int rn; static volatile int quit_;
static uint8_t q[512]; static int qn;
static void u32(uint8_t *p, uint32_t v){ memcpy(p,&v,4); }
static void tlv(uint8_t t, const void *d, int n){ q[qn]=t; q[qn+1]=n; q[qn+2]=0; memcpy(q+qn+3,d,n); qn+=3+n; }
static void t32(uint8_t t, uint32_t v){ tlv(t,&v,4); }
static void t8(uint8_t t, uint8_t v){ tlv(t,&v,1); }
static uint8_t *get(uint8_t t, int *len){ int i=7; while(i+3<=rn){ int n=rx[i+1]|rx[i+2]<<8; if(i+3+n>rn) break; if(rx[i]==t){*len=n; return rx+i+3;} i+=3+n; } return 0; }
static int wait_(uint16_t id, int ms){
  while(ms>0){ struct pollfd p={s,POLLIN,0}; int r=poll(&p,1,500); ms-=500; if(quit_) return -1; if(r<=0) continue;
    rn=recv(s,rx,sizeof rx,0); if(rn<7) continue;
    if(rx[0]==2 && (rx[1]|rx[2]<<8)==txn && (rx[3]|rx[4]<<8)==id) return 0; }
  printf("timeout on 0x%04x\n",id); return -1; }
static int req(uint16_t id, int ms){
  uint8_t m[600]; txn++; m[0]=0; m[1]=txn; m[2]=txn>>8; m[3]=id; m[4]=id>>8; m[5]=qn; m[6]=qn>>8; memcpy(m+7,q,qn);
  if(sendto(s,m,7+qn,0,(void*)&to,sizeof to)<0){ perror("sendto"); return -1; }
  qn=0; if(wait_(id,ms)) return -1;
  int n; uint8_t *r=get(2,&n); if(!r||n<4) return -1;
  int res=r[0]|r[1]<<8, err=r[2]|r[3]<<8;
  if(res){ printf("request 0x%04x failed: QMI error %d",id,err); uint8_t *c=get(0x10,&n); if(c&&n>=2) printf(" reason %d",c[0]|c[1]<<8); uint8_t *v=get(0x11,&n); if(v&&n>=4) printf(" verbose %d/%d",v[0]|v[1]<<8,v[2]|v[3]<<8); puts(""); return err; }
  return 0; }
struct ext { uint32_t op; union { uint32_t data; struct { uint32_t id; char name[16]; } mux; uint32_t pad[8]; } u; };
static int io(int fd, uint32_t op, struct ext *e){ struct ifreq r; memset(&r,0,sizeof r); strcpy(r.ifr_name,"rmnet_ipa0"); e->op=op; r.ifr_data=(void*)e; if(ioctl(fd,0x89FD,&r)<0){ printf("ioctl 0x%x: ",op); fflush(stdout); perror(""); return -1; } return 0; }
static void ip4(const char *k, uint8_t t){ int n; uint8_t *d=get(t,&n); if(d&&n>=4) printf("%s=%d.%d.%d.%d\n",k,d[3],d[2],d[1],d[0]); }
static void onsig(int x){ (void)x; quit_=1; }
int main(int c, char **v){
  if(c<3) return 2; setvbuf(stdout,0,_IOLBF,0);
  s=socket(42,SOCK_DGRAM|SOCK_CLOEXEC,0); if(s<0){ perror("qrtr"); return 1; }
  to.fam=42; to.node=0; to.port=atoi(v[2]);
  struct sigaction sa; memset(&sa,0,sizeof sa); sa.sa_handler=onsig; sigaction(SIGTERM,&sa,0); sigaction(SIGINT,&sa,0); signal(SIGHUP,SIG_IGN);
  uint8_t ep[8]; u32(ep,4); u32(ep+4,1);
  if(!strcmp(v[1],"setup")){
    // QMAP both ways, raw IP, one packet per transfer
    t8(0x10,0); t32(0x11,2); t32(0x12,5); t32(0x13,5); t32(0x15,1); t32(0x16,2048); tlv(0x17,ep,8);
    if(req(0x0020,10000)) return 1;
    int n; uint8_t *d; if((d=get(0x12,&n))) printf("ul agg %d\n",d[0]); if((d=get(0x13,&n))) printf("dl agg %d\n",d[0]);
    if(!(d=get(0x12,&n))||d[0]!=5||!(d=get(0x13,&n))||d[0]!=5){ puts("modem did not accept QMAP, stopping"); return 1; }
    int fd=socket(AF_INET,SOCK_DGRAM,0); struct ext e;
    memset(&e,0,sizeof e); if(io(fd,0,&e)) return 1; printf("driver features 0x%x\n",e.u.data);
    if((e.u.data&7)!=7){ puts("unexpected driver features, stopping"); return 1; }
    memset(&e,0,sizeof e); e.u.data=(1<<1)|(1<<2)|(1<<3); if(io(fd,7,&e)) return 1; puts("ingress ok");
    memset(&e,0,sizeof e); e.u.data=(1<<1)|(1<<3); if(io(fd,6,&e)) return 1; puts("egress ok");
    memset(&e,0,sizeof e); e.u.mux.id=1; strcpy(e.u.mux.name,"rmnet_data0"); if(io(fd,5,&e)) return 1; puts("mux ok");
    return 0; }
  if(!strcmp(v[1],"online")){ t8(0x01,0); return req(0x002E,20000)?1:0; }
  // exit 0 only when registered and not roaming (fails closed)
  if(!strcmp(v[1],"home")){ int n; uint8_t *d; if(req(0x0024,10000)) return 1; if(!(d=get(0x01,&n))||d[0]!=1){ puts("not registered"); return 1; } if(!(d=get(0x10,&n))||n<1||d[0]!=1){ puts("roaming or unknown"); return 1; } puts("registered, home"); return 0; }
  if(!strcmp(v[1],"dpm")){ uint8_t a[17]; a[0]=1; u32(a+1,4); u32(a+5,1); u32(a+9,4); u32(a+13,5); tlv(0x11,a,17); if(req(0x0020,10000)) return 1; puts("dpm open"); while(!quit_) pause(); return 0; }
  tlv(0x10,ep,8); t8(0x11,1); if(req(0x00A2,10000)) return 1; puts("bound mux 1");
  t8(0x01,4); if(req(0x004D,10000)) return 1;
  t8(0x31,1); t8(0x19,4); if(c>3&&*v[3]&&strlen(v[3])<100) tlv(0x14,v[3],(int)strlen(v[3])); if(req(0x0020,60000)) return 1;
  int n; uint8_t *h=get(0x01,&n); uint32_t handle=0; if(h&&n>=4) memcpy(&handle,h,4); puts("connected");
  t32(0x10,0x2310); if(!req(0x002D,10000)){ ip4("ip",0x1E); ip4("gw",0x20); ip4("mask",0x21); ip4("dns1",0x15); ip4("dns2",0x16); uint8_t *m=get(0x29,&n); if(m&&n>=4){ uint32_t x; memcpy(&x,m,4); printf("mtu=%u\n",x);} }
  puts("ready");
  while(!quit_){ struct pollfd p={s,POLLIN,0}; if(poll(&p,1,1000)<=0) continue; rn=recv(s,rx,sizeof rx,0);
    if(rn>=7&&rx[0]==4&&(rx[3]|rx[4]<<8)==0x22){ uint8_t *d=get(1,&n); if(d&&n>=1){ printf("link status %d\n",d[0]); if(d[0]==1) { puts("disconnected"); return 0; } } } }
  quit_=0; t32(0x01,handle); req(0x0021,10000); puts("stopped"); return 0; }
