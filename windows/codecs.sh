#!/usr/bin/env bash
# Cross-build from Linux with MinGW-w64 POSIX, CMake and Ninja.
set -eu
cd "$(dirname "$0")"
src="$PWD/deps"
for lib in "libde265_1.1.3.orig.tar.gz:libde265-1.1.3" "libheif_1.23.7.orig.tar.gz:libheif-1.23.7" "libwebp.tar.gz:libwebp-1.6.0"; do
  if [[ ! -d "$src/${lib#*:}" ]]; then tar -C "$src" -xzf "$src/${lib%:*}"; fi
done
work="$PWD/out"
mkdir -p "$work"
prefix="$work/local"
cc=${CC:-x86_64-w64-mingw32-gcc-posix}
cxx=${CXX:-x86_64-w64-mingw32-g++-posix}
args=(-G Ninja -DCMAKE_SYSTEM_NAME=Windows -DCMAKE_SYSTEM_PROCESSOR=x86_64 -DCMAKE_C_COMPILER="$cc" -DCMAKE_CXX_COMPILER="$cxx" -DCMAKE_RC_COMPILER=x86_64-w64-mingw32-windres -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE="-O2 -DNDEBUG" -DCMAKE_C_FLAGS_RELEASE="-O2 -DNDEBUG" -DBUILD_SHARED_LIBS=OFF -DCMAKE_INSTALL_PREFIX="$prefix" -DCMAKE_FIND_ROOT_PATH="$prefix" -DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=ONLY -DCMAKE_FIND_ROOT_PATH_MODE_LIBRARY=ONLY -DCMAKE_FIND_ROOT_PATH_MODE_INCLUDE=ONLY -DCMAKE_DISABLE_FIND_PACKAGE_PkgConfig=ON)
jobs=${JOBS:-6}
if [[ ${1:-all} != heif ]]; then
cmake -S "$src/libwebp-1.6.0" -B "$work/webp" "${args[@]}" -DWEBP_BUILD_ANIM_UTILS=OFF -DWEBP_BUILD_CWEBP=OFF -DWEBP_BUILD_DWEBP=OFF -DWEBP_BUILD_GIF2WEBP=OFF -DWEBP_BUILD_IMG2WEBP=OFF -DWEBP_BUILD_VWEBP=OFF -DWEBP_BUILD_WEBPINFO=OFF -DWEBP_BUILD_WEBPMUX=OFF -DWEBP_BUILD_EXTRAS=OFF
cmake --build "$work/webp" --target webpdemux webpdecoder -j "$jobs"
fi
if [[ ${1:-all} != webp ]]; then
cmake -S "$src/libde265-1.1.3" -B "$work/de265" "${args[@]}" -DENABLE_DECODER=OFF -DENABLE_SDL=OFF -DENABLE_AVX512=OFF
cmake --build "$work/de265" --target de265 -j "$jobs"
cmake --install "$work/de265"
cmake -S "$src/libheif-1.23.7" -B "$work/heif" "${args[@]}" -DENABLE_PLUGIN_LOADING=OFF -DCMAKE_CXX_FLAGS=-DLIBDE265_STATIC_BUILD -DWITH_LIBDE265=ON -DWITH_LIBDE265_PLUGIN=OFF -DWITH_X265=OFF -DWITH_X264=OFF -DWITH_OpenH264_DECODER=OFF -DWITH_AOM_DECODER=OFF -DWITH_AOM_ENCODER=OFF -DWITH_LIBSHARPYUV=OFF -DWITH_EXAMPLES=OFF -DWITH_GDK_PIXBUF=OFF -DBUILD_TESTING=OFF -DBUILD_DOCUMENTATION=OFF
cmake --build "$work/heif" --target heif -j "$jobs"
cmake --install "$work/heif"
fi
