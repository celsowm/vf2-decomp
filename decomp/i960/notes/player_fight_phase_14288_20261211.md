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

## 0x142c0 body, now computed instead of pinned

The body used to add a fixed 56 (55 with `g1 == 1`) steps and refuse game
bytes 6 and 7. Disassembly of `0x4b838` and `0x4b5d0` gives the real count:

- `call 0x4b838`: 1, then 15 instructions with its ret on slot 0, 14 on slot
  1 (no branch to the shared tail), +2 when `g0` differs from the slot's live
  selector and byte `+0x44` of the slot's task record is cleared. Slot 1 reads
  its task record at `0x500840` and its selector at `0x5501a8`; the old code
  used the slot-0 addresses for both slots, which is why the `g1 == 1` case
  wrote the wrong byte (`0x515cc4`).
- game byte 6: 3 instructions to `0x142e8`; 7: 5; anything else: 5 plus
  `call 0x4b5d0` (1 + 11 + 15 for a live table entry or 2 for a null one + 1,
  two calls).
- tail `0x142e8..0x142fc`: 5, leaving at `0x14310` when byte `0x530005` is 0.

This reproduces 56/55 on the attract parks, 26 on the fight park, 27 on the
fight park with `g1 = 1`, and 54 on the next fight frame (game byte not 6/7,
selector already equal), each with full live-state equality.

## Pin

`vf2_player_fight_14288_live_differential` (ROM-backed) runs the reference
and the native corridor, head and body from the park and requires the
counts above plus full live-state equality at `0x1428c`, `0x142c0` and
`0x14310`. Given a second argument (another `0x14288` park), the test
compares native counts with the reference instead of the pinned values.

## Second fighter (player 0x512980, selector 0x4ca)

`scripts/fight_fixtures.sh` also writes `out/fight-14288-p2.vf2snap`, the
second 0x14288 entry of the same frame. Reference counts from that park:
0x1428c after 1633 steps, 0x14310 after 10918 steps / +11 / +11.

The control flow outside 0x26ef0 is identical to the 0x505 fighter (138
corridor steps); only the pose stream differs. Two routines are now
translated instruction by instruction with step counting, instead of
replaying measured shapes:

- 0x26ef0 (`player_execute_26ef0`): stream expansion into +0xbd8 + 0x78c,
  cursor stores at +0x780/+0x784/+0x788, and the census ladder (codes
  >5, 5, 4, 3, 2, 1, 0; codes 0..2 end their group and advance g5 by 3).
  1484 steps on the 0x505 stream, 1495 on 0x4ca.
- 0x27b5c and its 0x270d4 wrapper (`player_execute_270d4_general`): the
  same expansion into 0x50e2d0, the census copying to g3, and the 36-word
  `cvtri`/`stis` tail (`stis` replaces only the low halfword). Per-slot
  counts on the fight park: 1804, 1805, 1889, 1905, 1815; the wrapper is
  18 + their sum, and the 0x1428c head adds 11.

Both buffer every store and apply them only when the whole routine
succeeds, so a refused `cvtri` (non-finite or out-of-range real) leaves
memory untouched. The 0x284 and selector-1 corridor shapes keep their
measured replay. The corridor now admits any selector whose data record
has the 0x505 layout (packed word 0x200, bytes 4..7 zero) and whose setup
stream is opcode 1 then opcode 8 ending at data + 12.
