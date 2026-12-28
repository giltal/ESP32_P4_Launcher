/* QEMU user-ISA smoke test of exact packaged PAPP2 ARJ objects. Filesystem
 * callbacks are test mocks, implemented with newlib/Linux syscalls. */
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <reent.h>
#include "arj_extract.h"

static long sys(long nr,long a,long b,long c,long d,long e)
{
    register long x asm("a0")=a,y asm("a1")=b,z asm("a2")=c,w asm("a3")=d,v asm("a4")=e,n asm("a7")=nr;
    asm volatile("ecall":"+r"(x):"r"(y),"r"(z),"r"(w),"r"(v),"r"(n):"memory");
    if(x<0){errno=-x;return -1;}return x;
}
static char heap[2*1024*1024] __attribute__((aligned(16)));
static ptrdiff_t used;
static struct _reent rr=_REENT_INIT(rr);
struct _reent *__getreent(void){return &rr;}
void *_sbrk(ptrdiff_t n){if(n< -used||n>(ptrdiff_t)sizeof(heap)-used){errno=ENOMEM;return(void*)-1;}char*p=heap+used;used+=n;return p;}
static const char *safe(const char *p){if(!p||strstr(p,"..")||p[0]=='/'||!*p)return NULL;return p;}
int _write(int fd,const void*p,size_t n){return sys(64,fd,(long)p,n,0,0);}
int _read(int fd,void*p,size_t n){return sys(63,fd,(long)p,n,0,0);}
int _open(const char*p,int flags,...){p=safe(p);if(!p)return -1;int f=(flags&3)|((flags&O_CREAT)?64:0)|((flags&O_TRUNC)?512:0)|((flags&O_APPEND)?1024:0)|((flags&O_EXCL)?128:0)|0x20000;return sys(56,-100,(long)p,f,0600,0);}
int _close(int fd){return sys(57,fd,0,0,0,0);}
long _lseek(int fd,long off,int wh){int64_t out=0;return sys(62,fd,off<0?-1:0,off,(long)&out,wh)<0?-1:out;}
int _isatty(int fd){return fd<=2;}
int _fstat(int fd,struct stat*s){memset(s,0,sizeof *s);if(fd<=2){s->st_mode=S_IFCHR;return 0;}long at=_lseek(fd,0,SEEK_CUR),n=_lseek(fd,0,SEEK_END);if(at<0||n<0)return -1;_lseek(fd,at,SEEK_SET);s->st_mode=S_IFREG;s->st_size=n;return 0;}
int _stat(const char*p,struct stat*s){int fd=_open(p,0);if(fd<0)return -1;int r=_fstat(fd,s);_close(fd);return r;}
int _unlink(const char*p){p=safe(p);return p?sys(35,-100,(long)p,0,0,0):-1;}
int _rename(const char*a,const char*b){a=safe(a);b=safe(b);return a&&b?sys(276,-100,(long)a,-100,(long)b,1):-1;}
int _link(const char*a,const char*b){(void)a;(void)b;return -1;}
int _getpid(void){return 1;}int _kill(int p,int sig){(void)p;(void)sig;return -1;}
void _exit(int e){sys(93,e,0,0,0,0);for(;;);}
int _gettimeofday(struct timeval*t,void*z){(void)z;t->tv_sec=0;t->tv_usec=0;return 0;}
int system(const char*cmd){(void)cmd;return -1;}

static int handles,progress;
static void *op(const char*p,const char*m){FILE*f=fopen(p,m);if(f)handles++;return f;}
static int cl(void*f){handles--;return fclose(f);}
static size_t rd(void*p,size_t s,size_t n,void*f){return fread(p,s,n,f);}
static size_t wr(const void*p,size_t s,size_t n,void*f){return fwrite(p,s,n,f);}
static int sk(void*f,long o,int w){return fseek(f,o,w);}
static long tl(void*f){return ftell(f);}
static int st(const char*p,recipe_file_stat_t*out){struct stat s;if(_stat(p,&s))return -1;memset(out,0,sizeof *out);out->size=s.st_size;out->is_dir=S_ISDIR(s.st_mode);return 0;}
static const recipe_services_t services={.abi_version=RECIPE_SERVICES_VERSION,.file_open=op,.file_close=cl,.file_read=rd,.file_write=wr,.file_seek=sk,.file_tell=tl,.file_stat=st,.file_remove=_unlink,.file_rename=_rename,.mem_alloc=malloc,.mem_free=free};
static void report(void *ctx,uint64_t done,uint64_t total){(void)ctx;if(done>(uint64_t)progress)progress=(int)done;if(total!=1)_exit(41);}
static unsigned char stack[24576] __attribute__((aligned(16),used));
static char err[128];
int run(void)
{
    for(int method=0;method<5;method++){
        char archive[16],out[16];snprintf(archive,sizeof archive,"m%d.sow",method);snprintf(out,sizeof out,"m%d.out",method);
        const recipe_arj_mapping_t maps[]={{"SYNTHETIC.BIN",out}};
        for(int retry=0;retry<2;retry++){
            progress=0;memset(err,0,sizeof err);
            int rc=recipe_arj_extract(&services,archive,maps,1,report,NULL,err,sizeof err);
            if(rc||handles||progress!=1){printf("FAIL method=%d retry=%d rc=%d handles=%d progress=%d err=%s\n",method,retry,rc,handles,progress,err);fflush(stdout);return 42;}
        }
        printf("PASS RV32 exact objects, method %d including retry\n",method);
    }
    unsigned i=0;while(i<sizeof stack&&stack[i]==0xa5)i++;
    printf("PASS 24 KiB worker stack, high-water %u bytes, heap break %ld\n",(unsigned)sizeof stack-i,(long)used);
    fflush(stdout);return i<2048?43:0;
}
asm(".global _start\n_start:\n.option push\n.option norelax\nla gp,__global_pointer$\n.option pop\nla t0,stack\nli t1,24576\nadd sp,t0,t1\nli t1,165\n1: sb t1,0(t0)\naddi t0,t0,1\nbne t0,sp,1b\ncall run\nli a7,93\necall\n");
