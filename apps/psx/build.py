#!/usr/bin/env python3
"""PlayStation app: PCSX ReARMed from midworld's pcsx-esp32 (RV32 dynamic recompiler, UNAI GPU)
+ psx_run.c, a small libretro frontend on the odroid layer.
    python apps/psx/build.py  -> build/apps/psx/psx.papp
core/ = https://github.com/midworld/pcsx-esp32 at dd84609 (GPL-3.0-or-later; its core/ is
notaz/pcsx_rearmed 8b6c163, GPL-2.0-or-later), components/pcsx only, see README.md."""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "common", "odroid"))
import subprocess  # noqa: E402
from concurrent.futures import ThreadPoolExecutor  # noqa: E402
import emubuild  # noqa: E402
from emubuild import build_emu, papp_build  # noqa: E402

CORE = os.path.join(HERE, "core")
C = "core/"
LPC = C + "libpcsxcore/"
SRCS = ["../psx_optical.c", "../psx_optical_rcdrom.c", "../psx_run.c", "../psx_platform.c", "../psx_threads.c", "../psx_prof.c"] + [LPC + f for f in (
    "cdriso.c", "cdrom.c", "cdrom-async.c", "cheat.c", "database.c", "decode_xa.c", "mdec.c", "misc.c",
    "plugins.c", "ppf.c", "psxbios.c", "psxcommon.c", "psxcounters.c", "psxdma.c", "psxhw.c",
    "psxinterpreter.c", "psxmem.c", "psxevents.c", "r3000a.c", "sio.c", "gpu.c", "pad.c", "gte.c",
    "gte_nf.c", "gte_divider.c")] + [
    "spu/spu_core.c",
    C + "plugins/dfsound/dma.c", C + "plugins/dfsound/freeze.c", C + "plugins/dfsound/registers.c",
    C + "plugins/dfsound/spu.c", C + "plugins/dfsound/out.c", C + "plugins/dfsound/nullsnd.c",
    C + "plugins/gpulib/gpu.c", C + "plugins/gpulib/vout_pl.c", C + "plugins/gpulib/prim.c",
    C + "plugins/gpulib/gpu_async.c",
    "../psx_pie.c",
    C + "frontend/cspace.c", C + "frontend/libretro.c", C + "frontend/main.c", C + "frontend/plugin.c",
    "unai/unai_sprite.c", "unai/unai_fill.c",
    C + "deps/libchdr/deps/miniz-3.1.2/miniz.c",
] + [C + "deps/libchdr/src/libchdr_" + f + ".c" for f in (  # CHD discs (libchdr 9ccd3a7, BSD-3-Clause)
    "bitstream", "cdrom", "chd", "codec_cdfl", "codec_cdlz", "codec_cdzl", "codec_cdzs", "codec_flac",
    "codec_huff", "codec_lzma", "codec_zlib", "codec_zstd", "flac", "huffman")] + [
    C + "deps/libchdr/deps/lzma-26.02/src/LzmaDec.c", C + "deps/libchdr/deps/zstd-1.5.7/zstddeclib.c",
] + ["rv32rec/" + f for f in ("rv32rec.c", "rv32rec_gen.c", "rv32rec_decode.c", "rv32rec_rvc.c",
                              "rv32rec_gte.c")]

DEFS = ["HAVE_LIBRETRO", "HAVE_NO_LANGEXTRA", "NO_FRONTEND", "NO_DYLIB", "GPU_UNAI", "GPU_UNAI_NO_OLD",
        "USE_GPULIB=1", "GPULIB_USE_MMAP=1", "REARMED", "BUILTIN_GPU=unai", "USE_MINIZ", "P_HAVE_MMAP=0",
        "P_HAVE_POSIX_MEMALIGN=0", "DISABLE_MEM_LUTS=0", "PCSX_VRAM_STRIDE=1056", "NDEBUG",
        "RV32REC", "RV32REC_CODE_KB=" + os.environ.get("PSX_CODE_KB", "4096"),
        "GTE_CTC2_HOOK=rv32rec_gte_ctc2", "PCSX_CPU0_STACK_REGS", "USE_ASYNC_GPU", "PSX_PAPP",
        "PCSX_VRAM_COPY48", "HAVE_CHD", "HAVE_CDROM", "USE_ASYNC_CDROM", "PSX_OPTICAL_CD", "Z7_ST", "ZSTD_DISABLE_ASM"]

