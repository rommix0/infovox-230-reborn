#!/bin/sh
# Builds the Android app: one APK for 64-bit ARM (arm64-v8a) and 32-bit ARM
# (armeabi-v7a), with the Android SDK's own tools. No Gradle, no other libraries.
#
#   ANDROID_HOME=/path/to/android-sdk JAVA_HOME=/path/to/jdk sh android/build_apk.sh
#
# In the SDK (get them with sdkmanager, which asks you to accept Google's license):
#   sdkmanager "platforms;android-35" "build-tools;35.0.0" "ndk;27.3.13750724"
# Built and tested with these versions and JDK 17. The newest build-tools and NDK found
# in the SDK are used.
#
# JAVA_HOME      a JDK, version 17 or later
# ABIS           default "arm64-v8a armeabi-v7a"; x86_64 and x86 can be added for emulators
# MIN_SDK        default 21 (Android 5.0)
# TARGET_SDK     default 35 (Android 15); platforms/android-<this> must be in the SDK
# OUT            default build/android
# KEYSTORE, KEY_ALIAS, KEYSTORE_PASS
#                the key the APK is signed with. Default: the Android debug key in
#                ~/.android/debug.keystore, made if it is not there. An update of an
#                app must be signed with the same key as the app that is installed,
#                so keep the key file.
#
# The same file is in both engines' repositories; edit it in infovox-230-reborn.
# What differs between the engines is in android/app.conf.
set -e
cd "$(dirname "$0")/.."
. android/app.conf
: "${ANDROID_HOME:?set ANDROID_HOME to the Android SDK}"
: "${JAVA_HOME:?set JAVA_HOME to a JDK}"
MIN_SDK=${MIN_SDK:-21}
TARGET_SDK=${TARGET_SDK:-35}
ABIS=${ABIS:-"arm64-v8a armeabi-v7a"}
OUT=${OUT:-build/android}
JOBS=${JOBS:-8}
KEYSTORE=${KEYSTORE:-$HOME/.android/debug.keystore}
KEY_ALIAS=${KEY_ALIAS:-androiddebugkey}
KEYSTORE_PASS=${KEYSTORE_PASS:-android}
SRC=android/java/io/github/joshknnd1982/tts

