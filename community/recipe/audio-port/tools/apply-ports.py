"""Small, replayable portable fixes. Original release hashes are pinned in ../dependencies.json."""
from pathlib import Path
W=Path(__file__).resolve().parents[4]; P=W/'build/community/recipe/audio-deps/src'; j=next(P.glob('libcdio-paranoia-*'))
def repl(f,a,b):
 s=f.read_text()
 if a in s:f.write_text(s.replace(a,b))
# Retain the upstream physical-drive cache model (1200 sectors), but allocate
# verification/read windows for the P4 at 128 sectors. Enough for 32-sector overlap + jitter.
repl(j/'lib/paranoia/paranoia.c','long totaltoread=p->cdcache_size;', 'long totaltoread=128; /* bounded P4 acquisition window, independent of drive cache */')
repl(j/'lib/paranoia/p_block.c','sort_alloc(p->cdcache_size*CD_FRAMEWORDS)','sort_alloc(128*CD_FRAMEWORDS)')
repl(P/'flac-1.4.3/src/libFLAC/deduplication/bitreader_read_rice_signed_block.c','int *val, *end;','FLAC__int32 *val, *end;')
# Shine flush upstream discarded 0-3 last whole bytes in its 32-bit bit cache.
f=P/'shine-3.1.1/src/lib/layer3.c'
repl(f,'unsigned char *shine_flush(shine_global_config *config, int *written) {\n  *written', '''unsigned char *shine_flush(shine_global_config *config, int *written) {
  const unsigned int pending = (32 - config->bs.cache_bits) / 8;
  for (unsigned i=0;i<pending;i++) config->bs.data[config->bs.data_position++] = config->bs.cache >> (24-i*8);
  config->bs.cache_bits=32; config->bs.cache=0;
  *written''')
