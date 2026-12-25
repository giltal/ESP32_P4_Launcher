# PlayStation (apps/psx)

PCSX ReARMed as ported to the ESP32-P4 by Midworld Kim ([midworld/pcsx-esp32](https://github.com/midworld/pcsx-esp32)),
with its RV32 dynamic recompiler, as a launcher app (`emu.psx`).

    python apps/psx/build.py          -> build/apps/psx/psx.papp (also: python apps/build_all.py psx)
    PSX_CODE_KB=8192 python apps/psx/build.py   (JIT code cache, default 4096 KB)

## Sources

| Part | From | License |
| --- | --- | --- |
| `core/core/` | notaz/pcsx_rearmed `8b6c163` as kept in pcsx-esp32 (`components/pcsx/core`, with midworld's port changes) | GPL-2.0-or-later (`core/core/COPYING`); `gte_divider.c` BSD-3-Clause |
| `core/rv32rec/` | pcsx-esp32 `dd84609` `components/pcsx/rv32rec` (RV32 recompiler) | GPL-3.0-or-later (`core/COPYING`) |
| `core/unai/`, `core/pie/`, `core/spu/`, `core/cspace/`, `core/vram/`, `core/mdec/` | pcsx-esp32 `dd84609` (fast sprite, fill and polygon paths with their PIE / RV32 assembly, SPU glue, the PIE kernels for frames, SPU mixing, VRAM lines and MDEC output) | GPL-3.0-or-later |
| `core/core/deps/libretro-common/include` | 4 headers (libretro.h and its helpers) | MIT |
| `core/core/deps/libchdr/deps/miniz-3.1.2` | miniz (PBP and CHD zlib decompression) | MIT |
| `core/core/deps/libchdr/` (`include`, `src`, `deps/lzma-26.02`, `deps/zstd-1.5.7`) | rtissera/libchdr `9ccd3a7` (the commit pcsx_rearmed pins), CHD discs; build files, LZMA assembly and tests left out | BSD-3-Clause (`LICENSE.txt`); LZMA SDK public domain; zstd BSD |
| `psx_run.c`, `psx_platform.c`, `psx_threads.c`, `psx_pie.c`, `compat/` | this port | GPL-3.0-or-later |

`core/THIRD_PARTY_NOTICES.md` is pcsx-esp32's notice index. Left out of the copy: the other CPUs'
recompilers (new_dynarec ARM, lightrec), the other GPU plugins (neon, gles, dfxvideo), libpicofe and the
platform frontends, the GPU's `PCSX_GPU_APPROX` pair forms (`*_ap.S`, `*_a2.S`, `lit8p`) and
pcsx-esp32's own ESP-IDF application (`main/`, `components/p4_*`), which this frontend replaces.

## On the card

- Discs in `/sd/roms/psx`: `.cue` + `.bin`, `.chd`, `.pbp` (PSP eboot), `.iso`, `.img`, `.mdf`, `.m3u` (multi-disc).
  A `.cue` whose `FILE` name is not on the card falls back to the `.bin` of the cue's own name. Launchers
  after 0.52.0 list such a game once: the files a `.cue` or `.m3u` points to are left out of the browser.
- BIOS: optional. `/sd/roms/psx/scph5501.bin` (or `scph1001`, `scph5500`, `scph5502`, `scph7001`,
  `scph101`, `psxonpsp660`, `.bin`) is used when present; without one the core's HLE BIOS runs
  (most games boot; no BIOS menus).
- Saves in `/sd/odroid/data/psx`: memory card 1 = `<disc file>.srm` (written 3 s after a game changes it,
  and on exit), save state = `<disc file>.sav` (in-game menu; the browser's Resume loads it).
- Switches (empty files in `/sd/odroid/data/psx`): `hires` = 512/640-wide and 480-line screens at
  full size (default: the core's `scale_hires`, shown at 320x240); `nojit` = interpreter only (~8 fps);
  `nogputhread` = GPU on the emulator's thread; `v1jit` = generated code without Zba/Zbb/Zbs on v3.x too (test aid); `nopie` = RTPS/RTPT in C, without PIE;
  `nogpupie` = the GPU's C spans; `nokernpie` = frames, SPU mixing, VRAM lines and MDEC in C (`psx_pie.c`);
  `prof` = sampling profiler (see Performance).

## Controls

| Pad | PlayStation |
| --- | --- |
| A / B / X / Y | Circle / Cross / Triangle / Square |
| L / R | L1 / R1 |
| Select + L / Select + R | L2 / R2 |
| Select, Start, D-pad | Select, Start, D-pad |
| left screen edge | in-game menu (save / load state, restart, exit) |
| right screen edge | volume |

## Port notes

- **Frontend** (`psx_run.c`): the core's libretro interface on the odroid layer, as `apps/gba`:
  video RGB565 into a surface the launcher scales (PPA), audio 44.1 kHz into `odroid_audio_submit`
  (blocking = pacing), auto frameskip from the queued sound, in-game menu `odroid_menu.h`.
- **JIT code** in MEM v2 executable PSRAM (`papp_code_alloc` / `papp_code_sync`, `psx_platform.c`);
  without it (older launcher, `nojit`) the interpreter runs.
- **psxRegs on the stack.** Generated code runs with `sp` 64 bytes under `psxRegs` and takes interrupt
  frames in the 512 bytes below. pcsx-esp32 puts `psxRegs` in its emulator task's static stack; the
  launcher's hardware stack guard would stop anything else. Here `psxRegs`, `rv32rec_gte_known` and
  `rv32rec_gte_unr` are macros (`compat/psx_regs.h`, forced into every file) for a block in
  `psx_run()`'s stack frame (`PCSX_CPU0_STACK_REGS` layout: GTE words at +880 / +884).
- **v1.x chips** (7" / 4.3" before v3) have Zcb but not Zba, Zbb or Zbs (measured: `sh2add`, `andn`,
  `sext.h`, `bset` raise illegal instruction on the v1 7"; all run on the v3.2 7"). The recompiler
  emitted them in ~67 places; `rv32rec_gen.c` now writes each through `e_sh2add` / `e_andn` /
  `e_zext_h` / `e_sext_h` / `e_minmax` / `e_clz`, which emit the instruction when `rv32rec_zb` is set
  (chip rev >= 3.0, `papp_chip_rev()`) and plain RV32 sequences otherwise (MIN/MAX: a branch over a
  4-byte move; CLZ: a 5-step binary search with scratch registers free at each site, or a shift loop).
  C code is built for plain RV32IMAFC, so one `.papp` runs on both.
- **PIE in generated code.** The RTPS and RTPT routines (GTE perspective transforms) use PIE. PIE's
  instructions are the same on every P4, the encodings are not: v1.x takes `xesppie`, v3.x `xespv`, and
  each faults on the other generation (`mcause` 31: the Tab5 crashed as soon as a game's 3D started).
  As e3d does with its SIMD set, one `.papp` carries both: the `PIE_*` macros in `rv32rec_gen.c` give
  each instruction's v3.x and v1.x word (the v1.x ones taken from the assembler with `-march .._xesppie`,
  all registers and offsets checked against it), and `rv32rec_pie_v1` (chip rev < 3.0) picks one when the
  routines are generated. v1.x's `esp.srs.s.xacc` has no rounding field; it floors like the v3.x form used
  here (12 cases measured on both chips). `rv32rec_pie = 0` (`nopie`, or a launcher too old to tell the
  chip revision) leaves both routines out: those ops go to the C handler; MVMVA, DPCS, DCPL and GPF have no
  PIE. DPCS / DCPL were built only when RTPS was; they now key on MVMVA, built in the same block.
- **GPU: one build per chip generation in one `.papp`.** pcsx-esp32's polygon spans (`unai_poly.c` and
  `unai_poly_*.S`: textured and Gouraud rows in RV32 assembly with Zba/Zbb, vector passes in PIE) are
  built for both generations, as e3d builds its SIMD set twice. `build.py` compiles UNAI (`gpulib_if.cpp`)
  three times: `c` = the C spans, plain RV32IMAFC; `v1` = + the polygon spans with `-march .._xesppie`;
  `v3` = the same with `-march .._zba_zbb_zbs_zcb_xespv`. Each copy is prelinked (`ld -r
  --force-group-allocation`: its C++ template instances become its own sections) and every symbol is made
  local except its 12 `renderer_*` entry points, renamed `renderer_*_<copy>` (objcopy). `psx_pie.c`
  forwards gpulib's `renderer_*` calls to the copy picked at start (`papp_chip_rev()`; `nogpupie` or an
  unknown revision = `c`). The copies add ~520 KB to the image (0.95 -> 1.47 MB; 1.48 MB with the kernels below).
  - The assembly's PIE instructions all exist in the v1.x encoding. Its Zb instructions do not: in the
    v1 copy `compat/zb_v1.inc` (put in front with `-include`) turns `sh1add`, `sh2add`, `min`, `max`,
    `minu`, `maxu` into RV32I (rd equal to a source handled, labels unique per expansion; 7056 operand
    and aliasing cases checked against C on the v1 7"), and three sites are patched with a free register
    (`rori`, `ror` in `unai_poly_gt.S`, `bseti` and an in-place `sh1add` in `unai_poly_rows.S`,
    `#ifdef __riscv_zbb` / `_zbs` / `_zba`). `objdump` of the v1 copy: 695 PIE instructions, no Zb.
  - `.iram1.*` sections go to the app's `.text` (`-Diram1=text`); `pie_cfg.h` reads CFG through `a0`
    (constraint `"cr"` is missing in the v1 build).
  - `unai_poly.c` compares each PIE pass with its C loop at the first polygon and keeps a pass only when
    they match; the results are logged (`i unai_poly: ... (passed)`). All passed on the v1 7", the Tab5
    and the v3 7", the 4 bpp Gouraud pass in all 8 rounding modes.
  - `GTE_PIE_USED()` (`psx_platform.c`): a PIE pass on the emulator's thread (`nogputhread`) clears the
    JIT's "rows in q4-q6" bit; on the GPU thread (core 1) its PIE registers are its own. Checked: correct
    3D with `nogputhread` on the v1 7".
- **PIE kernels on the emulator's thread, the same way.** `build.py` builds a second set of copies
  (`kern_c`, `kern_v1`, `kern_v3`): BGR555 -> RGB565 frames (`cspace_rgb565.c`; the core's own converter
  is off, `HAVE_bgr555_to_rgb565`), SPU channel mixing (`spu_mix`, `PCSX_SPU_MIX` in `spu.c`), 48-byte VRAM
  line writes (`PCSX_VRAM_COPY48`) and MDEC RGB24 output (`PCSX_MDEC_RGB24`). MDEC's one `esp.vsl.s32`
  (Y * 1024) has no v1.x form: the v1 copy does it as ten `esp.vadd.s32` doublings (`PSX_PIE_V1`), exact
  for the values `mdec_rgb24()` accepts. `psx_pie.c` forwards to
  the chip's copy (`nokernpie` = C). Each kernel checks itself against C before use (`cspace` at the
  first frame, SPU and MDEC at start on the emulator's thread) and clears the JIT's PIE rows after it runs.
  Their checks passed on the v1 7", the Tab5 and the v3 7".
- **High-res screens.** With the libretro frontend the core converts each frame BGR555 -> RGB565 on the
  emulator's thread (pcsx-esp32's own frontend does it on the GPU thread). A 512x480 interlaced screen
  (Vagrant Story's title) then ran at 34 fps on the v3 7"; with `scale_hires` (one field drawn,
  512 -> 320 converter) it runs at 60 fps, shown in 4:3.
- **GPU thread**: gpulib's `gpu_async.c` renders on core 1 (`psx_threads.c`: papp threads, mutexes,
  condition variables made of a waiter count + semaphore).
- Patches to the copied sources are marked `[P4 launcher]`.

## Performance

Measured with Vagrant Story (PBP) on launcher 0.51.1, from the 5 s log lines (`PSX: fps (shown, skip
asked) ... run, video, audio wait, GPU wait`). "fps" = emulated frames per second (60 = full speed);
"shown" = frames the game drew and the frontend presented (auto frameskip leaves some out when the
sound queue drops under 30 ms).

| Board (chip) | Generated code, GPU | Title screen (2D, 320x240 + 512x480 interlaced) | Intro / first room (3D) | Sound |
| --- | --- | --- | --- | --- |
| Guition 7" v3 (v3.2, COM6) | Zb + PIE, v3 GPU | 60 fps, every frame shown | 57-60 fps, 11-18 shown/s; GPU thread less busy (main waits 0-0.8 s per 5 s) | 44.1 kHz, 472 underruns in a 2.5 min run incl. loading |
| Guition 7" (v1.0, COM10) | RV32IMC + v1.x PIE, v1 GPU | 56 fps, frames shown, skip asked on all | 55-60 fps, ~8 shown/s (45-56 in an earlier build); emulator thread busy | runs ~7-25 % slow in 3D: audible gaps (2583 underruns in 2.5 min) |
| M5Stack Tab5 (v1.x) | RV32IMC + v1.x PIE, v1 GPU | 60 fps | 55-60 fps, 10-11 shown/s | 1139 underruns in a 2 min run incl. loading |

The intro movie (MDEC, 320x240): 60 fps on the v3 7" and the Tab5, 57-58 fps on the v1 7".
Without the JIT (interpreter) it runs at ~8 fps.

PIE in RTPS/RTPT on v1.x, same steps on the v1 7" (three 5 s windows once the 3D room runs): 54.8 / 54.4 /
58.3 fps with it, 57.1 / 51.7 / 57.0 with `nopie`: no difference this scene shows; the GTE transforms are
not what limits it.

PIE GPU vs the C spans, same steps on the v3 7" (the three 5 s windows once the 3D room runs, where the
game's frame rate first drops): 57.0 / 58.7 / 60.1 fps, 57 / 90 / 87 frames shown, GPU wait 820 / 104 / 0 ms
with the v3 GPU; 53.3 / 55.8 / 58.0 fps, 59 / 51 / 76 shown, GPU wait 941 / 898 / 478 ms with `nogpupie`.
`unai_poly.c`'s own check timings (cycles per pixel, C -> PIE): 4 bpp Gouraud 62 -> 51 (v3 7"),
76 -> 54 (v1 7"), blended 72 -> 55 (v3 7"), 85 -> 57 (v1 7"). On the v1 boards the emulator's thread, not
the GPU, sets the pace: the v1 7" showed the same 36-42 frames per 5 s with either GPU.

PIE kernels vs C (`nokernpie`), same steps on the v1 7": 56.6 / 56.1 / 58.4 fps, 42 / 44 / 38 shown with
them; 56.2 / 55.4 / 58.2 fps, 48 / 41 / 39 shown without: no difference this scene shows. The kernels' own
checks: SPU mixing 14.2 -> 3.3 cycles per sample (v1 7"), 14.1 -> 3.4 (v3 7"); MDEC 13326 -> 5801 cycles
per macroblock (v3 7"), 13042 -> 6142 (v1 7"). In Vagrant Story these are small parts of a frame.

Other games, v1 7" vs v3 7" (5 s windows):

| Scene | v1 7" (v1.0) | v3 7" (v3.2) |
| --- | --- | --- |
| Superman (PBP), intro movie: MDEC, 15 frames/s | 53-57 shown (22-26 with the C MDEC, before the v1 kernel) | 75 shown (all) |
| Biohazard Gun Survivor (PBP), title, menus | 59.5 fps, ~122 shown, 120 skip asked | 60 fps, ~150 shown, 76 skip asked |
| Biohazard Gun Survivor, story text scroll | 57-60 fps, ~250 shown, ~45 skip asked | 60 fps, 300 shown (all) |

The `prof` switch runs a sampling profiler: a timer interrupt on each core at 2 kHz (IRQ service, handler
in PAPP_FAST) records the interrupted PC; each 5 s window goes to `/sd/review/prof/wNN.txt` (numbered from 0
each run: clear the folder first). `python apps/psx/prof_report.py build/apps/psx/psx.elf w05.txt ...
[--launcher <the board's exact launcher ELF>]` names the functions; `[JIT code]` = the recompiler's output.
A sample whose interrupt was held off lands where interrupts come back on (`vPortExitCriticalMultiCore`).

What the profiles show on the v1 boards (core 0 = the emulator's thread):

- **3D (Vagrant Story, Tab5):** generated code ~42 %, SPU mixing ~8.5 %, frame conversion 4 %, RTPT
  2.8 %; core 1 (GPU) ~37 % idle. Moving SPU mixing to a thread on core 1 (tried) made the GPU wait longer
  and showed no fps gain; a spin lock in place of the mutexes (tried) changed nothing. Without Zb*, the
  generated code is what limits v1.x in 3D.
- **Movies and 2D on the v1 7":** 15-19 % of core 0 in `vPortExitCriticalMultiCore`, interrupts held off
  (on the v3 7" that time is idle). It comes with presenting: with frames not presented (test build) the
  Superman movie showed all 75 frames per 5 s on the v1 7" and that lump was gone; presenting through a copy
  in place of `present_ext` brought it back (14.7 %, 45-48 shown). The launcher's present task
  (`lx_present`, not pinned to a core) writes back the cache of the panel buffer (`esp_cache_msync`,
  which IDF runs with interrupts masked); that is the likely cause, in the launcher, not the app.
- The Tab5's keyboard poll (`tab5_bsp_keyboard_read`, launcher task) takes ~3 % of core 0.

Where the time goes, and what would help (not done here):

- **v1.x CPU.** Without Zb* the generated code is longer.
- Hot code runs from PSRAM (the app image); pcsx-esp32 keeps its GPU spans and the recompiler's
  dispatch in IRAM. PAPP_FAST could hold some of them.
- Upstream's own frontend converts frames on the GPU thread (`pl_vout_async`); with `hires` on, that
  conversion costs the emulator thread ~6 ms per 512x480 frame here.

### Experimental direct playback from USB optical CD

The source picker offers **Open image file** (the ordinary image browser) and **Play physical CD (RAM saves only)**. Connect a single named USB optical CD/DVD drive and insert a readable PS1 CD. The existing USBH service lends the unmounted optical device until the app exits. The emulator uses its existing physical CD entry point and ordinary BIOS selection; no image file is made. A physical session's in-game memory card is in RAM and not persisted. Image-file saves and controls retain their existing behavior.

This initial implementation supports a standard data track starting at LBA 0 and optional subsequent CD audio tracks. It uses ordinary MMC TOC and complete raw sectors, with strict BOT status/length verification. Discs needing unsupported physical subchannels, multi-session layout, or other inaccessible data are outside this implementation. There is no new disc authentication emulation, decryption or substitute sector data. Read failure/disconnect ends the physical session instead of retrying a failed read.

The synchronous physical-CD cache starts with four sectors (9,408 bytes). It can grow to eight sectors (18,816 bytes of allocated PSRAM) for confirmed forward demand within one track, if the previous fill was fast enough and internal DMA-capable memory has headroom. Seeks, low DMA free memory, or slow refills retain the four-sector window; cache allocation failure falls back to four. Every read respects actual track and leadout bounds; no separate USB worker is added. The log reports demand, cache hits, READ_CD command count, fetched sectors, wide refills and refill latency in microseconds. Real FPS depends on the core, renderer, sound pacing and storage together.

Host-only synthetic transport/CDR/menu regression tests: run tests/psx_optical/run.sh from the repository root. They exercise the real source menu and CDR entry point with generated arbitrary-sector fixtures, not game data or a physical disc. In the 64-sector synthetic sequential case, commands fell from 16 to 9 with identical returned bytes and exactly 64 fetched sectors. This is a command-count comparison, not a real hardware FPS claim.

The direct-CD feature also needs the paired P4 launcher fix for ordinary return of a borrowed optical interface. Earlier launcher builds may fail INQUIRY/REQUEST SENSE after the app releases a drive. The launcher change closes every app USB handle before reinstallation and synchronizes the returned SFF-8020i bulk-only interface before the first MSC INQUIRY; it does not reset the USB port or unrelated devices. It is limited to P4; other storage classes and normal connection are unchanged.

Hardware qualification (local ESP32-P4 Nano rev1.0 board configuration, not an upstream board addition): the adaptive build reached actual 3D gameplay from a physical CD; with the paired reclaim fix, two consecutive plain physical-CD boots and ordinary app exits restored exactly the same optical drive to the launcher. Both returns logged BOT synchronization followed by successful INQUIRY and capacity. A single same-bus-speed startup sample was 4.562 s versus 4.993 s in the fixed-window lab, but that is not a repeatable performance claim. The different gameplay states do not establish an FPS speedup. Device coverage, CD-audio and disc compatibility remain limited; no persistent saves from physical sessions.

Additional host tests: `tests/optical-reclaim/run.sh` (actual MSC install/drive-return functions, generated control-response stubs) and `tests/usbh-cleanup/run.sh` (actual USB handle cleanup/return functions, synthetic device handles). These tests neither access a USB device nor contain retail game data.
