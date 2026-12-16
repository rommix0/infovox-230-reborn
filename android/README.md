# Infovox 230 Reborn for Android

An Android text-to-speech engine. Android can use it as the voice of the phone
(TalkBack and every app that speaks), and it can be installed from the APK file
without a store.

- One APK for 64-bit ARM (arm64-v8a) and 32-bit ARM (armeabi-v7a), Android 5.0 and later.
- 12 languages, 5 speakers each, both versions of the language rules. All files are
  in the app; it needs no network and asks for no permission.
- Settings: speaker, rate, pitch, inflection, aspiration, volume, longest pause
  between sentences, reading mode (sentences, word by word, spelling), rules version,
  pronunciation dictionary with import and export.
- Words are reported to Android as they are spoken (Android 8 and later), so apps
  can follow the speech.

## State

The APK is built: `infovox-230-reborn-1.0.3.apk` in the 1.0.3 release on GitHub. One file for
64-bit ARM (arm64-v8a) and 32-bit ARM (armeabi-v7a) phones, Android 5.0 and later.
The app is tested on a desktop computer, reading its language files from the finished
APK as a phone does, and the engine code that is in the APK on emulated 64-bit and
32-bit ARM processors (see Test). **Nothing here has run on a phone.** A friend's
Samsung Galaxy A15 (Android 16) ran 1.0.2 and stayed silent: 1.0.0 to 1.0.2 stored
their language files under names Android cannot find (`ANDROID_FIXED_BUGS.md`, A6).
1.0.3 fixes that.

## Files

| File | What it is |
| --- | --- |
| `app.conf` | name, package, version, the engine's C sources |
| `build_apk.sh` | builds the APK with the SDK's own tools, no Gradle |
| `AndroidManifest.xml`, `res/` | the app's description for Android |
| `jni/tts_jni.c` | the driver (`driver/ivxdrv.h`) as Java methods |
| `java/.../NativeEngine.java` | those Java methods |
| `java/.../Engine.java` | what the app needs from an engine, and helpers |
| `java/.../EngineImpl.java` | this engine: voices, settings, speaking |
| `java/.../TtsService.java` | the Android speech service |
| `java/.../SettingsActivity.java` | the settings screen |
| `java/.../CheckVoiceData.java`, `GetSampleText.java` | answers for Android's settings |
| `test/run_desktop.sh`, `DesktopTest.java`, `fakeandroid/` | the desktop test and its stand-ins for Android |
| `test/arm_check.sh`, `arm_check.c`, `armrun.py` | the engine on emulated ARM processors |

Everything but `app.conf`, `EngineImpl.java` and this file is the same in the
Keynote Gold repository (`keynote-gold-c89`). Edit the shared files here.

## Build

Needs a JDK (17 or later) and the Android SDK with a platform, build-tools and the NDK:

```
sdkmanager "platforms;android-35" "build-tools;35.0.0" "ndk;27.3.13750724"
```

```
ANDROID_HOME=/path/to/android-sdk JAVA_HOME=/path/to/jdk sh android/build_apk.sh
```

The result is `build/android/infovox-230-reborn-<version>.apk`. The script signs it
with the key named by `KEYSTORE` (default: the Android debug key, made on first use).
Keep that key file: an update must be signed with the same key as the installed app.
The released APK is signed with a test key that the owner keeps; it is not in the
repository. Built with JDK 17, platform 35, build-tools 35.0.0 and NDK 27.3.13750724.

The engine is compiled with `-fsigned-char` (plain `char` is unsigned on ARM),
`-ffp-contract=off` (no fused multiply-add) and `-fno-strict-aliasing`, so that it
computes as on a PC. The last one is needed: without it the engine never came back
from a sentence on 64-bit ARM (found with `test/arm_check.sh`; the cause is in the
comment in `build_apk.sh`).

## Test

```
JAVA_HOME=/path/to/jdk sh android/test/run_desktop.sh
```

This runs the app's real Java code, the real native layer and the real engine in a
desktop Java. Android's own classes are replaced by small stand-ins; the callback
that takes the audio follows the rules of Android's. It checks: all voices and how
Android's locales map to them, speech in every language, word reports and their
places in the audio, stop from another thread (the speaking call returns in under a
millisecond on a PC), every setting, the dictionary, block sizes, rate and pitch of a
request, and requests for languages the engine lacks. Last run (1.0.3): 379 checks,
0 failures.

With `ANDROID_JAR` set to an `android.jar`, the whole app is also compiled against
Android's real classes.

