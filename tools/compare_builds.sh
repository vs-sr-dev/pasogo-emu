#!/bin/bash
# The Windows and Linux packages in dist/ against each other: compare_builds.sh CART... (.ic4 or
# .zip), run in WSL, which runs both. Each cartridge plays 3000 frames of the same scripted
# buttons on the two pasogo-cli; pictures (every 500 frames), RAM, log and cycle count must be the
# same, the sound within 1 (the two C libraries round sinf differently now and then).
# Output in runs/compare/ (not in git). VER=x.y.z: another version than CMakeLists.txt's.
set -e
CARTS=(); for c in "$@"; do CARTS+=("$(realpath "$c")"); done
[ ${#CARTS[@]} -gt 0 ] || { echo "usage: compare_builds.sh CART..." >&2; exit 2; }
cd "$(dirname "$0")/.."
VER=${VER:-$(sed -n 's/^project(.* VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)}
WORK=runs/compare
rm -rf "$WORK"
mkdir -p "$WORK"
tar xzf "dist/pasogo-emu-$VER-linux-x86_64.tar.gz" -C "$WORK"
python3 -m zipfile -e "dist/pasogo-emu-$VER-win64.zip" "$WORK"
KEYS=$(python3 tools/script.py 600 "A w200 D A w200 R R A w200 D D A w200 B w200 A w100 L U A")
cd "$WORK"
LIN=./pasogo-emu-$VER-linux-x86_64/pasogo-cli
WIN=./pasogo-emu-$VER-win64/pasogo-cli.exe
chmod +x "$LIN" "$WIN"

play() {   # EXE PREFIX CART; relative paths, good for both systems
  "$1" "$3" --frames 3000 $KEYS --shots 500 "$2" --ram "$2.ram" --wav "$2.wav" --log "$2.log" \
    >"$2.txt" </dev/null || { echo "$1 failed on $3" >&2; return 1; }
}
PIDS=(); I=0
for c in "${CARTS[@]}"; do
  I=$((I + 1))
  cp "$c" "cart$I.${c##*.}"
  play "$LIN" "lin$I" "cart$I.${c##*.}" & PIDS+=($!)
  play "$WIN" "win$I" "cart$I.${c##*.}" & PIDS+=($!)
  [ $((I % 4)) != 0 ] || for p in "${PIDS[@]}"; do wait "$p"; done
done
for p in "${PIDS[@]}"; do wait "$p"; done

python3 - "${CARTS[@]}" <<'P'
import array, os, sys
bad = 0
for i, cart in enumerate(sys.argv[1:], 1):
    diff = []
    names = ["%d%s" % (i, x) for x in [".ram", ".log", ".txt"] + ["_%06d.png" % f for f in range(500, 3001, 500)]]
    for n in names:
        a, b = (open(p + n, "rb").read() for p in ("lin", "win"))
        if n.endswith((".log", ".txt")):
            b = b.replace(b"\r\n", b"\n")
        if a != b:
            diff.append(n)
    a, b = (array.array("h", open("%s%d.wav" % (p, i), "rb").read()[44:]) for p in ("lin", "win"))
    off = max((abs(x - y) for x, y in zip(a, b)), default=0)
    if len(a) != len(b) or off > 1:
        diff.append("%d.wav (%d and %d samples, up to %d apart)" % (i, len(a), len(b), off))
    print("%s: %s" % (os.path.basename(cart), "DIFFERENT: " + ", ".join(diff) if diff else "same"))
    print("    " + open("lin%d.txt" % i).read().strip())
    bad |= bool(diff)
sys.exit(bad)
P
