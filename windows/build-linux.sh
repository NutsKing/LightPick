#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")"
if [[ ! -f out/local/lib/libheif.a || ! -f out/webp/libwebpdecoder.a ]]; then
 bash codecs.sh
fi
if [[ ! -f out/jpeg/libturbojpeg.a ]];then bash jpeg-build.sh;fi
x86_64-w64-mingw32-windres --preprocessor=${CC:-x86_64-w64-mingw32-gcc-posix} --preprocessor-arg=-E --preprocessor-arg=-xc -i app.rc -O coff -o out/icon.o
${CXX:-x86_64-w64-mingw32-g++-posix} -std=c++17 -O2 -Wall -DLIBHEIF_STATIC_BUILD -Ideps/libjpeg-turbo-3.1.3/src -Iout/local/include -Ideps/libwebp-1.6.0/src -static -s -mwindows -municode main.cpp out/icon.o -Lout/local/lib -Lout/webp -lheif -lde265 -lwebpdemux -lwebpdecoder out/jpeg/libturbojpeg.a -lwindowscodecs -lole32 -luuid -lshell32 -lgdi32 -luser32 -lmsimg32 -ldwmapi -lmfuuid -lshlwapi -o LightPick-Windows-1.8.exe
