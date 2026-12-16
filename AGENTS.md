# AGENTS.md: Infovox 230 disassembly project

This project reverse-engineers the **Infovox 230** text-to-speech engine (`bin/Ivx230nt.dll`, Telia Promotor AB, 1996–1998). It's a RULSYS-family rule-based formant synthesizer from the KTH (Carlson and Granström) lineage, packaged as a Microsoft SAPI 4 COM engine.

**The goal is a standalone engine**, the `infovox230` library (`include/infovox230.h`) plus `ivxsay`, not a SAPI engine. The SAPI 4 layer is not a target (see the ground rules).

Read **`REFERENCE.md`** first. It has the paper summaries, every confirmed address and table, and a paper-vs-binary cross-reference with confidence tags.

## The owner's notes: read these too

- **`ONEDRIVE_NOT_SYNCED.md`**: the owner's folder `C:\Users\joshk\OneDrive\dev` is a local folder that is never synced to the cloud; OneDrive is disabled on his computers. GitHub is the only copy off the PC.
- **`ANDROID_FIXED_BUGS.md`**: every bug already fixed in the Android voices (volume, missing languages and voices, freezing and hanging, lock screen, build and release). None may come back. This repository holds the master copy, like the shared Android code in `android/`: add each new Android fix there and copy the file to `echogppc-android`, `keynote-gold-c89` and `sbtalker-c89`.
- **`NEXT_PROMPT.md`**: where the work stopped and what comes next.

## Repository layout

