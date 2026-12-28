/* Unit USB peripheral: exact Recipe BOT/TOC code talks to this generated CD-DA fixture. */
#include "papp/papp.h"
#include <stdio.h>
#include <assert.h>
#include <string.h>
#include <stdlib.h>
extern int failread,reads;
static FILE *opt;static unsigned tag,bytes,stage,status,lead;static uint8_t cmd[16];static int dev;
static int list(papp_usb_info_t*out,int n){assert(n>0);memset(out,0,sizeof *out);out->addr=2;strcpy(out->product,"Synthetic CD-ROM");return 1;}
static papp_usb_dev_t *op(uint8_t a,int *err){assert(a==2);*err=0;opt=fopen("disc.bin","rb");assert(opt);fseek(opt,0,SEEK_END);lead=ftell(opt)/2352;stage=0;return (void*)&dev;}
static void cl(papp_usb_dev_t*d){assert(d==(void*)&dev);fclose(opt);opt=NULL;}
static int conf(papp_usb_dev_t *d,void *b,size_t n){static const uint8_t c[]={9,2,32,0,1,1,0,0x80,50,9,4,0,0,2,8,2,0x50,0,7,5,0x81,2,64,0,0,7,5,2,2,64,0,0};assert(d==(void*)&dev&&n>=sizeof c);memcpy(b,c,sizeof c);return sizeof c;}
static int claim(papp_usb_dev_t*d,uint8_t i,uint8_t alt){assert(d==(void*)&dev&&!i&&!alt);return 0;}
static int ctrl(papp_usb_dev_t*d,uint8_t t,uint8_t r,uint16_t v,uint16_t i,void*p,uint16_t n,uint32_t tm){assert(d==(void*)&dev&&!p&&!v&&!n&&tm>0);assert((t==0x21&&r==0xff&&!i)||(t==2&&r==1&&(i==2||i==0x81)));return 0;}
static bool gone(papp_usb_dev_t*d){return d!=(void*)&dev||!opt;}
static int halt(papp_usb_dev_t*d,uint8_t ep){assert(!gone(d)&&(ep==2||ep==0x81));return 0;}
static int transfer(papp_usb_dev_t*d,uint8_t ep,void*v,size_t n,uint32_t tm){uint8_t *p=v;assert(!gone(d)&&tm>0);if(ep==2){assert(stage==0&&n==31&&!memcmp(p,"USBC",4)&&p[14]==12);memcpy(&tag,p+4,4);memcpy(&bytes,p+8,4);memcpy(cmd,p+15,12);assert(p[12]==128);stage=bytes?1:2;status=0;return n;}
 assert(ep==0x81);if(stage==2){assert(n==13);memset(v,0,13);memcpy(p,"USBS",4);memcpy(p+4,&tag,4);p[12]=status;stage=0;return 13;}
 assert(stage==1&&n==bytes);stage=2;memset(v,0,n);if(cmd[0]==0x12){assert(n==36);p[0]=5;return n;}if(cmd[0]==0x43){assert(n==(unsigned)(cmd[7]<<8|cmd[8])&&(n==28||n==4));p[1]=26;p[2]=1;p[3]=2;if(n>4){p[5]=0x14;p[6]=1;p[13]=0x10;p[14]=2;p[19]=4;p[21]=0x10;p[22]=0xaa;p[24]=lead>>24;p[25]=lead>>16;p[26]=lead>>8;p[27]=lead;}return n;}
 assert(cmd[0]==0xbe&&cmd[1]==4&&cmd[9]==16&&cmd[10]==0);unsigned l=(uint32_t)cmd[2]<<24|cmd[3]<<16|cmd[4]<<8|cmd[5],k=cmd[8];assert(l>=4&&l+k<=lead&&k>0&&k<=8&&n==2352*k);reads++;if(failread){status=1;return n;}assert(!fseek(opt,l*2352,SEEK_SET)&&fread(p,1,n,opt)==n);return n;}
static const papp_if_usbh_t api={.hdr={.version=1,.size=sizeof(papp_if_usbh_t)},.list=list,.open=op,.close=cl,.config_descriptor=conf,.claim=claim,.control=ctrl,.transfer=transfer,.clear_halt=halt,.gone=gone};
const papp_if_usbh_t *papp_usbh(void){return &api;}void papp_delay_ms(uint32_t ms){(void)ms;}void* papp_alloc(size_t n,uint32_t caps,size_t align){(void)caps;(void)align;return malloc(n);}void papp_free(void*p){free(p);}void papp_log(const char*fmt,...){(void)fmt;}
