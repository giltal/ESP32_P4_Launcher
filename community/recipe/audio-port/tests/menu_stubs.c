/* Only the legacy installers (unrelated to CD-DA) are off-limits in this synthetic test. */
#include "papp/papp.h"
#include <assert.h>
const papp_if_net_t *papp_net(void){return NULL;}
bool papp_disp_info(papp_disp_info_t*d){(void)d;assert(!"Unexpected legacy display");return false;}
papp_surface_t *papp_disp_surface_create(const papp_surface_cfg_t*c){(void)c;assert(!"Unexpected legacy surface");return NULL;}
int papp_disp_present_ext(papp_surface_t*s,const void*p){(void)s;(void)p;assert(0);return -1;}
papp_thread_t *papp_thread_create(papp_thread_fn_t f,void*a,const papp_thread_cfg_t*c){(void)f;(void)a;(void)c;assert(0);return NULL;}
bool papp_thread_join(papp_thread_t*t,uint32_t m,int*e){(void)t;(void)m;(void)e;assert(0);return false;}
int papp_ui_open_app(const char*t,const char*a){(void)t;(void)a;assert(0);return -1;}
int __wrap_recipe_ui_run(const void*s){(void)s;assert(!"Unexpected legacy recipe execution");return -1;}
