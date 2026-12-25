/* GPL-3.0-or-later.
 * Bounded read-only PAPP USBH optical CD backend for ordinary emulator playback.
 * USB BOT framing follows the local launcher apps/player/cd_audio.c reference.
 * Only recognized optical interfaces, standard INQUIRY/TUR/REQUEST SENSE,
 * READ TOC and READ CD. No export, writes, raw command entry, disc-auth commands,
 * artificial sector/subchannel repair or retry of failed media reads. Before the
 * first command only, resynchronize the selected optical BOT interface after
 * the launcher lends it (class reset + endpoint halt clear).
 */
#include "psx_optical.h"
#include "papp/papp.h"
#include <stdlib.h>
#include <string.h>

#define SCAN_MAX 16
#define CFG_MAX 1024
#define TRACK_MAX 99
#define TOC_MAX (4+8*(TRACK_MAX+1))
#define TOC_HEADER 4
#define TOC_MIN (TOC_HEADER+8*2)
#define CACHE_BASE_FRAMES 4
#define CACHE_MAX_FRAMES 8
#define SEQUENTIAL_CONFIRM 4
#define READ_AHEAD_DMA_FREE (96u*1024u)
#define FILL_BUDGET_US 80000u
#define SLOW_COOLDOWN_DEMANDS 32u
#define STATS_INTERVAL_US 5000000
#define MAX_CD_LBA (100u*60u*75u-150u)

struct psx_optical {
    const papp_if_usbh_t *host;
    papp_usb_dev_t *dev;
    uint8_t iface, subclass, ep_in, ep_out, last;
    uint32_t tag, leadout;
    uint32_t start[TRACK_MAX+1];
    bool data[TRACK_MAX+1];
    uint32_t cache_start;
    unsigned cache_count,cache_capacity;
    uint8_t *cache;
    bool failed,have_last,have_fill;
    uint32_t last_lba,consecutive,last_fill_us,cooldown;
    unsigned last_track;
    /* Per-session statistics: only counts and timing, never media contents. */
    uint32_t demands,hits,read_commands,completed_fills,fetched,wide_fills;
    uint32_t dma_limited,slow_limited,max_fill_us;
    uint64_t total_fill_us;
    int64_t last_report_us;
};
static bool s_failed;

static uint32_t be32(const uint8_t *p) {
    return (uint32_t)p[0]<<24 | (uint32_t)p[1]<<16 | (uint32_t)p[2]<<8 | p[3];
}
static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[3]<<24 | (uint32_t)p[2]<<16 | (uint32_t)p[1]<<8 | p[0];
}
static void put_be32(uint8_t *p,uint32_t n) {
    p[0]=n>>24; p[1]=n>>16; p[2]=n>>8; p[3]=n;
}
static void put_le32(uint8_t *p,uint32_t n) {
    p[3]=n>>24; p[2]=n>>16; p[1]=n>>8; p[0]=n;
}
static bool fail(psx_optical_t *cd,const char *reason) {
    if (!s_failed) papp_log("PSX optical: %s; stop, close and reopen disc.\n",reason);
    s_failed=true;
    if (cd) { cd->failed=true; cd->cache_count=0; cd->have_last=false; cd->consecutive=0; }
    return false;
}
bool psx_optical_failed(void) { return s_failed; }

/* Only these internally constructed standard read commands may enter BOT.
 * Every data phase is IN. A CHECK CONDITION is distinct from broken transport. */
