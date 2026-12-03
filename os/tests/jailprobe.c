#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <stdio.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/ptrace.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <sound/asound.h>
static int bad; static void ck(int ok,const char*n){printf("%s %s\n",ok?"ok  ":"FAIL",n);bad+=!ok;}
int main(void){ gid_t g[32];int n=getgroups(32,g);uid_t r,e,s;getresuid(&r,&e,&s);gid_t a,b,c;getresgid(&a,&b,&c);char buf[8];
 ck(r==5001&&e==5001&&s==5001,"uid dropped, real/effective/saved");ck(a==5001&&b==5001&&c==5001,"gid dropped");ck(n==1&&g[0]==3003,"only group 3003");
 ck(setuid(0)&&setgid(0)&&setresuid(0,0,0),"cannot become root");ck(prctl(PR_GET_NO_NEW_PRIVS,0,0,0,0)==1,"no new privileges");ck(prctl(PR_GET_SECCOMP)==2,"syscall filter active");
 int o=0;for(int i=3;i<1024;i++)if(fcntl(i,F_GETFD)>=0)o++;ck(o==0,"no extra descriptors");
 ck(mount("a","/","tmpfs",0,0)&&errno==EPERM,"mount refused");ck(chroot("/")&&errno==EPERM,"chroot refused");errno=0;ck(ptrace(PTRACE_TRACEME,0,0,0)<0,"ptrace refused");ck(mknod("/tmp/x",S_IFBLK|0600,makedev(179,0))&&errno==EPERM,"device nodes refused");
 ck(syscall(SYS_unshare,0x10000000)<0,"namespaces refused");ck(syscall(SYS_bpf,0,0,0)<0&&errno==EPERM,"bpf refused");ck(syscall(SYS_init_module,0,0,0)<0&&errno==EPERM,"modules refused");ck(syscall(SYS_reboot,0,0,0,0)<0&&errno==EPERM,"reboot refused");
 ck(open("/../../../../etc/shadow",O_RDONLY)<0,"nothing reachable above the jail");ck(open("/secret",O_RDONLY)<0,"root-only file in the jail unreadable");ck(open("/newfile",O_CREAT|O_WRONLY,0600)<0,"cannot write in the jail root");
 int k=socket(AF_INET,SOCK_STREAM,0);ck(k>=0,"internet sockets allowed");struct rlimit l;getrlimit(RLIMIT_CORE,&l);ck(!l.rlim_max,"no core dumps");getrlimit(RLIMIT_NOFILE,&l);ck(l.rlim_max==256,"descriptor limit");{struct snd_ctl_elem_value ev;memset(&ev,0,sizeof ev);ev.id.numid=1;ck(ioctl(0,SNDRV_CTL_IOCTL_ELEM_WRITE,&ev)<0&&errno==EPERM,"mixer writes refused");ck(ioctl(0,SNDRV_CTL_IOCTL_TLV_WRITE,0)<0&&errno==EPERM,"mixer TLV writes refused");ck(ioctl(0,SNDRV_CTL_IOCTL_ELEM_ADD,0)<0&&errno==EPERM,"adding controls refused");
 struct termios t;errno=0;ioctl(0,TCGETS,&t);ck(errno!=EPERM,"other ioctls still work");int cf=open("/dev/snd/controlC0",O_RDWR);if(cf>=0){struct snd_ctl_card_info ci;ck(!ioctl(cf,SNDRV_CTL_IOCTL_CARD_INFO,&ci),"sound card info readable");struct snd_ctl_elem_id ids[64];struct snd_ctl_elem_list li;memset(&li,0,sizeof li);li.space=64;li.pids=ids;ck(!ioctl(cf,SNDRV_CTL_IOCTL_ELEM_LIST,&li)&&li.used>1,"mixer list readable");int rd=0;for(unsigned i=0;i<li.used&&!rd;i++){memset(&ev,0,sizeof ev);ev.id.numid=ids[i].numid;rd=!ioctl(cf,SNDRV_CTL_IOCTL_ELEM_READ,&ev);}ck(rd,"mixer values readable");ck(ioctl(cf,SNDRV_CTL_IOCTL_ELEM_WRITE,&ev)<0&&errno==EPERM,"real mixer write refused");close(cf);}else printf("   (no sound card in this jail)\n");
 ck(open("/dev/snd/pcmC0D0c",O_RDONLY)<0,"no capture device");}
 (void)buf;printf("jail probe failed=%d\n",bad);return bad; }
