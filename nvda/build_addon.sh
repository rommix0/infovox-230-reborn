#!/bin/sh
# Build the Infovox 230 Reborn add-on for NVDA:
#   nvda/infovox230Reborn-<version>.nvda-addon
# It holds the driver (addon/synthDrivers/infovox230), the engine library for 64-bit
# NVDA (2026 and later) and 32-bit NVDA (2025), and the language files.
#
# Needs the MinGW-w64 compilers and their make. With the winlibs builds:
#   MINGW32=/c/winlibs/mingw32/bin MINGW64=/c/winlibs/mingw64/bin sh nvda/build_addon.sh
# (those are the defaults). "sh nvda/build_addon.sh test" also runs the driver test.
set -e
cd "$(dirname "$0")/.."
MINGW32=${MINGW32:-/c/winlibs/mingw32/bin}
MINGW64=${MINGW64:-/c/winlibs/mingw64/bin}
MAKE=${MAKE:-mingw32-make}
( PATH="$MINGW32:$PATH"; export PATH; $MAKE drv )
( PATH="$MINGW64:$PATH"; export PATH; $MAKE ARCH=64 drv )

cd nvda/addon/synthDrivers/infovox230
rm -rf lib ivx22 ivx112 __pycache__
mkdir -p lib/x86 lib/x64 ivx22 ivx112
cd ../../../..
cp build/ivxdrv.dll nvda/addon/synthDrivers/infovox230/lib/x86/
cp build64/ivxdrv.dll nvda/addon/synthDrivers/infovox230/lib/x64/
cp ivx22/*.ivx nvda/addon/synthDrivers/infovox230/ivx22/
cp bin/*.ivx nvda/addon/synthDrivers/infovox230/ivx112/
python sapi/tools/check_imports.py nvda/addon/synthDrivers/infovox230/lib/x86/ivxdrv.dll \
    nvda/addon/synthDrivers/infovox230/lib/x64/ivxdrv.dll

if [ "$1" = test ]; then
    python nvda/test/test_driver.py
fi

VERSION=$(sed -n 's/^version *= *//p' nvda/addon/manifest.ini | tr -d '\r ')
OUT=nvda/infovox230Reborn-$VERSION.nvda-addon
rm -f "$OUT"
python - nvda/addon "$OUT" <<'PY'
import os, sys, zipfile
root, out = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for top in ("manifest.ini", "synthDrivers", "doc"):
        p = os.path.join(root, top)
        files = [p] if os.path.isfile(p) else [os.path.join(d, f) for d, _s, fs in os.walk(p) for f in fs]
        for f in sorted(files):
            if "__pycache__" not in f:
                z.write(f, os.path.relpath(f, root).replace(os.sep, "/"))
print("built %s, %d bytes" % (out, os.path.getsize(out)))
PY
