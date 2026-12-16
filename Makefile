# C port of Ivx230nt.dll and the infovox230 library.
# Windows: needs the 32-bit winlibs gcc (C:\winlibs\mingw32\bin) on PATH:
#   export PATH=/c/winlibs/mingw32/bin:$PATH ; make test
# Linux (gcc-multilib): make test builds build/linux/ and runs the library tests.
# SSE2 double math matches the DLL's x87 tables (MSVC runs x87 at 53-bit precision).
#
# 64-bit: make ARCH=64 builds the library, ivxsay and api_test in build64/ (Windows: the
# 64-bit winlibs gcc, C:\winlibs\mingw64\bin, on PATH). The tests against the DLL are
# 32-bit only; "make ARCH=64 test" runs api_test and compares the 64-bit ivxsay with the
# 32-bit one byte for byte (tools/check_ivx64.py; build the 32-bit side first).

CC      = gcc
ARCH   ?= 32
ifeq ($(ARCH),64)
BSUF    = 64
else
BSUF    =
endif
# -fno-strict-aliasing: like the DLL, the port reaches the list anchors inside the Core
# through node pointers (SEGS_HEAD, SEGS_TAIL). A compiler that assumes pointers of
# different types never share memory may reorder those reads and writes: clang for
# 64-bit ARM did, and seg_hold then left a list that never ends (android/test/arm_check.sh).
CFLAGS  = -std=c11 -O2 -fno-strict-aliasing -Wall -Wextra -m$(ARCH) -msse2 -mfpmath=sse -Isrc -Itools/ghidra
LDLIBS  = -lm

SRC     = src/synth.c src/synth_data.c src/mem.c \
          src/contwork.c src/cwflow.c src/cwtest.c src/cwelem.c src/cwmath.c src/cwvars.c \
          src/cwmisc.c src/tpelem.c src/opsmooth.c src/opstart.c src/opbatch.c src/op_data.c \
          src/ttsctrl.c src/tpchar.c src/tpstr.c src/tp_data.c
OBJ     = $(patsubst src/%.c,build/%.o,$(SRC))
HDR     = src/ivx.h src/synth.h src/cw.h src/op.h src/tp.h src/tts.h tools/ghidra/ivx_types.h
TESTS   = build/synth_cmp.exe build/cw_cmp.exe build/op_cmp.exe build/tp_cmp.exe build/tts_cmp.exe

# the infovox230 shared library (include/infovox230.h) and its clients
ifeq ($(OS),Windows_NT)
B       = build$(BSUF)
EXE     = .exe
LIB     = $(B)/infovox230.dll
LIBLD   = -shared -static-libgcc -Wl,--out-implib,$(B)/libinfovox230.dll.a \
          -Wl,--output-def,$(B)/infovox230.def
LIBPOST =
PIC     =
RPATH   =
AUDIO   = cli/audio_win.c
AUDIOLIBS = -lwinmm
PLAT    = win$(ARCH)
PY      = python
else
B       = build/linux$(BSUF)
EXE     =
LIB     = $(B)/libinfovox230.so
LIBLD   = -shared -Wl,-soname,libinfovox230.so.0
# ld records the -soname as the runtime lookup name (DT_NEEDED), but only $(LIB)
# itself is built, so add the .so.0 name as a symlink or the loader can't find it
# even with rpath set.
LIBPOST = ln -sf libinfovox230.so $(B)/libinfovox230.so.0
PIC     = -fPIC
RPATH   = -Wl,-rpath,'$$ORIGIN'
AUDIO   = cli/audio_alsa.c
AUDIOLIBS = -lasound
ifeq ($(ARCH),64)
PLAT    = linux-x86_64
else
PLAT    = linux-i386
endif
PY      = python3
endif
LIBOBJ    = $(patsubst src/%.c,$(B)/lib/%.o,$(SRC)) $(B)/lib/infovox230.o $(B)/lib/ivxdict.o
LIBCFLAGS = $(CFLAGS) $(PIC) -fvisibility=hidden -DIVX_BUILD -Iinclude
CLIFLAGS  = -std=gnu11 -O2 -Wall -Wextra -m$(ARCH) -Iinclude

ifeq ($(OS)$(ARCH),Windows_NT32)
all: $(TESTS) $(LIB) $(B)/api_test$(EXE) $(B)/ivxsay$(EXE)
else
all: $(LIB) $(B)/api_test$(EXE) $(B)/ivxsay$(EXE)
endif

$(B)/lib/%.o: src/%.c $(HDR)
	@mkdir -p $(B)/lib
	$(CC) $(LIBCFLAGS) -c $< -o $@

$(B)/lib/infovox230.o: lib/infovox230.c lib/ivxdict.h include/infovox230.h $(HDR)
	@mkdir -p $(B)/lib
	$(CC) $(LIBCFLAGS) -c $< -o $@

$(B)/lib/ivxdict.o: lib/ivxdict.c lib/ivxdict.h include/infovox230.h $(HDR)
	@mkdir -p $(B)/lib
	$(CC) $(LIBCFLAGS) -c $< -o $@

