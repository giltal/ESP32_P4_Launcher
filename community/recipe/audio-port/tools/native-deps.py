"""Build only the portable upstream objects needed by the native PAPP; also supports host tests."""
from pathlib import Path
from toolchain import find_tool
import os, subprocess, sys, concurrent.futures, shlex
W=Path(__file__).resolve().parents[4]; P=W/'build/community/recipe/audio-deps/src'; A=W/'community/recipe'; C=W/'community/recipe/audio-port/libchdr'; J=next(P.glob('libcdio-paranoia-*')); L=P/'libcdio-2.1.0'; S=P/'shine-3.1.1/src/lib'
host='--host' in sys.argv; B=W/'build/community/recipe/audio-deps'/('host-deps' if host else 'native-deps'); B.mkdir(parents=True,exist_ok=True); (W/'build/community/recipe/audio-deps/temp').mkdir(exist_ok=True)
os.environ['TMPDIR']=str(W/'build/community/recipe/audio-deps/temp')
cc='cc' if host else find_tool('riscv32-esp-elf-gcc'); ar='ar' if host else find_tool('riscv32-esp-elf-ar')
base=['-Os','-ffunction-sections','-fdata-sections','-DNDEBUG','-std=gnu11']+([] if host else ['-march=rv32imafc_zicsr_zifencei','-mabi=ilp32f','-mcmodel=medany','-mno-relax','-msmall-data-limit=0'])
cfg=B/'include/cdio/paranoia';cfg.mkdir(parents=True,exist_ok=True);(cfg/'version.h').write_text((J/'include/cdio/paranoia/version.h.in').read_text().replace('@VERSION@','10.2+2.0.2').replace('@build@','portable'))
incs=['-I'+str(d) for d in (B/'include',L/'include',J/'include',J/'lib/paranoia',L/'lib/driver',L, S, C/'include',A/'miniz',C/'deps/lzma-26.02/include',C/'deps/zstd-1.5.7')]
groups=[(sorted(S.glob('*.c')),['-Dcalloc=ra_co_calloc','-Dmalloc=ra_co_malloc','-Dfree=ra_co_free','-Drealloc=ra_co_realloc']),([L/'lib/driver/sector.c'],['-include','string.h','-include','stdio.h']),(sorted((J/'lib/paranoia').glob('*.c')),['-DHAVE_STRING_H=1','-DHAVE_STDLIB_H=1','-DHAVE_STDIO_H=1','-Dmalloc=ra_pa_malloc','-Dcalloc=ra_pa_calloc','-Drealloc=ra_pa_realloc','-Dfree=ra_pa_free']), (sorted((C/'src').glob('libchdr_*.c'))+[C/'deps/lzma-26.02/src/LzmaDec.c',C/'deps/zstd-1.5.7/zstddeclib.c'],['-DZSTD_DISABLE_ASM','-DZ7_ST','-DLOWRAM_MAP=1'])]
def obj(task):
 f,ex=task;b=B/(f.stem+'.o');d=b.with_suffix('.d')
 # Build from a user-changeable corresponding source tree, not a magic binary.
 inputs=[f, Path(__file__), Path(__file__).with_name("toolchain.py")]
 if d.is_file():
  raw=d.read_text().replace(chr(92)+"\n"," ")
  inputs += [Path(x) for x in shlex.split(raw.split(":",1)[1])]
 if not b.is_file() or not d.is_file() or any(not i.is_file() or i.stat().st_mtime_ns>b.stat().st_mtime_ns for i in inputs):
  subprocess.run([cc,*base,*incs,*ex,'-MMD','-MF',str(d),'-c',str(f),'-o',str(b)],check=True)
 return str(b)
with concurrent.futures.ThreadPoolExecutor(4) as e: objs=list(e.map(obj,[(f,ex) for files,ex in groups for f in files]))
out=B/'librecipeaudio.new.a'
out.unlink(missing_ok=True)
subprocess.run([ar,'rcs',str(out),*objs],check=True)
out.replace(B/'librecipeaudio.a')
