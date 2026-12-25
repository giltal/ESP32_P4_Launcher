/*
 * PlayStation on the launcher: PCSX ReARMed as ported to the ESP32-P4 by midworld
 * (pcsx-esp32: RV32 dynamic recompiler, UNAI GPU, apps/psx/core), driven through
 * the core's libretro interface.
 *
 * emu_main.c (the shared emulator main) picks the disc and calls psx_run(path).
 * This file is a small libretro frontend on the odroid layer:
 *   video  RGB565 up to 640x480 -> ili9341_write_frame_rgb565_custom (the launcher scales it)
 *   GPU    UNAI renderer on a thread on core 1 (gpulib's gpu_async); SAVE_DIR/nogputhread = off
 *   audio  44100 Hz stereo -> odroid_audio_submit (blocks when the ring is full: paces the game)
 *   input  pad -> digital PlayStation pad: A = Circle, B = Cross, X = Triangle, Y = Square,
 *          L/R = L1/R1, Select/Start; Select + L / Select + R = L2 / R2.
 *          The left screen edge = menu, the right edge = volume (X / Y are game buttons)
 *   JIT    executable PSRAM from the launcher (papp_code_alloc, MEM v2), else the interpreter;
 *          SAVE_DIR/nojit = interpreter; SAVE_DIR/hires = 512/640-wide, 480-line frames at full size; SAVE_DIR/v1jit = generated code without Zb* on v3.x too; SAVE_DIR/nopie = GTE transforms without PIE;
 *          SAVE_DIR/nogpupie = the GPU's C spans; SAVE_DIR/nokernpie = frame conversion, SPU mixing,
 *          VRAM lines and MDEC in C (psx_pie.c); SAVE_DIR/prof = sampling profile to /sd/review/prof (psx_prof.c)
 *   BIOS   /sd/roms/psx/scph5501.bin (or scph1001, scph5500, scph5502, scph7001, scph101,
 *          psxonpsp660) when present, else the core's HLE BIOS
 *   cards  memory card 1 = SAVE_DIR/<disc>.srm (written when it changes, and on exit);
 *          save state SAVE_DIR/<disc>.sav (the browser's Resume)
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "papp/papp.h"
#include "libretro.h"
#include "psx_optical.h"
#include "odroid_audio.h"
#include "odroid_display.h"
#include "odroid_input.h"
#include "odroid_menu.h"
#include "odroid_settings.h"

#define SAVE_DIR    "/sd/odroid/data/psx"
#define SYSTEM_DIR  "/sd/roms/psx"

void app_return_to_launcher(void);
void psx_map_init(void);                                /* psx_platform.c */
void psx_regs_place(void *regs);
void rv32rec_code_usage(uint32_t *used, uint32_t *size, uint32_t *flushes, uint32_t *drops, uint32_t *compiles);
extern bool psx_nojit, psx_gpu_thread_off;
extern unsigned psx_code_bytes;
extern uint32_t psx_gpu_wait_us;
extern int rv32rec_zb, rv32rec_pie, rv32rec_pie_v1;     /* rv32rec_gen.c: Zba/Zbb/Zbs, PIE and its encoding in generated code */
const char *psx_gpu_pick(int chip_rev, int no_pie);     /* psx_pie.c: the GPU build for this chip */
const char *psx_kern_pick(int chip_rev, int no_pie);    /* psx_pie.c: the PIE kernels for this chip */
void psx_kern_check(void);
void psx_prof_start(void *jit, uint32_t jit_size);      /* psx_prof.c: SAVE_DIR/prof */
void psx_prof_mark(void);
extern void *psx_code_ptr;

/* ── libretro callbacks ────────────────────────────────────────────────── */

static const struct retro_core_option_v2_definition *s_core_options;
static bool s_optical;
static bool s_drc = true;
static bool s_hires;                                    /* SAVE_DIR/hires */

static const struct { const char *key, *value; } s_options[] = {
    { "pcsx_rearmed_bios", "auto" },                    /* a real BIOS if it's on the card, else HLE */
    { "pcsx_rearmed_region", "auto" },
    { "pcsx_rearmed_frameskip_type", "auto" },          /* skip drawing when the sound runs low */
    { "pcsx_rearmed_frameskip_threshold", "30" },
    { "pcsx_rearmed_rgb32_output", "disabled" },
    { "pcsx_rearmed_gpu_thread_rendering", "enabled" },
    { "pcsx_rearmed_scale_hires", "enabled" },          /* 512/640-wide and 480-line frames shown at 320x240 */
    { "pcsx_rearmed_show_bios_bootlogo", "disabled" },
    { "pcsx_rearmed_memcard2", "disabled" },
    { "pcsx_rearmed_multitap", "disabled" },
    { "pcsx_rearmed_negcon_deadzone", "0" },
    { "pcsx_rearmed_spu_interpolation", "simple" },
    { "pcsx_rearmed_spu_reverb", "enabled" },
    { "pcsx_rearmed_cd_readahead", "0" },
};

