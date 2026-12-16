# Changelog

## 1.0.3 (2026-12-15, release)

The Android app now speaks. A friend tried 1.0.2 on a Samsung Galaxy A15 with Android
16 and heard nothing. The cause was found: in every Android version so far (1.0.0 to
1.0.2) the language files were stored inside the APK under names that Android cannot
find, so the engine had no language to speak with on any phone and any Android
version. This version stores them under the right names, checks the names every time
it is built, and has a build number of 4, so Android installs it as an update.

What was run: the app's code with the engine in a desktop Java on this PC, reading the
language files from the finished APK by the exact names a phone uses (379 checks, 0
failed; the same test against the 1.0.2 APK fails in every language, which is the
silence the friend heard), the whole app compiled against Android 15's own classes,
the engine code of the APK on emulated 64-bit and 32-bit ARM processors (its native
libraries are byte for byte those of 1.0.2, and the test ran again: all 120 test
sentences in 12 languages the same as on the PC to the sample in all four test
programs), and the checks of the finished APK
(every file name, the signature with the same key as before, Android 5.0 and later,
libraries for arm64-v8a and armeabi-v7a, version 1.0.3 and version code 4). Nothing
ran on a phone or in an Android emulator.

Only the Android app changed. The Windows installers and the NVDA add-on in this
release are the 1.0.0 files, unchanged.

### The Android voice speaks: its language files are found
Inside the APK the 24 language files were named like `assets/ivx22\amrules.ivx`, with
a Windows backslash. Android looks for `assets/ivx22/amrules.ivx`, so it found none
of them, and every request ended with an error and no sound. The tests on the PC did
not show it, because Windows treats both kinds of slash alike. Now the files have the
names Android looks for, the build stops if any name is wrong, and the PC test reads
the files from the APK the way a phone does. This was most likely also why a friend's
Android 13 phone lost all speech, if Infovox was his voice.

How to test: install the APK (it updates 1.0.2 and keeps your settings). Open the app
"Infovox 230 Reborn" and choose "Speak a test sentence": you hear a sentence. Then in
Android's text-to-speech settings choose Infovox 230 Reborn as the preferred engine
and play the example; with TalkBack on, move around the screen. Try a second language
too, for example German, in Android's language setting for the voice.

Tell us: the phone, the Android version, and whether it spoke. If it is silent, open
the app, go to "Debug log" at the end, choose "Send the debug log" and send it; it now
names each language file that was loaded, or says which one could not be read and why.

### Speech on the lock screen and right after a restart
The voice was already allowed to run before the phone is unlocked for the first time
after a restart (Android 7 and later), with its settings kept where they can be read
then. Now the two small parts that answer Android's speech settings ("which voices are
installed" and "the example sentence") may run then too. Because 1.0.0 to 1.0.2 could
not find their language files, they spoke on the lock screen no more than anywhere
else; 1.0.3 does.

How to test: make Infovox 230 Reborn the preferred engine and turn TalkBack on.
Restart the phone. On the lock screen, before you enter the PIN, TalkBack should
speak with Infovox from the first words. Tell us if it speaks with another voice
there, or not at all.

## 1.0.2 (2026-12-15, release)

A second audit checked every Android bug fixed so far (the list is in
`ANDROID_FIXED_BUGS.md`) in all four voices of this family: Echo GPPC, Infovox 230
Reborn, Keynote Gold and SBTalker. One gap was left that could still keep a phone
silent. It is fixed here and in the other three voices. This version also has a higher
build number (version code 3), so Android installs it as an update.

What was run: the app's code with the engine in a desktop Java on this PC (376 checks,
0 failed, the whole app compiled against Android 15's own classes), the engine code of
the APK on emulated 64-bit and 32-bit ARM processors (its native libraries are byte
for byte those of 1.0.1, and the test ran again: all 120 test sentences in 12
languages the same as on the PC to the sample in all four test programs), and the
checks of the finished APK (signature with the same key as the last version, Android
5.0 and later, libraries for arm64-v8a and armeabi-v7a, version 1.0.2 and version code
3). Every Android call newer than Android 5.0 is still behind a check of the Android
version. Nothing ran on a phone or in an Android emulator.

