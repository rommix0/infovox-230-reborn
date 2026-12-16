# Infovox 230 Reborn for SAPI 5

A SAPI 5 text-to-speech engine for Windows, a voice manager and an installer.

- 32-bit and 64-bit, for Windows XP (SP2) to Windows 11. Built with MinGW-w64 against
  the system's own C runtime (msvcrt.dll); no other files are needed.
- 60 voices: 12 languages, each with the speakers Male, Female, Giant, Child and Zombie. Both versions of the language rules (2.2 and 1.12). Pronunciation dictionaries.
- Word, sentence and bookmark events, SAPI XML (rate, pitch, volume, silence, spell),
  sentence skip, stop within a millisecond.
- The code under `sapi/` is derived from the BstSpeech-sapi template and is licensed
  GPL-3.0-or-later (`COPYING`).

## Files

| File | What it is |
| --- | --- |
| `engine.conf` | names, version and ids of this engine |
| `build.sh` | builds everything for 32-bit and 64-bit |
| `src/ttscore.*`, `src/voices.cpp` | the SAPI engine, shared by both engines |
| `src/engine_ivx.cpp` | this engine: voices, settings, the calls of the driver |
| `manager/` | the voice manager |
| `installer/` | the Inno Setup script, the user's read-me, the build script |
| `tools/sapi_probe.cpp` | speaks through SAPI and prints events and timing; registers for tests |
| `tools/manager_test.py` | drives the voice manager's windows and checks what it does |
| `tools/check_imports.py` | checks that a program uses only functions Windows XP has |

The shared files are the same in both engines' repositories; edit them in
`infovox-230-reborn`.

## Build

With the winlibs MSVCRT builds of MinGW-w64 in `C:\winlibs\mingw32` and `mingw64`
(or `CC32`, `CC64` set), from a Git Bash:

```
mingw32-make drv            # with the 32-bit gcc first in PATH
mingw32-make ARCH=64 drv    # with the 64-bit gcc first in PATH
sh sapi/build.sh
sh sapi/installer/build_installer.sh
```

The results are in `sapi/build/x86`, `sapi/build/x64` and `sapi/installer/out`. The
installer script makes two editions from one script: with Inno Setup 6 for Windows 7
and later, and with Inno Setup 5.6.1 (`ISCC5`) for Windows XP and Vista, because an
Inno Setup 6 installer does not start on XP. It also writes `SHA256SUMS.txt`.

## What the installer does

It needs administrator rights. It copies the 32-bit engine, on 64-bit Windows also
the 64-bit engine, the voice manager, the language files and a read-me, registers the engines
(`regsvr32`), and adds Start menu entries. Removing it unregisters the engines and
deletes the voices from Windows' list.

## Voices and the voice manager

Windows lists only voices stored for the whole computer, so the voices the installer
registers are there for every user and every program. The voice manager makes
further voices with your own settings. They are kept in your user profile; "Add to
voice list" copies one to Windows' list, which asks for administrator rights once.

## Test

```
sapi/build/x64/sapi_probe.exe regtest sapi/build/x64/InfovoxSapi.dll
sapi/build/x64/sapi_probe.exe speak -fake IvxReborn_en-US_Male -text "Hello world." -events
sapi/build/x64/sapi_probe.exe regtest-clean sapi/build/x64/InfovoxSapi.dll
python sapi/tools/manager_test.py sapi/build/x64/InfovoxVoiceManager.exe
```

`regtest` runs the engine's real registration with the computer-wide part of the
registry redirected to a test key, so it needs no administrator rights and leaves
nothing behind after `regtest-clean`. `speak` goes through Windows' own speech
interface. The manager test makes, changes, exports, imports and deletes a voice.

Not covered by these tests: running the installer, the administrator step of the
voice manager, and a real Windows XP.
