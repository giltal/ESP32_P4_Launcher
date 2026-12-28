# Recipe: native ESP32-P4 CD audio extraction

**Build from the root of a P4 Launcher checkout:**

    python3 -B community/recipe/build.py

Install the launcher's documented ESP-IDF/toolchain and configure the launcher
once to obtain managed LVGL 9.2.2 (`idf.py reconfigure` in launcher/). Use
Python 3.12+, CMake, Ninja and Espressif riscv32-esp-elf. Exact compiler tested:
15.2.0_20251204. No external codecs or network connection are needed:
the exact upstream C/C++ sources, headers, build files and license notices needed
by all six linked libraries ship in `audio-port/corresponding-source.tar.xz`.
Read or extract it with `tar -xJf`. Apply our build scripts to rebuild/relink
modified sources. To regenerate the source bundle deterministically from the
official releases in `audio-port/dependencies.json`, run
`python3 community/recipe/audio-port/make_source_bundle.py /path/to/source-archives`.
No upstream binaries, generated test recordings or game data are in this bundle.
libchdr is supplied as the specific source snapshot used by the port. Sources,
patched copies and intermediates go in ignored build/community/recipe/audio-deps;
generated media never belong in the catalog. Builds on a different host should
use a fresh build directory. All PAPP2 outputs retain the filename recipe.papp.

**Repeat the native-object tests** after the build:

    python3 -B community/recipe/audio-port/tools/test-rv32.py
    python3 -B community/recipe/tests/sow_test.py
    python3 -B community/recipe/tests/sow_rv32.py

Also install qemu-riscv32, FFmpeg (including ffprobe), sndfile-info and the
arj command and normal host C toolchain for these tests. Nothing is uploaded, flashed or played.

**Use on P4:** Open Recipe, then **Extract CD audio tracks**. Select an ordinary
USB CD-DA capable drive with a game/audio CD, or select a .cue (leave the
referenced .bin files beside it) or .chd from SD. Select one or all audio
tracks, then WAV, FLAC, Ogg Vorbis or MP3. Exports keep the actual disc track
numbers under `/sd/roms/pax/audio/<source-name>-<toc-id>/trackNN.ext`.
The ID distinguishes common arrangements but is not a media fingerprint.
No disc images, tracks, music or private data ship in the app. No disc write
or authentication, DVD decryption, subchannel work or protected-disc handling.

**Port-specific recipes:** see `audio-port/tests/mapping.example.json`. A media entry
with `"format":"cd-audio"` maps `"source":"TRACK02"` to an exact
`"target":"/sd/roms/example/music/level-one.ogg"`. The filename selects the
encoder; open the recipe's Files view and select **Import CD audio tracks**.
All requested track numbers are checked before writing. Existing nonempty
outputs are skipped, not silently replaced or certified; stale .part files are
retained for the user. A title can use different encoders for different tracks.
Existing game-data recipes are not automatically assigned guessed soundtracks.
This is an extraction feature, not recognition/identification of game media.

**Formats:** two-channel 44,100 Hz 16-bit PCM. WAV and FLAC level 1 are lossless.
Vorbis q0.4 uses final granule positions for length; Shine MP3 uses 192 kbps
CBR and frame padding; there is no gapless metadata. CUE supports BINARY tracks;
images with no audio track layout (plain ISO), encoded WAVE/MP3 CUE companions,
multi-session layouts and uncommon quad/preemphasis use are not general-purpose
supported. CUE file boundaries/index 00/01 are checked. For optical, ranges are
INDEX 01 to next TOC start/lead-out; a TOC alone does not expose stored pregaps.
CHD uses the libchdr CD metadata path and handles stored versus virtual pregaps,
4-sector CHD padding and CDDA byte order. RIFF length is bounded by ordinary CD
duration. No CD-Text/artist lookup, MP3 album tags or automatic de-emphasis.

**Implementation:** native ILP32F/newlib objects for PAPP2. GNU libcdio sector
address functions; the real libcdio-paranoia algorithm, not a Linux drive driver,
with a PAPP USBH read-only MMC transport. A track is streamed in four-sector
output chunks; physical acquisition windows are bounded at 128 sectors. B/Esc
or touch cancels; cancellation can wait for an in-flight USB operation's timeout.
Don't interpret repeated reads from a drive cache as a proof of damaged-media
recovery. No AccurateRip or damaged-disc guarantees. Refuse unsupported data
tracks/missing sectors, preserve existing files, publish a new output only after
encoder finalization, flush, close and successful rename. A power interruption
may leave a .part file, never a deliberately complete-looking partial track.
No FAT power-fail atomicity guarantee. Existing game ROMs/saves are not modified.

**Verification boundary:** tests execute the package's actual RISC-V feature
objects and top-level menu entry with emulated PAPP UI/USB/FS calls in QEMU,
not a Linux/glibc build and not a P4 hardware run. Fixtures are generated
silence and per-channel tones, not commercial audio. Independent FFmpeg and
libsndfile checks cover PCM identity/track boundaries for lossless formats,
stereo content and durations for lossy, and nontruncated MP3 tails. Test CUE
with data+audio+pregap, v5 CHD with stored pregap and padding, ordinary USB audio
via mocked Bulk-Only Transport and the verifier, recipe JSON mappings, cancel,
OOM, read errors and stale files. The CHD test fixture is uncompressed.
Remaining hardware checks: P4 Launcher USB handoff/endianness on a real CD-DA
drive, FAT behavior and physical encoder speed/memory headroom. No firmware was
flashed. See audio-port/LICENSES.md for publishing cautions.
