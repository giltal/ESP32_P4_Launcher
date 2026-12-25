/* SPDX-License-Identifier: MIT */
#include <stdint.h>
#include <stdbool.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define ESP_OK 0
#define ESP_ERR_NOT_FOUND 1
#define ESP_ERR_INVALID_STATE 2
#define TAG "test"
#define PIPES 2
#define PAPP_USBH_MAX_DEVS 3
#define portMAX_DELAY -1
#define ESP_LOGE(...) ((void)0)
#define ESP_LOGI(...) ((void)0)
typedef int esp_err_t;
typedef struct { bool inflight;void *t,*done,*busy;uint8_t ep; } pipe_t;
typedef struct {bool used,closing;uint16_t claimed;void *h,*lock,*stream;uint8_t addr;pipe_t pipe[PIPES];} papp_usb_dev_t;
static papp_usb_dev_t s_devs[PAPP_USBH_MAX_DEVS];
static void *s_lock=(void*)1,*s_client=(void*)2;
static unsigned ret,failed_step,closed,released,freed;
static bool abandon(papp_usb_dev_t*d,pipe_t*p){assert(d&&p);if(failed_step==2)return false;p->inflight=false;return true;}
static bool lx_svc_usbh_iso_stop(papp_usb_dev_t*d){assert(d);if(failed_step==1)return false;d->stream=NULL;return true;}
static esp_err_t usb_host_transfer_free(void*t){assert(t);if(failed_step==3)return ESP_ERR_INVALID_STATE;freed++;return 0;}
static esp_err_t usb_host_interface_release(void*c,void*h,uint8_t i){assert(c&&h&&i<=15);if(failed_step==4)return ESP_ERR_INVALID_STATE;released++;return failed_step==6?ESP_ERR_NOT_FOUND:0;}
static esp_err_t usb_host_device_close(void*c,void*h){assert(c&&h);if(failed_step==5)return ESP_ERR_INVALID_STATE;closed++;return 0;}
static void vSemaphoreDelete(void*s){assert(s);}
static void xSemaphoreTake(void*s,int t){assert(s&&t==portMAX_DELAY);}
static void xSemaphoreGive(void*s){assert(s);}
static void lx_usbdisk_return_lent(void){for(unsigned i=0;i<PAPP_USBH_MAX_DEVS;i++)assert(!s_devs[i].used);ret++;}
#include "../../build/cleanup-production.inc"
static void init(unsigned f){memset(s_devs,0,sizeof(s_devs));ret=closed=released=freed=0;failed_step=f;s_devs[0]=(papp_usb_dev_t){.used=true,.claimed=1u<<3,.h=(void*)3,.lock=(void*)4,.stream=(void*)5,.addr=1,.pipe={{.inflight=true,.t=(void*)6,.done=(void*)7,.busy=(void*)8,.ep=0x81}}};}
int main(void){init(0);assert(lx_svc_usbh_end_run()==1&&ret==1&&closed==1&&released==1&&freed==1);puts("PASS fully closed owner returns lent drive");for(unsigned f=1;f<=5;f++){init(f);assert(!lx_svc_usbh_end_run()&&!ret&&s_devs[0].used&&s_devs[0].closing);if(f<=3)assert(!released&&!closed);if(f==4)assert(!closed&&s_devs[0].claimed);if(f==5)assert(!s_devs[0].claimed&&s_devs[0].h);printf("PASS failure %u retains ownership and suppresses return\n",f);}init(6);assert(lx_svc_usbh_end_run()==1&&ret==1);puts("PASS interface already absent may complete release");init(3);s_devs[1]=(papp_usb_dev_t){.used=true,.addr=2,.h=(void*)9};assert(lx_svc_usbh_end_run()==1&&!ret&&s_devs[0].used&&!s_devs[1].used);puts("PASS mixed completion with one retained owner does not return any lent drives");puts("8 actual cleanup-path tests passed");return 0;}