Only the Android app changed. The Windows installers and the NVDA add-on in this
release are the 1.0.0 files, unchanged.

### A hung engine can no longer keep the phone silent
Since 1.0.1 a watchdog stops a request that has given no sound for 10 seconds. But it
could only ask the engine to stop. Had the engine's code been caught in a loop that
never looks at its stop flag, the request would never have ended, and every later
request would have waited behind it: the screen reader would have stayed silent until
the phone restarted. Now, if the engine still has the request 5 seconds after the
stop, the request ends with an error, so the screen reader knows and can go on; the
debug log gets a line that starts with WATCHDOG; and the app ends itself. Android
starts it again for the next request, so speech comes back by itself after about 15
seconds. No such hang is known; this is a safety net.

How to test: nothing to do on purpose. If speech ever stops and comes back after about
15 seconds, send the debug log and look in it for "WATCHDOG: the engine still has the
request".

### A higher build number, so Android installs it as an update
Infovox 230 Reborn 1.0.2 has version code 3 (1.0.1 had 2). Android installs it over
1.0.1 as an update and keeps your settings.

How to test: download the APK and open it with 1.0.1 installed. Android offers to
update the app, not to install a new one, and says nothing about a different
signature. Afterwards your settings are the same, and Settings, Apps, Infovox 230
Reborn shows version 1.0.2.

## 1.0.1 (2026-12-14, release)

A friend installed the engines on an Android 13 phone and lost all speech with his
screen reader. Nothing here can show what happened on that phone: there is no phone to
try it on, and the last version kept no log. At the default settings all four voices
are loud (checked on a PC), so the volume alone does not explain it. But the audit
found several faults that could leave a screen reader silent, and they are fixed here.
This version also keeps a debug log on the phone, so the next report can show what the
engine did.

What was run: the app's code with the engine in a desktop Java on this PC (367
checks, 0 failed, the whole app compiled against Android 15's own classes), the engine
code of the APK on emulated 64-bit and 32-bit ARM processors (all 120 test sentences the same as on the PC to the sample in all four test programs), and the checks of
the finished APK (signature with the same key as the last version, Android 5.0 and
later, libraries for arm64-v8a and armeabi-v7a, 16 KB pages). Nothing ran on a phone
or in an Android emulator.

Only the Android app changed. The Windows installers and the NVDA add-on in this
release are the 1.0.0 files, unchanged.

### The volume can no longer be set so low that the voice is silent
In the last version the Volume setting went down to 0, and at 0 the engine made no
sound, so a screen reader that used it went silent with it. The lowest volume is now
50; the default stays 100, which is full. A lower volume saved by the last version is
spoken at 50. To make speech quieter, use the phone's own volume keys. The
engine also gets its volume when it loads, before the first sound.

How to test: open the app "Infovox 230 Reborn", find Volume and open it: the lowest choice is 50.
Choose 50, then "Speak a test sentence": it is quieter but clear. Set it back to 100.

### A language the engine does not have is spoken, not refused
When an app asked for a language that Infovox 230 Reborn does not have, the last version refused
the request in a way that gave the asking app no proper answer, so a screen reader
could wait for it in silence. Now the request is spoken with the voice in use. Echo
GPPC already did this.

How to test: with Infovox 230 Reborn as the phone's voice, open a web page in a language it does
not have (for example Japanese or Arabic) and let TalkBack read it. You hear Infovox 230 Reborn read it as well as it
can, and TalkBack keeps speaking afterwards.

### The screen reader is always told when speech fails
Every request now ends with sound or with an error that the asking app is told
about, so that a screen reader can change to another voice. In the last version some
failures ended a request with no answer at all, and a fault in the app's own code
ended the app. Such a fault is now written to the debug log instead.

How to test: nothing to do on purpose. Use the phone with TalkBack for some minutes.
If the voice ever stops, send the debug log (see below): an ERROR line says why.

