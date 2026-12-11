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
# fa_coli 0x225cc long-body entry (the vf2_coli_225cc live test): the
# midbody park with +0x1a4 bit 8 and the 0x5111a0 byte set, 130 steps on.
"$BUILD/vf2probe" --rom-dir "$ROMS" --snapshot coli-midbody-22210.vf2snap \
    --set-ip 0x22210 --set-reg g7=0x510980 --set-reg g8=0x512980 \
    --set-reg g13=0x514940 --set-u32 0x510b24=0x100 --set-u8 0x5111a0=0x01 \
    --set-u32 0x5149cc=0xffff --until 0x225cc --max-steps 200000 \
    --output-snapshot coli-225cc-entry.vf2snap | tail -n 1
cd ..
# The tests open out/... relative to the build directory.
[ -e "$BUILD/out" ] || ln -s "$(pwd)/out" "$BUILD/out"
echo "fixtures in out/: coli-parked-221e8.vf2snap coli-midbody-22210.vf2snap coli-225cc-entry.vf2snap"
