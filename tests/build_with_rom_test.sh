#!/usr/bin/env bash
# Tests ./build-with-rom.sh up to the prepared disc, and the "no game data" gate, with synthetic
# images (no game data). Works on a scratch copy: the real root and personal/ are not touched.
#
#   tests/build_with_rom_test.sh

set -uo pipefail
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
R="$T/repo"
IN="$T/in"
mkdir -p "$R/android" "$IN"
cp "$REPO/build-with-rom.sh" "$REPO/VERSION" "$R/"
cp "$REPO/android/native.gradle" "$R/android/"
ln -s "$REPO/externals" "$R/externals"
ln -s "$REPO/tools" "$R/tools"
ln -s "$REPO/cmake" "$R/cmake"
MAKE="python3 $REPO/tests/make_synthetic_disc.py"
failures=0

# expect <ok|fail> <text in the output> <description> [args...]
expect() {
    local want="$1" text="$2" what="$3"
    shift 3
    local out got=ok
    out="$("$R/build-with-rom.sh" --disc-only "$@" 2>&1)" || got=fail
    if [[ "$got" != "$want" || "$out" != *"$text"* ]]; then
        echo "FAIL: $what (exit: $got)"
        printf '%s\n' "$out" | sed 's/^/    /'
        failures=$((failures + 1))
    else
        echo "ok: $what"
    fi
}
clean() { rm -f "$R"/*.[bcimBCIM][uihsmUIHSM][neodgNEODG]; rm -f "$R/personal/ctr-u.bin" "$R/personal/.work/disc.stamp"; }
check() { if "$@"; then echo "ok: $*"; else echo "FAIL: $*"; failures=$((failures + 1)); fi; }

$MAKE "$IN/good.bin"
$MAKE "$IN/good.chd"
$MAKE "$IN/other.bin" --boot SLUS_005.94
$MAKE "$IN/cooked.iso" --cooked
$MAKE "$IN/short.bin" --truncate 100
head -c 60000 /dev/urandom >"$IN/junk.bin"

expect fail "no disc image found" "empty root"
expect fail "not found" "--rom with a missing file" --rom "$IN/none.bin"

for ext in bin iso img; do
    clean; cp "$IN/good.bin" "$R/Crash (USA).$ext"
    expect ok "personal/ctr-u.bin" "raw .$ext in the root"
    check cmp "$IN/good.bin" "$R/personal/ctr-u.bin"
done
expect ok "Already prepared" "second run keeps the prepared disc"

clean; cp "$IN/good.chd" "$R/GAME.CHD"
expect ok "personal/ctr-u.bin" ".chd in the root"
check cmp "$IN/good.bin" "$R/personal/ctr-u.bin"

clean; cp "$IN/good.bin" "$R/Track 1.bin"
printf 'FILE "Track 1.bin" BINARY\r\n  TRACK 01 MODE2/2352\r\n    INDEX 01 00:00:00\r\n' >"$R/game.cue"
expect ok "Disc: Track 1.bin" ".cue + .bin count as one disc"
check cmp "$IN/good.bin" "$R/personal/ctr-u.bin"
rm "$R/Track 1.bin"
expect fail 'needs "Track 1.bin" next to it' ".cue without its .bin"

clean; cp "$IN/good.bin" "$R/a.bin"; cp "$IN/good.chd" "$R/b.chd"
expect fail "more than one disc image" "two candidates"
expect ok "Disc: a.bin" "two candidates, --rom chooses" --rom "$R/a.bin"

clean
expect fail "boot file SLUS_005.94, expected SCUS_944.26" "another game" --rom "$IN/other.bin"
expect fail "2048-byte ISO" "cooked ISO" --rom "$IN/cooked.iso"
expect fail "truncated" "truncated image" --rom "$IN/short.bin"
expect fail "not a raw PlayStation disc" "junk" --rom "$IN/junk.bin"
cp "$IN/junk.bin" "$IN/junk.chd"
expect fail "CHD file could not be opened" "junk .chd" --rom "$IN/junk.chd"
check test ! -e "$R/personal/ctr-u.bin"
check test ! -e "$R/personal/ctr-u.bin.part"
expect fail "is not connected" "unknown serial" --rom "$IN/good.bin" --install no-such-device
expect fail "--abi must be" "unknown ABI" --abi mips

# The gate: an APK with the personal marker or a disc is refused, a clean one passes.
mkdir -p "$T/apk/assets"
echo x >"$T/apk/classes.dex"
(cd "$T/apk" && zip -q "$T/clean.apk" classes.dex)
echo x >"$T/apk/assets/PERSONAL_BUILD.txt"
(cd "$T/apk" && zip -q "$T/personal.apk" classes.dex assets/PERSONAL_BUILD.txt)
echo x >"$T/apk/assets/ctr-u.bin"
(cd "$T/apk" && zip -q "$T/disc.apk" classes.dex assets/ctr-u.bin)
gate() { "$REPO/scripts/check-no-game-data.sh" "$1" >/dev/null 2>&1; }
refused() { ! gate "$1"; }
check gate "$T/clean.apk"
check refused "$T/personal.apk"
check refused "$T/disc.apk"

[[ $failures -eq 0 ]] && echo "build_with_rom_test: all checks passed" || { echo "$failures failure(s)"; exit 1; }