static int command(psx_optical_t *cd,const uint8_t *cdb,unsigned n,
                   void *data,uint32_t bytes,uint32_t *actual) {
    if (!cd || cd->failed || papp_exit_requested() || cd->host->gone(cd->dev)) {
        fail(cd,"device removed or playback stopped");
        return -1;
    }
    unsigned opcode=cdb[0];
    if (!((opcode==0x00 && n==6 && bytes==0) ||
          (opcode==0x03 && n==6 && bytes==18) ||
          (opcode==0x12 && n==6 && bytes==36) ||
          (opcode==0x43 && n==10 &&
           (bytes==TOC_HEADER || (bytes>=TOC_MIN && bytes<=TOC_MAX &&
                                  (bytes-TOC_HEADER)%8==0)) &&
           bytes==((uint32_t)cdb[7]<<8|cdb[8])) ||
          (opcode==0xbe && n==12 && bytes && bytes%PSX_CD_FRAME_BYTES==0 &&
           bytes<=cd->cache_capacity*PSX_CD_FRAME_BYTES &&
           bytes/PSX_CD_FRAME_BYTES==((uint32_t)cdb[6]<<16|(uint32_t)cdb[7]<<8|cdb[8]))) ||
        (bytes && !data)) {
        fail(cd,"command outside playback allowlist");
        return -1;
    }
    uint8_t cbw[31]={0}, csw[13]={0};
    memcpy(cbw,"USBC",4);
    uint32_t tag=++cd->tag;
    put_le32(cbw+4,tag); put_le32(cbw+8,bytes);
    /* SFF-8020i optical BOT expects 12-byte ATAPI command packets,
     * including the zero padding of nominal 6/10-byte SCSI commands.
     * The launcher MSC path uses the same framing on this BU40N. */
    cbw[12]=(bytes || cd->subclass==2)?0x80:0;
    cbw[14]=cd->subclass==2?12:n;
    memcpy(cbw+15,cdb,n);
    int r=cd->host->transfer(cd->dev,cd->ep_out,cbw,sizeof(cbw),2000);
    if (r!=(int)sizeof(cbw)) {
        papp_log("PSX optical: opcode %02x CBW OUT rc=%d wanted=31\n",opcode,r);
        fail(cd,"BOT command transfer failed"); return -1;
    }
    uint32_t got=0;
    if (bytes) {
        /* Match the launcher's normal optical MSC data timeout. The USBH
         * service itself still honors normal app exit and disconnect. */
        r=cd->host->transfer(cd->dev,cd->ep_in,data,bytes,15000);
        if (r<0 || (uint32_t)r>bytes) {
            papp_log("PSX optical: opcode %02x DATA IN rc=%d wanted=%u\n",opcode,r,(unsigned)bytes);
            fail(cd,"BOT IN transfer failed"); return -1;
        }
        got=r;
    }
    r=cd->host->transfer(cd->dev,cd->ep_in,csw,sizeof(csw),2000);
    if (r!=13 || memcmp(csw,"USBS",4) || le32(csw+4)!=tag ||
        le32(csw+8)!=bytes-got || csw[12]>1) {
        papp_log("PSX optical: opcode %02x CSW rc=%d signature_ok=%d tag_ok=%d residue=%u expected=%u status=%u\n",
                 opcode,r,!memcmp(csw,"USBS",4),le32(csw+4)==tag,
                 (unsigned)le32(csw+8),(unsigned)(bytes-got),(unsigned)csw[12]);
        fail(cd,"invalid BOT status/length/tag");
        return -1;
    }
    if (actual) *actual=got;
    if (csw[12] || got!=bytes)
        papp_log("PSX optical: opcode %02x status=%u data=%u/%u residue=%u\n",opcode,
                 (unsigned)csw[12],(unsigned)got,(unsigned)bytes,(unsigned)le32(csw+8));
    return csw[12]?1:0;
}

/* Normal CD-ready probe. Only initial unit attention is cleared once; no resets,
 * spin/eject/lock commands or read retries. */
static bool ready(psx_optical_t *cd,bool initial) {
    const uint8_t tur[6]={0};
    int ret=command(cd,tur,sizeof(tur),NULL,0,NULL);
    if (ret==0) return true;
    if (ret==1 && initial) {
        uint8_t sense[18]={0};
        const uint8_t cdb[6]={0x03,0,0,0,sizeof(sense),0};
        uint32_t actual=0;
        if (command(cd,cdb,sizeof(cdb),sense,sizeof(sense),&actual)==0 &&
            actual>=14 && (sense[0]&0x7e)==0x70 &&
            (sense[2]&15)==6 && command(cd,tur,sizeof(tur),NULL,0,NULL)==0)
            return true;
    }
    return fail(cd,"disc not ready or media changed");
}
bool psx_optical_ready(psx_optical_t *cd) { return cd && !cd->failed && ready(cd,false); }

