/* Mock PAPP services for tests ONLY. All paths relative to an isolated generated fixture cwd.
 * Runs the very same compiled PAPP2 feature/menu/encoder objects with newlib in QEMU user ISA. */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <reent.h>
#include "track.h"
#include "edu_ui.h"
#include "psx_optical.h"
#include <assert.h>
static long sc(long nr,long a,long b,long c,long d,long e){register long x asm("a0")=a,y asm("a1")=b,z asm("a2")=c,w asm("a3")=d,v asm("a4")=e,n asm("a7")=nr;asm volatile("ecall":"+r"(x):"r"(y),"r"(z),"r"(w),"r"(v),"r"(n):"memory");if(x<0){errno=-x;return -1;}return x;}
static char heap[32*1024*1024] __attribute__((aligned(16)));static ptrdiff_t used;
static struct _reent rr=_REENT_INIT(rr);struct _reent *__getreent(void){return &rr;}
void *_sbrk(ptrdiff_t n){if(n< -used||n>(ptrdiff_t)sizeof(heap)-used){errno=ENOMEM;return(void*)-1;}char *p=heap+used;used+=n;return p;}
static const char *safe(const char *p){if(!p||strstr(p,".."))return NULL;if(!strncmp(p,"/sd/",4))p+=1;if(!*p||*p=='/')return NULL;return p;}
int _write(int fd,const void *p,size_t n){return sc(64,fd,(long)p,n,0,0);}
int _read(int fd,void *p,size_t n){return sc(63,fd,(long)p,n,0,0);}
int _open(const char *p,int f,...){p=safe(p);if(!p)return -1;int flags=(f&3)|((f&O_CREAT)?64:0)|((f&O_TRUNC)?512:0)|((f&O_APPEND)?1024:0)|((f&O_EXCL)?128:0)|0x20000;return sc(56,-100,(long)p,flags,0600,0);}
int _close(int fd){return sc(57,fd,0,0,0,0);}
long _lseek(int fd,long off,int wh){int64_t r=0;return sc(62,fd,off<0?-1:0,off,(long)&r,wh)<0?-1:r;}
int _isatty(int fd){return fd<=2;}
int _fstat(int fd,struct stat *s){memset(s,0,sizeof *s);if(fd<=2){s->st_mode=S_IFCHR;return 0;}long at=_lseek(fd,0,SEEK_CUR);long n=_lseek(fd,0,SEEK_END);if(at<0||n<0)return -1;_lseek(fd,at,SEEK_SET);s->st_mode=S_IFREG;s->st_size=n;return 0;}
int _stat(const char *p,struct stat *s){int fd=_open(p,0);if(fd<0)return -1;int r=_fstat(fd,s);_close(fd);return r;}
int _unlink(const char *p){p=safe(p);return p?sc(35,-100,(long)p,0,0,0):-1;}
int _rename(const char *a,const char *b){a=safe(a);b=safe(b);return a&&b?sc(276,-100,(long)a,-100,(long)b,1):-1;}
int _link(const char *a,const char *b){(void)a;(void)b;return -1;}
int _getpid(void){return 1;}int _kill(int p,int sig){(void)p;(void)sig;return -1;}
void _exit(int e){sc(93,e,0,0,0,0);for(;;);}
int _gettimeofday(struct timeval*t,void*z){(void)z;t->tv_sec=0;t->tv_usec=0;return 0;}
int system(const char*cmd){(void)cmd;return -1;}
static int force_oom;extern void *__real_malloc(size_t);
void *__wrap_malloc(size_t n){return force_oom&&n>2048?NULL:__real_malloc(n);}
static int64_t clock_us;int64_t papp_time_us(void){return clock_us+=7000;}
static int scenario,fmt,stages,catalog;int failread,reads;
static char result[400]; void papp_ui_message(const char*t,const char*m){(void)t;snprintf(result,sizeof result,"%s",m);}
int papp_ui_menu(const char*t,const char*const *opts,int n,int def){(void)opts;(void)n;(void)def;stages++;if(!strcmp(t,"Get game data")){if(catalog++)return -1;assert(!strcmp(opts[0],"Extract CD audio tracks"));return 0;}if(!strcmp(t,"Extract CD audio"))return scenario==2?0:1;if(!strcmp(t,"Choose CD audio tracks"))return 0;if(!strcmp(t,"Output format"))return fmt;return -1;}
int papp_ui_pick_file(const papp_pick_cfg_t*c,papp_pick_result_t*r){(void)c;strcpy(r->path,scenario?"cd.chd":"mix.cue");return PAPP_PICK_RUN;}
static int dir(const char*p){p=safe(p);if(!p)return -1;int r=sc(34,-100,(long)p,0700,0,0);return r<0&&errno==EEXIST?0:r;}
static const papp_if_fs_t fs={.mkdir=dir};const papp_if_fs_t *papp_fs(void){return &fs;}
bool papp_exit_requested(void){return false;}bool papp_input_key_down(uint16_t k){(void)k;return false;}
bool papp_input_gamepad(int n,papp_gamepad_t*p){(void)n;(void)p;return false;}
int papp_disp_touch(papp_surface_t*s,papp_touch_point_t*p,int n){(void)s;(void)p;(void)n;return 0;}
void papp_disp_surface_destroy(papp_surface_t*s){(void)s;}papp_surface_t *ui_open(void){return (void*)1;}
void ui_begin(papp_surface_t*s){(void)s;}void ui_end(papp_surface_t*s){(void)s;}
const ui_font_t *const ui_small=NULL,*const ui_med=NULL,*const ui_large=NULL;
void ui_text_c(const ui_font_t*f,int x,int y,const char*s,uint16_t c){(void)f;(void)x;(void)y;(void)s;(void)c;}
void ui_rrect(int x,int y,int w,int h,int r,uint16_t c){(void)x;(void)y;(void)w;(void)h;(void)r;(void)c;}
static bool stop(void*v,uint32_t a,uint32_t b){(void)v;(void)b;return a<4;}
extern int main(int,char**);extern bool parse_recipe(const char*,int);
extern void recipe_audio_ui(void);
#include "recipe_audio_map.h"
static void ck(int ok,const char*m){if(!ok){printf("FAIL: %s (%s)\n",m,result);fflush(stdout);_exit(31);}}
static unsigned char checkstack[196608] __attribute__((aligned(16),used));
int run(void){
 for(scenario=0;scenario<=2;scenario++){for(fmt=0;fmt<(scenario?1:4);fmt++){stages=catalog=0;result[0]=0;char *argv[]={"recipe",NULL};ck(main(1,argv)==0,"native entry");printf("UI source=%d format=%d: %s\n",scenario,fmt,result);fflush(stdout);ck(stages==5&&catalog==2&&strstr(result,"Saved")&&!strstr(result,"failed")&&strstr(result,scenario==0?"Saved 2":"Saved 1"),"UI export");}}
 FILE *js=fopen("mapping.json","rb");assert(js);char json[2000];int n=fread(json,1,sizeof(json)-1,js);json[n]=0;fclose(js);
 ck(parse_recipe(json,n),"stock installer accepts cd-audio recipe");char *bad=strstr(json,"TRACK02");assert(bad);bad[6]='0';ck(!parse_recipe(json,n),"stock installer rejects track zero");
 scenario=0;const char *ss[]={"TRACK02","TRACK03"},*tt[]={"/sd/roms/example/music/level-one.ogg","/sd/roms/example/music/end.wav"};
 ck(recipe_audio_mapping_valid(ss[0],tt[0])&&!recipe_audio_mapping_valid("TRACK00",tt[0])&&!recipe_audio_mapping_valid("TRACK01","/sd/roms/../apps/ab.mp3"),"mapped path check");
 ck(!recipe_audio_run_map(ss,tt,2),"mapped output");ck(!recipe_audio_run_map(ss,tt,2),"existing mapped outputs preserved");
 FILE *f=fopen("oom.bin","wb");ck(!!f,"oom test fixture");force_oom=1;ck(!ra_enc_open(f,RA_OGG,4704),"encoder heap refusal");force_oom=0;ra_enc *recover=ra_enc_open(f,RA_FLAC,4704);ck(!!recover,"encoder recovers after OOM");ra_enc_close(recover,false);fclose(f);
 FILE *locked=fopen("exclusive.part","wb");ck(!!locked,"exclusive fixture");fputs("keep",locked);fclose(locked);ck(!fopen("exclusive.part","wbx"),"newlib exclusive create refused");
 ra_disc *d=calloc(1,sizeof *d);const char *e=ra_open(d,"mix.cue");ck(!e&&d->count==3&&!d->t[0].audio&&d->t[1].start==4&&d->t[1].end==304,"CUE geometry");
 e=ra_export(d,1,RA_WAV,"exclusive",NULL,NULL);ck(!!e,"stale partial retained");e=ra_export(d,0,RA_WAV,"data.wav",0,0);ck(!!e,"data refused");e=ra_export(d,1,RA_WAV,"cancel.wav",stop,NULL);ck(!!e,"cancel");ra_close(d);
 e=ra_open(d,"bad.cue");ck(!!e,"unsafe CUE rejected");ra_close(d);ck(!ra_open(d,"cdrom://usb"),"drive open");force_oom=1;ck(!ra_secure_open(d,&d->t[1],NULL,NULL),"secure heap refusal");force_oom=0;failread=1;e=ra_export(d,1,RA_WAV,"fail.wav",NULL,NULL);ck(!!e,"bad optical read refused");ra_close(d);printf("PASS: RV32 entry/outputs, cancel, mixed TOC, failure; physical transport mocked, sector batches=%d, heap highwater=%ld\n",reads,(long)used);int i=0;while(i<sizeof checkstack&&checkstack[i]==0xa5)i++;printf("RV32 stack high-water: %u/%u bytes\n",(unsigned)(sizeof checkstack-i),(unsigned)sizeof checkstack);ck(i>12000,"stack margin");fflush(stdout);return 0;}
asm(".global _start\n_start:\n.option push\n.option norelax\nla gp,__global_pointer$\n.option pop\nla t0,checkstack\nli t1,196608\nadd sp,t0,t1\nli t1,165\n1: sb t1,0(t0)\naddi t0,t0,1\nbne t0,sp,1b\ncall run\nli a7,93\necall\n");
