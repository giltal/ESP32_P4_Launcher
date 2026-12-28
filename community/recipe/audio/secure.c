/* GPL-3.0-or-later. Bounded CDDA-only callbacks for GNU libcdio-paranoia.
 * The reader sees one selected audio track, never neighboring data sectors. */
#include "psx_optical.h"
#include "track.h"
#include <cdio/cdio.h>
#include <cdio/paranoia/cdda.h>
#include <cdio/paranoia/paranoia.h>
#include <setjmp.h>
#include <stdlib.h>
#include <string.h>
#ifdef RA_HOST_TEST
extern int64_t papp_time_us(void);
#else
#include "papp/papp.h"
#endif
extern bool recipe_cd_audio_track(psx_optical_t *, unsigned);
extern int recipe_cd_read(psx_optical_t *, unsigned, uint32_t, unsigned,
                          void *);
const char *ra_drive_open(ra_disc *d) {
  psx_optical_t *o = psx_optical_open(PSX_OPTICAL_PATH);
  if (!o)
    return "Could not open the USB CD drive or read its track list.";
  d->handle = o;
  unsigned n = psx_optical_last_track(o);
  if (!n || n > 99)
    return "Unsupported CD track layout.";
  for (unsigned i = 1; i <= n; i++) {
    ra_track *t = &d->t[i - 1];
    t->no = i;
    t->audio = recipe_cd_audio_track(o, i);
    t->start = psx_optical_track_lba(o, i);
    t->end = i == n ? psx_optical_leadout(o) : psx_optical_track_lba(o, i + 1);
    if (t->end <= t->start || t->end > 450000)
      return "Invalid CD track boundary.";
  }
  d->count = n;
  return NULL;
}
void ra_drive_close(ra_disc *d) {
  if (d->handle)
    psx_optical_close(d->handle);
}
typedef struct block {
  struct block *prev, *next;
  size_t size;
  max_align_t align;
} block;
struct ra_secure {
  cdrom_drive_t drive;
  cdrom_paranoia_t *p;
  ra_disc *disc;
  ra_track *track;
  ra_progress poll;
  void *ctx;
  uint32_t pos;
  size_t bytes;
  block *blocks;
  jmp_buf escape;
  unsigned calls;
  int bad;
};
static ra_secure *active;
#ifndef RA_MEMORY_LIMIT
#define RA_MEMORY_LIMIT (12u * 1024u * 1024u)
#endif
void *ra_pa_malloc(size_t n) {
  if (!active)
    return NULL;
  if (n > RA_MEMORY_LIMIT - active->bytes || n > SIZE_MAX - sizeof(block))
    longjmp(active->escape, 1);
  block *b = malloc(sizeof *b + n);
  if (!b)
    longjmp(active->escape, 1);
  b->next = active->blocks;
  b->prev = 0;
  if (b->next)
    b->next->prev = b;
  b->size = n;
  active->blocks = b;
  active->bytes += n;
  return b + 1;
}
void *ra_pa_calloc(size_t n, size_t z) {
  if (z && n > SIZE_MAX / z)
    longjmp(active->escape, 1);
  void *p = ra_pa_malloc(n * z);
  memset(p, 0, n * z);
  return p;
}
void ra_pa_free(void *p) {
  if (!p)
    return;
  block *b = (block *)p - 1;
  if (b->prev)
    b->prev->next = b->next;
  else
    active->blocks = b->next;
  if (b->next)
    b->next->prev = b->prev;
  active->bytes -= b->size;
  free(b);
}
void *ra_pa_realloc(void *p, size_t n) {
  if (!p)
    return ra_pa_malloc(n);
  if (!n) {
    ra_pa_free(p);
    return 0;
  }
  block *b = (block *)p - 1;
  void *q = ra_pa_malloc(n);
  memcpy(q, p, b->size < n ? b->size : n);
  ra_pa_free(p);
  return q;
}
static ra_secure *state(cdrom_drive_t *d) { return (ra_secure *)d->p_cdio; }
const driver_id_t cdio_os_driver = DRIVER_DEVICE;
driver_id_t cdio_get_driver_id(const CdIo_t *d) {
  (void)d;
  return DRIVER_DEVICE;
}
track_t cdio_get_first_track_num(const CdIo_t *d) {
  (void)d;
  return 1;
}
track_t cdio_get_last_track_num(const CdIo_t *d) {
  (void)d;
  return 1;
}
lsn_t cdio_cddap_disc_firstsector(cdrom_drive_t *d) {
  return state(d)->track->start;
}
lsn_t cdio_cddap_disc_lastsector(cdrom_drive_t *d) {
  return state(d)->track->end - 1;
}
lsn_t cdio_cddap_track_firstsector(cdrom_drive_t *d, track_t t) {
  return t == 1 ? cdio_cddap_disc_firstsector(d) : -1;
}
lsn_t cdio_cddap_track_lastsector(cdrom_drive_t *d, track_t t) {
  return t == 1 ? cdio_cddap_disc_lastsector(d) : -1;
}
int cdio_cddap_sector_gettrack(cdrom_drive_t *d, lsn_t n) {
  return n >= cdio_cddap_disc_firstsector(d) &&
                 n <= cdio_cddap_disc_lastsector(d)
             ? 1
             : -1;
}
int cdio_cddap_track_audiop(cdrom_drive_t *d, track_t t) {
  (void)d;
  return t == 1;
}
long cdio_cddap_read_timed(cdrom_drive_t *d, void *p, lsn_t b, long n,
                           int *ms) {
  ra_secure *s = state(d);
  int64_t before = papp_time_us();
  if (ms)
    *ms = 0;
  if (s->poll && !s->poll(s->ctx, s->pos, s->track->end - s->track->start))
    longjmp(s->escape, 1);
  if (++s->calls > 4096)
    longjmp(s->escape, 1);
  if (n <= 0 || b < cdio_cddap_disc_firstsector(d) ||
      (uint64_t)b + n > s->track->end)
    return -1;
  uint8_t scratch[RA_BYTES];
  if (!p) {
    if (n != 1)
      return -1;
    p = scratch;
  }
  int found = recipe_cd_read(s->disc->handle, s->track->no, b, n, p);
  if (ms)
    *ms = (papp_time_us() - before) / 1000;
  return found;
}
long cdio_cddap_read(cdrom_drive_t *d, void *p, lsn_t b, long n) {
  return cdio_cddap_read_timed(d, p, b, n, NULL);
}
static void feedback(long loc, paranoia_cb_mode_t m) {
  (void)loc;
  if (m == PARANOIA_CB_SKIP || m == PARANOIA_CB_READERR) {
    active->bad = 1;
    longjmp(active->escape, 1);
  }
}
ra_secure *ra_secure_open(ra_disc *d, ra_track *t, ra_progress cb, void *ctx) {
  if (active || !t->audio || !d->handle)
    return NULL;
  ra_secure *s = calloc(1, sizeof *s);
  if (!s)
    return NULL;
  active = s;
  if (setjmp(s->escape)) {
    ra_secure_close(s);
    return NULL;
  }
  s->disc = d;
  s->track = t;
  s->poll = cb;
  s->ctx = ctx;
  s->drive.opened = 1;
  s->drive.nsectors = 8;
  s->drive.tracks = 1;
  s->drive.p_cdio = (CdIo_t *)s;
  s->p = cdio_paranoia_init(&s->drive);
  if (!s->p) {
    ra_secure_close(s);
    return NULL;
  }
  cdio_paranoia_modeset(s->p, PARANOIA_MODE_VERIFY | PARANOIA_MODE_OVERLAP);
  cdio_paranoia_set_range(s->p, t->start, t->end - 1);
  return s;
}
int ra_secure_read(ra_secure *s, int16_t *dst) {
  if (!s || s != active || s->bad)
    return 0;
  if (setjmp(s->escape)) {
    s->bad = 1;
    return 0;
  }
  s->calls = 0;
  int16_t *p = cdio_paranoia_read_limited(s->p, feedback, 3);
  if (!p || s->bad)
    return 0;
  memcpy(dst, p, RA_BYTES);
  s->pos++;
  return 1;
}
void ra_secure_close(ra_secure *s) {
  if (!s)
    return; /* This also handles partially initialized upstream state. */
  while (s->blocks)
    ra_pa_free(s->blocks + 1);
  active = NULL;
  free(s);
}
