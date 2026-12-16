# NEXT_PROMPT: Infovox 230 Reborn

Written 2026-12-15, afternoon. The prompt "infovox230 is not speaking on a friend's
Samsung Galaxy A15 with Android 16; investigate and fix, make it speak on many Android
versions, make it boot aware so it speaks right away at start-up and on the lock
screen; recompile and release a new APK with a higher build number" is finished.

## Where we are

Infovox 230 Reborn 1.0.3 (version code 4) is the latest full release:
https://github.com/joshknnd1982/infovox-230-reborn/releases/tag/v1.0.3
Direct link to this version's APK:
https://github.com/joshknnd1982/infovox-230-reborn/releases/download/v1.0.3/infovox-230-reborn-1.0.3.apk
Direct link that always gives the newest APK:
https://github.com/joshknnd1982/infovox-230-reborn/releases/latest/download/infovox-230-reborn.apk

Working copy on this PC: `C:\Users\joshk\OneDrive\dev\sapivoice\infovox-230-reborn`. The four
engine repositories and tts-tester-android are all cloned in
`C:\Users\joshk\OneDrive\dev\sapivoice`. The latest releases of the others are still
Echo GPPC 1.0.2, Keynote Gold 1.1.2 and SBTalker 1.1.2.

## What this prompt did

- Found why Infovox never spoke on a phone (`ANDROID_FIXED_BUGS.md`, A6). In every
  APK so far (1.0.0 to 1.0.2) aapt2 on Windows stored the 24 language files as
  `assets/ivx22\amrules.ivx`, with a backslash. Android looks for
  `assets/ivx22/amrules.ivx`, found nothing, and every request ended with an error:
  silent on every phone and every Android version. The desktop test and the ARM check
  read the files from Windows folders, so they could not see it. Probably also the
  cause of the Android 13 friend's silence of 2026-12-14, if Infovox was his voice.
- `android/build_apk.sh`: the language files are added with `jar` (always `/`), and
  the build now stops if any name in the APK has a backslash or a language file is
  not there by its exact name.
- The desktop test can read the app's files from the finished APK, by exact name, as
  Android does (`APK=... sh android/test/run_desktop.sh`; the stand-in
  `fakeandroid/.../AssetManager.java`). Against the 1.0.2 APK it fails in every
  language with result -2, which is the phones' silence; against 1.0.3 it passes.
- `EngineImpl.java` writes to the debug log which language file it loaded, or which
  one it could not read and why. New desktop checks for both lines.
- Lock screen and start-up: the service was already direct-boot aware with its
  settings in device-protected storage. Now the two activities that answer Android's
  speech settings (`CheckVoiceData`, `GetSampleText`) are direct-boot aware too. The
  language files are in the APK, which is readable before the first unlock, so with
  A6 fixed the lock screen has speech. No boot receiver was added: the screen reader
  starts the service itself at boot, and a receiver would need a permission.
- Version 1.0.3, version code 4 (`android/app.conf`). CHANGELOG, `android/README.md`,
  README and `ANDROID_FIXED_BUGS.md` (A6, D1, E2, E4, E6, G) updated.
- Shared files copied: `build_apk.sh`, `AndroidManifest.xml`, `run_desktop.sh` and
  `AssetManager.java` to keynote-gold-c89 and sbtalker-c89, `DesktopTest.java` to
  keynote-gold-c89, the `apk=` lines into SBTalker's own test, and
  `ANDROID_FIXED_BUGS.md` to all three other engines. Their APKs were not hit (they
  pack no files) and were not released again.

## What was run, and what was not

- Desktop test reading from the 1.0.3 APK: 379 checks, 0 failures; the whole app
  compiled against Android 15's `android.jar`. From the folders: 379 checks, 0
  failures. Against the 1.0.2 APK: fails in every language (as expected).
- ARM check: all 120 sentences the same as on the PC, to the sample, in all four test
  programs (Zig 64-bit and 32-bit, the APK's own object files 64-bit and 32-bit). The
  native libraries are byte for byte those of 1.0.2; the language files too.
- APK checks: 33 names, all with `/`; signed with the same key (certificate SHA-256
  6d85d2cd...), schemes 1 to 3; zipalign OK; no permissions; not debuggable;
  minSdk 21, targetSdk 35, arm64-v8a and armeabi-v7a; directBootAware on the service
  and the two activities.
- Keynote and SBTalker: desktop tests 228 and 204 checks, 0 failures; trial builds
  into `build/android-check` pass the new name check.
- Not run: nothing ran on a phone or in an Android emulator. How to run the tests on
  this PC: `ANDROID_FIXED_BUGS.md`, E4 (Zig as `CC`, `DESKTOP_LIB_PATH`).

## Owner-needed items

None. The friend with the Galaxy A15 should install 1.0.3 and report.

## Next step

Wait for the friend's report on 1.0.3. If it speaks: nothing to do. If it is silent,
read his debug log ("Send the debug log"): it now names the language files. Then the
next Keynote and SBTalker releases carry the shared manifest and build changes when
they are next built. Model: the strongest available for a phone report; effort high.

## Prompt for the next session

```text
Work on the Android speech engines in C:\Users\joshk\OneDrive\dev\sapivoice:
echogppc-android, infovox-230-reborn, keynote-gold-c89 and sbtalker-c89 (GitHub
joshknnd1982/<name>). Read each one's AGENTS.md, ANDROID_FIXED_BUGS.md,
NEXT_PROMPT.md, CHANGELOG.md and Android README first, and the rules in
C:\Users\joshk\OneDrive\dev\AGENTS.md and its parts.
A friend tried Infovox 230 Reborn 1.0.3 on his phone. Here is what he reported and
his debug log (Settings of the engine's app, "Send the debug log"):

(paste the report and the log here, and say which phone and Android version)

Find the cause of any fault and fix it in every engine it touches, without bringing
back any bug in ANDROID_FIXED_BUGS.md. The shared Java code of Infovox, Keynote and
SBTalker is edited in infovox-230-reborn/android and copied to the other two. Run the
desktop test with APK= set to the built APK (android/test/run_desktop.sh, Zig as the
C compiler, DESKTOP_LIB_PATH=build/desktop-zig/libdrv.a), the ARM check, and the APK
checks. Sign every APK with C:\Users\joshk\tools\keys\android-test.keystore; never
delete or commit it. Raise VERSION and VERSION_CODE in android/app.conf, add the
change to CHANGELOG.md with "How to test", add the bug to ANDROID_FIXED_BUGS.md
(master in infovox-230-reborn, copied to the other three), commit and push, and
publish a full release (not a pre-release) with SHA256SUMS.txt and every file twice:
with the version in its name and without it. Check the direct links afterwards. I
have no Android phone: do not ask me to try an APK.
```
