/* GPL-3.0-or-later. Adapter for PCSX ReARMed's existing physical CD core. */
#include "psx_optical.h"
#include "core/core/libpcsxcore/cdrom-async.h"
#include "core/core/libpcsxcore/cdrom.h"

void *rcdrom_open(const char *name,u32 *total_lba,u32 *have_sub) {
    *total_lba=0; *have_sub=0;
    psx_optical_t *cd=psx_optical_open(name);
    if (cd) *total_lba=psx_optical_leadout(cd);
    return cd;
}
void rcdrom_close(void *stream) { psx_optical_close(stream); }
int rcdrom_getTN(void *stream,u8 *tn) {
    unsigned n=psx_optical_last_track(stream);
    if (!n) return -1;
    tn[0]=1; tn[1]=n; return 0;
}
int rcdrom_getTD(void *stream,u32 total_lba,u8 track,u8 *rt) {
    if (!stream || track>psx_optical_last_track(stream)) return -1;
    uint32_t lba=track?psx_optical_track_lba(stream,track):psx_optical_leadout(stream);
    if (!track && lba!=total_lba) return -1;
    lba2msf(lba+150,&rt[0],&rt[1],&rt[2]); return 0;
}
int rcdrom_getStatus(void *stream,struct CdrStat *stat) {
    stat->Type=CDRT_DATA; stat->mode1=0; stat->nodisk=!stream || psx_optical_failed();
    return 0;
}
int rcdrom_readSector(void *stream,unsigned int lba,void *b) {
    return psx_optical_read(stream,lba,b)?0:-1;
}
int rcdrom_isMediaInserted(void *stream) {
    return psx_optical_ready(stream)?1:0;
}
/* No synthesized subchannels or disc-auth support. Existing core unchanged. */
int rcdrom_readSub(void *stream,unsigned int lba,void *b) {
    (void)stream; (void)lba; (void)b; return -1;
}
