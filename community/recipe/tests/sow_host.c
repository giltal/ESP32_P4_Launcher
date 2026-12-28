/* Exercise Recipe's real parser, incoming list, media dispatch and ARJ decoder.
 * The only substitutions are kiosk UI and filesystem host services. */
#define _GNU_SOURCE 1
#include <assert.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../src/main.c"

#ifdef HAVE_RECIPE_AUDIO
/* The audio path has its own tests. These fail fast if this SOW-only suite
 * ever invokes the unrelated audio parser/dispatcher. */
bool recipe_audio_mapping_valid(const char *source,const char *target)
{ (void)source;(void)target;abort(); }
const char *recipe_audio_run_map(const char *const *source,
                                const char *const *target,unsigned count)
{ (void)source;(void)target;(void)count;abort(); }
#endif

static unsigned open_files;
static const char *safe_path(const char *path)
{
  /* Tests run in an isolated generated fixture cwd. Mock /sd and /usbN. */
  assert(path && (!strncmp(path, "/sd", 3) || !strncmp(path, "/usb", 4)));
  assert(!strstr(path, "..") && path[0] == '/');
  return path + 1;
}
static void *svc_open(const char *path, const char *mode)
{
  FILE *f = fopen(safe_path(path), mode);
  if (f) ++open_files;
  return f;
}
static int svc_close(void *f)
{
  assert(open_files);
  --open_files;
  return fclose(f);
}
static size_t svc_read(void *p, size_t s, size_t n, void *f) { return fread(p,s,n,f); }
static size_t svc_write(const void *p, size_t s, size_t n, void *f) { return fwrite(p,s,n,f); }
static int svc_seek(void *f, long v, int whence) { return fseek(f,v,whence); }
static long svc_tell(void *f) { return ftell(f); }
static int svc_stat(const char *p, recipe_file_stat_t *out)
{
  struct stat s;
  if (stat(safe_path(p), &s)) return -1;
  out->size=s.st_size; out->mtime=s.st_mtime; out->is_dir=S_ISDIR(s.st_mode);
  return 0;
}
static int svc_mkdir(const char *p) { return mkdir(safe_path(p),0700); }
static int svc_remove(const char *p) { return unlink(safe_path(p)); }
static int svc_rename(const char *a,const char *b) { return rename(safe_path(a),safe_path(b)); }
static int svc_list(const char *p,char *out,int len)
{
  DIR *d=opendir(safe_path(p));
  if(!d) return -1;
  unsigned n=0;
  struct dirent *e;
  while((e=readdir(d))) {
    if(!strcmp(e->d_name,".") || !strcmp(e->d_name,"..")) continue;
    size_t sz=strlen(e->d_name)+1;
    if(sz>(size_t)len) break;
    memcpy(out,e->d_name,sz);out+=sz;len-=sz;++n;
  }
  closedir(d);
  return n;
}
static const recipe_services_t services={
 .abi_version=RECIPE_SERVICES_VERSION,
 .file_open=svc_open,.file_close=svc_close,.file_read=svc_read,.file_write=svc_write,
 .file_seek=svc_seek,.file_tell=svc_tell,.file_stat=svc_stat,.file_mkdir=svc_mkdir,
 .file_remove=svc_remove,.file_rename=svc_rename,.file_list_dir=svc_list,
 .mem_alloc=malloc,.mem_free=free,.log_printf=printf,
};

/* These are deliberately fail-fast: this headless test is for actual extraction
 * and UI selection dispatch, not LVGL rendering. */
void lv_label_set_text(lv_obj_t *obj,const char *text) { (void)obj;(void)text;abort(); }
void lv_obj_set_style_text_color(lv_obj_t *obj,lv_color_t c,lv_style_selector_t s) { (void)obj;(void)c;(void)s;abort(); }
lv_color_t lv_color_hex(uint32_t c) { (void)c;abort(); }
void lv_bar_set_value(lv_obj_t *obj,int32_t v,lv_anim_enable_t a) { (void)obj;(void)v;(void)a;abort(); }
uint32_t lv_timer_handler(void) { abort(); }
void lv_obj_delete(lv_obj_t *o) { (void)o;abort(); }
lv_obj_t *lv_display_get_screen_active(lv_display_t *d) { (void)d;abort(); }
lv_obj_t *lv_obj_create(lv_obj_t *p) { (void)p;abort(); }
void lv_obj_set_size(lv_obj_t *o,int32_t w,int32_t h) { (void)o;(void)w;(void)h;abort(); }
void lv_obj_remove_style_all(lv_obj_t *o) { (void)o;abort(); }

static bool load(const char *path)
{
  FILE *f=fopen(path,"rb"); assert(f);
  char *buf=malloc(MAX_JSON_BYTES+1); assert(buf);
  size_t n=fread(buf,1,MAX_JSON_BYTES,f);
  assert(!ferror(f) && feof(f));fclose(f);
  buf[n]=0; bool ok=parse_recipe(buf,(int)n);free(buf);return ok;
}
static int choose(const char *needle)
{
  scan_incoming_files();
  printf("Found %d rows:\n", g_incoming_count);
  for(int i=0;i<g_incoming_count;i++) printf(" %d: %s\n",i,g_incoming_names[i]);
  for(int i=0;i<g_incoming_count;i++)
    if(text_equal_ci(g_incoming_names[i],needle))return i;
  return -1;
}
int main(int argc,char **argv)
{
  assert(argc>=3);
  g_svc=&services;
  if(!strcmp(argv[1],"catalog")) {
    for(int i=2;i<argc;i++) {
      if(!load(argv[i])) {fprintf(stderr,"Invalid catalog recipe: %s\n",argv[i]);return 1;}
    }
    printf("PASS: selected native parser accepts %d catalog recipes\n",argc-2);
    return 0;
  }
  assert(argc==4);
  assert(load(argv[1]));
  int index=choose(argv[2]);
  if(index<0) return strcmp(argv[3],"absent")!=0;
  bool ok=run_recipe_for_incoming(index);
  printf("Result: %s; ready=%d; status=%s; open=%u\n",ok?"OK":"FAIL",g_success,g_status,open_files);
  if(open_files) return 2;
  return ok != (!strcmp(argv[3],"ok"));
}
