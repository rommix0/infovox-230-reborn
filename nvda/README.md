# Infovox 230 Reborn add-on for NVDA

A synthesizer driver for the NVDA screen reader. It talks to the engine through the
streaming driver (`driver/ivxdrv.h`) and plays through NVDA's own audio player.

- NVDA 2025.1 and later (32-bit Python 3.11) and NVDA 2026 (64-bit Python 3.13).
  Written against the source of NVDA 2026.3.2.
- 12 voices (the languages), 5 variants (the speakers), rate, rate boost, pitch,
  inflection, volume, aspiration, longest pause between sentences, text mode, language
  rules version, pronunciation dictionaries.
- Index marks, character mode, breaks, pitch, rate and volume commands, automatic
  language switching.

## Files

| File | What it is |
| --- | --- |
| `addon/manifest.ini` | name, version, NVDA versions |
| `addon/synthDrivers/infovox230/__init__.py` | the driver: settings and engine calls |
| `addon/synthDrivers/infovox230/_stream.py` | speaking thread, player, indexes, cancel |
| `addon/doc/en/readme.html` | the user's guide |
| `build_addon.sh` | builds the engine library and packs the add-on |
| `test/test_driver.py` | the test |
| `test/fakenvda/` | stand-ins for NVDA's modules |

`_stream.py` and `test/fakenvda/` are the same in the Keynote Gold add-on
(`keynote-gold-c89`). Edit them here.

## Build

With the winlibs MinGW-w64 compilers in `C:\winlibs`:

```
sh nvda/build_addon.sh
```

It builds `ivxdrv.dll` for 32-bit and 64-bit, copies the language files next to the
driver, checks that the libraries only use functions Windows XP has, and writes
`nvda/infovox230Reborn-<version>.nvda-addon`.

## Test

```
python nvda/test/test_driver.py
```

The test loads the real driver and the real engine. NVDA itself is replaced by small
stand-ins; the audio player among them follows NVDA's player (`wasapi.cpp`) in the
points that matter for timing: when a done-callback fires, what `stop` throws away,
how `feed` blocks. It checks that the audio that reaches the player equals the
engine's own byte for byte, that indexes are reported at the engine's mark positions,
that no audio of cancelled speech reaches the player, and every setting and command.
Run it with a 64-bit and a 32-bit Python to test both libraries.

It does not run inside NVDA. That has to be tried by hand: install the add-on, choose
the synthesizer, read a document with say all, and interrupt it.

## How it answers fast

- The language file of the selected voice is loaded when NVDA sets the voice, not at
  the first word.
- NVDA's thread only queues the text. A second thread runs the engine.
- Audio goes to the player the moment the engine has it. The first block is there
  about 1 ms after `speak`.
- `cancel` raises the engine's stop flag and empties the player. The engine stops at
  its next block of 20 ms. New speech starts about 1 ms later.
- The engine's own silence before the first word (100 ms) and after the last (1 second)
  is cut by the driver.
