#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../../../.."; W=$PWD/build/community/recipe/audio-deps
P="$W/src"; B="$W/codecs"; I="$B/install"; mkdir -p "$B" "$I" "$W/temp"
export TMPDIR="$W/temp"
TC=$(dirname "$(python3 -B "$PWD/community/recipe/audio-port/tools/toolchain.py" gcc)"); export PATH="$TC:$PATH"
cat > "$B/toolchain.cmake" <<EOT
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR riscv32)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(CMAKE_C_COMPILER "$TC/riscv32-esp-elf-gcc")
set(CMAKE_CXX_COMPILER "$TC/riscv32-esp-elf-g++")
set(CMAKE_AR "$TC/riscv32-esp-elf-ar")
set(CMAKE_RANLIB "$TC/riscv32-esp-elf-ranlib")
set(CMAKE_C_FLAGS_INIT "-march=rv32imafc_zicsr_zifencei -mabi=ilp32f -mcmodel=medany -ffunction-sections -fdata-sections")
set(CMAKE_CXX_FLAGS_INIT "-march=rv32imafc_zicsr_zifencei -mabi=ilp32f -mcmodel=medany -ffunction-sections -fdata-sections")
set(CMAKE_FIND_ROOT_PATH "$I")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
EOT
common=(-G Ninja -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DCMAKE_BUILD_TYPE=MinSizeRel -DCMAKE_TOOLCHAIN_FILE="$B/toolchain.cmake" -DCMAKE_INSTALL_PREFIX="$I" -DBUILD_TESTING=OFF -DBUILD_SHARED_LIBS=OFF)
cmake -S "$P/libogg-1.3.5" -B "$B/ogg" "${common[@]}" -DINSTALL_DOCS=OFF
cmake --build "$B/ogg" -j4 && cmake --install "$B/ogg"
cmake -S "$P/libvorbis-1.3.7" -B "$B/vorbis" "${common[@]}" -DOGG_INCLUDE_DIR="$I/include" -DOGG_LIBRARY="$I/lib/libogg.a"
cmake --build "$B/vorbis" -j4 && cmake --install "$B/vorbis"
cmake -S "$P/flac-1.4.3" -B "$B/flac" "${common[@]}" -DBUILD_PROGRAMS=OFF -DBUILD_CXXLIBS=OFF -DBUILD_DOCS=OFF -DBUILD_EXAMPLES=OFF -DWITH_OGG=OFF -DWITH_STACK_PROTECTOR=OFF -DWITH_FORTIFY_SOURCE=OFF -DINSTALL_MANPAGES=OFF -DWITH_ASM=OFF
cmake --build "$B/flac" --target FLAC -j4
cp "$B/flac/src/libFLAC/libFLAC.a" "$I/lib/"
cp -a "$P/flac-1.4.3/include/FLAC" "$I/include/"