| Path | Contents |
|---|---|
| `bin/Ivx230nt.dll` | The DLL being reverse-engineered: the rule interpreter and formant synthesizer inside a SAPI 4 engine wrapper (PE32, MSVC 5, base `0x10000000`) |
| `bin/*.ivx` | Per-language compiled RULSYS files: 6 rule-bytecode modules, phoneme inventory, character tables, lexicon. **Format fully decoded:** see `REFERENCE.md` §5. |
| `ivx22/*.ivx` | Newer language files for all 12 languages (1999–2002, versions up to v4.0, dictionaries up to 251k words), from the Infovox 230 v2.2 installer (`Infovox230v2_2complete.exe`). Same format and opcodes as `bin/`; the port runs them bit-exact against the v1.1 DLL (`REFERENCE.md` §5.8). Use them by path: `ivxsay -l ivx22/amrules.ivx "Hello."`; a release ships them as `lang/v2.2/`. Like `bin/`, don't modify them. |
| `bin/darules.dll` | Danish language library. Exports `norm` at ordinal 1 and is loaded through the `LibraryFile` registry value. |
| `bin/sx32w.dll` | Rainbow Sentinel SuperPro dongle client (`RNBOspro*`). Copy protection only. It's already cracked in this copy and no longer required. |
| `docs/*.pdf` | Research papers. Most are scanned images with no text layer (see "Reading the papers" below). |
| `docs/superpowers/specs/` | Design specs for new work, e.g. `2026-09-28-infovox230-library-api-design.md` (the `infovox230` shared-library API). |
| `include/infovox230.h` | The public API of the `infovox230` library: an opaque `IvxEngine` handle, pull-based streaming (`ivx_feed`/`ivx_read`), events (marks, phonemes, errors, done) and UTF-8 text by default. Spec: `docs/superpowers/specs/2026-09-28-infovox230-library-api-design.md`. |
| `lib/infovox230.c` | The library over `src/`: the input queue, the read loop with the `tp_putc` resend protocol, 441-sample blocks, the UTF-8 → cp1252 conversion, events stamped with exact sample positions, and cancel. Also `ivx_dict_add`/`remove`/`clear`, over `lib/ivxdict.c`'s table and engine user/exception dictionary callbacks, and spans that keep replaced words final. Built as `build/infovox230.dll` (plus `libinfovox230.dll.a` and `infovox230.def`) on Windows, or `build/linux/libinfovox230.so` (with a `libinfovox230.so.0` soname symlink) on Linux. |
| `cli/ivxsay.c` | A client of the `infovox230` library (`build/ivxsay.exe` / `build/linux/ivxsay`): `ivxsay -l bin/swrules.ivx "God morgon."` speaks through the speaker by default (`cli/audio_win.c` waveOut on Windows, `cli/audio_alsa.c` ALSA on Linux) or writes a WAV with `-o out.wav`. Options cover the voice, rate, pitch, FD, sample rate, text mode, frame rate, input encoding (`-e utf8|cp1252`, default UTF-8) and an event trace (`-E`), dictionary files (`-d FILE`: `[!?]word = replacement`, `/…/` phonetic); text can come from a file or stdin. Its WAV output is byte-identical to the DLL's in all 12 languages (`tools/check_ivxsay.py`, run by `make test`) and `-d` must match the text with its replacements made. |
| `editor/` | `ivxedit`, the `.ivx` editor (spec `docs/superpowers/specs/2026-10-03-ivx-editor-design.md`). Steps 1–5 are done. `ivxedit.model.load` reads a file into a model (phonemes, rule modules with phoneme references, tables, character tables, lexicons); `ivxedit.writer.to_bytes`/`save` write it back (byte-identical for all 12 files, phoneme ids relocated, `bin/` and `ivx22/` refused); `ivxedit.checks.check` lists what would stop the engine loading it, plus warnings (a duplicate phoneme name). `load` raises only `IvxFormatError` for a file it cannot read. The GUI (`python editor/ivxedit.pyw [file.ivx]`, PySide6) shows every section and edits all of it but A0, the second lexicon and the unknown bytes (`ivxedit.edits`, with undo, Save, Save As and a Problems panel), with the rules in the notation `A → B / C _ D` (`ivxedit.notation`, grammar in `editor/ivxedit/NOTATION.md`; 15,526 of the 15,564 shipped rules) and the rest in instruction form (`ivxedit.listing`, whose `parse_rule` reads it back); a rule is edited as one line in either form (`edits.read_rule`). Its Speak panel runs `ivxsay` on the model (`ivxedit.speak`) and draws waveform, spectrogram and phoneme strip, with A/B against the file as opened. Tests: `make editor-test`. |
| `tools/` | Static-analysis helpers (see below). `full.asm`, `xref.json`, `ops.txt`, `handlers.txt` and `out/*.lst` are generated outputs, and you can regenerate them. |
| `tools/ghidra/` | Ghidra knowledge base: `ivx_types.h` (generated by `gen_types.py`), `symbols.tsv` (every known address → name/prototype/comment) and `IvxApply.java` (applies both). |
| `ivx_ghidra/` | Ghidra project containing `Ivx230nt.dll`, analysed and labelled. It's in `.gitignore`: to rebuild it, import `bin/Ivx230nt.dll`, run auto-analysis, then run `IvxApply.java`. |
| `src/` | **C port**, one file per original source file, all bit-exact against the DLL except five crash guards, marked `GUARD, not in the DLL`, that change only cases where the DLL crashes or reads or writes outside its buffers (REFERENCE §2.2.2). `synth.c` is the complete synth module. `contwork.c`/`cw*.c` are the rule interpreter (`cw.h`), and `tpelem.c` holds the segment lists. `opsmooth.c`/`opstart.c`/`opbatch.c` are the frame generator (`op.h`). `tpchar.c`/`tpstr.c` are the text side (`tp.h`), plus `ctl_word_end` in `contwork.c`. `ttsctrl.c` is the control interface (`tts.h`: `tts_ctrl` and all its commands, the .ivx swap and bind, the class flags). **All of RULSYS is ported:** `.ivx` file and text to samples runs without the DLL. `ivx.h` includes `tools/ghidra/ivx_types.h`, so the port shares the verified struct layouts; the node-pool code works for 32-bit and 64-bit pointers: on 64-bit the two node structs get padding right after their pointers (`PAD64` in `gen_types.py`), so nodes are 72 bytes, items still end at the node end and `ItemBlk.len` is still the word before `data` (`cw_match_pattern` reads it as an item header when a payload starts a block). `make ARCH=64 test` proves the 64-bit build speaks like the 32-bit one (`tools/check_ivx64.py`). `synth_data.c`, `op_data.c` and `tp_data.c` are generated by `tools/gen_synth_data.py`, `tools/gen_op_data.py` and `tools/gen_tp_data.py`. |
| `tests/` | Differential tests that load the real DLL. `synth_cmp.c` compares the synth port sample for sample. `cw_cmp.c` hooks the DLL's `run_module` and replays every module run through the port. `op_cmp.c` hooks `op_start_utterance` and the tpelem entry points, checks every `op_next_frame` call, and replays each utterance through `opb_*`. `tp_cmp.c` runs DLL and port side by side from `tp_putc` down (text to frames, no hooks) in 12 configurations, comparing the Core, pool, callbacks and frames after every char; a vectored handler and a watchdog abandon a run where the DLL itself crashes or livelocks (small pools). `tts_cmp.c` checks the .ivx swap, every `tts_ctrl` command (a script plus a random command stream, Core and pool compared after each), and the whole pipeline end to end: DLL versus all-port, text to samples, plus a `stops 22050` configuration that fires the engine's stop sequence (`tts_ctrl` reset 1, reset 2, `synt_ctrl 0x0f`) at random points mid-utterance, DLL versus port. `tts_cmp bin wav` writes the port's audio to `build/wav/`, and `tools/check_ivxsay.py` then requires `ivxsay` to produce the same files. All run on real text in all 12 languages. `harness.c`/`.h` hold the shared parts: DLL loading, jmp hooks and trampolines, the language texts, and Core/pool images with typed pointer relocation and comparison. `api_test.c` is the `infovox230` library's own test, with no DLL: the queue and read loop at several block sizes, marks, phonemes, errors, UTF-8/cp1252 encoding, every error code and cancel. It also feeds random bytes, a 3,300-letter word and the Danish quotation-mark REPL case, and speaks with voices 2 and 4 in every language, to cover the crash guards. Its `test_dict_*` tests cover the dictionaries: TEXT/PHONETIC/FALLBACK entries against the replaced input, case rules, finality across buffer compaction, limits, lifetime and random bytes with entries installed. It runs unchanged on Windows and Linux. |
| `Makefile` | `make test` builds and runs all five DLL-differential tests (32-bit), the `infovox230` library, `api_test` and `ivxsay`, then checks `ivxsay` against the audio of the DLL-verified run. `cw_cmp.exe`, `op_cmp.exe`, `tp_cmp.exe` and `tts_cmp.exe` link a `-DCW_COVERAGE -DCW_STEP_LIMIT` build of the port, for opcode/A1-type/branch coverage and a runaway guard. On Linux (`gcc-multilib`, `libasound2-dev:i386`), it builds `build/linux/libinfovox230.so` (plus its `.so.0` soname symlink), `build/linux/api_test` and `build/linux/ivxsay`, and `make test` there runs `api_test` and the `ivxsay` WAV comparison only, since the DLL-differential tests need Windows. |
| `dist/` | Release builds from `make dist` (generated, removed by `make clean`). On Windows it builds `dist/infovox230-<version>-win32/` and a `.zip`; on Linux (or WSL), `dist/infovox230-<version>-linux-i386/` and a `.tar.gz`. The version comes from `IVX_VERSION`. Each release holds the stripped `ivxsay` and library, `lang/v1.12/*.ivx` (the 12 `bin/` files) and `lang/v2.2/*.ivx` (the 12 `ivx22/` files), `sdk/` (the header, plus the import library and `.def` on Windows) and `README.txt` (from `cli/README.dist.txt`). `ivxsay -l` takes an `.ivx` path (no language codes, since there are two versions of each); a relative path not found from the current directory is tried from the executable's folder, so `ivxsay -l lang/v2.2/swrules.ivx` works from any directory in a release. |
| `REFERENCE.md` | Technical findings. Keep it up to date. |

