![](ifvx.jpg)

# Telia Promotor's Infovox 230 (REBORN)

**Full disclosure**. This software is proprietary abandonware, and Acapela Group (and the defunct Telia Promotor) haven't sold this particular product and licenses for it for more than 20 years. Do with what you will with this decompiled code.

A reverse-engineered, standalone C port of the **Infovox 230** text-to-speech engine
(Telia Promotor AB, 1996–1998): the KTH RULSYS rule interpreter and OVE III-style
formant synthesizer, extracted from the SAPI 4 engine `bin/Ivx230nt.dll`.

The port is bit-exact against the original DLL, from text to audio samples, in all
12 languages. It needs neither SAPI nor the DLL at runtime.

## Download

Ready-made files for Windows, NVDA and Android are on the
[page of the newest release](https://github.com/joshknnd1982/infovox-230-reborn/releases/latest). Direct links to its files:

- [Windows 7 to 11: SAPI 5 voices with the voice manager](https://github.com/joshknnd1982/infovox-230-reborn/releases/latest/download/infovox-230-reborn-sapi5-setup.exe),
  60 voices in 12 languages, for 32-bit and 64-bit programs. Windows asks for
  administrator rights.
- [Windows XP and Vista: the same SAPI 5 voices](https://github.com/joshknnd1982/infovox-230-reborn/releases/latest/download/infovox-230-reborn-sapi5-setup-xp.exe).
- [NVDA add-on](https://github.com/joshknnd1982/infovox-230-reborn/releases/latest/download/infovox230Reborn.nvda-addon), for NVDA 2025.1 and
  later. Open the file while NVDA runs.
- [Android app (APK)](https://github.com/joshknnd1982/infovox-230-reborn/releases/latest/download/infovox-230-reborn.apk): a voice for the
  whole phone, Android 5.0 and later, 64-bit and 32-bit ARM phones, also on the lock
  screen after a restart. Versions before 1.0.3 were silent on every phone (their
  language files could not be found); 1.0.3 fixes that but has not been tried on a
  phone yet. Please say what happens in an
  [issue](https://github.com/joshknnd1982/infovox-230-reborn/issues).

What changed in each version: [CHANGELOG.md](CHANGELOG.md).
Every version: [all releases](https://github.com/joshknnd1982/infovox-230-reborn/releases).

More speech engines by the same maker:

- [Keynote Gold](https://github.com/joshknnd1982/keynote-gold-c89/releases/latest):
  the Keynote GOLD Multimedia synthesizer, 6 languages, for Windows, NVDA and Android.
- [Echo GPPC for Windows](https://github.com/joshknnd1982/echogppc-sapi5/releases/latest):
  the Echo speech synthesizer of the Apple II as a SAPI 5 voice.
- [Echo GPPC for Android](https://github.com/joshknnd1982/echogppc-android/releases/latest):
  the Echo as an Android voice, and TTS Tester, an app to try any Android voice.

## Build

Requires 32-bit gcc (MinGW on Windows; `gcc-multilib` and `libasound2-dev:i386` on Linux).
The reference build is 32-bit, like the DLL. A 64-bit build works too and speaks
identically: `make ARCH=64` (output in `build64/`), and `make ARCH=64 test` compares it
with the 32-bit build byte for byte over every language file.

```bash
make          # build/infovox230.dll + build/ivxsay.exe  (build/linux/... on Linux)
make test     # differential tests against the DLL (Windows), api_test, ivxsay WAV check
make dist     # release archive in dist/
```

## Usage

```bash
ivxsay -l bin/swrules.ivx "God morgon."              # speak through the speaker
ivxsay -l ivx22/gerules.ivx -o hallo.wav "Hallo."    # write a WAV file
echo "Hello." | ivxsay -l ivx22/blrules.ivx          # read from stdin
```

`-l` takes the path of a language file: `bin/` has the 12 earlier ones, `ivx22/` the
12 from the v2.2 release (a release build has them in `lang/v1.12/` and `lang/v2.2/`).
A relative path is tried from the current directory, then from `ivxsay`'s folder.
Languages: `sw` `no` `da` `fi` `ic` `ge` `du` `fr` `it` `sp` `bl` (British English)
`am` (American English), as `<code>rules.ivx`. Run `ivxsay` with no arguments for all
options.

The library API (`include/infovox230.h`) is a pull-based stream: create an engine,
`ivx_feed` UTF-8 text, `ivx_read` samples and events (marks, phonemes, done), with
user dictionaries via `ivx_dict_add`.

## Speech engines

Three engines are built on the port. All use the streaming driver in `driver/`.

- **Windows (SAPI 5)**: `sapi/`. 60 voices for every program that uses Windows'
  speech interface, 32-bit and 64-bit, Windows XP to Windows 11, with a voice manager
  and an installer. See [`sapi/README.md`](sapi/README.md).
- **NVDA**: `nvda/`. An add-on for the NVDA screen reader, NVDA 2025.1 to 2026.3.
  See [`nvda/README.md`](nvda/README.md).
- **Android**: `android/`. A text-to-speech engine that Android can use as the
  phone's voice. The APK is in the release; it has not run on a phone yet. See
  [`android/README.md`](android/README.md).

Installers, the add-on and the APK are on the [Releases page](https://github.com/joshknnd1982/infovox-230-reborn/releases/latest) (see
"Download" above). Changes are listed in [`CHANGELOG.md`](CHANGELOG.md).

## Layout

| Path               | Contents                                                              |
| ------------------ | --------------------------------------------------------------------- |
| `src/`             | The RULSYS port, one file per original source file                    |
| `lib/`, `include/` | The `infovox230` library and its public header                        |
| `cli/`             | `ivxsay`                                                              |
| `driver/`          | The streaming driver the speech engines use                           |
| `sapi/`            | SAPI 5 engine, voice manager and installer for Windows                |
| `nvda/`            | Add-on for the NVDA screen reader                                     |
| `android/`         | Android text-to-speech engine                                         |
| `ivx22/`           | The `.ivx` language files of the v2.2 release                         |
| `tests/`           | Differential tests against the real DLL, plus the library's own tests |
| `tools/`           | Disassembly, `.ivx` decoding and Ghidra helpers                       |
| `bin/`             | The original DLL and the `.ivx` language files                        |
| `docs/`            | Research papers and design specs                                      |

See [`REFERENCE.md`](REFERENCE.md) for the technical findings (synth, `.ivx` format,
rule bytecode) and [`AGENTS.md`](AGENTS.md) for the working conventions.
