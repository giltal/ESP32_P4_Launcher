# Recipe audio source and distribution notes

Combined Recipe PAPP2 is distributed under GPL-3.0-or-later because it includes
GNU libcdio sector code, GNU libcdio-paranoia, and the optical adapter.
Original launcher/Recipe source remains under its original terms; upstream
contributors retain their copyrights. The component notices in `notices/` and
the source and patch/build recipes apply independently. Sources here can be
modified and rebuilt; the package does not have external game data or music.
When redistributing the combined package, provide its exact corresponding
source, these component notices, the build/patch scripts and dependency
sources under their own terms. The exact unmodified upstream code files used by
this build accompany the binary in corresponding-source.tar.xz. Local changes
are in tools/ and in the tracked app sources; see [AUDIO.md](../AUDIO.md). The ARJ port is derived from the compatible 7-Zip code,
not UNARJ; see [its notice](../third_party/7zip-arj/NOTICE.md).

- GNU libcdio 2.1.0, portable sector.c, and GNU libcdio-paranoia 10.2+2.0.2,
  lib/paranoia/*.c: GPL-3.0-or-later source headers and respective COPYING
  files in the pinned source archives; local copy: notices/GPL-3.0.txt. Source releases from https://ftp.gnu.org/gnu/libcdio/ .
  Port's ordinary USB driver selected from local PlayStation optical work
  (based on official launcher 17d0cf9fad13c6b740800446c7a2cd815472c775);
  its source header says GPL-3.0-or-later. No PSX engine is linked.
- Xiph libFLAC 1.4.3 (encoder library), libogg 1.3.5, libvorbis/libvorbisenc
  1.3.7: retain Xiph BSD-style notices in COPYING.Xiph / COPYING. CLI programs,
  docs and their distinct licenses are not part of the app. Upstream:
  https://downloads.xiph.org/releases/ .
- Shine 3.1.1: upstream includes GNU Library General Public License version 2
  (notices/Shine-LGPL-2.0.txt); preserve source and notices and relink/build
  materials. Upstream: https://github.com/savonet/shine/tree/3.1.1 .
- libchdr source snapshot included in libchdr/:
  BSD-3-Clause, libchdr/LICENSE.txt. LZMA SDK public domain; zstd 1.5.7 decoder
  dual BSD/GPL, selecting its BSD terms (see libchdr/deps/zstd-1.5.7/LICENSE).
  Also retain miniz notices (existing Recipe source) and dr_flac.h notices;
  this port reuses Recipe's miniz rather than bundling a second copy.
- Papp SDK, launcher assets, LVGL, C runtime/toolchain libraries retain their
  own terms. Root LICENSE describes original launcher code only. No retail
  media, SDK binaries from another distribution, or game tracks are shipped
  by the app. Runtime tests synthesize local fixtures.

The six original releases are mirrored as matching source-only files in corresponding-source.tar.xz; dependencies.json
pins their contents. tools/prepare-native.py and tools/apply-ports.py carry local
fixes for 32-bit types, verifier allocation window and MP3 bitstream flush.
tools/guard-libs.py namespaces encoder allocators for graceful bounded failure.