static bool likely_optical(papp_usb_info_t *i) {
    i->product[sizeof(i->product)-1]=0;
    return strstr(i->product,"BU40N") || strstr(i->product,"BD-RE") ||
           strstr(i->product,"DVD") || strstr(i->product,"CD-ROM") ||
           strstr(i->product,"Optical"); /* named drive only, not a generic bridge */
}
static bool parse_interface(psx_optical_t *cd,const uint8_t *b,unsigned len) {
    if (len<9 || b[0]!=9 || b[1]!=2 || ((unsigned)b[3]<<8|b[2])!=len) return false;
    bool found=false, current=false;
    uint8_t iface=0,subclass=0,in=0,out=0;
    for (unsigned o=0;o<len;) {
        if (len-o<2 || b[o]<2 || b[o]>len-o) return false;
        unsigned n=b[o],type=b[o+1];
        if (type==4) {
            if (current && in && out) {
                if (found) return false;
                found=true; cd->iface=iface; cd->subclass=subclass; cd->ep_in=in; cd->ep_out=out;
            }
            if (n<9) return false;
            current=b[o+3]==0 && b[o+5]==8 &&
                (b[o+6]==2 || b[o+6]==5 || b[o+6]==6) && b[o+7]==0x50;
            iface=b[o+2]; subclass=b[o+6]; in=out=0;
        } else if (type==5 && current) {
            if (n<7) return false;
            uint8_t ep=b[o+2];
            if ((b[o+3]&3)==2) {
                if (!(ep&15) || (ep&0x70)) return false;
                if (ep&0x80) { if(in) return false; in=ep; }
                else { if(out) return false; out=ep; }
            }
        }
        o+=n;
    }
    if (current && in && out) {
        if (found) return false;
        found=true; cd->iface=iface; cd->subclass=subclass; cd->ep_in=in; cd->ep_out=out;
    }
    return found;
}

/* The MSC owner has relinquished the interface, so the host's new pipes are
 * initially DATA0 but the drive may retain the previous owner's endpoint data
 * toggles. Standard BOT reset plus the two CLEAR_FEATURE(ENDPOINT_HALT)
 * requests resets only this device interface's transport synchronization.
 * Never call during playback, never retry a failed media read.
 */
static bool sync_bot(psx_optical_t *cd) {
    if (papp_exit_requested() || cd->host->gone(cd->dev))
        return fail(cd,"optical drive no longer available");
    int r=cd->host->control(cd->dev,0x21,0xff,0,cd->iface,NULL,0,5000);
    papp_log("PSX optical: BOT interface resync iface=%u reset_rc=%d\n",cd->iface,r);
    if (r!=0) return fail(cd,"optical interface transport reset failed");
    papp_delay_ms(10);
    const uint8_t eps[2]={cd->ep_in,cd->ep_out};
    for (unsigned i=0;i<2;++i) {
        if (papp_exit_requested() || cd->host->gone(cd->dev))
            return fail(cd,"optical drive removed during synchronization");
        uint8_t ep=eps[i];
        int dev=cd->host->control(cd->dev,0x02,0x01,0,ep,NULL,0,5000);
        if (dev!=0) {
            papp_log("PSX optical: endpoint %02x device clear feature rc=%d\n",ep,dev);
            return fail(cd,"optical endpoint clear feature failed");
        }
        int host=cd->host->clear_halt(cd->dev,ep);
        papp_log("PSX optical: endpoint %02x device clear=%d host clear=%d\n",ep,dev,host);
        if (host!=PAPP_E_OK) return fail(cd,"optical host endpoint clear failed");
    }
    papp_log("PSX optical: selected interface synchronized before INQUIRY\n");
    return true;
}