## Ground rules

- **The Ghidra phase has started** (project `ivx_ghidra`, reached through the ghidra-mcp tools). The goal is C code that compiles. **Don't rename things by hand in the GUI only.** Put every name, prototype and struct in `tools/ghidra/symbols.tsv` or `gen_types.py`, then re-run `IvxApply.java`, so the knowledge base stays reproducible. The Python tools (pefile, capstone) still work for quick checks.
- **Toolchain:** 32-bit gcc 14.2 (winlibs) is at `C:\winlibs\mingw32\bin`. It isn't on PATH, so use `export PATH=/c/winlibs/mingw32/bin:$PATH`. `C:\winlibs\mingw64` holds the 64-bit build.
- **Tag every claim** as `[CONFIRMED]`, `[LIKELY]`, `[HYPOTHESIS]` or `[NOT FOUND]`, matching `REFERENCE.md`. Don't promote a hypothesis to confirmed without citing the address or data that proves it.
- **Distinguish VA from file offset.** `strings -t x` and `xxd` print *file offsets*. Code and xrefs use *VAs*. Section map:

  | Section | VA | File offset (raw) |
  |---|---|---|
  | `.text` | 0x10001000 | 0x400 |
  | `.rdata` | 0x10040000 | 0x3ee00 |
  | `.data` | 0x10044000 | 0x42a00 |
  | `.rsrc` | 0x10054000 | 0x4f800 |

  So a VA in `.data` is `file offset − 0x42a00 + 0x10044000`.