PER_FILE = {
    C + "deps/libchdr/deps/miniz-3.1.2/miniz.c": ["-DMINIZ_NO_STDIO", "-DMINIZ_NO_DEFLATE_APIS",
                                                  "-DMINIZ_NO_ARCHIVE_APIS"],
    # the PIE kernels' hooks (psx_pie.c forwards to the chip's copy)
    C + "frontend/cspace.c": ["-DHAVE_bgr555_to_rgb565"],
    C + "plugins/dfsound/spu.c": ["-DPCSX_SPU_MIX"],
    C + "libpcsxcore/mdec.c": ["-DPCSX_MDEC_RGB24"],
}

INCLUDES = [os.path.join(HERE, "compat"), C + "include", C + "frontend", C + "deps/libretro-common/include",
            C + "deps/libchdr/deps/miniz-3.1.2", C + "deps/libchdr/include", C + "deps/libchdr/deps/lzma-26.02/include",
            C + "deps/libchdr/deps/zstd-1.5.7", "rv32rec", "unai", "spu", "vram", "mdec", "."]
CFLAGS = ["-fomit-frame-pointer", "-include", os.path.join(HERE, "compat", "psx_regs.h")]
OPT = "-O2"

# The UNAI GPU, three times (psx_pie.c picks one at run time, as e3d picks its SIMD set): PIE has
# the same instructions on v1.x and v3.x chips but other encodings, each faulting on the other
# generation. Each copy is prelinked (ld -r) into one object with every symbol local except its
# renderer_* entry points, renamed renderer_*_<tag>: the copies' C++ template instances and
# asm labels can't meet at the final link.
RENDERER = ["renderer_do_cmd_list", "renderer_init", "renderer_finish", "renderer_sync_ecmds",
            "renderer_update_caches", "renderer_flush_queues", "renderer_set_interlace",
            "renderer_set_field", "renderer_get_field", "renderer_ilace_rows", "renderer_set_config",
            "renderer_notify_screen_change"]
GPU_C = [C + "plugins/gpu_unai/gpulib_if.cpp"]
GPU_PIE = GPU_C + ["unai/unai_poly.c"] + ["unai/unai_poly_%s.S" % f for f in (
    "esp_pie", "esp_pie_b0", "lit8_pie", "rows", "rows_il", "gt", "gt_il")]
GPU_DEFS = ["PCSX_UNAI_FAST_SPRITES", "PCSX_UNAI_FAST_FILL"]
PIE_DEFS = GPU_DEFS + ["PCSX_UNAI_FAST_POLYS", "PCSX_UNAI_PIE", "PCSX_UNAI_ROWS_ASM"]
ISA = "-march=rv32imafc_zicsr_zifencei"
V1 = ISA + "_xesppie"
V3 = ISA + "_zba_zbb_zbs_zcb_xespv"
ZB_V1 = ["-include", os.path.join(HERE, "compat", "zb_v1.inc"), "-DPSX_PIE_V1"]
# The PIE kernels on the emulator's thread, the same way: BGR555 -> RGB565 (frontend frames), SPU
# channel mixing, 48-byte VRAM lines, MDEC RGB24 output (v1.x: its esp.vsl.s32 done with adds, PSX_PIE_V1)
KERN = ["bgr555_to_rgb565", "spu_mix", "spu_mix_check", "vram_copy48_esp_pie"]
KERN_MDEC = ["mdec_rgb24", "mdec_rgb24_check", "mdec_rgb24_counts"]
KERN_PIE = ["cspace/cspace_rgb565.c", "cspace/cspace_rgb565_esp_pie.S", "spu/spu_mix.c",
            "spu/spu_mix_esp_pie.S", "vram/vram_copy48_esp_pie.S"]
