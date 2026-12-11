#!/bin/sh
# Rebuilds the local audio-session snapshots that vf2_session_audio_pump,
# vf2_session_audio_pump_staged and vf2_session_sound_isr read from out/
# (never committed, they hold game state). Chain from the ROM alone, as
# measured in exit_testmode_attract_v0354.md and
# audio_e1r_reaper_exhaust_consume_v0825.md:
#   sixth dispatch -> reference resume to 0xa6c0 (1895 steps, TEST MENU,
#   live sound queue ae101f / 9e0a7f / ae101f)
#   -> zero-step probe that stages a two-entry queue (BE 00 00, 9E 0A 7F).
# Usage: scripts/audio_fixtures.sh /path/to/vf2 [build-dir]
# Then: ctest --test-dir <build-dir> -R "vf2_session_(audio|sound)"
set -e
ROMS=${1:?usage: audio_fixtures.sh /path/to/vf2 [build-dir]}
case "$ROMS" in /*) ;; *) ROMS="$(pwd)/$ROMS" ;; esac
cd "$(dirname "$0")/.."
BUILD=${2:-build}
for tool in vf2i960 vf2probe; do
    [ -x "$BUILD/$tool" ] || { echo "build first: cmake --build $BUILD (looked for $BUILD/$tool)" >&2; exit 1; }
done
BUILD="$(cd "$BUILD" && pwd)"
mkdir -p out
cd out
[ -e sixth-fresh.vf2snap ] || \
    "$BUILD/vf2i960" native-sixth-dispatch "$ROMS" sixth-fresh.vf2snap | tail -n 2
"$BUILD/vf2i960" resume-trace "$ROMS" sixth-fresh.vf2snap 5000 0 0 0 0 \
    park-sixth-a6c0.vf2snap 0x0000a6c0 | grep -E "stop address reached|steps="
"$BUILD/vf2probe" --rom-dir "$ROMS" --snapshot park-sixth-a6c0.vf2snap \
    --until 0x0000a6c0 \
    --set-u8 0x00504001=2 --set-u8 0x00504002=0 --set-u8 0x00504014=0xff \
    --set-u32 0x00504020=0x00be0000 --set-u32 0x00504024=0x009e0a7f \
    --output-snapshot park-staged-2entries.vf2snap | tail -n 1
cd ..
[ -e "$BUILD/out" ] || ln -s "$(pwd)/out" "$BUILD/out"
echo "fixtures in out/: park-sixth-a6c0.vf2snap park-staged-2entries.vf2snap"
