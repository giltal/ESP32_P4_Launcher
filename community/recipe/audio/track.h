/* Native Recipe audio track interface. All offsets are source-file sectors, end
 * exclusive. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#define RA_MAX_TRACKS 99
#define RA_PATH 384
#define RA_FRAMES 588
#define RA_BYTES 2352
enum ra_kind { RA_CUE, RA_CHD, RA_DRIVE };
enum ra_format { RA_WAV, RA_FLAC, RA_OGG, RA_MP3 };
typedef struct {
  int no, audio;
  uint32_t start, end, gap;
  char path[RA_PATH];
} ra_track;
typedef struct {
  enum ra_kind kind;
  int count;
  ra_track t[RA_MAX_TRACKS];
  void *handle, *hunk;
  uint32_t hunkbytes, cached;
} ra_disc;
typedef bool (*ra_progress)(void *, uint32_t, uint32_t); /* false cancels */
const char *ra_open(ra_disc *, const char *);
void ra_close(ra_disc *);
const char *ra_export(ra_disc *, int, enum ra_format, const char *, ra_progress,
                      void *);
const char *ra_ext(enum ra_format);
const char *ra_chd_open(ra_disc *, const char *);
int ra_chd_read(ra_disc *, uint32_t, int16_t *);
const char *ra_drive_open(ra_disc *);
void ra_drive_close(ra_disc *);
typedef struct ra_secure ra_secure;
ra_secure *ra_secure_open(ra_disc *, ra_track *, ra_progress, void *);
int ra_secure_read(ra_secure *, int16_t *);
void ra_secure_close(ra_secure *);
typedef struct ra_enc ra_enc;
ra_enc *ra_enc_open(FILE *, enum ra_format, uint32_t);
bool ra_enc_write(ra_enc *, const int16_t *, unsigned);
bool ra_enc_close(ra_enc *, bool);
