#!/bin/bash
# Windows release package: dist/pasogo-emu-<version>-win64.zip with pasogo-emu.exe,
# pasogo-cli.exe, SDL2.dll, the README and the licences (after bpc-emu's, same author). A clean
# Release build in build-release/ with the version suffix removed. No cartridge, save or clock
# file goes in: bring your own.
# Needs MSYS2 mingw64 (gcc, cmake, ninja, pkgconf), curl and a Python (only its zipfile module).
# SDL2 is libsdl.org's own build, fetched once to deps/: MSYS2's package is now sdl2-compat, whose
# SDL2.dll does not run without SDL3.dll.
# MINGW=/path: mingw64's folder, if it is not /c/msys64/mingw64 (GitHub's runners).
# Refuses to package uncommitted changes unless ALLOW_DIRTY=1.
set -e
PY=${PY:-$(command -v python)}      # resolve before mingw64 joins PATH
cd "$(dirname "$0")/.."
MINGW=${MINGW:-/c/msys64/mingw64}
export PATH=$MINGW/bin:$PATH
SDL2_VER=2.32.10
SDL2_SHA256=83a5d74012311edc3c0d40ea6faecbe57ad692aa033fa5dc273cc937e3938ff2

if [ -n "$(git status --porcelain)" ] && [ "${ALLOW_DIRTY:-0}" != 1 ]; then
  echo "uncommitted changes: commit them first (or ALLOW_DIRTY=1)" >&2
  exit 1
fi

SDL2_TGZ=deps/SDL2-devel-$SDL2_VER-mingw.tar.gz
SDL2=deps/SDL2-$SDL2_VER
mkdir -p deps
[ -f "$SDL2_TGZ" ] || curl -fsSL --retry 3 -o "$SDL2_TGZ" \
  "https://github.com/libsdl-org/SDL/releases/download/release-$SDL2_VER/SDL2-devel-$SDL2_VER-mingw.tar.gz"
echo "$SDL2_SHA256 *$SDL2_TGZ" | sha256sum -c --quiet
rm -rf "$SDL2"
tar xzf "$SDL2_TGZ" -C deps
export PKG_CONFIG_PATH=$(cygpath -m "$PWD/$SDL2/x86_64-w64-mingw32/lib/pkgconfig")

rm -rf build-release
cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release -DPSG_VERSION_SUFFIX= >/dev/null
cmake --build build-release --target pasogo-emu pasogo-cli
VER=$(build-release/pasogo-emu.exe --version | sed 's/^pasogo-emu //' | tr -d '\r')
NAME=pasogo-emu-$VER-win64
OUT=dist/$NAME

rm -rf "$OUT" "dist/$NAME.zip"
mkdir -p "$OUT"
cp build-release/pasogo-emu.exe build-release/pasogo-cli.exe "$OUT/"
strip "$OUT/pasogo-emu.exe" "$OUT/pasogo-cli.exe"
cp "$SDL2/x86_64-w64-mingw32/bin/SDL2.dll" "$OUT/"
cp README.md LICENSE THIRD_PARTY_NOTICES.md "$OUT/"
cp "$SDL2/LICENSE.txt" "$OUT/LICENSE-SDL2.txt"

# nothing copyrighted may slip in
if ls "$OUT" | grep -qiE '\.(ic4|sav|rtc|bin|zip|rom)$'; then
  echo "a dump ended up in $OUT: refusing to package" >&2
  exit 1
fi

(cd dist && "$PY" -m zipfile -c "$NAME.zip" "$NAME")
echo "dist/$NAME.zip ($(git rev-parse --short HEAD))"
ls -l "$OUT"
