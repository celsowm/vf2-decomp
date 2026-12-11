# fa_player in a real fight: 0x14288 -> 0x14310 (2026-12-11)

## Fixture

`scripts/fight_fixtures.sh <roms> <build>` rebuilds `out/fight-14288.vf2snap`
from the ROM alone (about 30 s): reference interpreter with the MB86234 TGP
device (`VF2_TGP_LLE=1`), reset, 1100 boot frames, two coins, START, PUNCH,
then `coverage` with `VF2_COVERAGE_STOP_IP=0x14288` parks at the first
fa_player entry of the round (frame 69, `0x50002a=0x08`, game byte
`0x0050002b=7`). Two runs give byte-identical snapshots. The snapshot is game
state and stays out of git.

New tool switches used by the script:

- `coverage`: `VF2_COVERAGE_STOP_IP=<hex>` (and optional
  `VF2_COVERAGE_STOP_HIT=<n>`, default 1) stops before the n-th execution of
  that address and writes the output snapshot there.
- `vf2probe`: with `VF2_TGP_LLE=1` it restores `<snapshot>.tgp` and writes
  `<output>.tgp`, so probes can continue a TGP-backed snapshot.

## Shape

Player `0x510980`, selector `g0=0x505`, depth 2, record `0x0201c2fc`,
scratch `0x520000`. Reference counts from the park:

| Boundary | Steps | Calls / rets |
|---|---|---|
| `0x14288 -> 0x1428c` (0x19ef8 corridor) | 1622 | +4 / +4 |
| `-> 0x142c0` (head) | 10869 | +10 / +10 |
| `-> 0x14310` (body) | 10895 | +11 / +11 |

Differences from the measured attract-mode parks:

- the head is entered with F0 `0x80000800` (bit 31 set). The head and the
  five-slot `0x270d4` wrapper give the same counts and memory, so the word
  is admitted next to `0x00000800` and `0x80000882`;
- game byte `0x0050002b` is 7, so `0x142d4`/`0x142e0` branch past the
  `0x4b5d0` call: the body is 26 steps / +1 / +1, sets F0 bit 21, keeps `r2`
  at the `0x4b838` return `0x142c4`, and leaves at `0x14310` with
  `r14=0x530005` byte (0) and `r15=7`.

The `g1 == 1` sibling of the phase 6/7 path diverges inside `0x4b838`
(27 reference steps and an extra work-RAM byte write at `0x515cc4`) and is
refused before any write.

## Pin

`vf2_player_fight_14288_live_differential` (ROM-backed) runs the reference
and the native corridor, head and body from the park and requires the
counts above plus full live-state equality at `0x1428c`, `0x142c0` and
`0x14310`.
