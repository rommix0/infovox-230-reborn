# ivxdrv: the streaming driver

`ivxdrv.h` and `ivxdrv.c` put one small interface on top of the `infovox230` library.
The SAPI 5 engine, the NVDA add-on and the Android voice all use it unchanged.

What it adds to the library:

- Text, settings, marks and silences go in piece by piece. Audio and marks come back
  through one callback, in the order they are heard, as soon as the engine has them.
- A stop flag that any thread may set (`ivd_abort`), and that the callback may raise by
  returning nonzero.
- Volume, removal of the silence the engine puts before an utterance (about 100 ms),
  and a limit on the silence it leaves after the last word (about 1 second in English;
  the driver keeps 60 ms unless told otherwise). This is what makes the voice answer fast.
- A limit on the pauses inside the speech (`IVD_CFG_MAX_PAUSE_MS`). The engine leaves
  about 900 ms between two sentences; with a limit of 200 the same text is heard with
  200 ms pauses, and no sound is lost. Off unless asked for. A silence that the caller
  asks for (`ivd_silence`) comes on top of the engine's own pause; the limit holds for
  the engine's part.
- The voice settings under the names of the original Infovox voice dialog (speaker,
  pitch, intonation, aspiration) plus speed, and the table of the 60 stock voices
  (12 languages, 5 speakers) with the values of the original installer.
- UTF-8 text input, converted to what the engine reads.
- A loader for dictionary files (the format of `ivxsay -d`).

## Build

With the winlibs GCC on `PATH` (32-bit shown; add `ARCH=64` for 64-bit):

```
mingw32-make drv
```

```
mingw32-make drv-test
```

`drv` builds `build/libivxdrv.a` (for linking into another module) and
`build/ivxdrv.dll` (for Python ctypes). `drv-test` runs `tests/drv_test.c`: for every
language of both language sets it checks that the driver with trimming off gives the
library's audio sample for sample, that the trimmed audio is the same audio without
the silent ends, and it checks marks, silences, pieces, stop, volume, speed, sample
rate, spelling mode, text outside ASCII and the dictionary loader.

The Windows builds are made to run on Windows XP and later: no extra DLLs, subsystem
version 5.1 (32-bit) and 5.2 (64-bit). The 32-bit build needs a processor with SSE2.