$(LIB): $(LIBOBJ)
	$(CC) $(CFLAGS) $(LIBLD) $^ -o $@ $(LDLIBS)
	$(LIBPOST)

$(B)/api_test$(EXE): tests/api_test.c include/infovox230.h $(LIB)
	$(CC) $(CLIFLAGS) tests/api_test.c -o $@ -L$(B) -linfovox230 $(RPATH)

# text to speech through the library
$(B)/ivxsay$(EXE): cli/ivxsay.c cli/audio.h $(AUDIO) include/infovox230.h $(LIB)
	$(CC) $(CLIFLAGS) cli/ivxsay.c $(AUDIO) -o $@ -L$(B) -linfovox230 $(RPATH) $(AUDIOLIBS)

# The streaming driver (driver/ivxdrv.h): the engine linked in, only ivd_* exported.
# libivxdrv.a is for linking into another module (the SAPI engine, the Android library);
# the shared library is for Python ctypes (the NVDA add-on). On Windows both run on
# Windows XP and later: static C runtime glue, no extra DLLs, subsystem version 5.
ifeq ($(OS),Windows_NT)
DRVLIB  = $(B)/ivxdrv.dll
ifeq ($(ARCH),64)
XPLD    = -static -Wl,--major-os-version,5,--minor-os-version,2,--major-subsystem-version,5,--minor-subsystem-version,2
else
XPLD    = -static -Wl,--major-os-version,5,--minor-os-version,1,--major-subsystem-version,5,--minor-subsystem-version,1
endif
else
DRVLIB  = $(B)/libivxdrv.so
XPLD    =
endif
DRVCFLAGS = $(CFLAGS) $(PIC) -fvisibility=hidden -DIVX_STATIC -Iinclude -Idriver
DRVOBJ    = $(patsubst src/%.c,$(B)/drv/%.o,$(SRC)) $(B)/drv/infovox230.o $(B)/drv/ivxdict.o

$(B)/drv/%.o: src/%.c $(HDR)
	@mkdir -p $(B)/drv
	$(CC) $(DRVCFLAGS) -c $< -o $@

$(B)/drv/%.o: lib/%.c lib/ivxdict.h include/infovox230.h $(HDR)
	@mkdir -p $(B)/drv
	$(CC) $(DRVCFLAGS) -c $< -o $@

$(B)/drv/ivxdrv_s.o: driver/ivxdrv.c driver/ivxdrv.h include/infovox230.h
	@mkdir -p $(B)/drv
	$(CC) $(DRVCFLAGS) -DIVD_STATIC -c $< -o $@

$(B)/drv/ivxdrv_d.o: driver/ivxdrv.c driver/ivxdrv.h include/infovox230.h
	@mkdir -p $(B)/drv
	$(CC) $(DRVCFLAGS) -DIVD_BUILD -c $< -o $@

$(B)/libivxdrv.a: $(DRVOBJ) $(B)/drv/ivxdrv_s.o
	rm -f $@
	ar rcs $@ $^

$(DRVLIB): $(DRVOBJ) $(B)/drv/ivxdrv_d.o
	$(CC) $(CFLAGS) -shared -static-libgcc $(XPLD) $^ -o $@ $(LDLIBS)

$(B)/drv_test$(EXE): tests/drv_test.c $(B)/libivxdrv.a
	$(CC) $(CLIFLAGS) -msse2 -mfpmath=sse -DIVX_STATIC -DIVD_STATIC -Idriver tests/drv_test.c -o $@ $(B)/libivxdrv.a $(LDLIBS)

drv: $(B)/libivxdrv.a $(DRVLIB)

drv-test: drv $(B)/drv_test$(EXE)
	$(B)/drv_test$(EXE) ivx22 bin

src/synth_data.c: tools/gen_synth_data.py bin/Ivx230nt.dll
	python tools/gen_synth_data.py

src/op_data.c: tools/gen_op_data.py bin/Ivx230nt.dll
	python tools/gen_op_data.py

src/tp_data.c: tools/gen_tp_data.py bin/Ivx230nt.dll
	python tools/gen_tp_data.py

build/%.o: src/%.c $(HDR)
	@mkdir -p build
	$(CC) $(CFLAGS) -c $< -o $@

build/%.exe: tests/%.c $(OBJ)
	@mkdir -p build
	$(CC) $(CFLAGS) $^ -o $@ $(LDLIBS)

# the interpreter test counts opcode executions (CW_COVERAGE build of the port)
build/cov/%.o: src/%.c $(HDR)
	@mkdir -p build/cov
	$(CC) $(CFLAGS) -DCW_COVERAGE -DCW_STEP_LIMIT=20000000 -c $< -o $@

build/cw_cmp.exe: tests/cw_cmp.c tests/harness.c tests/harness.h $(patsubst src/%.c,build/cov/%.o,$(SRC))
	$(CC) $(CFLAGS) -Itests -DCW_COVERAGE $(filter %.c %.o,$^) -o $@ $(LDLIBS)

