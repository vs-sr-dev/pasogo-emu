#!/bin/bash
# Linux release package: dist/pasogo-emu-<version>-linux-x86_64.tar.gz with pasogo-emu,
# pasogo-cli, the icon, the README and the licences (after Flick's, same author). Run it on Linux
# (WSL works): a clean Release build with the version suffix removed, in a temporary folder. No
# cartridge, save or clock file goes in: bring your own.
# Needs gcc, cmake, pkg-config and libsdl2-dev; the binary uses the system's SDL2
# (libsdl2-2.0-0). Prints the glibc it needs, which the README gives.
# Refuses to package uncommitted changes unless ALLOW_DIRTY=1.
set -e
cd "$(dirname "$0")/.."
GIT="git -c safe.directory=* -c core.fileMode=false -c core.autocrlf=true"   # also from WSL on a Windows checkout

if [ -n "$($GIT status --porcelain)" ] && [ "${ALLOW_DIRTY:-0}" != 1 ]; then
  echo "uncommitted changes: commit them first (or ALLOW_DIRTY=1)" >&2
  exit 1
fi

# built and staged on a Linux file system: quicker, and the permissions are real ones (not
# WSL's 777 on /mnt)
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
cmake -S . -B "$TMP/build" -DCMAKE_BUILD_TYPE=Release -DPSG_VERSION_SUFFIX= >/dev/null
cmake --build "$TMP/build" -j"$(nproc)" --target pasogo-emu pasogo-cli
VER=$("$TMP/build/pasogo-emu" --version | sed 's/^pasogo-emu //')
NAME=pasogo-emu-$VER-linux-x86_64
OUT=$TMP/$NAME

mkdir "$OUT"
cp "$TMP/build/pasogo-emu" "$TMP/build/pasogo-cli" "$OUT/"
strip "$OUT/pasogo-emu" "$OUT/pasogo-cli"
cp README.md LICENSE THIRD_PARTY_NOTICES.md res/pasogo-emu.png "$OUT/"
sed -i 's/\r$//' "$OUT"/*.md "$OUT/LICENSE"
chmod 644 "$OUT"/*
chmod 755 "$OUT" "$OUT/pasogo-emu" "$OUT/pasogo-cli"

# nothing copyrighted may slip in
if ls "$OUT" | grep -qiE '\.(ic4|sav|rtc|bin|zip|rom)$'; then
  echo "a dump ended up in $OUT: refusing to package" >&2
  exit 1
fi

mkdir -p dist
rm -f "dist/$NAME.tar.gz"
tar -C "$TMP" -czf "dist/$NAME.tar.gz" --owner=0 --group=0 "$NAME"
echo "dist/$NAME.tar.gz ($($GIT rev-parse --short HEAD))"
tar tvzf "dist/$NAME.tar.gz"
echo "needs glibc $(objdump -T "$OUT/pasogo-emu" "$OUT/pasogo-cli" | grep -oE 'GLIBC_[0-9.]+' | sort -uV | tail -1)"
