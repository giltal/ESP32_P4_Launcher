/* Recipe CD-DA: CUE layout and bounded streaming. */
#include "track.h"
#include <cdio/sector.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <libchdr/chd.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
static char *trim(char *s) {
  while (isspace((unsigned char)*s))
    ++s;
  size_t n = strlen(s);
  while (n && isspace((unsigned char)s[n - 1]))
    s[--n] = 0;
  return s;
}
static bool word(char **s, const char *key) {
  size_t n = strlen(key);
  if (strncasecmp(*s, key, n) || ((*s)[n] && !isspace((unsigned char)(*s)[n])))
    return false;
  *s = trim(*s + n);
  return true;
}
static bool rel(const char *p) {
  if (!*p || *p == '/' || strchr(p, '\\') || strchr(p, ':'))
    return false;
  while (*p) {
    const char *e = strchr(p, '/');
    size_t n = e ? (size_t)(e - p) : strlen(p);
    if (!n || (n == 1 && *p == '.') || (n == 2 && !strncmp(p, "..", 2)))
      return false;
    for (size_t i = 0; i < n; i++)
      if ((unsigned char)p[i] < 32)
        return false;
    if (!e)
      return true;
    p = e + 1;
  }
  return false;
}
static bool msf(const char *s, uint32_t *v) {
  int m, a, f, i = 0;
  if (strlen(s) > 9 || sscanf(s, "%3d:%2d:%2d%n", &m, &a, &f, &i) != 3 ||
      s[i] || m < 0 || a < 0 || a >= 60 || f < 0 || f >= 75)
    return false;
  *v = cdio_msf3_to_lba(m, a, f);
  return true;
}
static const char *cue(ra_disc *d, const char *path) {
  FILE *f = fopen(path, "rb");
  if (!f)
    return "Cannot open CUE sheet.";
  char line[768], file[RA_PATH] = "";
  uint32_t size = 0, last0 = 0;
  int width = 0, needs = 0, index1 = 0, have0 = 0;
  int lno = 0;
  const char *err = "Unsupported or inconsistent CUE sheet.";
  while (fgets(line, sizeof line, f)) {
    if (++lno > 32768 || (!strchr(line, '\n') && !feof(f)))
      goto fail;
    char *p = trim(line);
    if (word(&p, "FILE")) {
      if (d->count && (!index1 || needs))
        goto fail;
      char *name = p;
      if (*p == '"') {
        name = ++p;
        p = strchr(p, '"');
        if (!p)
          goto fail;
        *p++ = 0;
      } else {
        p = strpbrk(p, " \t");
        if (!p)
          goto fail;
        *p++ = 0;
      }
      if (strcasecmp(trim(p), "BINARY") || !rel(name))
        goto fail;
      const char *slash = strrchr(path, '/');
      int prefix = slash ? (int)(slash - path + 1) : 0;
      if (snprintf(file, sizeof file, "%.*s%s", prefix, path, name) >=
          (int)sizeof file)
        goto fail;
      struct stat st;
      if (stat(file, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 ||
          (uint64_t)st.st_size > INT32_MAX) {
        err = "Missing or oversized CUE companion file.";
        goto fail;
      }
      for (int j = 0; j < d->count; j++)
        if (!strcasecmp(file, d->t[j].path))
          goto fail;
      size = (uint32_t)st.st_size;
      width = 0;
      needs = 1;
    } else if (word(&p, "TRACK")) {
      int no, pos = 0;
      char mode[32];
      if (!file[0] || (!needs && !index1) || d->count == 99 ||
          sscanf(p, "%2d %31s%n", &no, mode, &pos) != 2 || p[pos] ||
          no != d->count + 1)
        goto fail;
      int audio = !strcasecmp(mode, "AUDIO"),
          w = audio || !strcasecmp(mode, "MODE1/2352") ||
                      !strcasecmp(mode, "MODE2/2352")
                  ? 2352
              : !strcasecmp(mode, "MODE1/2048") ? 2048
                                                : 0;
      if (!w || (width && width != w) || size % (unsigned)w)
        goto fail;
      width = w;
      ra_track *t = &d->t[d->count++];
      t->no = no;
      t->audio = audio;
      t->end = size / w;
      strcpy(t->path, file);
      needs = index1 = have0 = 0;
    } else if (word(&p, "INDEX")) {
      int ix, pos = 0;
      uint32_t n;
      if (!d->count || needs || sscanf(p, "%2d %n", &ix, &pos) != 1 || ix < 0 ||
          ix > 99 || !msf(p + pos, &n))
        goto fail;
      ra_track *t = &d->t[d->count - 1];
      if (n >= t->end)
        goto fail;
      if (ix == 0) {
        if (index1 || have0)
          goto fail;
        have0 = 1;
        last0 = n;
      } else if (ix == 1) {
        if (index1 || (have0 && last0 > n))
          goto fail;
        t->start = n;
        t->gap = have0 ? n - last0 : 0;
        if (d->count >= 2) {
          ra_track *prev = t - 1;
          if (!strcmp(t->path, prev->path)) {
            prev->end = have0 ? last0 : n;
            if (prev->end <= prev->start)
              goto fail;
          }
        }
        index1 = 1;
      } else if (!index1 || n < t->start)
        goto fail;
    } else if (word(&p, "FLAGS")) {
      if (!d->count || needs)
        goto fail;
      for (char *k = strtok(p, " \t"); k; k = strtok(NULL, " \t"))
        if (!strcasecmp(k, "PRE") || !strcasecmp(k, "4CH")) {
          err = "Pre-emphasis and four-channel CD audio are not supported.";
          goto fail;
        }
    } else if (!*p || word(&p, "REM") || word(&p, "TITLE") ||
               word(&p, "PERFORMER") || word(&p, "SONGWRITER") ||
               word(&p, "ISRC") || word(&p, "CATALOG") ||
               word(&p, "CDTEXTFILE"))
      continue;
    else if (word(&p, "PREGAP") || word(&p, "POSTGAP")) {
      uint32_t ignored;
      if (!d->count || needs || !msf(p, &ignored))
        goto fail;
    } else
      goto fail;
  }
  if (ferror(f) || !index1 || needs || !d->count)
    goto fail;
  fclose(f);
  return NULL;
fail:
  fclose(f);
  return err;
}
const char *ra_open(ra_disc *d, const char *p) {
  memset(d, 0, sizeof *d);
  if (!strcmp(p, "cdrom://usb")) {
    d->kind = RA_DRIVE;
    return ra_drive_open(d);
  }
  const char *e = strrchr(p, '.');
  if (e && !strcasecmp(e, ".cue"))
    return cue(d, p);
  if (e && !strcasecmp(e, ".chd")) {
    d->kind = RA_CHD;
    return ra_chd_open(d, p);
  }
  return "Select a CUE or CD CHD. Plain ISO does not contain CD audio tracks.";
}
void ra_close(ra_disc *d) {
  if (d->kind == RA_DRIVE)
    ra_drive_close(d);
  if (d->kind == RA_CHD && d->handle)
    chd_close(d->handle);
  free(d->hunk);
  memset(d, 0, sizeof *d);
}
const char *ra_ext(enum ra_format t) {
  return t == RA_WAV   ? "wav"
         : t == RA_MP3 ? "mp3"
         : t == RA_OGG ? "ogg"
                       : "flac";
}
const char *ra_export(ra_disc *d, int idx, enum ra_format fmt, const char *out,
                      ra_progress cb, void *ctx) {
  if (!out || idx < 0 || idx >= d->count || !d->t[idx].audio || fmt < RA_WAV ||
      fmt > RA_MP3)
    return "Not an audio track.";
  ra_track *t = d->t + idx;
  uint32_t len = t->end - t->start;
  if (!len || len > 99 * 60 * 75 + 59 * 75 + 74)
    return "Invalid track length.";
  char temp[RA_PATH];
  if (snprintf(temp, sizeof temp, "%s.part", out) >= (int)sizeof temp)
    return "Destination path too long.";
  struct stat st;
  if (!stat(out, &st) || !stat(temp, &st))
    return "Track or partial file already exists; nothing overwritten.";
  const char *err = NULL;
  FILE *in = NULL, *dest = NULL;
  ra_enc *enc = NULL;
  ra_secure *sec = NULL;
  int16_t *pcm = malloc(RA_BYTES * 4);
  if (!pcm) {
    err = "Not enough memory.";
    goto done;
  }
  if (d->kind == RA_CUE) {
    in = fopen(t->path, "rb");
    if (!in || fseek(in, (long)t->start * RA_BYTES, SEEK_SET)) {
      err = "Cannot open selected track.";
      goto done;
    }
  }
  if (d->kind == RA_DRIVE) {
    sec = ra_secure_open(d, t, cb, ctx);
    if (!sec) {
      err = "CD verification could not start.";
      goto done;
    }
  }
  /* The SDK preserves O_EXCL through the FS open mode, so a racing partial
   * is never truncated. FAT f_rename likewise refuses an existing name. */
  dest = fopen(temp, "wbx");
  if (!dest) {
    err = "Cannot create SD track.";
    goto done;
  }
  enc = ra_enc_open(dest, fmt, len * RA_FRAMES);
  if (!enc) {
    err = "Encoder could not start.";
    goto done;
  }
  for (uint32_t i = 0; i < len;) {
    unsigned n = len - i > 4 ? 4 : len - i;
    if (cb && !cb(ctx, i, len)) {
      err = "Cancelled.";
      break;
    }
    if (in) {
      if (fread(pcm, RA_BYTES, n, in) != n) {
        err = "Short read in track image.";
        break;
      }
    } else {
      for (unsigned j = 0; j < n; j++) {
        int ok =
            sec ? ra_secure_read(sec, pcm + j * RA_FRAMES * 2)
                : ra_chd_read(d, t->start + i + j, pcm + j * RA_FRAMES * 2);
        if (!ok) {
          err = "Audio read or verification failed; no track saved.";
          break;
        }
      }
      if (err)
        break;
    }
    if (!ra_enc_write(enc, pcm, n * RA_FRAMES)) {
      err = "Encoder or SD write failed.";
      break;
    }
    i += n;
  }
done:
  if (enc && !ra_enc_close(enc, !err) && !err)
    err = "Could not finish audio file.";
  if (dest) {
    if (fflush(dest) && !err)
      err = "Could not flush audio file.";
    if (fclose(dest) && !err)
      err = "Could not close audio file.";
    if (!err && (!stat(out, &st) || rename(temp, out)))
      err = "Could not publish track.";
    if (err)
      remove(temp);
  }
  if (in)
    fclose(in);
  if (sec)
    ra_secure_close(sec);
  free(pcm);
  if (!err && cb)
    cb(ctx, len, len);
  return err;
}
