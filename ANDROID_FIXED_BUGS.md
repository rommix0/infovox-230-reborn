# Android speech engines: bugs already fixed

Read this before you change any Android code of these engines. Every bug below was
found and fixed once. None of them may come back.

This same file is in all four repositories that hold an Android voice:
`echogppc-android`, `infovox-230-reborn`, `keynote-gold-c89` and `sbtalker-c89` (all
on GitHub under `joshknnd1982`). The master copy is in `infovox-230-reborn`, like the
shared Android code. Change it there and copy it to the other three in the same
session, so the four copies stay the same.

Written 2026-12-15 from an audit of the four repositories: their commits, `AUDIT.md`,
`CHANGELOG.md`, `DECISIONS.md`, `NEXT_PROMPT.md` and the Java code. Each fix named
here was checked to be in the code on that day.

Checked again the same day, fix by fix, in all four engines (Echo GPPC 1.0.2,
Infovox 1.0.2, Keynote 1.1.2, SBTalker 1.1.2). Two gaps were found and fixed in those
versions: the watchdog's stop could be ignored (C10), and Echo told Android its voices
were usable when its native code could not load (D2). The rest held in every engine
where it applies. Lone letters (B4) were measured: Echo, Infovox and Keynote already
say a lone "a" as the letter, like "day", not as "uh". SBTalker cuts its 255-character
pieces only at blanks, so never inside "3.14" (the Echo's cutting bug in B4). Word
marks have no fixed limit in Infovox, Keynote and SBTalker (C9 is Echo's alone).

Later on 2026-12-15 a friend's Samsung Galaxy A15 (Android 16) showed that Infovox
never spoke on a phone at all: its language files had wrong names inside the APK (A6,
fixed in Infovox 1.0.3). The other three engines were checked for the same fault and
are clean.

## How the code is shared

- Infovox 230 Reborn, Keynote Gold and SBTalker use the same Java files
  (`android/java/io/github/joshknnd1982/tts`, all but `EngineImpl.java`) and the same
  `android/build_apk.sh`. The master copy is `infovox-230-reborn/android`. Fix it
  there, then copy it to the other two.
- Echo GPPC has its own copy of the same ideas in package
  `io.github.joshknnd1982.echogppc`. A fix in the shared code needs its own fix in
  Echo, and the other way round.
- On Windows the Infovox files check out with CRLF line ends (that repository has no
  `.gitattributes`); the other two keep LF. Compare the copies with
  `diff --strip-trailing-cr`, or the copies look different when they are not.

## A. Silence and volume

The worst fault an engine can have is a silent phone: a blind user then cannot reach
any setting. On 2026-12-14 a friend lost all speech with his screen reader on Android
13 after installing these engines. The exact cause is still not known (see section G).
These faults were found and fixed in Echo 1.0.1, Infovox 1.0.1, Keynote 1.1.1 and
SBTalker 1.1.1.

**A1. The volume could be set to silence.**
Symptom: speech too quiet to hear, or none. Cause: Infovox, Keynote and SBTalker
allowed volume 0. Echo allowed Textalker volume 0 and Loudness 10, together about 44 dB
below normal. SBTalker's engine volume steps 0 to 2 are up to 15 dB below normal.
Fix: Volume 50 to 100 (Infovox, Keynote, SBTalker); SBTalker engine volume steps 3 to
9 only; Echo Textalker volume 10 to 15 and Loudness 50 to 300. A lower value saved by
an old version is held at the new lowest. Quieter speech is for the phone's volume
keys. Where: the `VOLUME` setting in each `EngineImpl.java`, `VOLUME_STEPS` in
SBTalker's, `VOLUME` and `LOUDNESS` in Echo's `Engine.java`. Check: the desktop test's
volume floor checks, "a stored volume of 0 is still heard", and "loudness at the
defaults, peak at least half of full scale". Never: a volume setting that can reach
silence.

**A2. The volume reached the engine only with the first request.**
Fix: the volume is set when the engine loads (Echo: when the emulator boots), before
the first sound. Keep it that way.

**A3. Silence that is not the engine's fault.**
TalkBack speaks on Android's accessibility volume, not the media volume. The phone can
stop the app to save battery. A screen reader may keep a failed engine instead of
changing to another. The debug log's report (A5) shows each volume, the default
engine, the screen reader and the last reasons the app ended. Look there first.

**A4. Default loudness, measured on the PC (keep at least this).**
Peak below full scale on a test sentence: Echo 0 dB, Keynote 0.8 dB, SBTalker 2.0 dB,
Infovox 2.5 dB. Sample rates Echo and Infovox 22,050 Hz, Keynote 11,025 Hz, SBTalker
8,475 Hz: all are rates Android accepts.

**A5. There was no log, so a fault on a phone could not be found.**
Fix: a debug log, on by default (the owner's rule 0.15). Two files of at most 256 KB
in device-protected storage, written by a low-priority thread, mirrored to logcat
under the tag `SpeechEngine`. It starts with a report of the phone and a silent
self-test ("self-test with ... peak ... dB below full scale", or `SILENT`), then one
line per request. It never holds the spoken words, a password, key or account name,
and never leaves the phone by itself: "Send the debug log", "Save the debug log to a
file" and "Clear the debug log" are in the app. Where: `DebugLog.java`,
`PhoneInfo.java`. Never: log spoken text, or turn the log off by default.

**A6. Infovox was silent on every phone: its language files had wrong names in the APK.**
Symptom: Infovox 230 Reborn 1.0.0 to 1.0.2 installed and could be chosen as the
phone's voice, but never spoke, on any phone and any Android version (reported on a
Samsung Galaxy A15 with Android 16 on 2026-12-15; likely also the Android 13 silence of
section G). Every request ended with an error, so a screen reader that keeps a failed
engine stayed silent. Cause: `build_apk.sh` let aapt2 pack the language files
(`aapt2 link -A`). On Windows aapt2 names a file in a subfolder with a backslash:
`assets/ivx22\amrules.ivx`. Android looks for `assets/ivx22/amrules.ivx`, finds
nothing, and the engine has no language. Every test passed, because the desktop test
and the ARM check read the language files from folders on Windows, which takes `\`
for `/`. Python's `zipfile` hides it too: on Windows it turns `\` into `/` when it
lists an APK; `jar tf` shows the names as they are stored. Fix (Infovox 1.0.3):
`build_apk.sh` adds the files with `jar` (always `/`), then checks every name in the
finished APK and stops the build if a name has a backslash or if any language file is
not there by its exact name. The desktop test reads the files from the APK when `APK`
is set (`android/test/run_desktop.sh`), by exact name, as Android does. The log names
each language file loaded, or says which one could not be read and why. Check: build
output "names in the APK: ... all found by the names the app uses"; the desktop test
with `APK=build/android/<name>-<version>.apk` (against the 1.0.2 APK, every language
fails with result -2: the phone's silence). Keynote, SBTalker and Echo pack no such
files and were not hit. Never: pack files with aapt2's `-A` on Windows, or release
without the desktop test reading from the APK.

## B. Missing languages and voices

**B1. A request in a language the engine lacks got no answer.**
Symptom: the screen reader went silent on text in another language and waited.
Cause: Infovox, Keynote and SBTalker refused the request before it started, so Android
got neither "done" nor "error". Fix: `voiceFor()` in `TtsService.java` takes the voice
the request names, else the voice for its language, else the voice in use, else the
default voice. A voice that reads a language badly is better than a silent phone. Echo
always did this. `onIsLanguageAvailable` still answers truthfully; only the speaking
falls back. Check: the desktop test "an unknown language is spoken". Never: return
from `onSynthesizeText` without `done()` or `error()`.

**B2. Choosing a voice restarted a running engine.**
Android asks about voices far more often than it speaks with them. Echo: announcing a
voice restarted the running emulator (fixed in commit 546615c): `Engine.prepare` now
boots the emulator only when none is running (`handle == 0`), and a request boots the
Textalker version it needs. Infovox, Keynote and SBTalker prepare a voice only when it
differs from the one in use (`v != current` in `onLoadLanguage` and `onLoadVoice`).
Keep both checks: a restart on every voice query makes speech late.

**B3. The voice list.** `onGetVoices` lists every voice with its locale,
`onIsValidVoiceName` and `onLoadVoice` find voices by name, `CheckVoiceData` answers
Android's question which voices exist. Echo has three voices (Echo, Echo Textalker
3.1.3, Echo Textalker 1.3); Infovox 72 (12 languages, the chosen speaker plus 5 named
ones); Keynote 6; SBTalker 1. If the engine cannot load, `CheckVoiceData` must say the
voice is unusable, not crash, and the service must offer no voice (D2).

**B4. Text the engine could not read made it silent or wrong.**
- SBTalker: one character above ASCII made the original silent for the whole phrase.
  The driver (`driver/sbtdrv.c`) turns UTF-8 into the engine's ASCII: accented letters
  into base letters, typographic signs into plain ones, signs such as the euro into
  words, anything else into a blank.
- SBTalker: a lone letter was read as a word ("a" as the article). The driver says a
  lone letter by its name. Runs of blanks are joined, so they make no long pause.
- SBTalker: text such as `<<P9>>` is an engine command, so a web page could change the
  voice. The driver splits `<<` and `>>` unless "Allow embedded commands" is on. Echo
  removes the control characters that are commands to the Echo.
- Echo: a line feed without a carriage return was deleted, so two lines ran together.
  Every kind of line break now becomes the Echo's own "speak now" character.
- Echo: a line over 80 characters was cut at the last punctuation mark, which could
  be inside "3.14", "1,000", "10:30" or a web address. `Engine.prepare` now cuts long
  lines only at blanks.
- Echo: punctuation and spelling modes were stored but never sent to Textalker. The
  Android version sends them.

**B5. TTS Tester saw no engines on Android 11 and later without `<queries>`.**
Its manifest asks to see apps with the `TTS_SERVICE` intent. Keep it, or the engine
list is empty. (TTS Tester now lives in its own repository, `tts-tester-android`.)

## C. Freezing, hanging and late speech

**C1. Infovox never came back from the first sentence on 64-bit ARM.**
Symptom: an endless loop on arm64 phones. Cause: the engine reaches its list anchors
through pointers of another type, and clang for ARM reordered those reads and writes
in `seg_hold` (strict aliasing). Fix: every engine is compiled with
`-fno-strict-aliasing` in `android/build_apk.sh` (all four repositories) and in
Infovox's `Makefile`. Check: `android/test/arm_check.sh` runs the APK's own code on
emulated ARM v8 and ARM v7 and compares every sentence with the PC, to the sample.
Never: drop that flag, and never release without the ARM check.

**C2. Nothing stopped an engine that hung.**
Fix: `Watchdog.java` stops a request that gives no sound for 10 seconds. Time while
Android holds the audio (inside `audioAvailable`) does not count. The request then
ends with an error and a `WATCHDOG` line in the log. Check: the desktop test, which
makes the watchdog fire once on a stuck request and never on one that gives sound or
waits for Android.

**C3. A fault in the Java code ended the app, or ended a request without an answer.**
Fix: `onSynthesizeText` catches every `Throwable`, writes it to the log, and ends the
request with `start` then `error`. With no engine loaded, the request also ends with
`start` then `error`. A screen reader needs that error to change to another engine.
Never: a code path that leaves a request without `done()` or `error()`.

**C4. A stop must never stick.** Every driver clears its stop flag at the start of
each request. Keep it.

**C5. The first sound came late and a stop came late.**
- Echo: the emulator made a whole 80-character piece before handing out the first
  sample, and could not stop inside a piece. Now it hands out 20 ms blocks while the
  chip makes them, checks a stop flag after every emulated instruction, and puts back
  a snapshot of the machine after a stop. First block about 1 ms, stop 0.001 ms on the
  PC.
- Keynote: `kgmm_abort` let the engine tick run to its end (up to 39 ms). Now it halts
  at the next block of audio.
- SBTalker: the engine checks its stop flag at every sample; the silence before the
  first sound is cut.

**C6. SBTalker can lock up where the original locked up.** The original's joining of
pitch periods can push a period out of range (about 0.2 percent of sentences at pitch
step 9, rare elsewhere). The library returns `SBT_ERR_LOCKUP` and the driver leaves
out the rest of that piece (at most 255 characters) and goes on.

**C7. SBTalker's slow tempo spoke without end.** In the tempo extension a repeated
pitch period first earned repeats of its own, and the engine's period counter counted
the repeats. Either one made speech at tempo 25 practically endless. Now repeats earn
no repeats and do not move the engine's clock.

**C8. Echo: one emulator per process.** The 6502 emulator keeps its registers in
global variables. Never make a second one; the app restarts the one emulator when the
other Textalker version is asked for.

**C9. Echo: 256 word marks were too few.** Android can send 4,000 characters. The
Android version keeps 2,048 marks and reports every word to Android.

**C10. An engine that ignored the watchdog's stop kept the phone silent for good.**
Symptom: speech stops and never comes back until the phone or the app restarts.
Cause: the watchdog (C2) only raised the engine's stop flag. Native code caught in a
loop that never looks at that flag kept the request, so Android's one speaking thread
stayed blocked and every later request waited behind it. The watchdog also called the
stop on its own thread, and Echo's stop waits for a lock that the emulator's start
holds, so a hang there blocked the watchdog itself. Fix (Echo 1.0.2, Infovox 1.0.2,
Keynote 1.1.2, SBTalker 1.1.2): a second stage in `Watchdog.java`. The stop runs on a
short-lived thread of its own. If the engine still has the request 5 seconds after
the stop (`HUNG_MS`; again only time inside the engine counts), the watchdog thread
answers the request with `error()` then `done()` (Android's own thread would call
`done()` once `onSynthesizeText` returns, but that thread is blocked), writes
`WATCHDOG: the engine still has the request` to the log, flushes the log, and ends the
process (`Process.killProcess`, API 1). Android starts the service again for the next
request. The speaking thread never touches a request the watchdog answered (the
`speaking` and `answered` fields of `TtsService`). Check: the desktop test's
watchdog checks (an engine that ignores the stop is ended once; one that obeys is
not; time with Android does not count; a stop that blocks does not delay the end) and
its hung-service test (a request held inside the engine is answered with an error and
done, the app ends once, the next request speaks). With the second stage switched
off, 9 of these checks fail. Never: let one request block the speaking thread for
good, or run the stop on the watchdog's own thread.

## D. Start-up, lock screen and crashes

**D1. No speech on the lock screen after a restart.**
Cause: Infovox, Keynote and SBTalker kept their settings in credential-protected
storage and the service was not marked direct-boot aware. Fix:
`android:directBootAware="true"` on the service, settings in device-protected storage
(`createDeviceProtectedStorageContext`, old settings moved once with
`moveSharedPreferencesFrom`, Android 7 and later only). Echo always did this. Since
Infovox 1.0.3 (and the next Keynote and SBTalker builds) the two activities that
answer Android's speech settings, `CheckVoiceData` and `GetSampleText`, are
direct-boot aware too; they read only the app's own files. The settings screen is not:
nobody can open an app before the first unlock. Check: the APK check looks for
`directBootAware` in the manifest (`aapt2 dump xmltree <apk> --file
AndroidManifest.xml`: on the service and on those two activities).

**D2. If the engine could not load, the settings screen and the voice check crashed.**
Fix: the screen says the engine did not load; Android is told the voice cannot be
used. Echo up to 1.0.1 still told Android its voices were installed and usable when
its native code (`libechogppc.so`) could not load, because its voice check and voice
list never touch the native code; only each request then failed. Fix in Echo 1.0.2:
`NativeEcho` catches the load error (`NativeEcho.loadError()`); then `CheckVoiceData`
answers `CHECK_VOICE_DATA_FAIL`, the service offers no language and no voice and ends
every request with start and error, the settings screen says "The engine did not load
on this phone" with the debug log below it, and the log and the phone report say why.
Check: Echo's desktop test "without native code ..." (a service whose native code did
not load).

**D3. On Android 15 the settings screen went under the status bar.**
Fix: `android:windowOptOutEdgeToEdgeEnforcement` in `res/values-v35/styles.xml` (both
engine apps and TTS Tester). Warning: Android 16 ignores this opt-out for apps that
target API 36. Before raising `TARGET_SDK` to 36, handle the window insets in code.

**D4. Calls newer than Android 5.0 must be behind a version check.**
`minSdkVersion` is 21. Every newer call is behind `Build.VERSION.SDK_INT` (23, 24, 26,
30). The SDK's standalone lint does not check Java in these no-Gradle builds, so the
check is done by listing the compiled code's Android calls (javap) against
`platforms/android-35/data/api-versions.xml`.

## E. Build, signing and release

**E1. One signing key, always.** Every APK is signed with
`C:\Users\joshk\tools\keys\android-test.keystore` (certificate SHA-256 starting
`6d85d2cd`). Android installs an update only when the key is the same. Never delete
it, never commit it.

**E2. What every APK must hold.** Code for arm64-v8a and armeabi-v7a and no other
processor; libraries laid out for 16 KB memory pages (`-Wl,-z,max-page-size=16384`);
no text relocations; only Android's C, math and dl libraries; one exported name,
`JNI_OnLoad`; no permissions; not debuggable; signature schemes 1, 2 and 3; the
service marked direct-boot aware; every name in the APK with `/` between folders and
every packed file there by the exact name the app opens (A6; `build_apk.sh` checks
this itself). Check: Echo's `test/apk_check.sh`; for the other
three, the SDK tools named in each `android/README.md` (apksigner, zipalign, aapt2,
llvm-readelf).

**E3. Releases.** The owner wants full releases, not pre-releases. Every release
holds each file twice, with and without the version in its name (`echogppc.apk`,
`infovox-230-reborn.apk`, `keynote-gold.apk`, `sbtalker.apk`), or the README links
through `releases/latest/download/` break. Re-upload unchanged files of the last
release under both names.

**E4. Tests without a phone.** The owner has no Android phone, and the Android
emulator cannot run on his PC without administrator rights and a restart. Before a
release run: the desktop test of the real Java code against stand-ins for Android's
classes (`android/test/run_desktop.sh`, for an engine with files in the APK also with
`APK=` the finished APK, A6), the ARM check (`android/test/arm_check.sh` or Echo's
`test/arm_check.sh`), the APK checks, and for Echo `sh build_all.sh`. The stand-ins
must behave like the real Android classes, and that includes Android's exact names: a
test that reads from folders on Windows cannot see a name with `\` or the wrong case.
Say plainly that nothing ran on a phone. On this PC the desktop test and the ARM check
need Zig as the C compiler (`CC` a wrapper for `zig cc -target x86_64-windows-gnu`)
and `DESKTOP_LIB_PATH` set to the driver built with Zig (Infovox:
`build/desktop-zig/libdrv.a`); there is no gcc or mingw32-make.

**E5. Echo's `.gitattributes`.** In the Windows engine a later `* text=auto` line
overrode the binary lines, so Git could change the Textalker files. In
`echogppc-android` the `* text=auto eol=lf` line comes first and the binary lines
after it. Keep that order.

**E6. Every update needs a higher version code.** Android installs an APK over the
installed app only when its `VERSION_CODE` (in `android/app.conf`) is higher, and
testers know an update by its version. Raise `VERSION` and `VERSION_CODE` together
for every release. 1.0.2 of Echo and Infovox, and 1.1.2 of Keynote and SBTalker, have
version codes 4, 3, 4 and 3; Infovox 1.0.3 has 4.

**E7. The shared native files.** `android/jni/tts_jni.c` and `android/test/arm_check.c`
serve Infovox, Keynote and SBTalker (`-DENGINE_IVX`, `-DENGINE_KG`, `-DENGINE_SBT`).
SBTalker's copy was the first with `ENGINE_SBT`; since 2026-12-15 the three copies are
the same again, edited in `infovox-230-reborn`. A change of comments only leaves the
compiled libraries the same, byte for byte: compare the `lib/*.so` of a new APK with
the last release's to know whether the native code changed.

## F. TTS Tester

TTS Tester moved to its own repository, `joshknnd1982/tts-tester-android`, on
2026-12-15. Its fixed bugs:

- The seconds of sound were wrong for engines that are not 16-bit mono. The size of
  one moment of sound now comes from the format (8-bit, 16-bit or float) times the
  channels.
- The status line is a polite live region only for results, so the screen reader does
  not talk over the voice under test.
- Standard Android controls only, each with a label; lists instead of sliders.

## G. Still open

The cause of the friend's silence on Android 13 is not known for certain. If his
voice was Infovox, A6 explains it: Infovox 1.0.0 to 1.0.2 spoke on no phone. If it
was another engine, or Infovox 1.0.3 or later is silent too, the next step is his
debug log: "Send the debug log" in the engine's app. If a phone
is silent and the user cannot reach the settings, a sighted helper sets Settings,
Accessibility, Text-to-speech output, Preferred engine back to Google's engine, or
uninstalls the engine's app.

## When you fix a new Android bug

Add it to this file with symptom, cause, fix, where and check, copy the file to the
other three repositories, and commit and push all four in the same session.
