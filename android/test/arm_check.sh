#!/bin/sh
# Does the engine compute the same on ARM as on this computer? Without a phone.
#
# Builds android/test/arm_check.c for this computer with the desktop driver library,
# and as programs for 64-bit ARM and for 32-bit ARM. Runs the ARM programs on an
# emulated processor (android/test/armrun.py) and compares every line with this
# computer's: for each language and several settings, the number of samples and a
# checksum of them. The ARM programs are made in two ways, each of which is optional:
#
# 1. With Zig, from the engine's sources, with the flags of android/build_apk.sh, as
#    Linux programs. Needs nothing of Android.
#      ZIG=/path/to/zig sh android/test/arm_check.sh
# 2. From the object files that build_apk.sh left when it made the APK: the very code
#    that is in the APK's library, linked with Android's own C library by the Android
#    NDK. Run build_apk.sh first.
#      ANDROID_HOME=/path/to/android-sdk sh android/test/arm_check.sh
#
# ZIG     the Zig compiler (ziglang.org), used as a C compiler for ARM Linux; any
#         recent version. Like the Android NDK's compiler it is clang. Default: zig,
#         if there is one.
# ANDROID_HOME or ANDROID_NDK_HOME
#         the Android SDK with an NDK in it, or the NDK
# APK_OUT the OUT folder of the build_apk.sh run (default build/android)
# PYTHON  a Python 3 with the "unicorn" package (pip install unicorn); default python
# CC      a C compiler for this computer (default gcc)
# OUT     default build/armcheck
# DESKTOP_LIB_PATH  the driver as a static library for this computer, if it is not
#         where app.conf says
#
# This is not a phone: it tests the engine and the driver, compiled for Android, on
# the two kinds of ARM processor. It does not test the app or Android itself.
# The same file is in both engines' repositories; edit it in infovox-230-reborn.
set -e
cd "$(dirname "$0")/../.."
. android/app.conf
ZIG=${ZIG:-zig}
PYTHON=${PYTHON:-python}
CC=${CC:-gcc}
OUT=${OUT:-build/armcheck}
APK_OUT=${APK_OUT:-build/android}
DESKTOP_LIB=${DESKTOP_LIB_PATH:-$DESKTOP_LIB}
eval "$(grep '^NATIVE_COMMON=' android/build_apk.sh)"
: "${NATIVE_COMMON:?NATIVE_COMMON not found in android/build_apk.sh}"
mkdir -p "$OUT"

kinds=
if command -v "$ZIG" >/dev/null 2>&1; then
    kinds="arm64 arm32"
else
    echo "no Zig compiler ($ZIG): not building from the sources"
fi
NDK=${ANDROID_NDK_HOME:-$(ls -d "$ANDROID_HOME"/ndk/* 2>/dev/null | sort -V | tail -1)}
case "$(uname -s)" in
MINGW* | MSYS* | CYGWIN*) host=windows-x86_64 ;;
Darwin) host=darwin-x86_64 ;;
*) host=linux-x86_64 ;;
esac
TC=$NDK/toolchains/llvm/prebuilt/$host/bin
if [ -n "$NDK" ] && [ -d "$TC" ]; then
    [ -d "$APK_OUT/obj/arm64-v8a" ] && kinds="$kinds apk-arm64"
    [ -d "$APK_OUT/obj/armeabi-v7a" ] && kinds="$kinds apk-arm32"
    [ -d "$APK_OUT/obj" ] || echo "no object files in $APK_OUT/obj (run android/build_apk.sh first): not testing the APK's code"
else
    echo "no Android NDK (ANDROID_HOME): not testing the APK's code"
fi
[ -n "$kinds" ] || { echo "nothing to run: set ZIG, or ANDROID_HOME after a build of the APK"; exit 1; }

if [ ! -f "$DESKTOP_LIB" ]; then
    echo "making $DESKTOP_LIB"
    $DESKTOP_MAKE
fi
echo "this computer"
"$CC" -O2 -D"$ENGINE_DEFINE" $DESKTOP_CFLAGS android/test/arm_check.c "$DESKTOP_LIB" -o "$OUT/check_pc" -lm
"$OUT/check_pc" $ARMCHECK_ARGS | tr -d '\r' >"$OUT/pc.txt"
lines=$(wc -l <"$OUT/pc.txt")
bad=$(grep -vc "result 0, " "$OUT/pc.txt" || true)
echo "  $lines utterances, $bad with an error"
[ "$lines" -gt 0 ] && [ "$bad" -eq 0 ] || { echo "FAILED on this computer"; exit 1; }

# The APK's object files stay as they are. Only the test program and the start code are
# new; the start code is Android 10's (29), the oldest whose layout of thread storage
# the static C library of the NDK accepts.
apk_program() { # <clang target> <more flags> <folder of object files> <result>
    "$TC/clang" --target="$1" $2 -static $NATIVE_COMMON -D"$ENGINE_DEFINE" $DESKTOP_CFLAGS \
        android/test/arm_check.c $(ls "$3"/*.o | grep -v '/tts_jni\.o$') -o "$4" -lm
}

failed=0
for kind in $kinds; do
    echo "$kind: compiling"
    case $kind in
    arm64) "$ZIG" cc -target aarch64-linux-musl -static $NATIVE_COMMON $NATIVE_CFLAGS -D"$ENGINE_DEFINE" \
        android/test/arm_check.c $NATIVE_SOURCES -o "$OUT/check_$kind" -lm ;;
    arm32) "$ZIG" cc -target arm-linux-musleabihf -mcpu=cortex_a9 -mthumb -static $NATIVE_COMMON $NATIVE_CFLAGS \
        -D"$ENGINE_DEFINE" android/test/arm_check.c $NATIVE_SOURCES -o "$OUT/check_$kind" -lm ;;
    apk-arm64) apk_program aarch64-linux-android29 "" "$APK_OUT/obj/arm64-v8a" "$OUT/check_$kind" ;;
    apk-arm32) apk_program armv7a-linux-androideabi29 -mthumb "$APK_OUT/obj/armeabi-v7a" "$OUT/check_$kind" ;;
    esac
    echo "$kind: running on the emulated processor (this takes some minutes)"
    status=0
    "$PYTHON" android/test/armrun.py "$OUT/check_$kind" $ARMCHECK_ARGS >"$OUT/$kind.raw" || status=$?
    tr -d '\r' <"$OUT/$kind.raw" >"$OUT/$kind.txt"
    differ=$(diff "$OUT/pc.txt" "$OUT/$kind.txt" | grep -c '^<' || true)
    if [ "$status" -ne 0 ] || [ "$differ" -ne 0 ] || [ "$(wc -l <"$OUT/$kind.txt")" -ne "$lines" ]; then
        echo "$kind: FAILED: exit status $status, $(wc -l <"$OUT/$kind.txt") of $lines lines, $differ differ from this computer"
        diff "$OUT/pc.txt" "$OUT/$kind.txt" | head -6
        failed=1
    else
        echo "$kind: all $lines utterances are the same as on this computer, to the sample"
    fi
done
[ "$failed" -eq 0 ] && echo "arm_check: passed:" $kinds || { echo "arm_check: FAILED"; exit 1; }