/* MMC READ TOC format 0 supports a short allocation to obtain the
 * header and reported total size. Read exactly four bytes, then exactly
 * the validated whole table size. On the physical BU40N the old 804-byte
 * allocation returned 28 bytes but the following BOT CSW failed; this
 * bounded two-command sequence avoids the oversized short data phase.
 * Every command still requires its own valid status and residue, and
 * any short/inconsistent/no-response case terminates playback. */
static bool toc(psx_optical_t *cd) {
    uint8_t header[TOC_HEADER]={0}, b[TOC_MAX]={0};
    uint8_t cdb[10]={0x43,0,0,0,0,0,0,0,TOC_HEADER,0};
    uint32_t got=0;
    if (command(cd,cdb,sizeof(cdb),header,sizeof(header),&got)!=0 || got!=sizeof(header))
        return fail(cd,"CD TOC header read or status failed");
    unsigned n=((unsigned)header[0]<<8)|header[1],last=header[3];
    if (header[2]!=1 || !last || last>TRACK_MAX || n!=2+8*(last+1) ||
        n+2<TOC_MIN || n+2>TOC_MAX)
        return fail(cd,"unsupported or malformed CD TOC header");
    unsigned total=n+2;
    papp_log("PSX optical: CD TOC header first=%u last=%u reported=%u; exact table allocation=%u\n",
             (unsigned)header[2],last,n,total);
    cdb[7]=total>>8; cdb[8]=total;
    got=0;
    if (command(cd,cdb,sizeof(cdb),b,total,&got)!=0 || got!=total)
        return fail(cd,"CD TOC full read or status failed");
    if (memcmp(b,header,sizeof(header))!=0)
        return fail(cd,"CD TOC header changed between reads");
    papp_log("PSX optical: exact TOC table bytes=%u; status verified\n",total);
    uint32_t prev=0;
    for (unsigned i=1;i<=last+1;++i) {
        const uint8_t *ent=b+4+8*(i-1);
        uint32_t lba=be32(ent+4);
        if ((ent[1]>>4)!=1 || ent[2]!=(i==last+1?0xaa:i) ||
            lba>MAX_CD_LBA || (i==1?lba!=0:lba<=prev))
            return fail(cd,"unsupported CD track geometry");
        if (i<=last) {
            cd->start[i]=lba; cd->data[i]=(ent[1]&4)!=0;
            /* Scope: one standard data track plus optional CD-DA tracks.
             * No multi-session or audio-only discs in this PSX entry. */
            if (cd->data[i]!=(i==1)) return fail(cd,"expected first data track plus optional audio");
        } else cd->leadout=lba;
        prev=lba;
    }
    cd->last=last;
    papp_log("PSX optical: CD TOC tracks=%u leadout=%u sectors\n",last,(unsigned)cd->leadout);
    return true;
}

