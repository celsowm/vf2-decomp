#!/bin/sh
# Rebuilds the local collision snapshots that the vf2_coli_*_live
# differential tests read from out/ (never committed, they hold game state).
# Chain from the ROM alone, as measured in combat_live_v0351.md and
# fa_coli_midbody_v0289.md:
#   sixth dispatch -> 30 + 300 frames holding PUNCH (input mask 16)
#   -> native resume parked at the collision entry 0x221e8
#   -> reference probe to the midbody 0x22210 (9158 instructions).
# Usage: scripts/coli_fixtures.sh /path/to/vf2 [build-dir]   (about 15 s)
# Then: ctest --test-dir <build-dir> -R vf2_coli_
set -e
ROMS=${1:?usage: coli_fixtures.sh /path/to/vf2 [build-dir]}
case "$ROMS" in /*) ;; *) ROMS="$(pwd)/$ROMS" ;; esac
cd "$(dirname "$0")/.."
BUILD=${2:-build}
for tool in vf2i960 vf2cycles vf2probe; do
    [ -x "$BUILD/$tool" ] || { echo "build first: cmake --build $BUILD (looked for $BUILD/$tool)" >&2; exit 1; }
done
BUILD="$(cd "$BUILD" && pwd)"
mkdir -p out
cd out
"$BUILD/vf2i960" native-sixth-dispatch "$ROMS" sixth-fresh.vf2snap | tail -n 2
"$BUILD/vf2cycles" --rom-dir "$ROMS" --snapshot sixth-fresh.vf2snap \
    --state sixth-fresh.vf2snap.runtime --cycles 30 --input 16 \
    --output-snapshot coli-arm-fresh-c30.vf2snap | grep -E "result|Output checkpoint snapshot"
"$BUILD/vf2cycles" --rom-dir "$ROMS" --snapshot coli-arm-fresh-c30.vf2snap \
    --state coli-arm-fresh-c30.vf2snap.runtime --cycles 300 --input 16 \
    --output-snapshot coli-arm-fresh-c330.vf2snap | grep -E "result|Output checkpoint snapshot"
"$BUILD/vf2i960" native-resume "$ROMS" coli-arm-fresh-c330.vf2snap 64 0 0x000221e8 \
    coli-parked-221e8.vf2snap | head -n 1
"$BUILD/vf2probe" --rom-dir "$ROMS" --snapshot coli-parked-221e8.vf2snap \
    --until 0x00022210 --max-steps 200000 \
    --output-snapshot coli-midbody-22210.vf2snap | tail -n 1
cd ..
# The tests open out/... relative to the build directory.
[ -e "$BUILD/out" ] || ln -s "$(pwd)/out" "$BUILD/out"
echo "fixtures in out/: coli-parked-221e8.vf2snap coli-midbody-22210.vf2snap"