static void core_log(enum retro_log_level level, const char *fmt, ...)
{
    if (level < RETRO_LOG_INFO) return;
    va_list ap;
    va_start(ap, fmt);
    char line[200];
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    papp_log("PCSX: %s", line);
    if (!line[0] || line[strlen(line) - 1] != '\n') papp_log("\n");
}

static retro_audio_buffer_status_callback_t s_audio_status;
#define SKIP_BELOW_MS 30                                  /* less sound queued than this: skip drawing */

static bool environment(unsigned cmd, void *data)
{
    switch (cmd) {
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
        ((struct retro_log_callback *)data)->log = core_log;
        return true;
    case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION:
        *(unsigned *)data = 2;
        return true;
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2:
        s_core_options = ((const struct retro_core_options_v2 *)data)->definitions;
        return true;
    case RETRO_ENVIRONMENT_GET_LANGUAGE:
        *(unsigned *)data = RETRO_LANGUAGE_ENGLISH;
        return true;
    case RETRO_ENVIRONMENT_SET_AUDIO_BUFFER_STATUS_CALLBACK: {
        const struct retro_audio_buffer_status_callback *cb = data;
        s_audio_status = cb ? cb->callback : NULL;
        return true;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        struct retro_variable *v = data;
        if (!strcmp(v->key, "pcsx_rearmed_drc")) {
            v->value = s_drc ? "enabled" : "disabled";
            return true;
        }
        if (!strcmp(v->key, "pcsx_rearmed_scale_hires")) {    /* SAVE_DIR/hires = full-size high-res frames */
            v->value = s_hires ? "disabled" : "enabled";
            return true;
        }
        if (s_optical && !strcmp(v->key, "pcsx_rearmed_memcard1")) {
            v->value = "libretro"; return true;
        }
        for (size_t i = 0; i < sizeof(s_options) / sizeof(s_options[0]); i++)
            if (!strcmp(v->key, s_options[i].key)) {
                v->value = s_options[i].value;
                return true;
            }
        for (const struct retro_core_option_v2_definition *o = s_core_options; o && o->key; o++)
            if (!strcmp(v->key, o->key)) {
                v->value = o->default_value;
                return v->value != NULL;
            }
        v->value = NULL;
        return false;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
        *(bool *)data = false;
        return true;
    case RETRO_ENVIRONMENT_GET_CAN_DUPE:
        *(bool *)data = true;
        return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
        return *(enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_RGB565;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
        *(const char **)data = cmd == RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY ? SYSTEM_DIR : SAVE_DIR;
        return true;
    case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
        return true;
    case RETRO_ENVIRONMENT_SET_MESSAGE: {
        const struct retro_message *m = data;
        if (m && m->msg) papp_log("PCSX: %s\n", m->msg);
        return true;
    }
    case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
    case RETRO_ENVIRONMENT_SET_MEMORY_MAPS:
    case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO:
    case RETRO_ENVIRONMENT_SET_GEOMETRY:
        return true;
    default:
        return false;
    }
}

static int s_frames, s_shown, s_skip_asked;         /* skip_asked: frames run with the sound queue low */
static unsigned s_w, s_h;
static int64_t s_video_us, s_audio_us, s_run_us;

static void video_refresh(const void *data, unsigned w, unsigned h, size_t pitch)
{
    s_frames++;
    if (!data) return;                                  /* frame skipped or unchanged */
    int64_t t = papp_time_us();
    if (w != s_w || h != s_h) {
        papp_log("PSX: video %ux%u, pitch %u\n", w, h, (unsigned)pitch);
        s_w = w;
        s_h = h;
    }
    if (pitch == w * 2) ili9341_write_frame_rgb565_custom(data, (uint16_t)w, (uint16_t)h, 1.0f, false);
    s_video_us += papp_time_us() - t;
    s_shown++;
}

static unsigned s_audio_frames;

static size_t audio_batch(const int16_t *data, size_t frames)
{
    int64_t t = papp_time_us();
    odroid_audio_submit((short *)data, (int)frames);
    s_audio_us += papp_time_us() - t;
    s_audio_frames += frames;
    return frames;
}

static void audio_sample(int16_t l, int16_t r)
{
    int16_t s[2] = { l, r };
    odroid_audio_submit(s, 1);
}

static uint16_t s_buttons;                              /* RETRO_DEVICE_ID_JOYPAD_* bits */

static void input_poll(void) { }

static int16_t input_state(unsigned port, unsigned device, unsigned index, unsigned id)
{
    (void)index;
    if (port || device != RETRO_DEVICE_JOYPAD) return 0;
    if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return (int16_t)s_buttons;
    return id < 16 ? (s_buttons >> id) & 1 : 0;
}

/* ── Saves ─────────────────────────────────────────────────────────────── */

static char s_srm[300], s_state[300];
static uint8_t *s_srm_copy;                             /* what's on the card */
static size_t s_srm_size;

static void save_paths(const char *disc)
{
    const char *base = strrchr(disc, '/');
    base = base ? base + 1 : disc;
    snprintf(s_srm, sizeof(s_srm), SAVE_DIR "/%s.srm", base);
    snprintf(s_state, sizeof(s_state), SAVE_DIR "/%s.sav", base);
    mkdir("/sd/odroid", 0775);
    mkdir("/sd/odroid/data", 0775);
    mkdir(SAVE_DIR, 0775);
}

static void srm_load(void)
{
    uint8_t *mem = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
    s_srm_size = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    if (!mem || !s_srm_size) return;
    FILE *f = fopen(s_srm, "rb");
    if (f) {
        size_t n = fread(mem, 1, s_srm_size, f);
        fclose(f);
        papp_log("PSX: memory card %s (%u bytes)\n", s_srm, (unsigned)n);
    }
    s_srm_copy = malloc(s_srm_size);
    if (s_srm_copy) memcpy(s_srm_copy, mem, s_srm_size);
}

/* Writes the memory card if the game changed it */
static void srm_flush(void)
{
    uint8_t *mem = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
    size_t size = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    if (!mem || !size) return;
    if (s_srm_copy && size == s_srm_size && !memcmp(mem, s_srm_copy, size)) return;
    FILE *f = fopen(s_srm, "wb");
    if (!f) return;
    size_t n = fwrite(mem, 1, size, f);
    fclose(f);
    if (n == size && s_srm_copy && size == s_srm_size) memcpy(s_srm_copy, mem, size);
    papp_log("PSX: memory card written (%u bytes)\n", (unsigned)n);
}

static bool state_save(void)
{
    size_t size = retro_serialize_size();
    void *buf = size ? malloc(size) : NULL;
    bool ok = buf && retro_serialize(buf, size);
    FILE *f = ok ? fopen(s_state, "wb") : NULL;
    ok = f && fwrite(buf, 1, size, f) == size;
    if (f) fclose(f);
    free(buf);
    papp_log("PSX: state save %s (%u bytes)\n", ok ? "done" : "FAILED", (unsigned)size);
    return ok;
}

static bool state_load(void)
{
    struct stat st;
    if (stat(s_state, &st) != 0 || st.st_size <= 0) return false;
    size_t size = (size_t)st.st_size;
    void *buf = malloc(size);
    FILE *f = buf ? fopen(s_state, "rb") : NULL;
    bool ok = f && fread(buf, 1, size, f) == size;
    if (f) fclose(f);
    ok = ok && retro_unserialize(buf, size);
    free(buf);
    papp_log("PSX: state load %s\n", ok ? "done" : "FAILED");
    return ok;
}

static bool state_exists(void)
{
    struct stat st;
    return !s_optical && stat(s_state, &st) == 0;
}

/* ── Main loop ─────────────────────────────────────────────────────────── */

static void quit(void)
{
    if (!s_optical) srm_flush();
    free(s_srm_copy);
    s_srm_copy = NULL;
    retro_unload_game();
    retro_deinit();
    app_return_to_launcher();
}

static void menu(void)
{
    const char *note = NULL;
    for (;;) {
        switch (odroid_emu_menu(note, state_exists() ? EMU_MENU_HAS_SAVE : 0)) {
        case EMU_MENU_SAVE:    note = s_optical ? "RAM saves only for physical CDs" : state_save() ? "saved" : "save failed"; continue;
        case EMU_MENU_DELETE:  note = s_optical ? "No stored disc save" : remove(s_state) == 0 ? "save deleted" : "delete failed"; continue;
        case EMU_MENU_LOAD:    if (!s_optical) state_load(); return;
        case EMU_MENU_RESTART: retro_reset(); return;
        case EMU_MENU_EXIT:    quit(); return;
        default:               return;
        }
    }
}

static bool file_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

/* psxRegs' block (compat/psx_regs.h): the recompiler's interrupt room (512) and slots (64)
 * under psxRegs, then psxRegs with the GTE words (896, pcsx-esp32's CPU0_REGS) */
#define REGS_LOW   (512 + 64)
#define REGS_ROOM  896

void psx_run(const char *disc)
{
    /* on this function's stack: it never returns while the game runs (quit() leaves by longjmp) */
    uint8_t regs_block[REGS_LOW + REGS_ROOM + 64] __attribute__((aligned(64)));
    memset(regs_block, 0, sizeof(regs_block));
    psx_regs_place(regs_block + REGS_LOW);
    s_optical = !strcmp(disc,PSX_OPTICAL_PATH);
    if (!s_optical) save_paths(disc);
    else papp_log("PSX optical: RAM memory card only, no save files\n");
    psx_nojit = file_exists(SAVE_DIR "/nojit");
    psx_gpu_thread_off = file_exists(SAVE_DIR "/nogputhread");
    s_hires = file_exists(SAVE_DIR "/hires");
    int rev = papp_chip_rev();
    papp_log("PSX: chip rev %d, PSRAM free %u KB%s%s\n", rev, (unsigned)(papp_mem_free_size(PAPP_MEM_LARGE) >> 10),
             psx_nojit ? ", JIT off (nojit)" : "", psx_gpu_thread_off ? ", GPU thread off (nogputhread)" : "");
    s_drc = !psx_nojit;
    /* v1.x chips fault on Zba / Zbb / Zbs, and each generation on the other's PIE encoding:
       SAVE_DIR/v1jit = no Zb on v3.x too; nopie = GTE transforms in C, without PIE */
    rv32rec_zb = rev >= 300 && !file_exists(SAVE_DIR "/v1jit");
    rv32rec_pie = rev >= 0 && !file_exists(SAVE_DIR "/nopie");
    rv32rec_pie_v1 = rev < 300;
    papp_log("PSX: generated code %s, %s\n", rv32rec_zb ? "with Zba/Zbb/Zbs" : "in plain RV32IMC",
             !rv32rec_pie ? "no PIE" : rv32rec_pie_v1 ? "PIE in the v1.x encoding" : "PIE in the v3.x encoding");
    papp_log("PSX: GPU with %s\n", psx_gpu_pick(rev, file_exists(SAVE_DIR "/nogpupie")));
    papp_log("PSX: kernels %s\n", psx_kern_pick(rev, file_exists(SAVE_DIR "/nokernpie")));
    psx_kern_check();                                   /* on this thread: it mixes the SPU and decodes MDEC */
    odroid_input_xy_menu_disable = true;                /* X / Y are Triangle / Square */

    retro_set_environment(environment);
    retro_set_video_refresh(video_refresh);
    retro_set_audio_sample(audio_sample);
    retro_set_audio_sample_batch(audio_batch);
    retro_set_input_poll(input_poll);
    retro_set_input_state(input_state);
    psx_map_init();
    retro_init();

    struct retro_game_info info = { .path = disc };
    int64_t t0 = papp_time_us();
    if (!retro_load_game(&info)) {
        papp_log("PSX: cannot load %s\n", disc);
        retro_deinit();
        if (s_optical) papp_ui_message("Physical CD", "Cannot read or boot disc. Check drive and media.");
        app_return_to_launcher();
        return;
    }
    retro_set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
    struct retro_system_av_info av;
    retro_get_system_av_info(&av);
    papp_log("PSX: loaded in %d ms, %.2f Hz, audio %d Hz; JIT code %u KB%s; PSRAM free %u KB\n",
             (int)((papp_time_us() - t0) / 1000), av.timing.fps, (int)av.timing.sample_rate, psx_code_bytes / 1024,
             psx_code_bytes ? "" : " (none: interpreter)", (unsigned)(papp_mem_free_size(PAPP_MEM_LARGE) >> 10));
    if (!s_optical) srm_load();
    if (!s_optical && odroid_settings_StartAction_get() == ODROID_START_ACTION_RESTART && !state_load())
        papp_log("PSX: no save state to resume\n");

    odroid_audio_init((int)av.timing.sample_rate);
    if (!s_optical && file_exists(SAVE_DIR "/prof")) psx_prof_start(psx_code_ptr, psx_code_bytes);
    int64_t stat_t = papp_time_us(), srm_t = stat_t;
    int stat_frames = 0;
    uint32_t last_wait = psx_gpu_wait_us;
    for (;;) {
        if (papp_exit_requested()) quit();
        if (s_optical && psx_optical_failed()) {
            papp_ui_message("Physical CD", "Disc read failed or changed. Reopen to retry.");
            quit();
        }
        odroid_gamepad_state pad;
        odroid_input_gamepad_read(&pad);
        if (pad.values[ODROID_INPUT_MENU]) { menu(); continue; }
        if (pad.values[ODROID_INPUT_VOLUME]) { odroid_emu_volume(); continue; }
        uint16_t b = 0;
        bool sel = pad.values[ODROID_INPUT_SELECT];
        bool shoulder = pad.values[ODROID_INPUT_L] || pad.values[ODROID_INPUT_R];
        if (pad.values[ODROID_INPUT_A]) b |= 1 << RETRO_DEVICE_ID_JOYPAD_A;        /* Circle */
        if (pad.values[ODROID_INPUT_B]) b |= 1 << RETRO_DEVICE_ID_JOYPAD_B;        /* Cross */
        if (pad.values[ODROID_INPUT_X]) b |= 1 << RETRO_DEVICE_ID_JOYPAD_X;        /* Triangle */
        if (pad.values[ODROID_INPUT_Y]) b |= 1 << RETRO_DEVICE_ID_JOYPAD_Y;        /* Square */
        if (sel && !shoulder) b |= 1 << RETRO_DEVICE_ID_JOYPAD_SELECT;
        if (pad.values[ODROID_INPUT_START]) b |= 1 << RETRO_DEVICE_ID_JOYPAD_START;
        if (pad.values[ODROID_INPUT_UP]) b |= 1 << RETRO_DEVICE_ID_JOYPAD_UP;
        if (pad.values[ODROID_INPUT_DOWN]) b |= 1 << RETRO_DEVICE_ID_JOYPAD_DOWN;
        if (pad.values[ODROID_INPUT_LEFT]) b |= 1 << RETRO_DEVICE_ID_JOYPAD_LEFT;
        if (pad.values[ODROID_INPUT_RIGHT]) b |= 1 << RETRO_DEVICE_ID_JOYPAD_RIGHT;
        if (pad.values[ODROID_INPUT_L]) b |= 1 << (sel ? RETRO_DEVICE_ID_JOYPAD_L2 : RETRO_DEVICE_ID_JOYPAD_L);
        if (pad.values[ODROID_INPUT_R]) b |= 1 << (sel ? RETRO_DEVICE_ID_JOYPAD_R2 : RETRO_DEVICE_ID_JOYPAD_R);
        s_buttons = b;

        if (s_audio_status) {
            int ms = odroid_audio_queued_ms();
            if (ms >= 0) s_audio_status(true, (unsigned)(ms > 100 ? 100 : ms), ms < SKIP_BELOW_MS);
            if (ms >= 0 && ms < SKIP_BELOW_MS) s_skip_asked++;
        }
        int64_t run_t = papp_time_us();
        retro_run();
        s_run_us += papp_time_us() - run_t;
        stat_frames++;

        int64_t now = papp_time_us();
        if (now - stat_t >= 5000000) {
            uint32_t used = 0, size = 0, flushes = 0, drops = 0, compiles = 0;
            if (psx_code_bytes) rv32rec_code_usage(&used, &size, &flushes, &drops, &compiles);
            uint32_t wait = psx_gpu_wait_us;
            double secs = (now - stat_t) / 1e6;
            papp_log("PSX: %.1f fps (%d shown, %d skip asked) %ux%u, run %d ms, video %d ms, audio wait %d ms (%u Hz out), GPU wait %u ms, "
                     "JIT %u/%u KB, %u flushes\n",
                     stat_frames / secs, s_shown, s_skip_asked, s_w, s_h, (int)(s_run_us / 1000), (int)(s_video_us / 1000), (int)(s_audio_us / 1000),
                     (unsigned)(s_audio_frames / secs), (unsigned)((wait - last_wait) / 1000),
                     (unsigned)(used / 1024), (unsigned)(size / 1024), (unsigned)flushes);
            last_wait = wait;
            psx_prof_mark();
            s_video_us = s_audio_us = s_run_us = 0;
            s_audio_frames = 0;
            stat_t = now;
            stat_frames = 0;
            s_shown = s_skip_asked = 0;
        }
        if (now - srm_t >= 3000000) {
            srm_t = now;
            if (!s_optical) srm_flush();
        }
    }
}
