# Audit of the Android app

## Android audit of 2026-12-14 (evening): a friend lost speech

A friend installed the Android engines on a phone with Android 13 and lost all speech
with his screen reader. The four Android engines (Echo GPPC, Infovox 230 Reborn,
Keynote Gold, SBTalker) were audited again for anything that can leave a screen
reader silent. The engines share most of their Android code: Infovox, Keynote and
SBTalker the same Java files (`infovox-230-reborn/android` is the master copy), Echo
its own files built the same way.

Checked on the PC and found sound:

- Loudness at the default settings, measured on a test sentence: Echo peak 0 dB below
  full scale, Keynote 0.8 dB, SBTalker 2.0 dB, Infovox 2.5 dB. None is quiet. So the
  volume alone does not explain the friend's silence, unless a setting was lowered.
- Sample rates (Echo and Infovox 22,050 Hz, Keynote 11,025 Hz, SBTalker 8,475 Hz) are
  all rates Android's audio accepts.
- A stop never sticks: every driver clears its stop flag at the start of a request.
- The largest stack frame of the native code is about 4.4 KB.
- Both ARM kinds, 16 KB pages, Android 5.0 to 15, the same signing key in every
  release, no permissions.

Faults found, all fixed in this version:

1. The volume could be set to 0 (Infovox, Keynote, SBTalker), and 0 is silent. Echo's
   lowest settings were 24 dB (Textalker volume 0) plus 20 dB (Loudness 10) below
   normal, next to silence on a phone's speaker. SBTalker's engine volume steps 0 to 2
   are up to 15 dB below normal. Now: volume at least 50 (Echo: Textalker volume at
   least 10, Loudness at least 50), SBTalker steps 3 to 9; a lower stored value is
   held at the lowest allowed. The volume is set when the engine loads.
2. A request in a language the engine lacks was refused before it started (Infovox,
   Keynote, SBTalker). Android then gets no "done" and no "error" for it. Now it is
   spoken with the voice in use, as Echo already did.
3. A fault in the Java code during a request (any exception) ended the app, and some
   failures ended a request without telling the asking app. Now every request ends
   with sound or with `start` then `error`, which a screen reader needs to change to
   another engine.
4. Nothing stopped an engine that hung. Now a watchdog stops a request that gives no
   sound for 10 seconds (time while Android holds the sound does not count).
5. Infovox, Keynote and SBTalker could not start before the first unlock after a
   restart (their settings were in credential-protected storage, and the service was
   not marked direct-boot aware), so the lock screen had no speech. Now they are, as
   Echo already was; old settings are moved once.
6. If the engine could not load, the settings screen and Android's voice check
   crashed. Now the screen says so and Android is told the voice cannot be used.
7. On Android 15 the settings screen went under the status bar (edge to edge). Now it
   opts out.
8. There was no log. Now there is a debug log on the phone (never the spoken words),
   with a report of the phone and a silent self-test at start; see the Android README.

What could still silence a screen reader and is not in the engine: the accessibility
volume of Android (TalkBack speaks on it) turned down, the phone stopping the app to
save battery, or the screen reader keeping an engine that failed instead of changing
to another. The debug log's report now shows the accessibility volume, the default
engine and the screen reader, and the last reasons the app ended.
