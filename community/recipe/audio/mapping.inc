/* Shared selection/overlay from audio_ui.c; mapped tracks keep their actual
 * disc numbers. */
#include "recipe_audio_map.h"
#include <strings.h>
static int map_format(const char *p) {
  const char *e = strrchr(p, '.');
  if (!e)
    return -1;
  for (int i = 0; i <= RA_MP3; i++)
    if (!strcasecmp(e + 1, ra_ext(i)))
      return i;
  return -1;
}
bool recipe_audio_mapping_valid(const char *s, const char *p) {
  if (!s || strlen(s) != 7 || strncasecmp(s, "TRACK", 5) ||
      !isdigit((unsigned char)s[5]) || !isdigit((unsigned char)s[6]) ||
      !strcmp(s + 5, "00") || !p || strncmp(p, "/sd/roms/", 9) ||
      strlen(p) > RA_PATH - 7 || map_format(p) < 0)
    return false;
  const char *i = p + 9;
  int depth = 0;
  while (*i) {
    const char *slash = strchr(i, '/');
    size_t n = slash ? (size_t)(slash - i) : strlen(i);
    if (!n || i[0] == '.' || i[n - 1] == '.' || i[n - 1] == ' ')
      return false;
    for (size_t j = 0; j < n; j++)
      if ((unsigned char)i[j] < 32 || strchr("\\:*?\"<>|", i[j]))
        return false;
    depth++;
    if (!slash)
      break;
    i = slash + 1;
    if (!*i)
      return false;
  }
  return depth >= 2;
}
static bool parents(const char *p) {
  char b[RA_PATH];
  strcpy(b, p);
  for (char *s = b + 4; *s; s++) {
    if (*s != '/')
      continue;
    *s = 0;
    if (!directory(b))
      return false;
    *s = '/';
  }
  return true;
}
const char *recipe_audio_run_map(const char *const *source,
                                 const char *const *target, unsigned count) {
  if (!source || !target || !count || count > 99)
    return "Invalid CD audio mapping.";
  for (unsigned i = 0; i < count; i++) {
    if (!recipe_audio_mapping_valid(source[i], target[i]))
      return "Invalid CD track number or SD audio destination.";
    for (unsigned k = 0; k < i; k++)
      if (!strcasecmp(target[k], target[i]))
        return "Duplicate CD audio target.";
  }
  const char *srcs[] = {"USB optical drive", "CUE/BIN or CHD on SD"};
  int mode = papp_ui_menu("Extract CD audio", srcs, 2, 1);
  if (mode < 0 || mode > 1)
    return "Cancelled.";
  papp_pick_result_t r = {0};
  const char *path = "cdrom://usb";
  if (mode) {
    papp_pick_cfg_t cfg = {.title = "Choose disc image",
                           .root = "/sd",
                           .extensions = ".cue,.chd",
                           .flags = PAPP_PICK_FILES_F};
    if (papp_ui_pick_file(&cfg, &r) != PAPP_PICK_RUN)
      return "Cancelled.";
    path = r.path;
  }
  ra_disc *d = calloc(1, sizeof *d);
  if (!d)
    return "Not enough memory.";
  const char *err = ra_open(d, path);
  screen u = {0};
  if (err)
    goto done;
  for (unsigned i = 0; i < count; i++) {
    int t = atoi(source[i] + 5) - 1;
    if (t < 0 || t >= d->count || d->t[t].no != t + 1 || !d->t[t].audio) {
      err = "The selected disc does not have the required audio track numbers.";
      goto done;
    }
  }
  u.s = ui_open();
  if (!u.s) {
    err = "Not enough display memory.";
    goto done;
  }
  for (unsigned i = 0; i < count; i++) {
    struct stat st;
    if (!stat(target[i], &st)) {
      if (S_ISREG(st.st_mode) && st.st_size > 0)
        continue;
      err = "A destination already exists but is not an audio file. Nothing "
            "overwritten.";
      goto done;
    }
    if (!parents(target[i])) {
      err = "Could not create the SD audio folder.";
      goto done;
    }
    u.no = atoi(source[i] + 5);
    u.last = 0;
    u.start = papp_time_us();
    err =
        ra_export(d, u.no - 1, map_format(target[i]), target[i], progress, &u);
    if (err)
      goto done;
  }
done:
  if (u.s)
    papp_disp_surface_destroy(u.s);
  ra_close(d);
  free(d);
  return err;
}
