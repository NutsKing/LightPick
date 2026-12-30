#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")"
lib=libjpeg-turbo-3.1.3
if [ ! -d "deps/$lib" ];then tar -xzf deps/libjpeg-turbo_3.1.3.orig.tar.gz -C deps;fi
cmake --fresh -S "deps/$lib" -B out/jpeg -G Ninja -DCMAKE_INSTALL_PREFIX="$PWD/out/local" -DCMAKE_SYSTEM_NAME=Windows -DCMAKE_SYSTEM_PROCESSOR=x86_64 -DCMAKE_C_COMPILER="${CC:-x86_64-w64-mingw32-gcc-posix}" -DCMAKE_RC_COMPILER=x86_64-w64-mingw32-windres -DCMAKE_BUILD_TYPE=Release -DENABLE_SHARED=OFF -DENABLE_STATIC=ON -DWITH_TOOLS=OFF -DWITH_TESTS=OFF -DWITH_TURBOJPEG=ON -DWITH_SIMD=ON
cmake --build out/jpeg --target turbojpeg-static -j "${JOBS:-5}"
