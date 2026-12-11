#!/bin/sh
# Rebuilds the local fight snapshots that the vf2_player_fight_* live
# differential tests read from out/ (never committed, they hold game state).
# Chain from the ROM alone on the reference interpreter with the MB86234 TGP
# device (decomp/i960/notes/tgp_device_reset_to_fight_20261211.md):
#   reset -> 1100 boot frames -> two coins -> START -> player select
#   -> PUNCH -> first fa_player entry 0x14288 of the round (phase 0x08).
# Usage: scripts/fight_fixtures.sh /path/to/vf2 [build-dir]
# Then: ctest --test-dir <build-dir> -R "vf2_player_(fight_|1442c|1453c|14640)"
set -e
ROMS=${1:?usage: fight_fixtures.sh /path/to/vf2 [build-dir]}
case "$ROMS" in /*) ;; *) ROMS="$(pwd)/$ROMS" ;; esac
cd "$(dirname "$0")/.."
BUILD=${2:-build}
[ -x "$BUILD/vf2i960" ] || { echo "build first: cmake --build $BUILD (looked for $BUILD/vf2i960)" >&2; exit 1; }
BUILD="$(cd "$BUILD" && pwd)"
mkdir -p out
cd out
export VF2_TGP_LLE=1
"$BUILD/vf2i960" boot-trace "$ROMS" 1100 0 1 fight-boot.vf2snap | tail -n 1
"$BUILD/vf2i960" coverage "$ROMS" fight-boot.vf2snap 300 /dev/null "5:256,25:0" fight-coin.vf2snap | tail -n 1
"$BUILD/vf2i960" coverage "$ROMS" fight-coin.vf2snap 60 /dev/null "5:256,25:0" fight-coin2.vf2snap | tail -n 1
"$BUILD/vf2i960" coverage "$ROMS" fight-coin2.vf2snap 900 /dev/null "5:128,25:0" fight-select.vf2snap | tail -n 1
VF2_COVERAGE_STOP_IP=0x14288 "$BUILD/vf2i960" coverage "$ROMS" fight-select.vf2snap 600 /dev/null "5:16,15:0" fight-14288.vf2snap | grep -E "stopped|final"
# Second fa_player entry of the same frame: the other fighter (player
# 0x512980, selector 0x4ca).
VF2_COVERAGE_STOP_IP=0x14288 VF2_COVERAGE_STOP_HIT=2 "$BUILD/vf2i960" coverage "$ROMS" fight-select.vf2snap 600 /dev/null "5:16,15:0" fight-14288-p2.vf2snap | grep -E "stopped|final"
# First fa_rob fighter-exchange entry 0x1442c of the round (phase 0x09):
# the park the vf2_player_1442c/1453c/14640 live tests restore.
VF2_COVERAGE_STOP_IP=0x1442c "$BUILD/vf2i960" coverage "$ROMS" fight-select.vf2snap 600 /dev/null "5:16,15:0" park-1442c.vf2snap | grep -E "stopped|final"
# Fighter parks derived from park-1442c by patching one fighter record and
# stepping the reference to the arm under test (tools/make_player_park.c).
"$BUILD/make_player_park" "$ROMS" park-1442c.vf2snap park-14640-sib.vf2snap 0x14640 1 f0:0x194:2:1 f0:0x198:4:0 f0:0x654:4:0
"$BUILD/make_player_park" "$ROMS" park-1442c.vf2snap park-1442c-s25.vf2snap 0x144b0 1 f0:0x197:1:25 f0:0x194:2:0
"$BUILD/make_player_park" "$ROMS" park-1442c.vf2snap park-1442c-s25-nt.vf2snap 0x144b0 1 f0:0x197:1:25 f0:0x194:2:0 f1:0x808:2:1 f1:0x1aa:2:100
# Selector-1 parks for the 0x19ef8 setup/tail differential: state 25 with
# +0x194 = 1 takes the 0x144b0 nonzero arm into 0x19ef8 with selector 1.
"$BUILD/make_player_park" "$ROMS" park-1442c.vf2snap 144b0-nonzero-before1a1e4.vf2snap 0x1a044 1 f0:0x197:1:25 f0:0x194:2:1
"$BUILD/make_player_park" "$ROMS" park-1442c.vf2snap selector1-before-144b8.vf2snap 0x144b8 1 f0:0x197:1:25 f0:0x194:2:1

cd ..
# The tests open out/... relative to the build directory.
[ -e "$BUILD/out" ] || ln -s "$(pwd)/out" "$BUILD/out"
echo "fixtures in out/: fight-14288.vf2snap fight-14288-p2.vf2snap park-1442c.vf2snap park-14640-sib.vf2snap park-1442c-s25.vf2snap park-1442c-s25-nt.vf2snap 144b0-nonzero-before1a1e4.vf2snap selector1-before-144b8.vf2snap"