With `APK` set to the finished APK, the language files are read from it, by their
exact names, as Android reads them; without it they come from the folders `bin/` and
`ivx22/`. Run it this way before every release: Windows takes `\` for `/` and ignores
the case of names, a phone does not. Against the 1.0.2 APK every language fails with
result -2, the silence of the phones.

```
APK=build/android/infovox-230-reborn-1.0.3.apk JAVA_HOME=/path/to/jdk sh android/test/run_desktop.sh
```

`build_apk.sh` also checks the names itself: the build stops if a name in the APK has
a backslash or a language file is not there by the name the app opens.

```
ZIG=/path/to/zig ANDROID_HOME=/path/to/android-sdk sh android/test/arm_check.sh
```

This shows that the engine computes the same on ARM as on a PC. It makes test programs
for 64-bit ARM and for 32-bit ARM in two ways and runs them on an emulated processor
(Python with the `unicorn` package, `pip install unicorn`; `armrun.py` plays the part
of Linux for the program):

- With the Zig compiler (which, like Android's, is clang), from the engine's sources,
  with the flags of `build_apk.sh`, as Linux programs.
- From the object files that `build_apk.sh` left when it made the APK, linked with
  Android's own C library by the NDK. This is the very code that is in the APK.

A way whose tool is missing is left out. 120 utterances are spoken: every language with every speaker and with several speeds,
pitches, reading modes and pause limits, with both versions of the language files.
Last run: in all four programs, all 120 have the same number of samples and the same
checksum as on the PC. It takes about 6 minutes.

The released APK was also looked at with the SDK's tools: its manifest, its signature
(schemes 1, 2 and 3), its zip alignment, and its two libraries (aligned for 16 KB
memory pages, nothing exported but `JNI_OnLoad`).

What these cannot show: that the APK installs, that Android lists the engine, how it
sounds on a phone's speaker and how fast a phone is. The native layer
(`jni/tts_jni.c`) has run on the PC only. Those need a phone.

## How it answers fast

- Android calls the service on one thread, one request at a time. The audio goes to
  Android block by block as the engine makes it (441 samples, 20 ms), so speech starts
  when the first block is ready, not when the sentence is done.
- The language is loaded when Android names it (`onLoadLanguage`), on another thread,
  before the first request. Up to three languages stay loaded.
- Stop only raises the engine's stop flag from Android's thread. The engine halts at
  its next block.
- The engine's silence before the first sound is cut, and the silence after the last
  sound is held to 60 ms.

## Voices

Each language has six voices: `en-US` speaks with the speaker chosen in the app's
settings; `en-US-male`, `en-US-female`, `en-US-giant`, `en-US-child` and
`en-US-zombie` are fixed. Android's language choice uses the first; an app can ask
for the others by name (`TextToSpeech.setVoice`) or with the locale's variant.

## Never silent

A screen reader that uses this engine must never be left without a voice:

- The volume cannot be set below 50 (the default is 100, full); quieter speech is for
  the phone's own volume keys. The engine gets its volume when it loads.
- A request in a language the engine does not have is spoken with the voice in use.
- Every request ends with sound or with an error the asking app is told about, so a
  screen reader can change to another voice. A fault in the app's code is caught and
  written to the debug log; it does not end the app.
- A request that gives no sound for 10 seconds is stopped (a watchdog).
- The service can start before the phone is unlocked after a restart (Android 7 and
  later): it is marked direct-boot aware, its settings and debug log are in the
  storage that is readable then, and its language files are in the APK, which is
  readable then too. So the lock screen has speech from the start. The two answers
  for Android's speech settings (`CheckVoiceData`, `GetSampleText`) are direct-boot
  aware as well; the settings screen is not, as no app can be opened before the first
  unlock.

## Debug log

The app keeps a log of what the engine does, so that a fault on a phone nobody here
can touch can still be found. It is on from the start. It holds the phone's make,
model, Android version and processor, the volume of each sound stream, which engine is
the phone's voice and which screen reader is on, the settings, why the app last ended
(Android 11 and later), a silent self-test of the engine at start (how loud a test
word came out), and one line for each request: how many characters, which app asked,
language, voice, rate, pitch, time to the first sound, length of the sound, and how it
ended. It never holds the words that were spoken, and no password, key or account. It
is two files of at most 256 KB each in the app's own storage (`files/debug` in the
storage that is readable before the first unlock), and it never leaves the phone by
itself. The same lines go to logcat under the tag `SpeechEngine`.

At the end of the app's screen, under "Debug log": "Keep a debug log" (on or off),
"Send the debug log" (to an e-mail or chat app, with a report of the phone), "Save the
debug log to a file", "Clear the debug log". Code: `DebugLog.java` (the log),
`PhoneInfo.java` (the report), `Watchdog.java`.

## Test steps for a phone

For the person who tries the APK:

1. Copy the APK file to the phone and open it. Android asks whether to allow installing
   from this source; allow it, then install.
2. Open the app "Infovox 230 Reborn". Choose "Speak a test sentence". You should hear
   a sentence in the phone's language, or in English.
3. Choose "Android's text-to-speech settings". Set the preferred engine to
   Infovox 230 Reborn. Play the example there.
4. If you use TalkBack: it now speaks with this voice. Move around, type, and read a
   long text. Interrupt it often.
5. Back in the app, change Speaker, Rate and Pitch, and speak the test sentence again.
6. With Infovox as the preferred engine and TalkBack on, restart the phone. On the
   lock screen, before the PIN, TalkBack should speak with Infovox.

Please report: the phone's make and model, the Android version, whether it installed,
whether the test sentence spoke, whether TalkBack spoke with it (also on the lock
screen after a restart), whether speech
starts and stops at once or lags, any crash or silence, and which languages you tried.

If speech stops, or the engine is silent, too quiet or wrong: open the app, go to
"Debug log" at the end, choose "Send the debug log", and send it to Josh with the
report. It holds no words that were spoken.
