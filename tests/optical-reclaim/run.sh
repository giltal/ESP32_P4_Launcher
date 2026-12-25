#!/bin/sh
# SPDX-License-Identifier: MIT
set -eu
cd "$(dirname "$0")/../.."
mkdir -p build/tmp
export TMPDIR="$PWD/build/tmp"
python -B tests/optical-reclaim/gen.py
cc -std=gnu11 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer -no-pie tests/optical-reclaim/test.c -o build/optical-reclaim-test
ASAN_OPTIONS=detect_leaks=1 build/optical-reclaim-test