psx_optical_t *psx_optical_open(const char *path) {
    s_failed=false;
    if (!path || strcmp(path,PSX_OPTICAL_PATH)) { fail(NULL,"unsupported CD selection"); return NULL; }
    const papp_if_usbh_t *host=papp_usbh();
    if (!host || host->hdr.version<1 || host->hdr.size<offsetof(papp_if_usbh_t,claim_endpoint) ||
        !host->list || !host->open || !host->close || !host->config_descriptor ||
        !host->claim || !host->transfer || !host->control || !host->clear_halt || !host->gone) {
        fail(NULL,"USB optical host unavailable"); return NULL;
    }
    papp_usb_info_t infos[SCAN_MAX]={0};
    int count=host->list(infos,SCAN_MAX),selected=-1;
    if (count<1 || count>SCAN_MAX) { fail(NULL,"USB devices unavailable"); return NULL; }
    for (int i=0;i<count;++i) if (likely_optical(&infos[i])) {
        if (selected>=0) { fail(NULL,"disconnect other optical drives"); return NULL; }
        selected=i;
    }
    if (selected<0) { fail(NULL,"no recognized optical drive"); return NULL; }
    psx_optical_t *cd=calloc(1,sizeof(*cd));
    if (!cd) { fail(NULL,"no optical cache memory"); return NULL; }
    cd->host=host;
    /* Cache itself lives in PSRAM; the USBH service has its own DMA buffer.
     * If the optional expanded cache cannot be allocated, keep the proven
     * four-frame path. Do not issue a larger USB read to probe allocation. */
    cd->cache=papp_alloc(CACHE_MAX_FRAMES*PSX_CD_FRAME_BYTES,PAPP_MEM_LARGE,64);
    cd->cache_capacity=CACHE_MAX_FRAMES;
    if (!cd->cache) {
        cd->cache=papp_alloc(CACHE_BASE_FRAMES*PSX_CD_FRAME_BYTES,PAPP_MEM_ANY,64);
        cd->cache_capacity=CACHE_BASE_FRAMES;
    }
    if (!cd->cache) { fail(cd,"no optical cache memory"); goto error; }
    cd->last_report_us=papp_time_us();
    papp_log("PSX optical: read-ahead adaptive %u->%u sectors, cache=%u bytes; fallback on seeks/slow fill/DMA headroom\n",
             CACHE_BASE_FRAMES,cd->cache_capacity,cd->cache_capacity*PSX_CD_FRAME_BYTES);
    int err=0;
    cd->dev=host->open(infos[selected].addr,&err);
    if (!cd->dev) { fail(cd,"cannot open optical drive"); goto error; }
    uint8_t cfg[CFG_MAX];
    int n=host->config_descriptor(cd->dev,cfg,sizeof(cfg));
    if (n<0 || n>CFG_MAX || !parse_interface(cd,cfg,n) ||
        host->claim(cd->dev,cd->iface,0)!=PAPP_E_OK) {
        fail(cd,"optical BOT claim failed"); goto error;
    }
    papp_log("PSX optical: claimed named USB optical %s addr=%u speed=%u iface=%u subclass=%02x IN=%02x OUT=%02x\n",
             infos[selected].product,infos[selected].addr,infos[selected].speed,cd->iface,cd->subclass,cd->ep_in,cd->ep_out);
    if (!sync_bot(cd)) goto error;
    uint8_t inquiry[36]={0};
    const uint8_t inq[6]={0x12,0,0,0,sizeof(inquiry),0};
    uint32_t actual=0;
    if (command(cd,inq,sizeof(inq),inquiry,sizeof(inquiry),&actual)!=0 ||
        actual!=sizeof(inquiry) || (inquiry[0]&0x1f)!=5) {
        fail(cd,"device is not confirmed CD/DVD optical class"); goto error;
    }
    papp_log("PSX optical: SCSI INQUIRY optical peripheral confirmed\n");
    if (!ready(cd,true) || !toc(cd)) goto error;
    return cd;
error:
    psx_optical_close(cd);
    return NULL;
}
static void report_cache(psx_optical_t *cd,int64_t now,bool force) {
    if (!cd || !cd->demands || (!force && now-cd->last_report_us<STATS_INTERVAL_US)) return;
    cd->last_report_us=now;
    papp_log("PSX optical cache: demand=%u hits=%u READ_CD=%u fetched=%u wide=%u cap=%u avg_fill_us=%u max_fill_us=%u dma_limited=%u slow_limited=%u\n",
             (unsigned)cd->demands,(unsigned)cd->hits,(unsigned)cd->read_commands,
             (unsigned)cd->fetched,(unsigned)cd->wide_fills,cd->cache_capacity,
             (unsigned)(cd->completed_fills?cd->total_fill_us/cd->completed_fills:0),
             (unsigned)cd->max_fill_us,(unsigned)cd->dma_limited,(unsigned)cd->slow_limited);
}
void psx_optical_close(psx_optical_t *cd) {
    if (!cd) return;
    report_cache(cd,papp_time_us(),true);
    if (cd->dev) cd->host->close(cd->dev);
    if (cd->cache) papp_free(cd->cache);
    free(cd);
}
unsigned psx_optical_last_track(const psx_optical_t *cd) { return cd?cd->last:0; }
uint32_t psx_optical_track_lba(const psx_optical_t *cd,unsigned track) {
    return cd && track && track<=cd->last?cd->start[track]:0;
}
uint32_t psx_optical_leadout(const psx_optical_t *cd) { return cd?cd->leadout:0; }
bool psx_optical_read(psx_optical_t *cd,uint32_t lba,void *frame) {
    if (!cd || !frame || cd->failed) return false;
    if (papp_exit_requested() || cd->host->gone(cd->dev)) return fail(cd,"disc unavailable");
    if (lba>=cd->leadout) {
        /* Never issue a read outside the supplied TOC. Invalidate old cache
         * and forward-run confidence after an out-of-range request. */
        cd->cache_count=0; cd->have_last=false; cd->consecutive=0;
        return false;
    }
    unsigned tr=cd->last;
    while (tr>1 && lba<cd->start[tr]) --tr;
    ++cd->demands;
    if (cd->cooldown) --cd->cooldown;
    if (cd->have_last && tr==cd->last_track) {
        if (lba==cd->last_lba) {
            /* Re-reading the same sector is not new forward progress. */
        } else if (lba==cd->last_lba+1) {
            if (cd->consecutive<255) ++cd->consecutive;
        } else cd->consecutive=1;
    } else cd->consecutive=1;
    cd->have_last=true; cd->last_lba=lba; cd->last_track=tr;
    if (lba>=cd->cache_start && lba-cd->cache_start<cd->cache_count) {
        ++cd->hits;
        memcpy(frame,cd->cache+(lba-cd->cache_start)*PSX_CD_FRAME_BYTES,PSX_CD_FRAME_BYTES);
        return true;
    }
    cd->cache_count=0;
    unsigned window=CACHE_BASE_FRAMES;
    if (cd->cache_capacity>CACHE_BASE_FRAMES && cd->consecutive>=SEQUENTIAL_CONFIRM && cd->have_fill) {
        if (cd->cooldown || cd->last_fill_us>FILL_BUDGET_US) ++cd->slow_limited;
        else if (papp_mem_free_size(PAPP_MEM_FAST|PAPP_MEM_DMA)<READ_AHEAD_DMA_FREE) ++cd->dma_limited;
        else window=cd->cache_capacity;
    }
    uint32_t end=tr==cd->last?cd->leadout:cd->start[tr+1];
    unsigned count=end-lba<window?end-lba:window;
    int64_t began=papp_time_us();
    if (!ready(cd,false)) return false;
    /* Existing physical read semantics. Entire raw sector or CD-DA sample
     * bytes are returned unchanged. Never span track/leadout. The only USB
     * work stays on the main CDR caller; no prefetch task or concurrent BOT. */
    uint8_t cdb[12]={0xbe,cd->data[tr]?0:0x04};
    put_be32(cdb+2,lba);
    cdb[8]=count; cdb[9]=cd->data[tr]?0xf8:0x10;
    uint32_t bytes=count*PSX_CD_FRAME_BYTES,actual=0;
    ++cd->read_commands;
    if (command(cd,cdb,sizeof(cdb),cd->cache,bytes,&actual)!=0 || actual!=bytes)
        return fail(cd,"raw CD read failed or was short");
    int64_t now=papp_time_us(), elapsed=now-began;
    uint32_t took=(elapsed<0 || elapsed>UINT32_MAX)?UINT32_MAX:(uint32_t)elapsed;
    cd->have_fill=true; cd->last_fill_us=took;
    ++cd->completed_fills; cd->fetched+=count; cd->total_fill_us+=took;
    if (took>cd->max_fill_us) cd->max_fill_us=took;
    if (count>CACHE_BASE_FRAMES) {
        ++cd->wide_fills;
        if (took>FILL_BUDGET_US) cd->cooldown=SLOW_COOLDOWN_DEMANDS;
    }
    cd->cache_start=lba; cd->cache_count=count;
    memcpy(frame,cd->cache,PSX_CD_FRAME_BYTES);
    report_cache(cd,now,false);
    return true;
}