newest() { ls -d "$1"/* 2>/dev/null | sort -V | tail -1; }
PLATFORM=$ANDROID_HOME/platforms/android-$TARGET_SDK
BUILD_TOOLS=${BUILD_TOOLS:-$(newest "$ANDROID_HOME/build-tools")}
NDK=${ANDROID_NDK_HOME:-$(newest "$ANDROID_HOME/ndk")}
case "$(uname -s)" in
MINGW* | MSYS* | CYGWIN*) host=windows-x86_64 ;;
Darwin) host=darwin-x86_64 ;;
*) host=linux-x86_64 ;;
esac
TC=$NDK/toolchains/llvm/prebuilt/$host/bin
[ -f "$PLATFORM/android.jar" ] || { echo "not found: $PLATFORM/android.jar (sdkmanager \"platforms;android-$TARGET_SDK\")"; exit 1; }
[ -n "$BUILD_TOOLS" ] && [ -f "$BUILD_TOOLS/lib/d8.jar" ] || { echo "no build-tools in $ANDROID_HOME (sdkmanager \"build-tools;35.0.0\")"; exit 1; }
[ -n "$NDK" ] && [ -d "$TC" ] || { echo "no NDK in $ANDROID_HOME (sdkmanager \"ndk;27.3.13750724\")"; exit 1; }
echo "$APP_NAME $VERSION: SDK platform $TARGET_SDK, $(basename "$BUILD_TOOLS") build-tools, NDK $(basename "$NDK")"

mkdir -p "$OUT/gen/res/values" "$OUT/gen/res/xml" "$OUT/classes" "$OUT/dex" "$OUT/apk"

# ---- the native library, for each kind of processor ---------------------------------------
# -fno-strict-aliasing: the engines read the same memory through pointers of different
#   types. Without it the compiler may reorder those reads and writes: the Infovox
#   engine then never comes back from a sentence on 64-bit ARM.
# -fsigned-char: char is unsigned on ARM and signed on the PCs the engines came from.
# -ffp-contract=off: no fused multiply-add, so that the arithmetic is the PC's.
# max-page-size 16384: Android 15 phones with 16 KB memory pages load the library.
# android/test/arm_check.sh reads the next line, to try the same flags on emulated ARM.
NATIVE_COMMON="-O2 -fno-strict-aliasing -fsigned-char -ffp-contract=off"
for abi in $ABIS; do
    case $abi in
    arm64-v8a) target=aarch64-linux-android$MIN_SDK; extra= ;;
    armeabi-v7a) target=armv7a-linux-androideabi$MIN_SDK; extra=-mthumb ;;
    x86_64) target=x86_64-linux-android$MIN_SDK; extra= ;;
    x86) target=i686-linux-android$MIN_SDK; extra="-msse2 -mfpmath=sse" ;;
    *) echo "unknown ABI $abi"; exit 1 ;;
    esac
    obj=$OUT/obj/$abi
    mkdir -p "$obj" "$OUT/apk/lib/$abi"
    flags="--target=$target $extra $NATIVE_COMMON -fPIC -fvisibility=hidden -ffunction-sections -fdata-sections"
    echo "[$abi] engine"
    ls $NATIVE_SOURCES | xargs -P "$JOBS" -I{} sh -c '
        o='"$obj"'/$(basename {} .c).o
        if [ ! -f "$o" ] || [ {} -nt "$o" ]; then
            "'"$TC"'/clang" '"$flags $NATIVE_CFLAGS"' -c {} -o "$o" || exit 255
        fi'
    "$TC/clang" $flags -std=c99 -Wall -Wextra -D"$ENGINE_DEFINE" -Idriver -c android/jni/tts_jni.c -o "$obj/tts_jni.o"
    "$TC/clang" --target=$target -shared -Wl,-soname,libttsengine.so -Wl,--gc-sections -Wl,--no-undefined \
        -Wl,-z,max-page-size=16384 -o "$OUT/apk/lib/$abi/libttsengine.so" "$obj"/*.o -lm
    # the library with its names, to turn a crash trace from a phone into places in the code
    mkdir -p "$OUT/symbols/$abi"
    cp "$OUT/apk/lib/$abi/libttsengine.so" "$OUT/symbols/$abi/"
    "$TC/llvm-strip" --strip-unneeded "$OUT/apk/lib/$abi/libttsengine.so"
    echo "[$abi] $(wc -c <"$OUT/apk/lib/$abi/libttsengine.so") bytes"
done

# ---- the files packed with the app ----------------------------------------------------------
# They are added with jar below, not with aapt2's -A: on Windows aapt2 names a file in a
# subfolder "assets/ivx22\amrules.ivx", with a backslash. Android looks for
# "assets/ivx22/amrules.ivx", finds nothing, and the engine has no language: Infovox
# 1.0.0 to 1.0.2 were silent on every phone for this reason. jar always writes "/".
rm -rf "$OUT/assets"
assets=
for pair in $ASSETS; do
    from=${pair%%:*}
    to=${pair##*:}
    mkdir -p "$OUT/assets/$to"
    cp "$from"/*.ivx "$OUT/assets/$to/"
    assets="-C $OUT assets"
done

# ---- manifest and resources -----------------------------------------------------------------
sed -e "s/@PACKAGE@/$PACKAGE/" -e "s/@VERSION_CODE@/$VERSION_CODE/" -e "s/@VERSION@/$VERSION/" \
    -e "s/@MIN_SDK@/$MIN_SDK/" -e "s/@TARGET_SDK@/$TARGET_SDK/" android/AndroidManifest.xml >"$OUT/gen/AndroidManifest.xml"
sed -e "s/@APP_NAME@/$APP_NAME/" android/res/values/strings.xml >"$OUT/gen/res/values/strings.xml"
cp android/res/xml/tts_engine.xml "$OUT/gen/res/xml/"
for dir in android/res/values*; do
    if [ -f "$dir/styles.xml" ]; then
        mkdir -p "$OUT/gen/res/$(basename "$dir")"
        cp "$dir/styles.xml" "$OUT/gen/res/$(basename "$dir")/"
    fi
done
"$BUILD_TOOLS/aapt2" compile --dir "$OUT/gen/res" -o "$OUT/res.zip"
"$BUILD_TOOLS/aapt2" link -o "$OUT/unsigned.apk" -I "$PLATFORM/android.jar" --manifest "$OUT/gen/AndroidManifest.xml" \
    --min-sdk-version "$MIN_SDK" --target-sdk-version "$TARGET_SDK" "$OUT/res.zip"

# ---- Java ------------------------------------------------------------------------------------
"$JAVA_HOME/bin/javac" -nowarn --release 8 -encoding UTF-8 -proc:none -classpath "$PLATFORM/android.jar" -d "$OUT/classes" $SRC/*.java
"$JAVA_HOME/bin/java" -cp "$BUILD_TOOLS/lib/d8.jar" com.android.tools.r8.D8 --release --min-api "$MIN_SDK" \
    --lib "$PLATFORM/android.jar" --output "$OUT/apk" $(find "$OUT/classes" -name '*.class')

# ---- put together, align, sign ---------------------------------------------------------------
# jar keeps what is in the APK as it is (resources.arsc must stay uncompressed)
"$JAVA_HOME/bin/jar" uf "$OUT/unsigned.apk" -C "$OUT/apk" classes.dex -C "$OUT/apk" lib $assets
"$BUILD_TOOLS/zipalign" -f -p 4 "$OUT/unsigned.apk" "$OUT/aligned.apk"
if [ ! -f "$KEYSTORE" ]; then
    mkdir -p "$(dirname "$KEYSTORE")"
    "$JAVA_HOME/bin/keytool" -genkeypair -keystore "$KEYSTORE" -storepass "$KEYSTORE_PASS" -keypass "$KEYSTORE_PASS" \
        -alias "$KEY_ALIAS" -keyalg RSA -keysize 2048 -validity 10950 -dname "CN=Android Debug,O=Android,C=US"
fi
apk=$OUT/$APK_NAME-$VERSION.apk
"$JAVA_HOME/bin/java" -jar "$BUILD_TOOLS/lib/apksigner.jar" sign --ks "$KEYSTORE" --ks-key-alias "$KEY_ALIAS" \
    --ks-pass "pass:$KEYSTORE_PASS" --key-pass "pass:$KEYSTORE_PASS" --min-sdk-version "$MIN_SDK" --out "$apk" "$OUT/aligned.apk"
"$JAVA_HOME/bin/java" -jar "$BUILD_TOOLS/lib/apksigner.jar" verify --min-sdk-version "$MIN_SDK" "$apk"

# ---- the names in the APK, as Android reads them ---------------------------------------------
# Android finds a file in an APK only by its exact name, "/" between folders and the case
# as written. Windows does not care about either, so a test on Windows cannot see a wrong
# name: check the names themselves. (jar tf prints them as they are stored.)
"$JAVA_HOME/bin/jar" tf "$apk" | tr -d '\r' >"$OUT/names.txt"
if grep -q '\\' "$OUT/names.txt"; then
    echo "FAILED: names with a backslash in $apk:"
    grep '\\' "$OUT/names.txt" | head -5
    exit 1
fi
missing=0
for need in AndroidManifest.xml classes.dex resources.arsc $(for abi in $ABIS; do echo "lib/$abi/libttsengine.so"; done); do
    grep -qx "$need" "$OUT/names.txt" || { echo "FAILED: $need is not in $apk"; missing=1; }
done
for pair in $ASSETS; do
    from=${pair%%:*}
    to=${pair##*:}
    for f in "$from"/*.ivx; do
        grep -qx "assets/$to/$(basename "$f")" "$OUT/names.txt" || { echo "FAILED: assets/$to/$(basename "$f") is not in $apk"; missing=1; }
    done
done
[ $missing = 0 ] || exit 1
echo "names in the APK: $(wc -l <"$OUT/names.txt") files, all found by the names the app uses"
"$BUILD_TOOLS/aapt2" dump badging "$apk" | grep -E "^package|^minSdkVersion|^sdkVersion|^targetSdkVersion|^native-code|^application-label:"
echo "built $apk, $(wc -c <"$apk") bytes"
