/* Prototype: libmpv software renderer into plain memory. usage: mpvsw FILE SECONDS OUT.ppm [untimed] */
#include <mpv/client.h>
#include <mpv/render.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec/1e9;}
static double cpu(void){struct timespec t;clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&t);return t.tv_sec+t.tv_nsec/1e9;}
int main(int c,char**v){ if(c<4)return 2; int W=1080,H=608; size_t st=W*4; void*px=aligned_alloc(64,st*H); double limit=atof(v[2]);
 mpv_handle*m=mpv_create(); mpv_set_option_string(m,"vo","libmpv"); mpv_set_option_string(m,"ao","null"); mpv_set_option_string(m,"hwdec","no");
 mpv_set_option_string(m,"ytdl-format","bestvideo[height<=480][fps<=30]+bestaudio/best[height<=480]"); mpv_set_option_string(m,"profile","sw-fast"); if(c>4)mpv_set_option_string(m,"untimed","yes");
 if(mpv_initialize(m)<0)return 3; mpv_request_log_messages(m,"warn"); mpv_render_context*r; mpv_render_param cp[]={{MPV_RENDER_PARAM_API_TYPE,(void*)MPV_RENDER_API_TYPE_SW},{0}};
 int e=mpv_render_context_create(&r,m,cp); printf("sw context: %s\n",mpv_error_string(e)); if(e<0)return 4;
 const char*cmd[]={"loadfile",v[1],0}; mpv_command(m,cmd); double t0=now(),first=0,c0=0,rt=0,maxr=0; int frames=0,dropped=0,done=0; int64_t d=0;
 while(!done&&now()-t0<120){ mpv_event*ev=mpv_wait_event(m,0.004); if(ev->event_id==MPV_EVENT_LOG_MESSAGE){mpv_event_log_message*l=ev->data;printf("mpv[%s] %s",l->prefix,l->text);} if(ev->event_id==MPV_EVENT_END_FILE)done=1;
  if(mpv_render_context_update(r)&MPV_RENDER_UPDATE_FRAME){ int sz[2]={W,H}; mpv_render_param p[]={{MPV_RENDER_PARAM_SW_SIZE,sz},{MPV_RENDER_PARAM_SW_FORMAT,(void*)"rgb0"},{MPV_RENDER_PARAM_SW_STRIDE,&st},{MPV_RENDER_PARAM_SW_POINTER,px},{0}};
   double a=now(); mpv_render_context_render(r,p); a=now()-a; if(!first){first=now();c0=cpu();} else {rt+=a; if(a>maxr)maxr=a;} frames++; mpv_render_context_report_swap(r); if(first&&now()-first>limit)done=1; } }
 mpv_get_property(m,"frame-drop-count",MPV_FORMAT_INT64,&d); double el=first?now()-first:0; printf("first frame after %.1fs; %d frames in %.2fs = %.1f fps; render avg %.1f ms max %.1f ms; cpu %.2f core-s; mpv dropped %d\n",first?first-t0:-1,frames,el,el>0?frames/el:0,frames>1?rt/(frames-1)*1e3:0,maxr*1e3,first?cpu()-c0:0,(int)d); (void)dropped;
 FILE*f=fopen(v[3],"wb"); fprintf(f,"P6 %d %d 255\n",W,H); for(int i=0;i<W*H;i++)fwrite((char*)px+i*4,1,3,f); fclose(f); mpv_render_context_free(r); mpv_terminate_destroy(m); return 0; }
