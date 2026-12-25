#!/bin/sh
# SPDX-License-Identifier: MIT
set -eu
cd "$(dirname "$0")/../.."
mkdir -p build/tmp
export TMPDIR="$PWD/build/tmp"
python -B - <<'PYCODE'
from pathlib import Path
s=Path('components/lx_loader/lx_svc_usbh.c').read_text()
a=s.index('static bool free_dev(');b=s.index('static papp_usb_dev_t *usbh_open(',a);c=s.index('int lx_svc_usbh_end_run(void)')
Path('build/cleanup-production.inc').write_text(s[a:b]+s[c:])
PYCODE
cc -std=gnu11 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer -no-pie tests/usbh-cleanup/test.c -o build/cleanup-test
ASAN_OPTIONS=detect_leaks=1 build/cleanup-test
