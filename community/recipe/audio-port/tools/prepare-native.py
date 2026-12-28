from pathlib import Path
W=Path(__file__).resolve().parents[4]; P=W/'build/community/recipe/audio-deps/src'; A=W/'community/recipe/audio'; A.mkdir(exist_ok=True)
# Newlib's int32_t is long on RV32; upstream 1.4.3 aliases it with int in its decoder.
for f in [P/'flac-1.4.3/src/libFLAC'/n for n in ('stream_decoder.c','bitreader.c','include/private/bitreader.h','bitreader_intrin_bmi2.c')]:
 if f.exists():
  s=f.read_text();new=s.replace('int vals[], uint32_t nvals','FLAC__int32 vals[], uint32_t nvals').replace('FLAC__uint32 rice_parameter;\n\tint i;', 'FLAC__uint32 rice_parameter;\n\tFLAC__int32 i;')
  if new!=s:f.write_text(new)
