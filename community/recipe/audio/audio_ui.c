/* Controller/touch entry for native PAPP2. Uses the launcher's SD browser. */
#include "edu_ui.h"
#include "track.h"
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
typedef struct {
  papp_surface_t *s;
  int no;
  int64_t start, last;
  bool armed;
} screen;
static bool progress(void *v, uint32_t n, uint32_t total) {
  screen *u = v;
  int64_t now = papp_time_us();
  papp_gamepad_t g = {0};
  papp_touch_point_t p;
  if (papp_exit_requested() || papp_input_key_down(0x29) ||
      (papp_input_gamepad(0, &g) && (g.buttons & PAPP_BTN_B)))
    return false;
  int touch = papp_disp_touch(u->s, &p, 1);
  if (!touch)
    u->armed = true;
  if (u->armed && touch > 0 && p.y >= 355)
    return false;
  if (n < total && u->last && now - u->last < 180000)
    return true;
  u->last = now;
  char line[100];
  ui_begin(u->s);
  ui_text_c(ui_large, 400, 91, "Extract CD audio", C_TEXT);
  snprintf(line, sizeof line, "Track %02d    %u%%", u->no,
           (unsigned)((uint64_t)n * 100 / total));
  ui_text_c(ui_med, 400, 185, line, C_TEXT);
  ui_rrect(70, 229, 660, 24, 8, C_RAISED);
  if (n)
    ui_rrect(70, 229, (uint64_t)n * 660 / total, 24, 8, C_BLUE);
  if (n && now - u->start >= 1000000) {
    uint32_t sec = ((now - u->start) / 1000) * (uint64_t)(total - n) / n / 1000;
    snprintf(line, sizeof line, "%u:%02u remaining (estimate)",
             (unsigned)(sec / 60), (unsigned)(sec % 60));
  } else
    strcpy(line, "Measuring read and encoder speed...");
  ui_text_c(ui_small, 400, 304, line, C_DIM);
  ui_rrect(90, 358, 620, 66, 9, C_BORDER);
  ui_text_c(ui_med, 400, 390, "Cancel (B)", C_TEXT);
  ui_end(u->s);
  return true;
}
static int pick_tracks(ra_disc *d) {
  int map[99], count = 0;
  for (int j = 0; j < d->count; j++)
    if (d->t[j].audio)
      map[count++] = j;
  if (!count) {
    papp_ui_message(
        "CD audio",
        "No ordinary stereo CD audio tracks. Data tracks are not audio.");
    return -2;
  }
  for (int first = 0;;) {
    int n = 0, ref[9];
    const char *items[9];
    char names[5][50];
    if (count > 1) {
      items[n] = "All audio tracks";
      ref[n++] = -1;
    }
    if (first) {
      items[n] = "Previous tracks";
      ref[n++] = -3;
    }
    for (int i = 0; i < 5 && first + i < count; i++) {
      ra_track *t = &d->t[map[first + i]];
      uint32_t s = (t->end - t->start) / 75;
      snprintf(names[i], sizeof names[i], "Track %02d    %u:%02u", t->no,
               (unsigned)(s / 60), (unsigned)(s % 60));
      items[n] = names[i];
      ref[n++] = map[first + i];
    }
    if (first + 5 < count) {
      items[n] = "More tracks";
      ref[n++] = -4;
    }
    int c = papp_ui_menu("Choose CD audio tracks", items, n, 0);
    if (c < 0 || c >= n)
      return -2;
    if (ref[c] == -3) {
      first -= 5;
      continue;
    }
    if (ref[c] == -4) {
      first += 5;
      continue;
    }
    return ref[c];
  }
}
static bool directory(const char *s) {
  const papp_if_fs_t *fs = papp_fs();
  if (!fs || !fs->mkdir)
    return false;
  if (!fs->mkdir(s))
    return true;
  struct stat st;
  return !stat(s, &st) && S_ISDIR(st.st_mode);
}
void recipe_audio_ui(void) {
  const char *srcs[] = {"USB optical drive", "CUE/BIN or CHD on SD"};
  int src = papp_ui_menu("Extract CD audio", srcs, 2, 1);
  if (src < 0 || src > 1)
    return;
  papp_pick_result_t r = {0};
  const char *path = "cdrom://usb";
  if (src) {
    papp_pick_cfg_t cfg = {.title = "Choose disc image",
                           .root = "/sd",
                           .extensions = ".cue,.chd",
                           .flags = PAPP_PICK_FILES_F};
    if (papp_ui_pick_file(&cfg, &r) != PAPP_PICK_RUN)
      return;
    path = r.path;
  }
  ra_disc *d = calloc(1, sizeof *d);
  if (!d) {
    papp_ui_message("CD audio", "Not enough memory for the track list.");
    return;
  }
  const char *err = ra_open(d, path);
  char summary[256] = {0};
  if (err)
    goto finish;
  int track = pick_tracks(d);
  if (track == -2)
    goto finish;
  const char *formats[] = {"WAV (uncompressed)", "FLAC (lossless)",
                           "Ogg Vorbis", "MP3 (192 kb/s)"};
  int fmt = papp_ui_menu("Output format", formats, 4, 0);
  if (fmt < 0 || fmt > 3)
    goto finish;
  uint32_t id = 2166136261u;
  for (int i = 0; i < d->count; i++) {
    id = (id ^ d->t[i].start) * 16777619u;
    id = (id ^ d->t[i].end) * 16777619u;
    id = (id ^ d->t[i].audio) * 16777619u;
  }
  char stem[70] = "usb-disc", folder[160];
  if (src) {
    const char *s = strrchr(path, '/');
    s = s ? s + 1 : path;
    size_t n = 0;
    while (s[n] && s[n] != '.' && n < sizeof(stem) - 1) {
      stem[n] = isalnum((unsigned char)s[n]) ? s[n] : '_';
      n++;
    }
    stem[n] = 0;
  }
  snprintf(folder, sizeof folder, "/sd/roms/pax/audio/%s-%08lx", stem,
           (unsigned long)id);
  if (!directory("/sd/roms") || !directory("/sd/roms/pax") ||
      !directory("/sd/roms/pax/audio") || !directory(folder)) {
    err = "Cannot create the SD audio folder.";
    goto finish;
  }
  screen u = {.s = ui_open()};
  if (!u.s) {
    err = "Not enough display memory.";
    goto finish;
  }
  int done = 0;
  for (int j = 0; j < d->count; j++) {
    if (!d->t[j].audio || (track >= 0 && j != track))
      continue;
    char out[RA_PATH];
    snprintf(out, sizeof out, "%s/track%02d.%s", folder, d->t[j].no,
             ra_ext(fmt));
    u.no = d->t[j].no;
    u.start = papp_time_us();
    u.last = 0;
    err = ra_export(d, j, fmt, out, progress, &u);
    if (err)
      break;
    done++;
  }
  papp_disp_surface_destroy(u.s);
  snprintf(summary, sizeof summary, "%s%sSaved %d track(s) in %s",
           err ? err : "", err ? "\n" : "", done, folder);
finish:
  ra_close(d);
  free(d);
  if (summary[0] || err)
    papp_ui_message("CD audio", summary[0] ? summary : err);
}

#include "mapping.inc"
