#!/bin/sh
# Build the installers from the files build.sh made (run that first):
#   out/<name>-setup.exe      with Inno Setup 6, for Windows 7 and later
#   out/<name>-setup-xp.exe   with Inno Setup 5.6.1, for Windows XP (SP2) and Vista
# and a SHA256SUMS.txt for both. The same installer holds the 32-bit and the 64-bit
# engine. ISCC6 and ISCC5 name the two compilers; an edition whose compiler is not
# there is left out with a note.
set -e
cd "$(dirname "$0")/.."
. ./engine.conf

ISCC6=${ISCC6:-"$LOCALAPPDATA/Programs/Inno Setup 6/ISCC.exe"}
ISCC5=${ISCC5:-"$USERPROFILE/tools/InnoSetup5/ISCC.exe"}

for f in build/x86/$DLL_NAME.dll build/x64/$DLL_NAME.dll build/x86/$MANAGER_NAME.exe build/x64/$MANAGER_NAME.exe; do
    [ -f "$f" ] || { echo "$f is missing: run build.sh first"; exit 1; }
done
python tools/check_imports.py build/x86/$DLL_NAME.dll build/x64/$DLL_NAME.dll \
    build/x86/$MANAGER_NAME.exe build/x64/$MANAGER_NAME.exe

mkdir -p installer/out
rm -f installer/out/*.exe installer/out/SHA256SUMS.txt

compile() {     # compile <compiler> <output name>
    if [ ! -f "$1" ]; then
        echo "not found: $1 (this edition is left out)"
        return 0
    fi
    # the switches start with a slash: keep the shell from turning them into paths
    MSYS_NO_PATHCONV=1 MSYS2_ARG_CONV_EXCL='*' "$1" /Q \
        "/DProductName=$PRODUCT" "/DVersion=$VERSION" "/DAppGuid=$APP_GUID" "/DDllName=$DLL_NAME" \
        "/DManagerName=$MANAGER_NAME" "/DRegKey=$REG_KEY" "/DSetupName=$2" "/DRepoUrl=$REPO_URL" \
        $ISS_EXTRA 'installer\setup.iss'
    echo "built installer/out/$2.exe"
}

compile "$ISCC6" "$SETUP_NAME-$VERSION-setup"
compile "$ISCC5" "$SETUP_NAME-$VERSION-setup-xp"
( cd installer/out && sha256sum *.exe > SHA256SUMS.txt && cat SHA256SUMS.txt )