build/op_cmp.exe: tests/op_cmp.c tests/harness.c tests/harness.h $(patsubst src/%.c,build/cov/%.o,$(SRC))
	$(CC) $(CFLAGS) -Itests -DCW_COVERAGE $(filter %.c %.o,$^) -o $@ $(LDLIBS)

build/tp_cmp.exe: tests/tp_cmp.c tests/harness.c tests/harness.h $(patsubst src/%.c,build/cov/%.o,$(SRC))
	$(CC) $(CFLAGS) -Itests -DCW_COVERAGE $(filter %.c %.o,$^) -o $@ $(LDLIBS)

build/tts_cmp.exe: tests/tts_cmp.c tests/harness.c tests/harness.h $(patsubst src/%.c,build/cov/%.o,$(SRC))
	$(CC) $(CFLAGS) -Itests -DCW_COVERAGE $(filter %.c %.o,$^) -o $@ $(LDLIBS)

ifeq ($(ARCH),64)
# the layout asserts for this pointer size, the API test, then the 64-bit ivxsay against
# the 32-bit one (which is verified against the DLL)
test: all
	$(CC) -std=c11 -m64 -Itools/ghidra -c tools/ghidra/ivx_types_check.c -o $(B)/ivx_types_check.o
	$(B)/api_test$(EXE) bin
ifeq ($(OS),Windows_NT)
	$(PY) tools/check_ivx64.py build/ivxsay.exe $(B)/ivxsay.exe
else
	$(PY) tools/check_ivx64.py build/linux/ivxsay $(B)/ivxsay
endif
else ifeq ($(OS),Windows_NT)
test: all editor-test
	build/synth_cmp.exe bin/Ivx230nt.dll
	build/cw_cmp.exe bin
	build/op_cmp.exe bin
	build/tp_cmp.exe bin
	build/tts_cmp.exe bin wav
	build/api_test.exe bin
	python tools/check_ivxsay.py
else
test: all editor-test
	$(B)/api_test bin
	python3 tools/check_ivxsay.py $(B)/ivxsay
endif

# the .ivx editor's model and writer (editor/); the relocation test speaks through ivxsay
editor-test: $(B)/ivxsay$(EXE)
	IVXSAY=$(B)/ivxsay$(EXE) $(PY) -m unittest discover -s editor/tests -t editor

# release folder and archive for this platform: dist/infovox230-<version>-<plat>/
VERSION := $(shell v=$$(sed -n 's/^\#define IVX_VERSION \(0x[0-9a-fA-F]*\).*/\1/p' include/infovox230.h); \
             echo $$((v >> 16)).$$((v & 0xffff)))
DIST    = dist/infovox230-$(VERSION)-$(PLAT)

dist: $(LIB) $(B)/ivxsay$(EXE) cli/README.dist.txt include/infovox230.h
	rm -rf $(DIST) $(DIST).zip $(DIST).tar.gz
	mkdir -p $(DIST)/lang/v1.12 $(DIST)/lang/v2.2 $(DIST)/sdk
	cp $(B)/ivxsay$(EXE) $(LIB) $(DIST)/
	strip $(DIST)/ivxsay$(EXE)
	strip --strip-unneeded $(DIST)/$(notdir $(LIB))
	cp bin/*.ivx $(DIST)/lang/v1.12/
	cp ivx22/*.ivx $(DIST)/lang/v2.2/
	cp include/infovox230.h $(DIST)/sdk/
	cp cli/README.dist.txt $(DIST)/README.txt
ifeq ($(OS),Windows_NT)
	cp $(B)/libinfovox230.dll.a $(B)/infovox230.def $(DIST)/sdk/
	cd dist && python -m zipfile -c $(notdir $(DIST)).zip $(notdir $(DIST))
else
	ln -s libinfovox230.so $(DIST)/libinfovox230.so.0
	# pack a copy with normal modes: a checkout under /mnt/c (WSL) makes every file 777
	t=$$(mktemp -d) && cp -a $(DIST) $$t/ && \
	find $$t -type d -exec chmod 755 {} + && find $$t -type f -exec chmod 644 {} + && \
	chmod 755 $$t/$(notdir $(DIST))/ivxsay $$t/$(notdir $(DIST))/libinfovox230.so && \
	tar -C $$t -czf $(DIST).tar.gz --owner=0 --group=0 --numeric-owner $(notdir $(DIST)) && \
	rm -rf $$t
endif

clean:
	rm -f build/*.o build/cov/*.o $(TESTS) $(B)/ivxsay$(EXE) $(B)/lib/*.o $(LIB) \
	      $(B)/api_test$(EXE) $(B)/libinfovox230.dll.a $(B)/infovox230.def \
	      $(B)/libinfovox230.so.0 $(B)/ivx_types_check.o
	rm -rf $(B)/drv $(B)/libivxdrv.a $(DRVLIB) $(B)/drv_test$(EXE)
	rm -rf dist

.PHONY: all test clean dist editor-test drv drv-test
