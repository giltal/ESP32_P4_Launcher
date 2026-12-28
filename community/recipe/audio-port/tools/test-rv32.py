from pathlib import Path
from toolchain import find_tool
import sys,subprocess as sp,os,tempfile
W=Path(__file__).resolve().parents[4];O=W/'build/community/recipe/obj';B=O.parent/'audio-deps';A=W/'community/recipe';T=B/'rv32-tests';T.mkdir(exist_ok=True)
env=dict(os.environ,TMPDIR=str(B/'temp'));prefix=find_tool('riscv32-esp-elf-gcc')
d=Path(tempfile.mkdtemp(prefix='run-',dir=T));sp.run([sys.executable,'-B',W/'community/recipe/audio-port/tests/fixtures.py',d],check=True,env=env)
inc=[A/'audio',W/'apps/education/common',W/'papp-sdk/include',W/'components/papp_abi/include']
loaded=[Path(l[5:]) for l in (O.parent/'recipe.map').read_text().splitlines() if l.startswith('LOAD ') and l.endswith('.o')]
objs=[next(o for o in loaded if o.name.endswith('_'+n+'.o')) for n in ('papp2_main','track','chd_tracks','secure','encode','codec_guard','audio_ui','psx_optical','miniz','miniz_tdef','miniz_tinfl','miniz_zip')]
libs=[B/'native-deps/librecipeaudio.a',*(B/'codec-guard'/n for n in ('libFLAC.a','libvorbisenc.a','libvorbis.a','libogg.a'))]
# Expose only an existing local symbol (no change to its machine code) to test the shipped recipe JSON parser.
legacy=next(o for o in loaded if o.name.endswith('_main.o') and 'papp2' not in o.name)
exposed=T/'parser-test.o'
sp.run([find_tool('riscv32-esp-elf-objcopy'),'--globalize-symbol=parse_recipe',legacy,exposed],check=True)
objs+=[exposed]
(d/'mapping.json').write_bytes((W/'community/recipe/audio-port/tests/mapping.example.json').read_bytes())
elf=T/'audio.elf'
sp.run([prefix,'-march=rv32imafc_zicsr_zifencei','-mabi=ilp32f','-mcmodel=medany','-ffunction-sections','-fdata-sections','-Os','-nostartfiles','-static','-Wl,--gc-sections,--no-relax,-e,_start,--wrap=malloc,--wrap=recipe_ui_run',*['-I'+str(i) for i in inc],W/'community/recipe/audio-port/tests/rv32_harness.c',W/'community/recipe/audio-port/tests/usbh_mock.c',W/'community/recipe/audio-port/tests/menu_stubs.c',*objs,'-Wl,--start-group',*libs,'-lc','-lm','-lgcc','-Wl,--end-group','-o',elf],check=True,env=env)
print('Generated fixture directory:',d,flush=True)
sp.run(['qemu-riscv32',elf],cwd=d,check=True,timeout=200,env=env)
sp.run([sys.executable,'-B',W/'community/recipe/audio-port/tests/verify.py',d],check=True,env=env)
