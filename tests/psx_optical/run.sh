#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
cd "$(dirname "$0")/../.."
out=build/tests/psx-optical
mkdir -p "$out/tmp"
export TMPDIR="$PWD/$out/tmp"
inc=(-Ipapp-sdk/include -Icomponents/papp_abi/include -Iapps/psx -Iapps/psx/core/core/include -Iapps/psx/core/core/frontend -Iapps/psx/core/core/deps/libretro-common/include -Iapps/common/odroid/include)
flags=(-std=gnu11 -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer -ffunction-sections -fdata-sections -DHAVE_CDROM -DUSE_ASYNC_CDROM -DPSX_OPTICAL_CD -DHAVE_LIBRETRO -DNO_DYLIB -DNO_FRONTEND -DREARMED)
cc "${flags[@]}" "${inc[@]}" -Dmain=emu_test_main '-DEMU_NAME="PlayStation"' '-DEMU_ID="emu.psx"' '-DEMU_ROOT="/sd/roms/psx"' '-DEMU_EXTS=".cue,.chd"' '-DEMU_SAVE_DIR="/sd/odroid/data/psx"' -DEMU_RUN=mock_run '-DPAPP_APP_VERSION="0.2.1"' -c apps/common/odroid/emu_main.c -o "$out/emu-test.o"
cc "${flags[@]}" "${inc[@]}" -Wl,--gc-sections tests/psx_optical/entry_test.c apps/psx/psx_optical.c apps/psx/psx_optical_rcdrom.c apps/psx/core/core/libpcsxcore/cdrom-async.c "$out/emu-test.o" -o "$out/entry-test"
ASAN_OPTIONS=detect_leaks=1 "$out/entry-test" | tee "$out/entry-test.log"
