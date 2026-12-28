"""Namespace allocators in encoder archives, without changing global PAPP allocation."""
from pathlib import Path
from toolchain import find_tool
import subprocess as sp
W=Path(__file__).resolve().parents[4];I=W/'build/community/recipe/audio-deps/codecs/install/lib';O=W/'build/community/recipe/audio-deps/codec-guard';O.mkdir(exist_ok=True)
tool=find_tool('riscv32-esp-elf-objcopy'); names=('calloc','malloc','free','realloc','strdup'); flags=['--redefine-sym='+n+'=ra_co_'+n for n in names]
for n in ('libFLAC.a','libvorbisenc.a','libvorbis.a','libogg.a'):sp.run([tool,*flags,I/n,O/n],check=True)
