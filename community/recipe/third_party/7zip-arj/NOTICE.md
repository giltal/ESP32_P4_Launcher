# 7-Zip ARJ decoding

Recipe's read-only `src/arj_decode.c` and `src/arj_decoder.h` adapt 7-Zip's LZH (ARJ methods 1–3) and ARJ method 4 decoders to bounded streaming on ESP32-P4. Copyright (C) 1999–2026 Igor Pavlov. These adapted files are licensed under LGPL-2.1-or-later, **not** the launcher's MIT license. The extractor has no ARJ encryption or archiving support. No UNARJ or RAR component is linked.

Pinned upstream: [7-Zip at d3296e39e1f1f92c7b41c0c3848e65640428d42d](https://github.com/ip7z/7zip/tree/d3296e39e1f1f92c7b41c0c3848e65640428d42d). Source components: `CPP/7zip/Compress/LzhDecoder.cpp`, `CPP/7zip/Archive/ArjHandler.cpp`. See `UPSTREAM-LICENSE.txt` and `COPYING.LESSER`. The adapted source is present in this tree and can be modified and relinked by rebuilding Recipe.
