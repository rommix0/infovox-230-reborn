#!/bin/sh
# Tests of the Android code without a phone and without the Android SDK: the app's
# Java classes, the native layer (android/jni/tts_jni.c) and the engine, in a desktop
# Java, with stand-ins for Android's own classes (android/test/fakeandroid).
#
#   JAVA_HOME=/path/to/jdk sh android/test/run_desktop.sh
#
# JAVA_HOME: a 64-bit JDK, version 11 or later.
# CC: a C compiler for this computer with the same word size (default gcc).
# DESKTOP_LIB_PATH: the driver as a static library, if it is not where app.conf says.
# ANDROID_JAR: optional; an android.jar (from the Android SDK, or the android-all jar
#   of the Robolectric project). With it, the whole app is also compiled against the
#   real Android classes, which checks every call of Android's interface.
# APK: optional; a built APK (build/android/<name>-<version>.apk). With it, the app's
#   files (Infovox's language files) are read from the APK by their exact names, as a
#   phone reads them, not from the folders of this computer. Run it before a release:
#   Windows ignores "\" against "/" and the case of names, a phone does not.
# The same file is in both engines' repositories; edit it in infovox-230-reborn.
set -e
cd "$(dirname "$0")/../.."
. android/app.conf
: "${JAVA_HOME:?set JAVA_HOME to a JDK}"
CC=${CC:-gcc}
OUT=${OUT:-build/android-test}
DESKTOP_LIB=${DESKTOP_LIB_PATH:-$DESKTOP_LIB}
SRC=android/java/io/github/joshknnd1982/tts

case "$(uname -s)" in
MINGW* | MSYS* | CYGWIN*) os=win32; lib=ttsengine.dll ;;
Darwin) os=darwin; lib=libttsengine.dylib ;;
*) os=linux; lib=libttsengine.so ;;
esac

if [ ! -f "$DESKTOP_LIB" ]; then
    echo "making $DESKTOP_LIB"
    $DESKTOP_MAKE
fi
mkdir -p "$OUT/classes" "$OUT/app"

echo "native layer"
"$CC" -O2 -Wall -Wextra -shared -static-libgcc -fPIC -D"$ENGINE_DEFINE" $DESKTOP_CFLAGS \
    -I"$JAVA_HOME/include" -I"$JAVA_HOME/include/$os" android/jni/tts_jni.c "$DESKTOP_LIB" -o "$OUT/$lib" -lm

echo "java"
"$JAVA_HOME/bin/javac" -nowarn --release 8 -encoding UTF-8 -d "$OUT/classes" \
    $(find android/test/fakeandroid -name '*.java') \
    $SRC/NativeEngine.java $SRC/Engine.java $SRC/EngineImpl.java $SRC/TtsService.java $SRC/DebugLog.java $SRC/Watchdog.java android/test/DesktopTest.java

if [ -n "$ANDROID_JAR" ]; then
    echo "the whole app against Android's own classes"
    "$JAVA_HOME/bin/javac" -nowarn --release 8 -encoding UTF-8 -proc:none -classpath "$ANDROID_JAR" -d "$OUT/app" $SRC/*.java 2>&1 |
        grep -v "Cannot find annotation method\|^Note: \|^[0-9]* warnings\?$" || true
    [ -f "$OUT/app/io/github/joshknnd1982/tts/SettingsActivity.class" ] || {
        echo "the app does not compile against $ANDROID_JAR"
        exit 1
    }
    echo "  compiled"
fi

files=$DESKTOP_ASSETS
if [ -n "$APK" ]; then
    [ -f "$APK" ] || { echo "no APK at $APK"; exit 1; }
    files="apk=$APK"
fi
"$JAVA_HOME/bin/java" -Dfile.encoding=UTF-8 -Djava.library.path="$OUT" -cp "$OUT/classes" DesktopTest $files
