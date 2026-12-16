#!/bin/sh
# Build the SAPI 5 engine, the voice manager and the tools for 32-bit and 64-bit Windows
# (Windows XP and later). Needs the MSVCRT builds of MinGW-w64 GCC (winlibs):
#   CC32, CXX32: the 32-bit gcc and g++    (default C:\winlibs\mingw32\bin)
#   CC64, CXX64: the 64-bit gcc and g++    (default C:\winlibs\mingw64\bin)
# The streaming driver library must be built first (see driver/README.md).
# kernel32 is not named on the link lines on purpose: it then comes after msvcrt, and the
# 64-bit programs take __C_specific_handler from msvcrt.dll, as every Windows x64 has it.
set -e
cd "$(dirname "$0")"
. ./engine.conf

CC32=${CC32:-/c/winlibs/mingw32/bin/gcc}
CC64=${CC64:-/c/winlibs/mingw64/bin/gcc}
OUT=${OUT:-build}

# C++ as "C with classes": no exceptions, no RTTI, no C++ runtime library, so the
# modules import only what every Windows since XP has.
CXXFLAGS="-x c++ -std=gnu++11 -O2 -Wall -Wextra -fno-exceptions -fno-rtti -fno-threadsafe-statics \
 -fno-asynchronous-unwind-tables -DUNICODE -D_UNICODE -DWINVER=0x0501 -D_WIN32_WINNT=0x0501 \
 -Isrc $DRV_CFLAGS"

build_arch() {
    arch=$1; cc=$2; minor=$3; drvlib=$4
    o=$OUT/$arch
    mkdir -p "$o/obj"
    xp="-static -static-libgcc -Wl,--major-os-version,5,--minor-os-version,$minor,--major-subsystem-version,5,--minor-subsystem-version,$minor"
    mflags=""
    [ "$arch" = x86 ] && mflags="-msse2 -mfpmath=sse"
    for f in ttscore voices $ADAPTER; do
        "$cc" $CXXFLAGS $mflags -c src/$f.cpp -o "$o/obj/$f.o"
    done
    # the product name and version for the resources
    {
        echo "#define PRODUCT_NAME \"$PRODUCT\""
        echo "#define VERSION_STR \"$VERSION\""
        echo "#define VERSION_NUM $(echo "$VERSION" | tr . ,),0"
    } > "$o/obj/product.h"
    windres=$(dirname "$cc")/windres
    "$windres" -I"$o/obj" src/version.rc -O coff -o "$o/obj/version_res.o"
    kill=""
    [ "$arch" = x86 ] && kill="-Wl,--kill-at"
    "$cc" -shared $xp $kill -Wl,--enable-stdcall-fixup -o "$o/$DLL_NAME.dll" \
        "$o/obj/ttscore.o" "$o/obj/voices.o" "$o/obj/$ADAPTER.o" "$o/obj/version_res.o" src/exports.def \
        "$drvlib" -lole32 -luuid -ladvapi32 -lshell32 -luser32
    echo "[$arch] built $o/$DLL_NAME.dll"

    if [ -f manager/voice_manager.cpp ]; then
        rcdef=""
        case "$("$cc" -print-file-name=default-manifest.o)" in
            default-manifest.o) ;;                  # the toolchain has none: ours is used
            *) rcdef="-DTOOLCHAIN_MANIFEST" ;;
        esac
        "$windres" $rcdef -I"$o/obj" -Imanager manager/voice_manager.rc -O coff -o "$o/obj/manager_res.o"
        "$cc" $CXXFLAGS $mflags -Imanager -c manager/voice_manager.cpp -o "$o/obj/voice_manager.o"
        "$cc" $xp -mwindows -municode -o "$o/$MANAGER_NAME.exe" \
            "$o/obj/voice_manager.o" "$o/obj/voices.o" "$o/obj/$ADAPTER.o" "$o/obj/manager_res.o" \
            "$drvlib" -lole32 -luuid -ladvapi32 -lshell32 -lcomdlg32 -lwinmm -luser32
        echo "[$arch] built $o/$MANAGER_NAME.exe"
    fi
    if [ -f tools/sapi_probe.cpp ]; then
        "$cc" $CXXFLAGS $mflags -c tools/sapi_probe.cpp -o "$o/obj/sapi_probe.o"
        "$cc" $xp -municode -o "$o/sapi_probe.exe" "$o/obj/sapi_probe.o" -lole32 -luuid -loleaut32 -ladvapi32
        echo "[$arch] built $o/sapi_probe.exe"
    fi
}

build_arch x86 "$CC32" 1 "$DRVLIB32"
build_arch x64 "$CC64" 2 "$DRVLIB64"
