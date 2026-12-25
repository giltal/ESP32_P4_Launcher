/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>
#include <sys/queue.h>

typedef int esp_err_t;
#define CONFIG_IDF_TARGET_ESP32P4 1
#define ESP_OK 0
#define ESP_ERR_NO_MEM 1
#define ESP_ERR_INVALID_STATE 2
#define ESP_ERR_NOT_FOUND 3
#define ESP_ERR_INVALID_SIZE 4
#define ESP_ERR_MSC_INTERNAL 5
#define SFF8020I_COMMAND_SET 2
#define SCSI_COMMAND_SET 6
#define BULK_ONLY_TRANSFER 0x50
#define DEFAULT_XFER_SIZE 64
#define OPTICAL_WAIT_FOR_READY_TIMEOUT_MS 30000
#define WAIT_FOR_READY_TIMEOUT_MS 5000
#define pdMS_TO_TICKS(x) (x)
#define USB_BM_REQUEST_TYPE_DIR_OUT 0
#define USB_BM_REQUEST_TYPE_TYPE_CLASS 0x20
#define USB_BM_REQUEST_TYPE_RECIP_INTERFACE 1
#define USB_BM_REQUEST_TYPE_TYPE_STANDARD 0
#define USB_BM_REQUEST_TYPE_RECIP_ENDPOINT 2
#define USB_B_REQUEST_CLEAR_FEATURE 1
#define USB_SETUP_PACKET_SIZE 8
#define ESP_LOGI(tag,...) do {if(0) printf(__VA_ARGS__);}while(0)
#define ESP_LOGD ESP_LOGI
#define ESP_LOGW ESP_LOGI
static const char *esp_err_to_name(int e){(void)e;return "mock";}
#define TAG "test"
#define MSC_ENTER_CRITICAL() ((void)0)
#define MSC_EXIT_CRITICAL() ((void)0)
#define MSC_GOTO_ON_FALSE(exp,error) do { if (!(exp)) {ret=(error);goto fail;} }while(0)
#define MSC_GOTO_ON_FALSE_CRITICAL MSC_GOTO_ON_FALSE
#define MSC_GOTO_ON_ERROR(exp) do {ret=(exp);if(ret)goto fail;}while(0)
#define MSC_RETURN_ON_ERROR(exp) do {esp_err_t e=(exp);if(e)return e;}while(0)
typedef struct { uint8_t bmRequestType,bRequest;uint16_t wValue,wIndex,wLength; } usb_setup_packet_t;
typedef int usb_config_desc_t;
typedef struct { uint8_t iface_num,subclass,protocol,bulk_in_ep,bulk_out_ep; } msc_config_t;
typedef struct { uint8_t data_buffer[64]; } usb_transfer_t;
typedef struct msc_host_device {
 STAILQ_ENTRY(msc_host_device) tailq_entry;
 int transfer_done,handle; usb_transfer_t *xfer; msc_config_t config;
 struct{uint32_t block_size,block_count;}disk;
} msc_device_t,*msc_host_device_handle_t;
static struct {int client_handle; STAILQ_HEAD(,msc_host_device) devices_tailq;} drv={.client_handle=1};
static __typeof__(drv)*s_msc_driver=&drv;
typedef struct {uint8_t key,code,code_q;} scsi_sense_data_t;
static char trace[128];static unsigned ti,ctrl_count,fail_ctrl;static bool fail_claim,fail_inquiry;
static msc_config_t config={.iface_num=3,.subclass=2,.protocol=0x50,.bulk_in_ep=0x8b,.bulk_out_ep=0x0a};
static usb_setup_packet_t controls[3];
static void mark(char c){assert(ti+1<sizeof(trace));trace[ti++]=c;trace[ti]=0;}
static int xSemaphoreCreateBinary(void){return 1;}
static int usb_host_device_open(int cl,uint8_t a,int*h){(void)cl;(void)a;mark('O');*h=1;return 0;}
static int usb_host_get_active_config_descriptor(int h,const usb_config_desc_t **d){static int desc;assert(h==1);*d=&desc;return 0;}
static int extract_config_from_descriptor(const usb_config_desc_t*d,msc_config_t*c){assert(d);*c=config;return 0;}
static int usb_host_transfer_alloc(size_t n,int iso,usb_transfer_t**out){(void)n;(void)iso;*out=calloc(1,sizeof(**out));assert(*out);return 0;}
static int usb_host_interface_claim(int cl,int h,uint8_t i,int alt){assert(cl==1&&h==1&&i==3&&!alt);mark('C');return fail_claim?ESP_ERR_INVALID_STATE:0;}
static esp_err_t msc_control_transfer(msc_device_t*d,size_t n){assert(n==8&&ctrl_count<3);mark('R'+ctrl_count);memcpy(&controls[ctrl_count],d->xfer->data_buffer,8);return ++ctrl_count==fail_ctrl?ESP_ERR_MSC_INTERNAL:0;}
static void vTaskDelay(int ms){assert(ms==10);mark('D');}
static esp_err_t scsi_cmd_inquiry(msc_device_t*d){assert(d);mark('I');return fail_inquiry?ESP_ERR_MSC_INTERNAL:0;}
static esp_err_t scsi_cmd_start_stop(msc_device_t*d,bool start){assert(d&&start);mark('S');return 0;}
static esp_err_t scsi_cmd_sense(msc_device_t*d,scsi_sense_data_t*s){(void)d;(void)s;mark('!');return 0;}
static esp_err_t msc_wait_for_ready_state(msc_device_t*d,size_t n){assert(d&&n);mark('U');return 0;}
static esp_err_t scsi_cmd_read_capacity(msc_device_t*d,uint32_t*size,uint32_t*count){assert(d);mark('Q');*size=2048;*count=10;return 0;}
static esp_err_t msc_deinit_device(msc_device_t*d,bool failed){assert(d);mark(failed?'F':'E');STAILQ_REMOVE(&drv.devices_tailq,d,msc_host_device,tailq_entry);free(d->xfer);free(d);return 0;}
#define LX_USBDISK_MAX_DEVICES 4
static struct {uint8_t addr;} s_disks[LX_USBDISK_MAX_DEVICES];
static uint8_t s_waiting[8],s_lent[LX_USBDISK_MAX_DEVICES];
static bool s_waiting_returned[sizeof(s_waiting)],full;
static int free_slot(void){return full?-1:0;}
typedef enum {EV_CONNECTED,EV_RETURN} ev_type_t;
typedef struct {ev_type_t type;uint8_t addr;} ev_t;
#include "../../build/optical-reclaim-production.inc"
static void init(void){STAILQ_INIT(&drv.devices_tailq);ti=ctrl_count=fail_ctrl=0;trace[0]=0;fail_claim=fail_inquiry=false;config.subclass=2;config.protocol=0x50;memset(controls,0,sizeof(controls));memset(s_lent,0,sizeof(s_lent));memset(s_waiting,0,sizeof(s_waiting));memset(s_waiting_returned,0,sizeof(s_waiting_returned));full=false;}
static void eq(const char*s){if(strcmp(s,trace))fprintf(stderr,"expected %s got %s\n",s,trace);assert(!strcmp(s,trace));}
static void check_controls(void){assert(ctrl_count==3);assert(controls[0].bmRequestType==0x21&&controls[0].bRequest==0xff&&controls[0].wIndex==3);assert(controls[1].bmRequestType==2&&controls[1].bRequest==1&&controls[1].wIndex==0x8b);assert(controls[2].bmRequestType==2&&controls[2].bRequest==1&&controls[2].wIndex==0x0a);for(unsigned i=0;i<3;i++){assert(!controls[i].wValue&&!controls[i].wLength);}}
int main(void){msc_host_device_handle_t d=NULL;
 init();assert(!msc_host_install_device_after_lend(2,&d));eq("OCRDSTISUQ");check_controls();msc_deinit_device(d,false);puts("PASS returned optical: claim then reset then clears then INQUIRY");
 init();assert(!msc_host_install_device(2,&d));eq("OCISUQ");assert(!ctrl_count);msc_deinit_device(d,false);puts("PASS normal optical enumeration unchanged");
 init();config.subclass=6;assert(!msc_host_install_device_after_lend(2,&d));eq("OCIUQ");assert(!ctrl_count);msc_deinit_device(d,false);puts("PASS returned non-optical unchanged");
 init();config.protocol=0;assert(!msc_host_install_device_after_lend(2,&d));eq("OCISUQ");assert(!ctrl_count);msc_deinit_device(d,false);puts("PASS non-BOT no BOT reset");
 const char*errs[]={"OCRF","OCRDSF","OCRDSTF"};for(unsigned i=1;i<=3;i++){init();fail_ctrl=i;d=NULL;assert(msc_host_install_device_after_lend(2,&d)==ESP_ERR_MSC_INTERNAL&&!d);eq(errs[i-1]);assert(STAILQ_EMPTY(&drv.devices_tailq));}puts("PASS every reset/clear failure aborts before inquiry; cleanup no retry");
 init();fail_claim=true;d=NULL;assert(msc_host_install_device_after_lend(2,&d)==ESP_ERR_INVALID_STATE&&!d);eq("OCF");assert(!ctrl_count);puts("PASS claim failure means no control transfer");
 init();fail_inquiry=true;d=NULL;assert(msc_host_install_device_after_lend(2,&d)==ESP_ERR_MSC_INTERNAL&&!d);eq("OCRDSTIF");puts("PASS inquiry failure after resync propagates");
 init();event((ev_t){EV_CONNECTED,2});eq("OCISUQE");puts("PASS real disk event new enumeration uses ordinary install");
 init();s_lent[0]=2;event((ev_t){EV_RETURN,0});eq("OCRDSTISUQE");assert(!s_lent[0]);puts("PASS real disk return uses optical resync");
 init();full=true;s_lent[0]=2;event((ev_t){EV_RETURN,0});eq("");assert(s_waiting[0]==2&&s_waiting_returned[0]);full=false;next_waiting();eq("OCRDSTISUQE");assert(!s_waiting[0]&&!s_waiting_returned[0]);puts("PASS queued return retains provenance and consumes it");
 init();full=true;s_lent[0]=2;event((ev_t){EV_RETURN,0});event((ev_t){EV_CONNECTED,2});assert(s_waiting[0]==2&&!s_waiting_returned[0]);full=false;next_waiting();eq("OCISUQE");puts("PASS reused address receives normal enumeration not stale reset");
 init();s_lent[0]=2;fail_ctrl=2;event((ev_t){EV_RETURN,0});eq("OCRDSF");assert(!s_lent[0]);puts("PASS failed return not automatically retried");
 puts("12 actual-path tests passed");return 0;}