- **SAPI is a non-goal.** The COM/SAPI layer (`0x10001000–0x10012xxx`: `CEngine`, `CAudioDev`, `CEnumFactory`, the registry and audio-device code) is not ported. Read it only where it shows how the engine drives RULSYS (as it did for the `tp_putc` resend protocol, the stop sequence and the bookmark serials); otherwise label it and skip it, like the licensing code.
- **Licensing and copy protection** (Sentinel dongle, Crypkey, `IVX230.LIC`, `DEVELOP` / `NTHDEMO` / `STHDEMO`) has already been cracked in this copy so it runs on modern systems. It isn't relevant to the speech work, so just label that code and skip it.
- Don't modify anything in `bin/` or the papers in `docs/`. Our own design documents go in `docs/superpowers/specs/` (`YYYY-MM-DD-<topic>-design.md`).

## Tools (`tools/`)

Run them from `tools/`. They use Python 3.13 with `pefile` and `capstone`.

```bash
python ivxdis.py full.asm xref.json
```

This linearly disassembles `.text` into `full.asm`, annotated with imports and inline string literals, and writes `xref.json` (call-target counts and immediate-operand xrefs). Regenerate it after changing the script.

```bash
python xr.py 0x100490d0 0x10049500
```

This lists the code addresses that reference any VA in the given range.

```bash
python rng.py 100245e0 10024940
```

This prints the disassembly between two VAs (hex without `0x`), skipping nop/int3 padding.

```bash
python ops.py > ops.txt
```

This emulates the rule-interpreter dispatch in `cw_step` (`0x10020240`) and prints `opcode → handler` for every opcode 0x00–0x1FC.

```bash
python ivx.py ../bin/swrules.ivx
```

This prints the `.ivx` directory and every phoneme/symbol record with its parameter and variable items.

```bash
python ivxdasm.py
```

With no arguments, this validates the opcode operand-size table. Every rule in every `.ivx` file must decode to exactly its length prefix; currently 15,564/15,564 do. Re-run it after touching `SZ`/`opsize`.

```bash
python ivxdasm.py ../bin/gerules.ivx 12
```

This prints a readable listing of the rule modules (section numbers 9, 10, 12, 5, 6, 11 = M0–M5; default = all), with phoneme names, feature masks, parameter@time specs and fixed-point factors. Saved listings are in `tools/out/`.