KERN_MDEC_SRC = ["mdec/mdec_rgb24.c", "mdec/mdec_rgb24_esp_pie.S"]
COPIES = [  # name, tag, sources, defines, -march, asm-only flags, exported names
    ("gpu", "c", GPU_C, GPU_DEFS, ISA, [], RENDERER),
    ("gpu", "v1", GPU_PIE, PIE_DEFS, V1, ZB_V1, RENDERER),
    ("gpu", "v3", GPU_PIE, PIE_DEFS, V3, [], RENDERER),
    ("kern", "c", ["cspace/cspace_rgb565.c"], [], ISA, [], ["bgr555_to_rgb565"]),
    ("kern", "v1", KERN_PIE + KERN_MDEC_SRC, ["PCSX_CSPACE_ESP_PIE"], V1, ZB_V1, KERN + KERN_MDEC),
    ("kern", "v3", KERN_PIE + KERN_MDEC_SRC, ["PCSX_CSPACE_ESP_PIE"], V3, [], KERN + KERN_MDEC),
]


def build_copy(kind, tag, srcs, defs, march, asm_flags, exports, out):
    """Compiles one copy into out/<kind>_<tag>.o (see COPIES): every symbol local except exports,
    renamed <name>_<tag>"""
    gcc = papp_build.find_tool("riscv32-esp-elf-gcc")
    obj_dir = os.path.join(out, kind + "_" + tag)
    os.makedirs(obj_dir, exist_ok=True)
    incs = [os.path.join(emubuild.HERE, "compat"), os.path.join(emubuild.HERE, "include")] + \
        [i if os.path.isabs(i) else os.path.join(CORE, i) for i in INCLUDES] + [os.path.join(CORE, "pie")]
    base = papp_build.CFLAGS + ["-I" + i for i in incs] + ["-D" + d for d in DEFS + defs]
    jobs = []
    for i, src in enumerate(srcs):
        path = os.path.join(CORE, src)
        obj = os.path.join(obj_dir, "%02d_%s.o" % (i, os.path.splitext(os.path.basename(src))[0]))
        if src.endswith(".S"):
            flags = base + [march, "-Diram1=text"] + asm_flags     # .iram1.* sections: the app's .text
        else:
            flags = base + emubuild.QUIET + CFLAGS + [OPT, march]
            if src.endswith(".cpp"):
                flags += ["-fno-exceptions", "-fno-rtti", "-fno-threadsafe-statics"]
        jobs.append(([gcc] + flags + ["-c", path, "-o", obj], obj))
    with ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
        codes = list(pool.map(lambda j: subprocess.run(j[0]).returncode, jobs))
    if any(codes):
        sys.exit("psx: %s copy %s failed to compile" % (kind, tag))
    whole = os.path.join(out, "%s_%s_r.o" % (kind, tag))
    final = os.path.join(out, "%s_%s.o" % (kind, tag))
    # --force-group-allocation: COMDAT groups (template instances) become plain sections of this copy
    papp_build.run([papp_build.find_tool("riscv32-esp-elf-ld"), "-r", "--force-group-allocation", "-o", whole]
                   + [o for _, o in jobs])
    cmd = [papp_build.find_tool("riscv32-esp-elf-objcopy")]
    for name in exports:
        cmd += ["--redefine-sym", "%s=%s_%s" % (name, name, tag), "--keep-global-symbol=%s_%s" % (name, tag)]
    papp_build.run(cmd + [whole, final])
    return final

OUT = os.path.join(emubuild.ROOT, "build", "apps", "psx")
copy_objs = [build_copy(*v, OUT) for v in COPIES]
build_emu("psx", CORE, SRCS, dict(id="emu.psx", name="PlayStation", root="/sd/roms/psx",
                                  exts=".cue,.m3u,.chd,.pbp,.iso,.img,.bin,.mdf",
                                  save_dir="/sd/odroid/data/psx", run="psx_run", stack=96 * 1024),
          defines=DEFS, includes=INCLUDES, opt=OPT, cxx=True, cflags=CFLAGS, per_file=PER_FILE,
          extra_ldflags=copy_objs)