### A stuck engine is stopped after 10 seconds
If the engine works for 10 seconds on one request without giving any sound, it is
stopped and the screen reader is told, so that the phone is not left silent. This
should never happen; if it does, the debug log has a line that starts with WATCHDOG.

How to test: nothing to do on purpose. If speech ever stops, look for WATCHDOG in the
debug log.

### Speech on the lock screen after a restart
From Android 7, an app's normal storage stays locked after a restart until the phone
is unlocked the first time. The last version kept its settings there, so Android
could not start it on the lock screen, and a screen reader that used it had no voice
there. The engine now keeps its settings in the storage that can be read before the
first unlock. Settings of the last version move there by themselves.

How to test: make Infovox 230 Reborn the preferred engine, turn on TalkBack and restart the
phone. Before you unlock it, TalkBack speaks the lock screen with Infovox 230 Reborn. Then unlock:
your settings are as you left them.

### If the engine cannot load, the app says so
If the engine could not load on a phone, the last version's screen closed with an
error. Now the app opens and says "The engine did not load on this phone", with the
debug log under it, and Android is told that the voice cannot be used.

How to test: nothing to do on a phone where it works. If the app ever shows that
message, send the debug log.

### The settings screen on Android 15
On Android 15 the settings screen began under the status bar, so its top was hidden.
Now it begins below the status bar.

How to test: on Android 15, open the app. With TalkBack, touch the top of the screen
under the status bar: you reach the app's title and its first item.

### A debug log, to find faults on a phone
The app now keeps a log of what the engine does. It is on from the start. It holds:
the phone's make, model and Android version, its processor, the volume of each sound
(accessibility, media, ring and the others), which engine is the phone's voice and
which screen reader is on, the app's settings, why the app ended the last times
(Android 11 and later), how loud a test word came out when the engine started, and one
line for each thing spoken: how many characters, which app asked, language, voice,
rate, pitch, how long until the first sound, how long the sound was, and how it
ended. It never holds the words that were spoken. It takes at most about 512 KB (two
files of 256 KB) and never leaves the phone by itself. The same lines also go to
Android's own log under the tag SpeechEngine.

At the end of the app's screen, under "Debug log": "Keep a debug log" turns it on and
off; "Send the debug log" shares it, with a report of the phone, to an e-mail or chat
app you choose; "Save the debug log to a file" writes it to a text file you choose;
"Clear the debug log" empties it.

How to test: open the app and go to "Debug log" at the end. "Keep a debug log" is
checked. Make Infovox 230 Reborn the phone's voice and use TalkBack for a minute. Back in the app,
choose "Send the debug log" and send it to yourself by e-mail. It starts with a report
of the phone and has a line that starts with "speak #" for each thing said; none of
the words that were spoken are in it. Then try "Save the debug log to a file" and
"Clear the debug log".

### A silent self-test when the engine starts
When the engine starts, it speaks the word "Ready." into nothing (you do not hear it)
and writes into the debug log how long the sound was and how loud. So the log shows
whether the engine makes sound at all on that phone.

How to test: send the debug log. Near its start is a line "self-test with" that ends
with "peak ... dB below full scale" and not with "SILENT".

## 1.0.0 full release, 2026-12-14

### Changed

- The 1.0.0 test release is now a full release, at the owner's word. The files did
  not change: the same installers, NVDA add-on and APK, with the same SHA-256 as
  before.
- The release also holds each of those files under a name without the version
  number (`infovox-230-reborn-sapi5-setup.exe`,
  `infovox-230-reborn-sapi5-setup-xp.exe`, `infovox230Reborn.nvda-addon`,
  `infovox-230-reborn.apk`): the same bytes, also listed in `SHA256SUMS.txt`. The
  README's download links use these names, so they always fetch the newest release.
- The README has a Download section near the top: a direct link for each file and
  what each one is for.

### Not tested

- Still nothing ran on a phone, inside NVDA, or on a real Windows XP, and the
  installers were not run (see 1.0.0 below).

## 1.0.0 Android APK, 2026-12-14 (added to the 1.0.0 release)

