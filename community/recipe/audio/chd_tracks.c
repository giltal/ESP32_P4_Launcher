#include "track.h"
#include <libchdr/chd.h>
#include <stdlib.h>
#include <string.h>
/* Modern CD CHD stores tracks in 2448-byte units, padded to four units.
 * CDDA samples in CHD are big endian, unlike ordinary BINARY CUE audio. */
const char *ra_chd_open(ra_disc *d, const char *p) {
  chd_file *c = NULL;
  if (chd_open(p, CHD_OPEN_READ, NULL, &c) != CHDERR_NONE)
    return "Cannot open this CHD.";
  d->handle = c;
  const chd_header *h = chd_get_header(c);
  if (!h || h->version != 5 || h->unitbytes != 2448 || !h->hunkbytes ||
      h->hunkbytes % 2448 || h->hunkbytes > 512 * 1024)
    return "Expected a standalone v5 CD CHD.";
  uint64_t base = 0;
  uint32_t used = 0;
  for (int i = 0; i <= 99; i++) {
    char s[320] = {0}, ty[24], sub[24], pgt[24], pgs[24];
    int no, frames, pg = 0, post = 0, consumed = 0;
    chd_error r = chd_get_metadata(c, CDROM_TRACK_METADATA2_TAG, i, s,
                                   sizeof(s) - 1, &used, NULL, NULL);
    if (r == CHDERR_NONE) {
      if (used >= sizeof s ||
          sscanf(s,
                 "TRACK:%d TYPE:%23s SUBTYPE:%23s FRAMES:%d PREGAP:%d "
                 "PGTYPE:%23s PGSUB:%23s POSTGAP:%d%n",
                 &no, ty, sub, &frames, &pg, pgt, pgs, &post, &consumed) != 8)
        return "Invalid CHD track metadata.";
    } else if (r == CHDERR_METADATA_NOT_FOUND) {
      r = chd_get_metadata(c, CDROM_TRACK_METADATA_TAG, i, s, sizeof(s) - 1,
                           &used, NULL, NULL);
      if (r == CHDERR_METADATA_NOT_FOUND)
        break;
      if (r != CHDERR_NONE || used >= sizeof s ||
          sscanf(s, "TRACK:%d TYPE:%23s SUBTYPE:%23s FRAMES:%d%n", &no, ty, sub,
                 &frames, &consumed) != 4)
        return "Invalid CHD track metadata.";
      pgt[0] = 0;
    } else
      return "Unreadable CHD track metadata.";
    if (i >= 99 || !consumed || no != i + 1 || frames <= 0 || frames > 450000 ||
        pg < 0 || post < 0 || pg > frames || base + frames > h->unitcount)
      return "Inconsistent CHD track layout.";
    ra_track *t = &d->t[i];
    t->no = no;
    t->audio = !strcmp(ty, "AUDIO");
    t->gap = pgt[0] == 'V' ? (unsigned)pg : 0;
    t->start = base + t->gap;
    t->end = base + frames;
    if (t->start >= t->end)
      return "Empty CHD track.";
    base += ((unsigned)frames + 3) & ~3u;
    d->count++;
  }
  if (!d->count || base != h->unitcount)
    return "Unsupported CHD track metadata or padding.";
  d->hunkbytes = h->hunkbytes;
  d->hunk = malloc(h->hunkbytes);
  d->cached = UINT32_MAX;
  return d->hunk ? NULL : "Not enough memory for a CHD hunk.";
}
int ra_chd_read(ra_disc *d, uint32_t sector, int16_t *out) {
  unsigned per = d->hunkbytes / 2448, idx = sector / per;
  if (idx != d->cached) {
    if (chd_read(d->handle, idx, d->hunk) != CHDERR_NONE)
      return 0;
    d->cached = idx;
  }
  const uint8_t *s = (uint8_t *)d->hunk + (sector % per) * 2448;
  for (int i = 0; i < 1176; i++)
    out[i] = (int16_t)((s[2 * i] << 8) | s[2 * i + 1]);
  return 1;
}
