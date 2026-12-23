#!/bin/bash
# Does a release package start? smoke_test.sh dist/pasogo-emu-<version>-win64.zip (in Git Bash) or
# ...-linux-x86_64.tar.gz (on Linux). Unpacks it in a temporary folder and, with no cartridge:
# the version is the one in the package's name, the headless runner answers, the window opens and
# goes on until the clock file is written (5 seconds in). SDL_VIDEODRIVER and SDL_AUDIODRIVER
# =dummy where there is no screen or sound.
set -e
PKG=$1
NAME=$(basename "$PKG"); NAME=${NAME%.zip}; NAME=${NAME%.tar.gz}
VER=${NAME#pasogo-emu-}; VER=${VER%%-*}
TMP=$(mktemp -d)
PID=
trap '[ -z "$PID" ] || kill "$PID" 2>/dev/null || true; wait; rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }

case $PKG in
*.zip)     # Windows's own tar reads zips; unzip is not on GitHub's runners
  "$(cygpath "$SYSTEMROOT")/System32/tar.exe" -xf "$(cygpath -w "$PKG")" -C "$(cygpath -w "$TMP")"
  EXE=.exe ;;
*.tar.gz) tar xzf "$PKG" -C "$TMP"; EXE= ;;
*) fail "not a package: $PKG" ;;
esac
cd "$TMP/$NAME"

GOT=$(./pasogo-emu$EXE --version | tr -d '\r')
[ "$GOT" = "pasogo-emu $VER" ] || fail "--version says '$GOT', the package $VER"
CODE=0; ./pasogo-cli$EXE 2>usage.txt || CODE=$?
[ $CODE = 2 ] && grep -q '^usage: pasogo-cli' usage.txt || fail "pasogo-cli without a cartridge: exit $CODE"

./pasogo-emu$EXE &
PID=$!
for _ in $(seq 30); do
  sleep 1
  kill -0 $PID 2>/dev/null || { PID=; fail "the window closed by itself"; }
  [ -s pasogo.rtc ] && break
done
[ -s pasogo.rtc ] || fail "no pasogo.rtc after 30 seconds"
echo "ok: $NAME starts"