### Added

- `infovox-230-reborn-1.0.0.apk`: the Android text-to-speech engine as one APK for
  64-bit ARM (arm64-v8a) and 32-bit ARM (armeabi-v7a), Android 5.0 and later. Built
  from commit 66deda8 with JDK 17, SDK platform 35, build-tools 35.0.0 and NDK
  27.3.13750724. Signed with a test key.
- `android/test/arm_check.sh`: runs the engine on emulated 64-bit and 32-bit ARM
  processors and compares its sound with the PC's. It tests the engine built from
  the sources with the APK's compiler flags, and the very object files that are in
  the APK, linked with Android's own C library.

### Fixed

- Android: on 64-bit ARM the engine never came back from the first sentence. The
  engine reaches its list anchors through pointers of another type, and the compiler
  for ARM reordered those reads and writes. It is now compiled with
  `-fno-strict-aliasing`, for Android and, to be safe, on Windows too (`Makefile`).
  The released Windows programs are not affected: their tests against the original
  DLL pass with and without the option. The APK was built after this fix.

### Tested

- Emulated ARM, 64-bit and 32-bit, built from the sources and from the APK's object
  files: 120 utterances in all 12 languages, each the same as on the PC to the
  sample, in all four programs.
- The APK with the SDK's tools: manifest, signature (schemes 1, 2 and 3), zip
  alignment, both libraries aligned for 16 KB memory pages.
- After the change of the compiler option: the tests against the original DLL
  (184936 checks), the library test (1071349 checks), the driver test (1070
  checks, 32-bit and 64-bit) and the Android desktop test (351 checks): 0 failures.

### Not tested

- The APK has not run on a phone. Not shown: that it installs, that Android lists
  the engine, how it sounds and how fast it is there.

## 1.0.0, 2026-12-14 (release)

First published as a test release; made the full release the same day, with the
same files.

First release of the speech engines built on the C port.

### Added

- `driver/`: a streaming driver (`ivxdrv`) used by all three engines below. Text goes
  in piece by piece; sound and marks come back at once. Stop from any thread,
  silences, volume, a limit on pause length, the 60 stock voices, dictionaries.
- `sapi/`: a SAPI 5 engine for Windows, 32-bit and 64-bit, Windows XP to Windows 11.
  60 voices (12 languages, 5 speakers). Word, sentence and bookmark events, XML tags,
  rate and pitch.
- A voice manager program, installed with the engine: make your own voices with
  pitch, inflection, aspiration, speed and volume, test them, export and import them,
  add them to or remove them from Windows' voice list.
- Two installers made with Inno Setup: one for Windows 7 and later, one for
  Windows XP and Vista. Each holds the 32-bit and the 64-bit engine.
- `nvda/`: an add-on for the NVDA screen reader, NVDA 2025.1 to 2026.3. 12 voices,
  5 speakers as variants, rate, rate boost, pitch, inflection, volume, aspiration,
  pause limit, reading mode, rules version, dictionaries.
- `android/`: the source of an Android text-to-speech engine, with a build script
  for one APK for 64-bit and 32-bit ARM.

### Tested

- Driver: 1070 checks, 32-bit and 64-bit.
- SAPI engine through Windows' own speech interface: 60 voices register, speech and
  events are right, 32-bit and 64-bit audio is the same. First sound 0.3 to 1 ms
  after a call. Stop takes under 1 ms.
- Voice manager: 126 checks of its windows, 32-bit and 64-bit.
- NVDA driver against a model of NVDA's audio player: 263 checks with 64-bit and
  with 32-bit Python. First sound about 0.5 ms after NVDA asks.
- Android code on a desktop Java with the real engine: 351 checks.

### Not tested

- The installers were built, not run: installing needs administrator rights.
- Nothing ran on a real Windows XP. The programs are checked to use only functions
  Windows XP has.
- The NVDA add-on did not run inside NVDA.
- The Android APK was not built yet at this point (it was added later the same
  day: see the section above). Nothing ran on a phone.