```bash
python failing.py ../bin/xx.ivx <sec> [n]
```

This shows rules that don't decode cleanly, with a raw word dump. Use it when extending the opcode table.

Ghidra knowledge base (`tools/ghidra/`):

```bash
python gen_types.py
gcc -std=c11 -fsyntax-only ivx_types_check.c
```

The first command regenerates `ivx_types.h` and `ivx_types_check.c` from the offset tables in `gen_types.py`. It fails on any overlap or size overflow. The second runs with 32-bit gcc and asserts every field offset.

To apply everything to Ghidra, copy `IvxApply.java` to `%USERPROFILE%\ghidra_scripts\` and run it with ghidra-mcp `run_ghidra_script` (script_name `IvxApply.java`, program `Ivx230nt.dll`). It is idempotent and prints `errors: 0` on success. Save the program afterwards.

- **`IvxApply.java` kinds:** `func`, `data` and `label`. There is also `nofunc`, which deletes a bogus function (for example a switch case that analysis split off) and re-absorbs its code into the parent function.
- **`IvxExport.java <out.c> [tag…]`** writes the decompiled C of every function with the given tags (default `RULSYS`), for example `src_opsmooth`. It's useful for bulk reading and as the starting point for the C port.

C port (repo root, with 32-bit gcc on PATH):

```bash
make test
```

This builds `src/*.c`, the five DLL-differential tests in `tests/`, the `infovox230` library, `api_test` and `ivxsay`. It runs the five tests against `bin/Ivx230nt.dll` and `api_test` against the library, and each must print `0 failures`. Then `tools/check_ivxsay.py` requires `ivxsay` to reproduce the DLL-verified audio in all 12 languages. `python tools/gen_synth_data.py`, `gen_op_data.py` and `gen_tp_data.py` regenerate `src/synth_data.c`, `src/op_data.c` and `src/tp_data.c`, and `make` runs them automatically when the DLL or the script is newer.

- **Hooking in tests:** to test a function that runs inside the DLL pipeline, patch a `jmp` to a hook into the loaded DLL (`patch_jump`). Keep a `trampoline(va, n)` to call the original, where n covers whole prologue instructions without relative operands.
- **Comparing state:** the hook copies the Core and pool with `image_take`, runs the original and the port, and compares them with `compare_core_pool`.
- **Nesting:** hooks nest, so guard them with a depth counter. Keep `-msse2 -mfpmath=sse`, because the table builders are only bit-exact with double (not x87 extended) math.

Known limitations:

- Linear sweep can misalign in data islands such as switch tables inside `.text`.
- Functions are found from call targets or `push ebp; mov ebp,esp`. The optimised (non-synth) code often has no frame pointer, so walk back to nop/int3 padding to find function starts.

## Editor (`editor/`)

```bash
python -m unittest discover -s editor/tests -t editor -v
```

This runs the editor's tests. `make editor-test` builds `ivxsay` first and runs them too, so the relocation and Speak tests are not skipped; `make test` includes it. The model, writer, checks and edits use the Python 3.13 standard library only. The GUI needs PySide6 and numpy (`pip install -r editor/requirements.txt`); its tests run offscreen and skip when PySide6 is missing.

```bash
python editor/ivxedit.pyw bin/swrules.ivx
```

This starts the editor (View ▸ Instruction form shows every rule in instruction form). In a rules view, Enter, F2 or a double-click edits the current rule as one line, in notation or instruction form; Insert adds a rule after it, Ctrl+D copies it, Delete removes it and Alt+Up/Alt+Down move it. Edit ▸ Undo and Redo cover every edit; File ▸ Save never writes into `bin/` or `ivx22/` and asks for another path instead. Speak looks for `build/ivxsay.exe` (or `build/linux/ivxsay`), or the file set with File ▸ ivxsay…. For offscreen screenshots, set `QT_QPA_PLATFORM=offscreen` and `QT_QPA_FONTDIR=C:/Windows/Fonts`.

## Reading the papers

Only `barbe89_eurospeech.pdf` has a usable text layer. Everything else is scanned.

- `pdftoppm` and `tesseract` are not installed. Render pages with `pypdfium2` (installed) to PNG and read the images:

  ```python
  import pypdfium2 as p
  d=p.PdfDocument(f); d[i].render(scale=1600/max(d[i].get_width(),d[i].get_height()), grayscale=True).to_pil().save(out)
  ```

- The paper facts that matter are already summarised in `REFERENCE.md` §1 and §4. Re-read the originals only to check a specific number.

## Architecture in one screen

```
SAPI4 COM (CEngine, CAudioDev, CEnumFactory)          0x10001000–0x10012xxx (C++)  [not a target]
  └─ tts_ctrl(h,cmd,arg)  0x10019f50  → table 0x10048460   [ttsctrl.c]
       ├─ text processing  tp*.c  (7-bit RULSYS transliteration tables at file 0x47000)
       ├─ .ivx load: CLangResource::Load 0x10016490 → tts_ctrl 0x21 (byte-swap, 0x1001a8f0) → cmd 3 (bind, 0x1001ab40)
       ├─ rule interpreter cw_run 0x100201b0 / cw_step 0x10020240   [contwork.c, cw*.c]
       │     run_module(core,i) 0x1001fe90: M0..M5 = H[9],H[10],H[12],H[5],H[6],H[11] of the .ivx
       │     optional LibraryFile function (darules.dll!norm) as the exception dictionary (tts_ctrl 0x15)
       ├─ output params    op*.c  (frame building / smoothing → synth)
       └─ synt_ctrl(h,cmd,arg) 0x10022cc5   formant synth 0x10022cb0–0x100250f0
             frame update 0x10023846, sample loops 0x100245e0 / 0x10024940 (fs=16000)
             tables built 0x10024ca0..0x10024fe5; freq index table 0x100490d0
```

## Established facts to build on

These are confirmed. Details are in `REFERENCE.md` §3 (synth) and §5 (`.ivx`).

- The synth has 21 parameters in this order: `F1 B1 F2 B2 F3 B3 F4 B4 FH K1 C1 K2 C2 FN BN AK AC AH AN A0 F0`. The rules' full phonetic vector adds `DR ST FS CS FD` in front.
- Frequency parameters are **quarter-tone indices**, `F = 200·2^((k−3)/24)` Hz with k = 0…127. Bandwidths are **additive ΔB indices** into a 32-entry table over the default `B(F)=√((F/20)²+50²)`. Amplitudes are **dB, 0…31**, with 31 = 0 dB.
- The source is an **impulse per pitch period** plus a 16-bit LFSR noise source. The output passes a **200 Hz one-pole low-pass**. This is the OVE III design, not GLOVE and not LF.
- Default speed (150 wpm) is **100 frames/s, or 10 ms frames**. The engine's speed setting changes the synth frame rate (`IVX_FRAME_RATE` in the library; the rules' "rate", `tts_ctrl` 9, is a voice parameter, not speed).
- There's no floating-point prosody code anywhere. **Prosody is rule bytecode in the `.ivx` files.** KIM is confirmed in `gerules.ivx` M2 (6 % downstep, 95 Hz floor, ×1.08 close-vowel summit, 130 Hz start). Swedish uses Hz target points too, not Fujisaki.
- `.ivx` files are big-endian. The body directory is `H[0..15]`, and phoneme ids are record offsets from `H[8]`. The rule bytecode is a pattern-match/rewrite machine (`RULE len … NEXT #rule`) with a small accumulator arithmetic unit. See `REFERENCE.md` §5.

## Suggested next steps (priority order)

**Ghidra/C-port track (current):**

1. ~~Type the remaining RULSYS code.~~ **Done:** tp/op/opbatch are fully named and typed, with `Core`, `Track` and `OpBatch` in `ivx_types.h`. Still open: the `cw_st_*` and `cw_ptest_*` internals (the time-spec and parameter-test formats), and a few unknown Core bytes (`f6d9`, `f6de`, …).
2. **Port to C per source file** (by `src_*` tag). The method:
   1. Export with `IvxExport.java`.
   2. Check any doubtful code against the disassembly (`tools/rng.py`).
   3. Write the port in `src/<file>.c` with the original address above each function.
   4. Add a differential test in `tests/` that calls the DLL's function by VA (`base + va − 0x10000000`) and compares the output and the struct state.

   - ~~`synth`~~ **done:** `src/synth.c`, bit-exact (REFERENCE §3.7).
   - ~~`cw*`~~ **done:** `src/contwork.c` and `src/cw*.c`, bit-exact on 1,765 module runs in 12 languages, including out-of-nodes runs (REFERENCE §5.6.1).
   - ~~`tpelem`, `op*`~~ **done:** `src/tpelem.c` (all 14 functions), `src/opsmooth.c`, `src/opstart.c` and `src/opbatch.c`. They are bit-exact on every frame in 12 languages, including out_mode 1, voice changes, opbatch replays and out-of-nodes runs (REFERENCE §5.3.1).
   - ~~`tpchar`, `tpstr`, `ctl_word_end`~~ **done:** `src/tpchar.c`, `src/tpstr.c`, `ctl_word_end` in `src/contwork.c`, and `tp_xlat_char`/`tp_char_class` in `src/ttsctrl.c`. They are bit-exact from `tp_putc` to the frames on 208k chars in 12 languages and 12 configurations (REFERENCE §5.5.1).
   - ~~`ttsctrl`~~ **done:** `src/ttsctrl.c` (`tts_ctrl`, all 34 commands, the .ivx swap, `ivx_bind`, the class flags). The .ivx swap is byte-identical, 54k commands are compared on the whole Core, and **17.4 M samples are identical from text to audio**, DLL versus all-port, in 12 languages and 3 configurations (REFERENCE §2.2.1) — **20.8 M** samples across all 4 configurations once the stop-sequence check is included (REFERENCE §2.2.2).
   - ~~**The engine driver**~~ **done:** the `infovox230` library (`include/infovox230.h`, `lib/infovox230.c`) drives RULSYS in place of the SAPI engine: create, bind, the `tp_putc` resend protocol, synth pulls, events and cancel. It is proven bit-exact against the DLL, including its stop sequence, and identical on Windows and Linux (REFERENCE §2.2.2).
   - ~~**Input that crashes the engine**~~ **done:** five guards (`dur_point`, the text buffer end and the text compaction in `tp_putc`, the REPL count in `cw_op_REPL`, the synth's table indices in `synt_set_resonator` and the `amp_db` lookups), each changing only cases where the DLL crashes, livelocks, writes past a buffer or reads outside its tables. The last one: voices 2 and 4 drive K1/K2 to −6 in 9 languages, a read before `res_b`/`res_c` that can fault in the port and is heap history in the DLL, in frames where it never reaches the audio. `api_test`'s `test_robust` covers each one; fuzzing (random bytes, phonetic input, all text modes) found nothing further, and `api_test` under AddressSanitizer/UBSan (WSL) is clean (REFERENCE §2.2.2).
   - **Open library features** (engine features that SAPI merely fed; none needs SAPI):
     - ~~**User and exception dictionaries**~~ **done:** `ivx_dict_add`/`ivx_dict_remove`/`ivx_dict_clear` (API 1.1, `lib/infovox230.c` over `lib/ivxdict.c`, spec `docs/superpowers/specs/2026-09-29-infovox230-dictionaries-design.md`) and `ivxsay -d` (REFERENCE §2.2.2).
   - **Optional:**
     - speed in words per minute: the engine's lookup `wpm_rate_table` (`0x100453d8`, REFERENCE §3.5) as a convenience over `IVX_FRAME_RATE`;
     - volume: scaling the samples (a caller can do it too);
     - the engine's start-up flag `feae` = 1 (`0x10010703`): check whether it changes the audio before copying it; the library and the tests leave it 0.
   - **Done (2026-12-14):** the node pool works with 64-bit pointers (`make ARCH=64`); the 64-bit build is byte-identical to the 32-bit one in `tools/check_ivx64.py`.
   - **Not planned:**
     - the SAPI COM layer;
     - `darules.dll!norm`, the Danish `LibraryFile` text normaliser that the SAPI engine installs as the exception dictionary (cmd 0x15 [LIKELY]). It's a companion file to `darules.ivx`, not part of the engine. The library runs Danish without it, and a caller can add its own respellings with `IVX_DICT_FALLBACK` entries, which go through the same `cb_excdict` path.
   - For a module that runs inside the pipeline, hook its entry with `patch_jump` and call the original through a `trampoline` (`tests/harness.c`). `tests/op_cmp.c` shows the pattern. Copy the state with typed pointer relocation (`image_take`), because item data can look like pool addresses.
   - The DLL loads cleanly with `LoadLibraryA` from a 32-bit test exe, so internal functions can be called directly.
3. **Build a 32-bit test harness.** It loads the real DLL, calls `tts_ctrl`/`synt_ctrl` directly, and dumps frames and samples, so every re-implemented module can be compared against the original.

**Rule-data track:**

1. **Name the modules and variables.**
   - Map M0–M5 onto the RULSYS stages (DIG/GRAF/FON…) by reading the listings in `tools/out/`.
   - Name the recurring variables (`va2`–`vc4`: accent/peak counters, stress, rate, etc.).
   - The source rule numbers (`NEXT #n`) group rules into source blocks.
2. **Finish the KIM mapping in `gerules.ivx` M2.**
   - Find the 18 % peak-to-base drop, the +15 Hz after voiceless obstruents, the 150/100/30 ms offsets, and the pause lengths.
   - ~~Decode the time spec (`@hhll`)~~ **done:** it is the LD/ST index word (REFERENCE §5.6): the high byte is 2 × the payload-word index (negative = from the end), and 0x80 selects the high byte.
3. ~~**Decode the pattern "parameter test" sub-format**~~ **done** (REFERENCE §5.6): `{id:8, 0x80 last word, 0x40 signed high byte, op:6}`, where ops capture into R/V or compare with the next word. The LD/ST index word and the item format are decoded too.
4. **Frame generator.** Done (REFERENCE §5.3):
   - the A1 type codes
   - the cosine/linear/approach handlers (F0 is cosine-interpolated)
   - `op_out_freq = A3 + v/4 + voice`

   - ~~the item time codes~~ **done:** a point is `{time:s8, value:u8}`, where time is a signed frame offset from the segment start. Negative times start the movement inside the previous segment (REFERENCE §5.4, §5.3.1).

   The module roles in step 1 are now traced in code (REFERENCE §5.5).
5. **Resolve the open synth questions:**
   - ~~F0 units~~ **resolved:** the synth fires impulses every `(fs/F0)/2` samples, so the pitch is 2 × the frame value, and `op_t0b_cosine` halves the rule value. The rules are in Hz [LIKELY] (REFERENCE §3.3).
   - mode 1 and the MBROLA/diphone path (`GetDiphoneResource`, around 0x10016fe3)
   - the `Aspiration` / `Dynamic` / `FormantNo` knobs
6. Once 1–4 are done, a Python re-implementation (rule interpreter, frame generator and synth) could be driven from the `.ivx` files and checked against the real DLL output.

## Conventions for new findings

- Add each new fact to the right section of `REFERENCE.md` with its VA and confidence tag. Update the §6 cross-reference table when a paper claim changes status.
- Name functions `module_verb` after the RULSYS source file they probably come from (`cw_step`, `synt_frame_update`, `op_smooth_…`), and keep one address→name table in `REFERENCE.md` §2.2.
