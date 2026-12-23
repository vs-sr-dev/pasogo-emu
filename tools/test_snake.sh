#!/bin/bash
# Builds Brick Snake as dist/brick-snake.ic4 and plays it on a Linux package's pasogo-cli:
# test_snake.sh dist/pasogo-emu-<version>-linux-x86_64.tar.gz. The snake starts, turns right and runs into the
# wall: the emulator must know every port and instruction it uses, and the program must be in its
# game-over state (its variable "state", at 0051B in RAM) and have written no record. Needs NASM.
set -e
PKG=$(realpath "$1")
cd "$(dirname "$0")/.."
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
mkdir -p dist
(cd homebrew/snake && nasm -f bin -o ../../dist/brick-snake.ic4 snake.asm)
tar xzf "$PKG" -C "$TMP" --strip-components=1
state() {   # FRAMES: "state" after that many
  "$TMP/pasogo-cli" dist/brick-snake.ic4 --frames "$1" --keys 300:16 --keys 310:0 --keys 420:8 --keys 425:0 \
    --ram "$TMP/ram" --log "$TMP/log" >"$TMP/out"
  od -An -tu1 -j $((0x51B)) -N 1 "$TMP/ram" | tr -d ' '
}
for want in 200:0 450:1 620:3; do      # the title, playing, over
  got=$(state "${want%:*}")
  cat "$TMP/out"
  [ "$got" = "${want#*:}" ] || { echo "FAIL: state $got after ${want%:*} frames, not ${want#*:}" >&2; exit 1; }
  grep -q '; 0 unknown accesses; .*SRAM untouched' "$TMP/out" || { echo "FAIL" >&2; cat "$TMP/log" >&2; exit 1; }
done
echo "ok: Brick Snake plays"
