/* Map fb0 (which makes mdss allocate it), draw "ALTOS", pan, and hold it. */
#include <fcntl.h>
#include <linux/fb.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <stdint.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
static const char *L="ALTOS";
static const uint8_t G[5][7]={{14,17,17,31,17,17,17},{16,16,16,16,16,16,31},{31,4,4,4,4,4,4},{14,17,17,17,17,17,14},{15,16,16,14,1,1,30}};
int main(void){
 struct fb_var_screeninfo v; struct fb_fix_screeninfo f; int d=open("/dev/fb0",O_RDWR);
 if(d<0){perror("open");return 1;}
 if(ioctl(d,FBIOGET_VSCREENINFO,&v)||ioctl(d,FBIOGET_FSCREENINFO,&f)){perror("info");return 1;}
 printf("%ux%u bpp%u stride%u smem%u r%u g%u b%u\n",v.xres,v.yres,v.bits_per_pixel,f.line_length,f.smem_len,v.red.offset,v.green.offset,v.blue.offset);
 size_t n=(size_t)f.line_length*v.yres*2; if(f.smem_len&&f.smem_len<n)n=f.smem_len;
 uint8_t*p=mmap(0,n,PROT_READ|PROT_WRITE,MAP_SHARED,d,0); if(p==MAP_FAILED){perror("mmap");return 1;}
 uint32_t bg=(20u<<v.red.offset)|(20u<<v.green.offset)|(19u<<v.blue.offset),fg=(217u<<v.red.offset)|(119u<<v.green.offset)|(87u<<v.blue.offset),al=v.transp.length?255u<<v.transp.offset:0;
 bg|=al;fg|=al; const char*t="ALTOS";int s=32,x0=(1080-5*6*s)/2,y0=900;
 for(size_t y=0;y<n/f.line_length;y++)for(unsigned x=0;x<v.xres;x++)((uint32_t*)(p+y*f.line_length))[x]=bg;
 for(int k=0;t[k];k++){int g=strchr(L,t[k])-L;for(int r=0;r<7;r++)for(int c=0;c<5;c++)if(G[g][r]>>(4-c)&1)
  for(int yy=0;yy<s;yy++)for(int xx=0;xx<s;xx++)((uint32_t*)(p+(size_t)(y0+r*s+yy)*f.line_length))[x0+(k*6+c)*s+xx]=fg;}
 errno=0; int b=ioctl(d,FBIOBLANK,FB_BLANK_UNBLANK);printf("unblank %d %s\n",b,strerror(errno));
 v.yoffset=0;v.activate=FB_ACTIVATE_VBL|FB_ACTIVATE_FORCE; errno=0; b=ioctl(d,FBIOPAN_DISPLAY,&v);printf("pan %d %s\n",b,strerror(errno));
 fflush(stdout); for(;;){sleep(1);v.activate=FB_ACTIVATE_VBL;ioctl(d,FBIOPAN_DISPLAY,&v);}
}
