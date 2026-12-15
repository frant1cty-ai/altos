/* Stand-in for altos-term: run the real altos-play, check that pausing really stops frames. */
#define _GNU_SOURCE
#include "altos-video.h"
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
static int S,bad,frames,hides,chk,wrongway;static uint8_t*M;static uint32_t ep=1,last,wrong;static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec/1e9;}
static void ck(int ok,const char*n){printf("%s %s\n",ok?"ok  ":"FAIL",n);bad+=!ok;}
static void tell(uint32_t t,uint32_t a){struct vmsg m={VMAGIC,t,a,ep};send(S,&m,sizeof m,MSG_NOSIGNAL);}
static void run(double s,int rel){double e=now()+s;frames=hides=0;wrong=0;while(now()<e){struct pollfd p={S,POLLIN,0};poll(&p,1,20);struct vmsg m;while(recv(S,&m,sizeof m,MSG_DONTWAIT)==sizeof m){if(m.type==V_FRAME){frames++;if(m.epoch!=ep)wrong++;last=m.a;if(chk&&m.a<VSLOTS){const uint8_t*q=M+VFRAME*m.a+(chk==1?((size_t)300*VW+30):((size_t)150*VW+540))*4;if(q[0]<6&&q[1]<6&&q[2]<6)wrongway++;}if(rel)tell(V_RELEASE,m.a);}else hides++;}}}
int main(int c,char**v){int sv[2];socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,sv);S=sv[0];int f=memfd_create("v",MFD_CLOEXEC|MFD_ALLOW_SEALING);ftruncate(f,VFRAME*VSLOTS);fcntl(f,F_ADD_SEALS,F_SEAL_SHRINK|F_SEAL_GROW|F_SEAL_SEAL);M=mmap(0,VFRAME*VSLOTS,PROT_READ,MAP_SHARED,f,0);
 pid_t p=fork();if(!p){int a=fcntl(sv[1],F_DUPFD,20),b=fcntl(f,F_DUPFD,20);dup2(a,3);dup2(b,4);for(int i=5;i<99;i++)close(i);execv(v[1],v+1);_exit(127);}close(sv[1]);
 if(getenv("PLAYMODE")){/* plain playback of whatever the player loads (a real stream in a test build): frames each second */
  tell(V_EPOCH,0);tell(V_TOGGLE,0);int tot=0,n=0;for(int i=0;i<40;i++){run(1,1);printf(" %d",frames);fflush(stdout);if(frames)n++;if(n>2)tot+=frames;}
  printf("\n   %d frames once playing (%d s)\n",tot,n>2?n-2:0);ck(n>10&&tot>=(n-2)*25,"plays at about 30 frames a second");
  close(S);sleep(2);waitpid(p,0,WNOHANG);kill(p,9);printf("player host failed=%d\n",bad);return bad;}
 if(getenv("SEEKMODE")){/* sound stress: twelve jumps back and forth; the player must keep its picture (and, by its log, its sound) going */
  tell(V_EPOCH,0);tell(V_TOGGLE,0);run(2,1);int tot=0,low=0;for(int i=0;i<12;i++){tell(V_SEEK,i%2?992:1008);run(1.5,1);printf("   jump %d: %d frames in 1.5 s\n",i,frames);tot+=frames;low+=frames<20;}
  ck(tot>=12*20,"keeps playing through twelve jumps");ck(low<=1,"no jump stalls the picture");run(3,1);printf("   %d frames in 3 s after the jumps\n",frames);ck(frames>=80,"smooth after the jumps");
  close(S);sleep(2);waitpid(p,0,WNOHANG);kill(p,9);printf("player host failed=%d\n",bad);return bad;}
 if(getenv("URLMODE")){tell(V_EPOCH,0);run(3,1);ck(frames==0,"idle before a link arrives");system("chmod 755 /usr/local/bin/mpv; ./altos-jail-e 5001 / /usr/local/bin/mpv --fs file:///etc/passwd; ./altos-jail-e 5001 / /usr/local/bin/mpv https://evil.example/watch?v=aqz-KE-bpKQ");run(4,1);ck(frames==0,"bad links do nothing");int e=system("./altos-jail-e 5001 / /usr/local/bin/mpv --some-option \"https://www.youtube.com/watch?v=aqz-KE-bpKQ\"");ck(e==0,"link handed over inside the jail");double t=now();int n=0;while(now()-t<60&&n<60){run(1,1);n+=frames;}printf("   %d frames, first minute\n",n);ck(n>=60,"real video plays through the jail");FILE*o=fopen("e2e.ppm","wb");fprintf(o,"P6 %d %d 255\n",VW,VH);for(size_t i=0;i<VFRAME;i+=4)fwrite(M+VFRAME*last+i,1,3,o);fclose(o);close(S);sleep(2);waitpid(p,0,WNOHANG);kill(p,9);printf("player host failed=%d\n",bad);return bad;}
 run(1.5,1);ck(frames==0,"silent until the terminal allows it");tell(V_EPOCH,0);run(1,1);printf("   frames after allow, still paused: %d\n",frames);tell(V_TOGGLE,0);run(5,1);printf("   %d frames in 5 s\n",frames);ck(frames>60,"plays after tap");ck(!wrong,"right epoch on every frame");int nz=0;for(size_t i=0;i<VFRAME;i+=997)nz+=M[VFRAME*last+i]>0;ck(nz>100,"frame has a picture");
 tell(V_PAUSE,0);ep++;run(.6,1);run(2,1);ck(frames==0,"pause stops all frames");tell(V_EPOCH,0);run(1,1);ck(frames<=3,"stays paused after allow");ck(!wrong,"redrawn picture uses the new epoch");tell(V_TOGGLE,0);run(2,1);ck(frames>20,"resumes on tap");
 chk=2;wrongway=0;tell(V_MODE,1);ep++;tell(V_EPOCH,0);run(.8,1);run(3,1);ck(!wrongway,"full screen: no frame that is not turned");printf("   full screen: %d frames in 3 s\n",frames);ck(frames>60,"full screen keeps playing");ck(!wrong,"full screen frames carry the new epoch");
 {int lo=0;for(size_t i=(size_t)VW*4*(VH+200);i<VFRAME;i+=997)lo+=M[VFRAME*last+i]>0;ck(lo>100,"full screen: the picture reaches below the normal height");FILE*o=fopen("full.ppm","wb");fprintf(o,"P6 %d %d 255\n",VW,VHF);for(size_t i=0;i<VFRAME;i+=4)fwrite(M+VFRAME*last+i,1,3,o);fclose(o);}
 chk=1;wrongway=0;tell(V_MODE,0);ep++;tell(V_EPOCH,0);run(.8,1);run(2,1);ck(!wrongway,"back to normal: no turned frame is ever sent");chk=0;ck(frames>40,"back to the normal picture, still playing");ck(!wrong,"normal frames carry the newest epoch");
 run(2,0);ck(frames<=3,"never more than 3 frames without release");tell(V_RELEASE,0);tell(V_RELEASE,1);tell(V_RELEASE,2);run(1,1);ck(frames>5,"recovers after release");tell(V_SEEK,1010);run(1,1);tell(V_STOP,0);run(1.5,1);ck(hides>0,"stop sends hide");run(1,1);ck(frames==0,"no frames after stop");
 close(S);int st=0,i;for(i=0;i<60&&waitpid(p,&st,WNOHANG)==0;i++)usleep(50000);ck(i<60,"player exits when the terminal goes away");if(i>=60)kill(p,9);printf("player host failed=%d\n",bad);return bad;}
