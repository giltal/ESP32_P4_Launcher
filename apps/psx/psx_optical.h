/* GPL-3.0-or-later. Read-only physical CD playback, not an image dumper. */
#ifndef PSX_OPTICAL_H
#define PSX_OPTICAL_H
#include <stdbool.h>
#include <stdint.h>
#define PSX_OPTICAL_PATH "cdrom://usb"
#define PSX_CD_FRAME_BYTES 2352
typedef struct psx_optical psx_optical_t;
psx_optical_t *psx_optical_open(const char *path);
void psx_optical_close(psx_optical_t *cd);
unsigned psx_optical_last_track(const psx_optical_t *cd);
uint32_t psx_optical_track_lba(const psx_optical_t *cd, unsigned track);
uint32_t psx_optical_leadout(const psx_optical_t *cd);
bool psx_optical_read(psx_optical_t *cd, uint32_t lba, void *frame);
bool psx_optical_ready(psx_optical_t *cd);
bool psx_optical_failed(void);
#endif
