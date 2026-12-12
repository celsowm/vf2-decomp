# Mapping of Uncovered and Unobserved Branches (v0.1.3)

## Round-two camera start (mode 15)

The round-start handler at `0x219d8` selects one of eight camera key
lists and sets mode 15. All eight lists in the verified VF2 2.1 ROM
start with a curve key. The camera mode table dispatches mode 15 to
`0x21bec`: switch to mode 16, clear the frame and key-transition
counters, then set up and apply the first key directly. This shares
the setup and apply paths with the mode-16 continuation at `0x21c08`,
but does not run its frame comparison or advance the key pointer.

Rebuild the private fight fixtures with `scripts/fight_fixtures.sh`,
then run `ctest --test-dir build -R '^vf2_native_select_lockstep_differential$'`
with the verified ROM configured. The select-to-fight differential now
checks **19,207 blocks / 20,784,188 instructions** after the initial
13-block select prefix. At the new boundary, the camera is in mode 16
at frame 1 with zero key transitions, and the runtime reaches the
game-display task at `0x2b1f8`.

## Round-two display banner (mode 1)

The `0x2b1f8` display task now recovers mode 1 (`0x2ccd0`), sharing the
existing tile/glyph helpers. It draws the fighter names, frame, marker
slots, clock and round banner, then decrements `0x50004a`. In the same
invocation, the sound-event helper copies bit 16's sentinel-terminated
ROM list into the 16-entry ring, enqueues bit 13's reset-only commands,
and drains one byte to the sound latch. The mode-1 overlay and bit-13
digit sequences remain explicitly unsupported.

The ROM differential pins the display block at **12,273 instructions**,
checks that a nonzero digit count refuses without mutation, and reaches
`sound_queue_output` (`0x43abc`) three blocks later.

## Round-two sound queue and next dispatcher

The `0x43abc` non-mode-1 path now pops one voice-script pointer at a
time (including ring wrap), observes command delays, and handles
stream opcodes 0 (end) and 1 (enqueue a command and load its delay).
Opcode 1 reuses the recovered `0x43888` command ring writer, including
its full-ring and hardware handshake behavior. The mode-1 event
branch and other opcodes remain unsupported.

The original-i960 differential checks the first queued voice in **103
instructions** and verifies that a misaligned cursor refuses without
mutation. It runs **5,704 more native blocks / 8,351,185 instructions**
through the second round to the selector-9 phase-16 cluster entry
(`0x9ff8`). Both original voice slots are clear and the cursors agree.
This proves queue behavior, not audible playback.

## End-of-match wait (phases 16 and 17)

With `0x500068` bit 1 set, the old gate rejected every phase-16/17
frame, even when the original went into the recovered wait at
`0xf85c`. At the natural second-round finish the
composite block returned unsupported only after it had already
advanced to its dispatcher. The gate now distinguishes a live wait from a path
that actually takes the unrecovered `0xf23c` arm of `0xf208`: the
direct branch for side 2, a qualifying start input, or a finished
countdown with both fighter fields at `+0x770` clear (phase 17).

The ROM differential crosses phase 16 in **414 instructions**, then
checks **5,369 more blocks / 9,459,308 instructions** through phase
17, then reaches the match-end arm of `0xf208`.

## Winning match: statistics and stage advance

The observed one-player winning route at `0xf23c` records the stage
attempt and elapsed time (`0x6d8b4`), records the win and rolls the
stage timer forward (`0x6d970`), and refreshes the operator-data CRC
after each update. The elapsed-time arithmetic uses low-word-first
64-bit values and preserves the i960 carry/borrow result in memory.
The C path increments the stage and resets selector 9 to phase 0.

The ROM differential matches **38,936 instructions** in the result
block, verifies the attempt/win counts in both mirrors, and follows
16 further blocks to the stage-2 phase-0 dispatcher entry. The
losing route (`0xf544`) still refuses without changing CPU or RAM;
versus and stage 11 or later are also gated. This proves the advance
to the stage-2 setup boundary, not stage-2 loading or gameplay.

### Stage-2 setup: phase 0 complete on the native route

Starting at the winning route's `0x9ff8`, the ROM-backed lockstep test
follows **121,550 native instructions** through selector 9, both
synchronous fighter bootstraps, display-profile setup and return to
`0xa010`. Stage 2 is then in phase 1. The test verifies the architectural
state throughout and checks that the native interpreter count does not
increase in this corridor.

The runtime also crosses the loading card, stage-strip load and stage
effects, and reaches phase 9. The no-coprocessor lockstep fixture matches
12 frames with player-one UP held then released, changing action
`0x0505` (idle) to `0x02d5` and `0x02d6`. Only the first of those frames
starts in phase 9: the opponent already has its ring-out flag set and
the ROM and the recovered path both proceed to the result.

The ROM writes the first out-of-bounds mask at `0x23b44` during the
first scheduler sweep after the loading card. In this fixture the
opponent is positioned at X=1.0, but its collision spheres still have
X coordinates around 1000, outside the arena's 7.5-unit limit. The
collision task issues the coprocessor command at `0x23578` before reading
those spheres. The fixture restores CPU and Model 2A memory without
attaching the reference coprocessor sidecar, so it cannot establish
normal combat or genuine stage-2 ring-out behavior.

The same test has a separate, optional coprocessor diagnostic. It
restores the stage-2 phase-1 checkpoint and attaches the tool-only
reference TGP from the fighter-select fixture sidecar to both
machines. This intentionally mixed starting checkpoint is not a
from-reset hardware match. With the device active, the opponent's
ring-out flag is clear at phase 9, the first fight sweep matches, and
the next sweep dispatches the human-side update and returns in
lockstep (136 native i960-equivalent instructions through the next
dispatch). The CPU-controlled side's active wrapper and observation
pass now match another 262 instructions in C. They capture health
difference, recovery timers, ring-edge distances and recent attacks,
and adjust the character's decision thresholds before entering
`0x3d52c`. The selected character now evaluates its priority rules
and the tested attack, crouch, approach and defense states in C.
With the CPU opponent enabled, UP press and release match six live
frames, and LEFT and RIGHT each match seven frames, including opposite
changes in the fighter's X position. A separate 12-frame PUNCH run
matches the player's strike and the opponent's defensive reaction
(decision 14, action `0x03ba`).

A close-range kick fixture changes only the starting gap, then uses
original input, opponent decisions and collision geometry to obtain a
sustained-stage-2 contact. From the active collision sweep to the
scheduler return, 9,186 i960-equivalent instructions match in C with
no i960 interpreter count increase, reducing opponent health from
176 to 131. This verifies the measured kick path, not arbitrary
contacts, simultaneous hits or a native geometry implementation.
Continuing only the ROM reference confirms 30 sustained
phase-9 frames. To test the human input while the opponent AI is
unfinished, the diagnostic then restores the two machines to the
same live state and switches the opponent to human control in the
fixture only. In separate 12-frame phase-9 runs, UP changes
`0x0505` to `0x02d5` and `0x02d6`, and PUNCH changes `0x0505` to
`0x0012`; both match the ROM throughout. The release and punch
patterns are recovered C; they are not general command matching.
The diagnostics use the tool-only device, which is not part of the
native game.

Existing hybrid runtime blocks still interpret some instructions
between phases 1 and 9. General command matching, unmeasured hit resolution paths, opponent
actions and native TGP geometry are still incomplete.

### Stage-2 continuation: native secondary motion and round two

The native fighter device now handles TGP function `0x4a`, which updates
the fighters' strands and returns one render matrix per strand. It reads
the caller's shared RAM records, applies their transforms and contact
constraints, and writes back updated positions and damped velocities.
The ROM differential compares FIFO words, RAM, and device state for
16 fixtures, including a multi-strand chain and degenerate inputs.
It runs as `vf2_tgp_osage_differential` with `VF2_ROM_DIR` configured.

In a segmented run from the first round's result lead-in, both
second-round initialization tasks complete in C, then normal round-two
combat reaches phase 9. This is progress past the previous coprocessor
blocker, not a complete native match: the wider scheduler trace still
contains interpreted CPU work in replay and specialized fighter paths.


## v0733 `block_coverage.py` factory: per-function coverage report

The factory chain previously had two complementary ranking views
(`frontier.py v2` ranks **edges**; `infer_structs.py` ranks **fighter
offsets**) but no automated way to map either ranking back to the
`decomp/i960/functions.csv` range the human is supposed to be filling.
`tools/python/block_coverage.py` (ctest #120
`vf2_python_factory_block_coverage`, 14/14 tests, ~0.4 s) closes that gap.
For each `functions.csv` entry with a real `(start, end)` range it
computes `range_words`, `addresses_in_trace`, `coverage_ratio`,
`total_uncovered_words`, `largest_uncovered_run` (longest contiguous
gap in i960 words), `status_bucket` and `is_wrapper` (true only for
`recovered-control-block` entries larger than 0x10000 — wrappers like
`main_texture_orchestrator_call` would otherwise dominate the
report; `--include-wrappers` opts them back in). The tool does not
decide hardware semantics or modify code, it is a navigation aid only.

Reading the report on the v0732 corpus
(`--trace out/trace-both.jsonl --trace out/trace-f0.jsonl --include-wrappers --limit 12`):

```text
name                              status                       size     in_trace  long_run   range
main_texture_orchestrator_call    recovered-control-block   269476         499     41012  0xa030..0x4bcd4
interrupt_return_wait_exit        recovered-observed-branch   66180           1     16427  0xd20..0x10fa4
video_register_compose            recovered-observed-branch   48988           0     12247  0x1064..0xcfc0
video_input_latch_write           recovered-observed-branch   48444           0     12111  0x1290..0xcfcc
input_ring_poll                   recovered-observed-branch   48392           0     12098  0x12d8..0xcfe0
input_bit0_sequence_gate          recovered-observed-branch   45420           0     11355  0x1e6c..0xcfd8
input_bit1_sequence_gate          recovered-observed-branch   45312           0     11328  0x1edc..0xcfdc
frame_shadow_verify               recovered-observed-branch   39628           0      9907  0x530..0x9ffc
main_frame_timer_call             recovered-control-block     28508           1      7014  0xa034..0x10f90
task_camera                       recovered-prefixes           7376           0      1844  0x1d320..0x1eff0
texture_status_dispatch_call      recovered-observed-branch    5532           0      1383  0x4bd24..0x4d2c0
texture_active_prepare_call       recovered-observed-branch    5004           0      1251  0x4bde0..0x4d16c
```

`interrupt_return_wait_exit` (1 traced address, 16 427 uncovered
words behind it) is the next unmeasured body the v0730 runbook's
`P3-P4` entry points at when extending the corridor past `0x10fa4`.
The remaining top-12 `recovered-observed-branch` rows are the
expected shape (one measured access, the rest unproven siblings); the
`task_camera` `recovered-prefixes` row is the unproven sibling set
noted under camera viewports, etc. See
`decomp/i960/notes/block_coverage_factory_v0733.md`.

## v0729a Frontier v2: per-edge fighter offset + per-source attribution (frontier.py)

`tools/python/frontier.py` is the queryable factory tool that ranks the
guest-i960 recovery frontier from probe corpora, sweeps and traces.
The v2 surface below lands:

- `rank_edges` now returns per-edge `fighter_read_offsets`,
  `fighter_write_offsets` and `fighter_access_count` (top-4 offsets
  each, hex32).  Edges that touch fighter fields surface exactly
  *which* fighter offsets they depend on, instead of just a generic
  "this edge has memory traffic".
- `rank_edges` now attributes each edge to the inputs that witnessed
  it via the new `sources` list (sorted).  Sources may come from
  traces, corpus manifests or both; sweeps do not contribute edges.
- The score formula gains a fighter-access bonus so an edge that
  reads/writes fighter offsets outranks an otherwise equivalent edge
  that does not, breaking ties among similarly-boundary-ranked edges.
- Default text output gets a `fighter` count column and a `src` count
  column; the JSON output keeps the same shape plus the new fields
  (additive, stable).

New tests in `tools/python/test_frontier.py`:

- `test_per_edge_fighter_offset_surfaces` -- two fighter reads on the
  same edge both surface in `fighter_read_offsets`; a non-fighter
  edge has empty fighter lists.
- `test_per_source_attribution` -- an edge witnessed by both a trace
  and a corpus manifest records both in `sources`; a sweep that did
  not contribute an edge does not appear.
- `test_fighter_access_score_bonus` -- two edges with the same
  witnesses and boundary distance rank fighter-aware edges first.

All 14 frontier tests green (11 existing + 3 new).

This is the factory layer that the next wave of TEST MENU /
`fa_player` slices will consume.  Each new slice is expected to:

1. generate a deterministic scenario from a measured boundary;
2. run the reference executor to a `vf2probe --until` stop;
3. emit a trace through `frontier.py v2 --fighter-base 0x...` so the
   next edge with fighter-offset traffic is automatically surfaced; and
4. commit a per-slice note under `decomp/i960/notes/playable_*` or
   `fa_player_*`.

## v0729b Taint unit tests: validate AGENTS.md next-work #3 contract

`tools/python/taint.py` is the targeted dynamic-taint harness that
tracks data flow for the operations actually seen in the corridor.
Its contract -- "branch 0x00018698 depends on: fighter0 + 0x1a4 bit
6" -- is now locked in by `tools/python/test_taint.py`:

- `test_tag_for_address_in_window` -- address within the configured
  fighter window is labelled `fighter0 + 0x01a4` (and `0x05b6` for
  fighter1); outside the window returns `None`.
- `test_parse_mem_operands_extracts_offset_base` -- `(offset, base)`
  pairs extracted from `0x1a4(r10),r6` operands.
- `test_regs_in_ops_skips_immediates` -- hex literals are not falsely
  registered as register operands.
- `test_is_branch_recognises_known_forms` -- `bbc`, `bbs`, `be`,
  `bne`, `cmpibg` are recognised; arithmetic/logical ops are not.
- `test_branch_depends_on_fighter_load` -- `ld 0x1a4(r10),r6` followed
  by `bbc 6, r6, target` produces
  `branch 0x18698 depends on: fighter0 + 0x01a4 bit 6`.
- `test_branch_depends_on_compare_chain` -- load + `cmpi r6,0` + `be`
  reaches the conditional branch with the fighter offset tag.
- `test_branch_independent_of_fighter_window` -- a compare with no
  preceding fighter load does not pick up fighter deps.

The 7-test taint suite is the validation that future
`taint_branch.py` orchestration on real `vf2probe --memory-trace`
JSONL will use to verify a measured dependency claim before promoting
it to recovered semantics.

`tools/python/test_taint_e2e.py` additionally validates the same
contract on the real `out/trace-bit14.jsonl` corpus (21 branch blocks,
24 fighter dependencies, all matching the
`fighter + 0xNNNN [bit N]` shape).  It is the gate a measured
dependency must pass on its way to becoming a recovered semantics.

## v0729d infer_structs dual-base promotion tests

`tools/python/test_infer_structs.py` (4/4) locks in:

- `load_scenario_bases` parses `metadata.fighter0` / `metadata.fighter1`
  correctly;
- `summarize_trace` promotes an offset touched from both fighter0 and
  fighter1 to multi-corridor provenance (`bases == {"fighter0",
  "fighter1"}`), preserves read/write counts and access widths, and
  attributes IPs from `step.ip_before`;
- `field_records` sorts multi-base fields first, then by total access
  count, then by offset;
- orphan memory accesses (those without a step record at the same step)
  stay unmatched but still counted.

Combined with v0729a-c, the next `fa_player` slice can:

1. run `infer_structs.py` on a memory trace to upgrade field candidates;
2. run `frontier.py v2 --fighter-base` on the same trace to surface the
   edges that touch them;
3. run `taint.py` to characterise the dependent branch.

## v0729e infer_rules conservative-refusal tests

`tools/python/test_infer_rules.py` (10/10) locks in the AGENTS.md
documented contract that infer_rules.py is deliberately conservative:

- `stable_outcome` produces a deterministic signature from the outcome
  fields alone, and collapses missing outcomes to `probe_failure`;
- `parse_bitfield` accepts `name:bits` specs and rejects every malformed
  form (missing colon, empty name, out-of-range bits, duplicates,
  non-numeric bits);
- `feature_vector` expands boolean + bitfield inputs into named bits
  and rejects non-binary boolean inputs;
- `try_boolean_minimize` refuses an incomplete truth table;
- `try_boolean_minimize` refuses when the same feature vector resolves
  to two different outcomes (the conservative core);
- `try_boolean_minimize` returns a minimized DNF rule on a complete
  table when sympy is available (or reports sympy-missing cleanly when
  not);
- `load_records` skips blank lines in the input JSONL.

The factory runbook now lists `infer_rules.py` as the fifth tool in
the chain and explicitly warns against weakening its refusal logic,
which is the same discipline that retired the 15-entry triple/quad
table in v0728.

## v0729g check_scenario scenario-validation tests

`tools/python/test_check_scenario.py` (9/9) locks in the scenario
gate every sweep passes through before any probe is launched:

- valid scenario is accepted with correct case count;
- missing required fields (probe / rom_dir / snapshot /
  dimensions) are rejected;
- invalid dimension kind (anything outside reg/u8/u16/u32) is
  rejected;
- `reg` dimension without `register` name is rejected;
- a dimension must specify exactly one of `values` or `bits`;
- values must be non-empty and within 32 bits;
- bit positions are validated (no duplicates, no negatives, ≤31)
  and the base mask must not overlap swept bits;
- the case count is the cartesian product of every dimension's
  value set (or 2^|bits| for a bit dimension);
- optional `until` address must be 32-bit.

## v0729f Python factory wired into ctest

`CMakeLists.txt` adds six `vf2_python_factory_*` ctest entries
covering frontier, taint, taint end-to-end, infer_structs,
infer_rules and check_scenario. Total Python test cases: 45. Total
ctest time: 6.55 s. Every `ctest --test-dir build -C Debug
--output-on-failure` run proves the factory contracts still hold,
keeping the factory in lock-step with the C gate.

## v0729h contiguous fighter-offset block detection

`tools/python/frontier.py v2` adds `contiguous_fighter_blocks(width,
min_count, min_length, ip_overlap)`. The function walks the
fighter-window roll-up and aggregates adjacent same-width accesses
into struct-like candidates, with `ip_overlap` as a stability
heuristic.

Live output on the dual-trace player corpus:

```text
width=4 -> 3 blocks
  0x00001680..0x00001860  len=120  size=480B  overlap=1.0  top_ips=['0x2399c', '0x23a38']
  0x00000998..0x000009a4  len=3    size=12B   overlap=1.0  top_ips=['0x2380c', '0x2381c']
  0x00000b74..0x00000b80  len=3    size=12B   overlap=1.0  top_ips=['0x23524', '0x2364c']
```

The 0x1680 block is the measured entry evidence for the next
`fa_player` struct promotion; the runbook was extended with a new
"Step 2a — automatic struct-block detection" section that wires the
detector into the playbook.

## v0727 COIN ASSIGNMENT natural entry, parent walk, edits and EXIT native

Selector-17 index 5 is now entered naturally from the TEST MENU and
operated end-to-end under strict per-block differential: the
TEST-held first coin frame (block 4420 = 232 cluster prefix +
4188/35 body), release and settled idles, all twelve parent
navigation transitions (0..5 circular, both directions, both wraps)
with per-row releases and idles (nav bodies 4194/4195 forward,
4191/4192 back, r25 = source-row cursor), the row-1 COIN CHUTE TYPE
edit cycle in both directions and both chute modes (COMMON->
INDIVIDUAL 4405/38 vs INDIVIDUAL->COMMON 4266/34 edit bodies; the
deferred value update lands on the release frame with the
mode-dependent render: 4060/32 INDIVIDUAL, 4188/35 COMMON), rows
2-4 TEST edit frames (pre-edit renders), and both EXIT actions
(TEST = real exit 19056/74 clearing bit 7 of a4; KICK = 4185/35
redraw - the exit triggers only on the +1 edit decode, which is
why EXIT- does not leave). The return path to the TEST MENU and
re-entry into GAME ASSIGNMENT also MATCHes on the proven index-4
machinery. Natural input latches are admitted through an exact
measured tuple table (input, previous, released, nav, source a5,
coin mode) with one shared poststate rule (caller-frame r14/r15;
flat globals on idle/nav/release, checksum/g1/g2 pins on edits);
the 0x85 condition poststate keeps the bridge-pinned CC for the
measured latch inputs. The post-edit **release** frames have since been
recovered separately - rows 2-4 under COMMON (v0732b/v0732c) and INDIVIDUAL
rows 1-2 (v0732g). Still fail-closed: INDIVIDUAL value rows 3-5 on the
post-edit release, and INDIVIDUAL-mode walks on other rows. See
`playable_coin_assignment_natural_v0727.md`.

## v0731f MANUAL SETTING natural entry (a5 = 5, COMMON) native

A TEST press on cursor row 5 is now native. The 549-byte tile-ram gap
recorded in v0731e was **not** a missing page render: the reference draws
no new page, it **blanks the whole COIN ASSIGNMENT screen**, writing
`0x0020` over 364 cells. That set is the exact inverse of the `runs[]`
render table under the current mode filter, minus the two redrawn hint
rows, plus the six `cursor_addresses[]` cells (30 runs = 358 cells + 6).
`r14` is the caller-frame value, not a parked pin.

Strict chained differential: native 14295 instructions / 42 calls to
`0xa010` (232 prefix + 14063 body; 5 prefix + 36 body) and
**`Snapshots match.`** The `a5 = 4` negative control still matches at
4635 / 43. Proof was two-step: with the teardown alone and `r14` pinned,
the only difference is `r14` and memory reports no differences.

**Still fail-closed:** the INDIVIDUAL entry is a *different* body (measured
13935 instructions / 34 calls versus 14063 / 37 in COMMON), so the admitted
tuple is COMMON-only; the nested `a7` editor; PUNCH/KICK at row 5. See
`f1_manual_setting_entry_teardown_v0731.md`.

## v0732h P1 dual-base blocker characterised; fighter1 trace exists

**Evidence only.** Confirms the premise both existing corpora are fighter0-only
(`trace-both.jsonl` 3122 events, fighter0 341 / fighter1 0; `trace-f0.jsonl`
3075, 336 / 0), so `base_count = 1` is correct and promotion could not fire.

**Correction.** `p1_taint_0x1680_block_v0730.md` quotes
`fighter1 + 0x01a4 bit 14`-style dependencies as surfacing from
`out/trace-both.jsonl`. That trace has zero fighter1 accesses;
`tools/python/taint.py` takes its bases from the *scenario*, not only the
trace. A caveat banner is now on that note and the conclusions need
re-derivation on a trace that really carries fighter1.

**Why a longer trace does not work.** The player park states stop
deterministically at `0x027cc8` after 1400 instructions / 10294 calls
(reproducible from `park-player-270d4` and `-270d4b`). The stop is
`cvtri r13, r13` in the 36-iteration tail at `0x27cc4..0x27cd8`; the last read
is `0x1a8` = `0x6005a115` (about 3.86e19) and `convert_real_to_integer` refuses
at `executor.c:306` on the int32 range check. This is **correct, not a bug**:
the decode is right (`0x6c0` = CVTRI, operands self-consistent), the refusal is
already documented and by design in `fa_player_27ce0_gate_v0687.md`, and the
i960 leaves out-of-range FP to integer conversion undefined, so a saturating
rule would be invented hardware behaviour. The park states are degenerate
because `F0+0x1a0` and `F0+0xbd8` are zero.

**The unblock.** Patching those two pointers (`scratch_base` is `player + 0xbd8`
per `player_selector_scratch_locate.inc:43`) gives a run the reference
completes - `status ok`, `ip 0x2712c`, **9235 instructions**, matching
`test_player_4505_live.c` - carrying the missing half:

```text
fighter0    2 accesses,    2 offsets, widths {4: 2}          offsets 0x0b20..0x1558
fighter1  660 accesses,  300 offsets, widths {2:180, 4:480}  offsets 0x01e0..0x068c
```

attributed by `infer_structs.py` to `0x27c40 / 0x27c54 / 0x27cc4 / 0x27ccc`,
the known `0x27b5c` conversion tail writing expanded packages into fighter1's
scratch slots.

**Still not promoted.** The new trace is single-base, and a mirror run came back
byte-identical, so the player base is not selected through those pointers. The
`0x27b5c` helper takes one `player` pointer, so promotion needs either a
both-bases-in-one-trace run or `infer_structs` extended to roll up across
traces - **that is the concrete next P1 step**. The `0x1680` block stays
single-base; the new region (`0x01e0..0x068c`) is a different one. See
`p1_dualbase_blocker_v0732h.md`.

## v0732g INDIVIDUAL value-row release RECOVERED - the render was never missing

**The v0732f "the render is NOT recovered" finding was a baseline error.** It
compared `indk2-rel.jsonl` (INDIVIDUAL row 2) against `f2-r4-rel.jsonl`
(COMMON **row 4**) - two variables at once. Against the correct control,
`f2r2k-rel.jsonl` (COMMON **row 2**, same KICK input, mode the only variable),
only **12 rows** differ and every one was already mode-aware in
`execute_frame_phase17_bit7_index5`:

```text
row  5   "COIN CHUTE TYPE  COMMON"     vs "COIN CHUTE TYPE  INDIVIDUAL"
row  7   1P CONTINUE 1 CREDIT          vs 1P CONTINUE 2 CREDITS   (credit state, not mode)
row 24   COIN CHUTE #2 COINS CREDITS   vs blank at cols 16-28
rows 25-33  blank 0x8020 / absent      vs cols 30-47 = 0x0020
```

Row 5 is the `runs[]` mode-scoped label, rows 24-33 are the INDIVIDUAL erase
recovered in the v0727 corridor. Text blanks are `0x8020`; the erase blank is
the **flag-clear** `0x0020`. **No render change was needed or made** - this
slice touches the latch table, the instruction count and the call count only.

**The 38 was the frame total, not the recovered body.** This block leaves a
fixed **232-instruction native tail** in both modes (4422 - 4190 under COMMON,
4294 - 4062 in INDIVIDUAL). The tail's *call* count differs by mode: 0 under
COMMON, 6 in INDIVIDUAL. So the body carries 32 in both, and
`38 = 32 recovered + 6 tail`. Pinning 38 is what the first differential caught
(`native 4294 calls=44`).

| leg | `credits[0..3]` | singulars | reference | native |
|---|---|---|---|---|
| `indk2-c` (KICK) | `[2,2,2,2]` | 0 | 4294 / 38 | **4294 / 38** |
| `indk-c` (KICK) | `[1,2,1,2]` | 1 | 4293 / 38 | **4293 / 38** |
| `indp-c` (PUNCH) | `[3,3,1,2]` | 1 | 4293 / 38 | **4293 / 38** |

Registers and memory match on all three. `indk2` and `indp` were built from
existing idles with no patched state. Row 1 is measured too (4292 total =
4060 body + 232 tail; 38 = 32 + 6).

**A fail-open the row-2 differential alone would have hidden.** The first
version keyed the new rule on `coin_flags` alone. The COMMON row-1 post-edit
latch is mode-agnostic (`coin_mode = both`), so an INDIVIDUAL **row-1** release
arrives on the same shape and the new arm claimed it as `4062/32` - wrong by 2
instructions with **registers and memory still matching**. Negative controls
on the *neighbouring* rows are what found it:

| control | reference | native | verdict |
|---|---|---|---|
| `nega5-1` (`0x005000a5` patched 2 -> 1) | 4292 / 38 | 4292 / 38 | FULL MATCH |
| `nega5-3` / `-4` / `-5` | - | refused at `0xa6c0` | fail-closed |

`nega5-1` is a patched-state probe, not a natural-walk claim: per
`f3_f4_individual_mode_measured_v0732.md` row 1 is not reachable in
INDIVIDUAL. It does prove the 4060/32 body is right for row 1 through the
post-edit entry as well as the steady idle. COMMON regression: all six legs
(`f2-r2/r3/r4-relcl`, `f2-r3-edit`, `f2-r4-edit`, `f2-r4-cl`) unchanged.

```text
COMMON      value rows 2,3  body = 4190 - singulars,  41 calls
COMMON      value row  4   body = 4193 (preset 0) / 4186 (preset >= 1), 41 calls
INDIVIDUAL  value row  1   body = 4060,               32 calls
INDIVIDUAL  value row  2   body = 4062 - singulars,   32 calls
INDIVIDUAL  value rows 3,4,5                        refused
```

"body" excludes the 232-instruction native tail. See
`f3_individual_value_row_recovered_v0732.md`.

## v0732f INDIVIDUAL release count completes; the render is NOT recovered

> **Superseded in part by v0732g above.** Two claims here are wrong: the render
> was already recovered, and the call count is 32, not 38. The 4062 base and
> the 0/1-singular spread are correct. Kept as the measurement record.

**Evidence only; no behaviour change.** Three INDIVIDUAL value-row releases,
all built without patching state, take the count rule across the singular
domain:

| snapshot | `credits[0..3]` | rendered `{c1,c2,c4,c5}` | singulars | reference | body |
|---|---|---|---|---|---|
| `indk2-rel` | `[2,2,2,2]` | `{2,2,2,2}` | 0 | **4294** / 38 | 4062 |
| `indk-rel` | `[1,2,1,2]` | `{2,1,2,2}` | 1 | **4293** / 38 | 4061 |
| `indp-rel` | `[3,3,1,2]` | `{3,1,2,2}` | 1 | **4293** / 38 | 4061 |

```text
COMMON     value-row release body = 4190 - singulars,  41 calls
INDIVIDUAL value-row release body = 4062 - singulars,  38 calls
```

The 0-singular case is higher by exactly one - the same direction as COMMON.
Direction does not matter: KICK and PUNCH both give 4293/38.

**The base is 4062, not the 4060 the existing INDIVIDUAL branch carries.**
That 4060/32 was measured on **row 1** after the COMMON->INDIVIDUAL toggle -
a different row, a different render, 6 fewer calls. Admitting `a5 = 2` in
INDIVIDUAL must narrow the existing 4060/32 branch to `a5 == 1` first.

**The render is a different shape, not a filtered COMMON one.** Reference row
histograms, `indk2-rel` against COMMON `f2-r4-rel`:

```text
COMMON     416 writes
  5:25  6:26  7:19  8:26  9:19 11:36 13:34 15:17 17:17 19:17 21:17
  24:33 26:17 28:17 30:17 32:17 35:14 38:4 44:24 45:20
INDIVIDUAL 510 writes
  5:25  6:27  7:19  8:26  9:19 11:35 13:36 15:17 17:17 19:17 21:17
  24:31 25:18 26:18 27:18 28:18 29:18 30:18 31:18 32:18 33:18
  35:14 38:4 44:24 45:20
```

Rows **25-33 are erased** at 18 cells each (162 extra writes), row 24 drops
33 -> 31, row 13 gains 2, row 6 gains 1, row 11 loses 1. So INDIVIDUAL is not
"COMMON minus the chute section"; pinning the values needs a cell-by-cell
comparison of the reference trace - a full slice, not a follow-up edit. The
native still refuses all three, correctly. See
`f3_individual_count_completed_v0732.md`.

## v0732e F5 is ALREADY CLOSED - the v0730 premise is false

Documentation only; no behaviour or CMake change. The F5 item in
`v0730_first_action_runbook.md` is a phantom work item.

The runbook claimed `vf2_native_seventh_dispatch` "does not yet exist in
`CMakeLists.txt` (verified at v0730)". It **did** exist -
`seventh_dispatch_v0144.md` records the seventh `fa_game_info` entry at
`0x1645c` / registry `0x515200` matching the reference exactly, 36 recovered
blocks and 2,170 instructions. It was then **deliberately retargeted** to
`vf2_native_eleventh_dispatch`, because the strict sixth-dispatch base now
ends at the **tenth** entry (8 repeated scheduler entries, 870 blocks,
7,404,901 instructions) and **dispatches 7-10 are already covered per-block
inside the sixth command**, which compares all 870 blocks individually. The
eleventh test proves one further 37-block / 2,166-instruction cycle.

Reproduced:

```text
$ vf2i960 native-nth-dispatch roms/vf2 7
Checkpoint represents dispatch 10; target must be >= that value.   (exit 1)
$ vf2i960 native-nth-dispatch roms/vf2 11
Native continuation checkpoint: dispatch 10 at 0x0001645c
Native dispatch 11 validation: MATCH                             (exit 0)
```

The `7` failure is the documented intended behaviour.
`current_dispatch = scheduler_entries / 2 + 6`, so with the sixth base's 8
entries the continuation can only target 11 and up.

**How the false premise happened:** the v0730 author grepped `CMakeLists.txt`
for the literal `seventh`, found nothing, and concluded the test had never
been wired, without reading the CHANGELOG entry that explains the rename. It
propagated into two places, both corrected here and in
`native_dispatch_boundary_v0730_measured.md`. This is the **third** v0730
premise found false, after MANUAL SETTING's location and the S1 reference. A
handoff asserting a *negative* needs the same evidence standard as a positive
one, and a literal-string grep is not evidence - a rename leaves no trace.

**Remaining queue:** P1-P4. The F3/F4 INDIVIDUAL value-row release that was
listed here is **done** in v0732g - three natural frames admitted, rows 3-5
refused. `native_dispatch_endurance.md` already warns that
longer baseline runs stop exposing boundaries; the three v0732c corrections
all came from controlled input and state mutations instead. See
`f5_already_closed_v0732.md`.

## v0732d INDIVIDUAL mode is reachable, and its walk differs - F3/F4 evidence

**Evidence only; no behaviour change.** Closes F3's last item as *measured*
and lands a concrete F4 finding.

**There is no INDIVIDUAL artifact, and the names lie.** Every `*-ind*` snapshot
in `out/` reads `coin_flags = 0x00000000` at the `0x9ff8` boundary, which is
**COMMON** mode - `f1-ind` and `f1-common` are identical in the state that
matters. The leg had to be built from scratch with no state patched: walk up
one row from the row-2 idle, then the `a5 = 1` PUNCH edit, which XORs
`coin_flags ^= 1` (frame 4637, ending at `flags = 0x1`).

**F4: the INDIVIDUAL walk is not the COMMON walk.** From the INDIVIDUAL idle
at row 1, one nav-down reaches `a5 = 2` with `coin_flags = 0x1` as expected. A
**second** nav-down does not reach row 3:

```text
step 1   a5=2   flags=0x00000001
step 2   a5=0   flags=0x00000000
```

Row 2's down-neighbour in INDIVIDUAL is **row 0**, and the step also **leaves
INDIVIDUAL mode**. Rows 3 and 4 are not reachable by walking while in
INDIVIDUAL, and the selection list wraps early. So F3's "KICK -1 from
INDIVIDUAL mode" has no row-3 or row-4 instance - only row 2, possibly row 1.

**F3's last item, measured at row 2:**

| leg | mode | body | ins | calls |
|---|---|---|---|---|
| row-2 KICK edit | COMMON | 4638 | 4638 | - |
| row-2 KICK edit | INDIVIDUAL | 4506 | 4506 | - |
| row-2 KICK release | COMMON | 4189 | 4421 | 41 |
| row-2 KICK release | INDIVIDUAL | **4061** | **4293** | **38** |

`credits = [1,2,1,2]` in both - the mode changes the rendering, not the
derivation. A **fourth distinct shape**, alongside the COMMON value-row release
(4189/41) and the existing INDIVIDUAL 4060/32 figure. **The native correctly
refused it** at the time - `unsupported operation at 0x0000a6c0`, before the
block is entered.

> **Resolved by v0732g.** This row-2 INDIVIDUAL release is now admitted: the
> count completes to `4062 - singulars` / **32** body calls, and the render
> needed no change. The 38 in the table above is the frame total, not the
> recovered body. The claim below about re-deriving the digit cells and the
> `runs[]` filter was unnecessary - the cell-level diff shows both were
> already mode-aware.

Not recovered at the time of that note: one sample could not pin the count, the
PUNCH counterpart was missing, and the existing 4060/32 was measured on row 1 -
a different row with a different render. INDIVIDUAL also erases rows 24-33 and
drops the chute section, so the digit cells and the `runs[]` filter both looked
like they needed re-deriving against a reference trace. See
`f3_f4_individual_mode_measured_v0732.md`.

## v0732c two corrections: (6,40) is credits[1]; row 24 shows the SELECTED chute

Both came from states that had never been measured - the row-2 and row-4
**KICK** releases. Neither needed any state patched: the direction lives in
the nav word (`0x4` PUNCH, `0x200` KICK) with input `0x0f000004` held, so the
press frame comes from the existing idle, then settle to `0x10fa0`, cross the
frame IRQ to `0x9ff8` and patch the release latch.

### Correction 1 - (6,40) is credits[1], not credits[0]

Each digit block sets its destination with `lda` and loads its source with
`ldob`, so the mapping is read out of the instruction stream:

| cell | destination | `ldob` source | index | site |
|---|---|---|---|---|
| (6,40) | `lda 0x01000350, g9` | `0x0000332a(g4)` | **credits[1]** | `0x0005bcd8` |
| (7,40) | `0x010003d0` | `0x0000332b(g4)` | credits[2] | `0x0005bd3c` |
| (8,40) | `lda 0x01000450, g9` | `0x0000332d(g4)` | credits[4] | `0x0005bda0` |
| (9,40) | `lda 0x010004d0, g9` | `0x0000332e(g4)` | credits[5] | `0x0005be04` |

**v0731l was wrong.** `t1` is the identity at exactly two indices, 2 and 3,
and every PUNCH sample had `credits[0]` in {2, 3} - so
`credits[0] == t1[credits[0]] == credits[1]` always. The two candidates were
numerically identical in every observation: unfalsifiable, not merely
unproven. The row-2 KICK breaks it (`credits[0]` 2 -> 1, `credits[1] = 2`) and
the reference renders `'2'` with the plural `S`. The same wrong byte also fed
the singular count, which is why the instruction counter was off by one in the
same run - one cause, two symptoms.

### Correction 2 - row 24's chute slot is `0x61550 + 2 * preset`

v0732 pinned row 24 to slot 2 unconditionally - right at `preset == 1`, wrong
elsewhere. The `ldob` walk settles it, one group per five rows, each reading
its value slot then four terminator reads at the odd slot:

```text
preset 0   0x61550, 0x61551 x4,  0x61550, 0x61551 x4
preset 1   0x61550, 0x61551 x4,  0x61552, 0x61553 x4
preset 2   0x61550, 0x61551 x4,  0x61554, 0x61553 x4
```

The first group (rows 13, 15, 17, 19, 21) always reads `0x61550`; the second
(rows 24, 26, 28, 30, 32) reads `0x61550 + 2 * preset`. **Row 13 shows chute 1
and row 24 shows the selected chute**, which is why the two groups coincide at
`preset == 0`.

### Correction 3 - the a5=4 body is 4193 at preset 0, 4186 at preset >= 1

| snapshot | preset | latch | reference | body |
|---|---|---|---|---|
| `f2-r4-cl` | 0 | idle | 4425 | 4193 |
| `f2r4-k-rel` | 0 | post-edit release | 4425 | 4193 |
| `f2-r4` | 1 | post-edit release | 4418 | 4186 |
| `f2r4-a-c` | 1 | release latch | 4418 | 4186 |
| `f2r4-p2-rel` | 2 | post-edit release | 4418 | 4186 |

**The 7-instruction delta is NOT the chute render.** The render difference is
exactly one tile write - the second blank at `(24,47)`, 417 against 416, with
row 24 the only row whose count changes - and the direction is wrong for the
singular-label rule, which makes more singulars take the *shorter* handler.
The cause is unknown; both values are pinned as measured and neither is
presented as derived. The singular subtraction is deliberately **not** applied
on the `a5 = 4` path - bank 0 is `0x11`, so 4193 is already measured with two
chute singulars present.

### Result

```text
body = 4190 - (number of {credits[1], credits[2], credits[4], credits[5]}
               that equal 1)
```

18 frames match on registers, memory, instruction count and call count. The
gate moved from `preset <= 1` to `preset <= 2`, the three measured values.
Still open: the 7-instruction `a5 = 4` delta, `preset >= 3` (refused), the
INDIVIDUAL variant of that row (refused), the edit path's 4625 / 4634 / 4636
variations (all refused), and KICK -1 from INDIVIDUAL mode (not started). See
`f3_row6_credit1_correction_v0732.md` and
`f3_chute_slot_and_count_correction_v0732.md`.

## v0732b F3 row-3 release body: a COUNT of singular labels, not a table

The 4421/4422 split is a counted rule with a mechanism:

```text
body = 4190 - (number of rendered credit values that equal 1)

(6,40) <- credits[0]   (7,40) <- credits[2]
(8,40) <- credits[4]   (9,40) <- credits[5]
```

`a5 == 4` keeps its own measured 4186 and is deliberately **not** covered by
the count - one `a5 = 4` row is measured and it has no singular value, so the
effect there is unknown rather than absent.

**A hypothesis was falsified.** "`credits[3] == 3` gives 4421" is a
coincidence: `credits[3] = 3` merely happens to be the only row where
`credits[5] = 1`. Completing the domain settled it - `credits[3] = 6` also has
`credits[5] = 1` and gives **4421**. The domain was completed by finishing the
natural edit sequence (`f2-r3-e2end` / `f2-r3-e4end` are real edit-frame ends
at `credits[3] = 4` and `6`; settle to `0x10fa0`, cross the frame IRQ, patch
the release latch at `0x9ff8`), not by patching state. A separate controlled
probe at `credits[3] = 0`, where **both** derived values are 1, gives **4420** -
so it is a count, not a yes/no.

Ten release frames now match on registers, memory, instruction count and call
count: the original `f2-r2` / `f2-r3` / `f2-r4` plus `f2-r3-cl`, `f2-r3-n8-c`,
`f2-r3-n9-c`, `f2-r3-n10-c`, `f2-r3-n11-c`, `f2-r3-k1-c`, `f2-r3-c3a-e2` and
`f2-r3-c3a-e4`.

**The singular label is a different string, not a substitution.**
`write_text` at `0x007fc0` is a plain `0x8000 | char` writer with no
conditional; the choice is a computed dispatch - `cmpobl` at `0x009478`
compares the row label and `bx` at `0x00947c` jumps to a handler. The plural
and singular handlers are separate and the singular one is one instruction
shorter. That also disposes of the digit-stamper `cmpibne` sites:
`sub_0005bd04` is `stos r15` / `addo 4, g9, g9` / `be` / `balx 0x9444` with
`r15` = the credit byte OR'd with `0x8030`; there is no comparison against 1 in
the digit path.

Still open in F3: row 2 and row 4 **KICK** releases (only the PUNCH shapes are
measured), KICK -1 from INDIVIDUAL mode (the `a5 = 4` release refuses the
INDIVIDUAL variant explicitly, so it is a clean fail-closed start), and the
`a5 = 4` singular case. The edit path's own 4636/4634 variation is also still
refused, so nothing is silently accepted with a wrong count. See
`f3_row3_release_count_rule_v0732.md`.

## v0732 rows 2-4 post-edit release frames RECOVERED and proven

F2 is closed. All three measured release frames print `Snapshots match.` on
both the register and the memory-region gate, with the instruction and call
counters equal to the reference:

| leg | a5 | `preset` | reference | native | result |
|---|---|---|---|---|---|
| `f2-r2` | 2 | 0 | 4422 / 41 | 4422 / 41 | MATCH |
| `f2-r3` | 3 | 0 | 4421 / 41 | 4421 / 41 | MATCH |
| `f2-r4` | 4 | 1 | 4418 / 41 | 4418 / 41 | MATCH |

Controls re-verified unchanged: `f2-r3-edit` 4637/44 MATCH, `f2-r4-edit`
4635/43 MATCH, `f2-r4-cl` 4425/41 MATCH, and the a5 = 5 control
`f1-a5-cl-0x4` still **fails closed**.

**A harness trap had to be retracted before any of this counted.**
`vf2i960 native-resume` is native only - it calls
`vf2_native_runtime_run_until` and never invokes the reference executor
(`tools/vf2i960/commands.c:3054`). An early harness ran it twice and reported
`Snapshots match.` for all three rows, which was a self-comparison. The
reference leg must be `vf2probe --until 0xa010`; get the per-frame delta by
running the same snapshot with `--until 0x9ff8` first, since that stops
immediately and exposes the start counters. Instruction counts are part of
the contract, not decoration: `test_phase17_zero.c:611` asserts both sides
against the same expected value.

Recovered beyond the previous note's measurement:

- **The `runs[]` text is the parked state.** On the COIN/CREDIT SETTING row
  the ROM re-renders that section from live data. Rows 13 and 24 re-emit the
  **plural** label `"  COINS   CREDITS"` and stamp a packed pair over it; the
  static `"1 COIN  1 CREDIT "` in `runs[]` is exactly that render over the
  default banks, which is why parked frames never showed the difference.
- **The stamper is `sub_00060d30`**, reached by `bx` dispatch. `ldob (r5), r6`
  at `0x060d30` loads a packed byte: high nibble = coins at column 31, low
  nibble = credits at column 39, and a value of 1 also blanks that word's
  trailing `S` at column 37 / 47 - the ROM's own singular form, the same rule
  as rows 6-9. Bank 0 (row 13) uses the `0x060c5c`/`0x060c7c`/`0x060ca0`/
  `0x060cc0` instantiation of the same shape.
- **The pair table is a per-chute slot array at `0x61550`, stride 2**:
  `0x11` chute 1, `0x12` chute 2, `0x13` chute 3 ... with the odd slot zero.
  The first row of a bank reads the even slot; the other four read the odd
  zero slot, take the `0x060e00` terminator and stay blank. The trace shows
  exactly that walk: `0x61552` once, then `0x61553` four times.
- **Row 11 column 45 carries the 1-based chute number**, not a literal, so
  the hardcoded `"1"` in `runs[]` is only right at `preset == 0`.
- **The digit cell encoding is `0x8000 | ASCII`** and a blank is `0x8020`.
  The first attempt wrote the bare numeric digit and a raw `0x0020` blank;
  the differential caught it immediately as 5 differing bytes.
- **Per-row bodies are pinned, not derived**: 4190 / 4189 / 4186 for a5 = 2 /
  3 / 4, applied only on the post-edit-release latch so the shared 4190 and
  4193 branches keep their own proven values. The cause of the 4189 and 4186
  deltas is **not** disassembled.
- **The gate is validated, not relaxed.** Post-edit release credits are
  checked against the measured derivation (counter bounds plus table
  consistency at `0x5bc74` / `0x5bc84`). `preset` is admitted only for a5 = 4,
  only for values 0 and 1, and only in COMMON; everything wider fails closed.

No CTest was added: `test_phase17_zero.c` cannot host this boundary (its
harness enters at depth 1 and the chain blocks rewrite `0x50016c`, so `base`
and frame depth do not match). The gate is the ROM-backed differential. See
`f2_post_edit_release_recovered_v0732.md`.

## v0731 rows 2-4 post-edit release frames measured, still fail-closed

F2 targets are now **measured** (not recovered) for rows 3 and 4. The
release frame carries latch `{input parked, previous 0x0f000004,
released 4, nav 0}` and the deferred update splits two ways:

| row | release body | effect |
|---|---|---|
| 3 | 4189 | derived credits: `[2,2,2,2,2,2]` -> `[2,2,2,3,3,1]` |
| 4 | 4186 | `preset` 0 -> 1, credits unchanged |
| 2 | — | **not measured** (no idle at `a5 = 2`; the only artifact is past the frame wait) |

Bodies are per-row (4189 / 4186 against 4188 for the idle render), so they
must not be folded into one rule from these samples. A recovery also needs
the value-driven digit render, since `runs[]` hardcodes `"2"` at screen
(6,40) (7,40) (8,40) (9,40).

**The two blockers are now identified, not guessed.** The value write lands
at the end of the **edit** frame, so at the release entry row 3 already
carries `credits = [2,2,2,3,3,1]` and row 4 already carries `preset = 1`.
Admitting the release latch tuples does not help: row 3 still fails the
`credits[index] != 2` refusal and row 4 still fails `preset != 0u`. Those
two fail-closed checks *are* the F2 frontier, and each must be widened
against a measured rule, not relaxed wholesale.

**The value-driven digit render is fully mapped, and one guess was wrong.**
Four memory traces give `screen (6,40) <- credits[0]`,
`(7,40) <- credits[2]`, `(8,40) <- credits[4]`, `(9,40) <- credits[5]`, each
with two distinct observed values. The (7,40) cell renders `'1'` at
`credits = [3,3,1,...]` - that is `credits[2]`, **not** `credits[1]`, which is
`3`. The render happens *before* the counter write in the same frame, so each
frame renders the stale vector then updates it.

**The whole value subsystem is characterised: one shared table pair.**
The row-2 routine at `0x5bb4c` is the same shape as row 3's at `0x5bb90`,
differing only in the index byte (`credits[0]` vs `credits[3]`); both read
the tables at `0x5bc74` / `0x5bc84`. `credits[0] += delta` and
`credits[3] += delta` clamped to `[0, 14]` are the two counters; `preset` is a
clamped 0..25 counter at `0x5b770`, **not** the `mem8[0x61500 + preset]`
routine at `0x5bbd4`, which does not run on these frames. The tables have
different periods, which is why a shared arithmetic formula fit n = 3..8 and
failed at n = 9 - encode the tables. The `credits[0]` clamp bound is
**unmeasured**; do not assume 14. Row 2 is measured (UP tap from
`out/f1-a2-idle`); the earlier 4422 figure stays withdrawn. Not yet proven
differentially. Note `base` is `0x599000` at the `0xa6c0` boundary, not the
`0x59a3d0` visible in the walk snapshots. See
`f2_post_edit_release_measured_v0731.md`.

## v0726 TEST+LEFT/RIGHT per-row edits 7-14 and post-edit releases native

Edit family complete: TEST+LEFT/TEST+RIGHT (`0x0f004004`/`0x0f008004`,
prev `0x0f000000`, nav `0x4004`/`0x8004`) on all settings rows 7-14
MATCH (16 frames: packed rows 4943/4945, row-10 4961/4963, row-11
18421/18423; LEFT and RIGHT take the identical edit_delta>0 path and
differ only in latch values, CC LESS). Post-edit releases (16 frames)
MATCH via per-cursor release arms (4575/4578; row 11 via the prefix
rebuild frame `test_edrel11_entry`, 16116). Also fixed the v0725 up8
gate-ordering regression: `test_up8_entry` had been listed in the UP
single-step predicate, shadowing the dedicated 7->3 skip branch, so
the frame charged 3279 instead of 3297 and the reference stopped 18
steps short at 0x5a7b8; after the fix the 7->3 frame re-MATCHes (4596)
with an output bit-identical to the v0725 record. Next: extend the
parallel evidence tracks (targeted taint, infer_structs aggregation,
0x28918) and menu-ct snapshot housekeeping. See
`playable_test_edits_v0726.md`.

## v0725 TEST+UP full walk 10->0, 0->15 wrap and EXIT-row corridor native

UP family complete: 10->9->8->7->(skip 6/5/4)->3->2->1->0 all MATCH
(single-step 3279/3047; 7->3 skip 3297/3065; 0->15 wrap 3280/3048,
r25=source-row destinations); post-UP releases render via the same
finishes as DOWN (match_count/special-assignment) plus two new
shapes: row-0 release via exit_control (3276/3044/38, r25=0x01001398,
CC GREATER intact) and row-15 EXIT stable via initialize
(r25=0x01001298, CC EQUAL). Probe calls-delta overcounts by 6 vs the
block contract — differential is authoritative. Fail-closed: DOWN at
row 15. Next: per-row LEFT/RIGHT edits on rows 7-14. See
`playable_test_up_walk_complete_v0725.md`.

## v0724 TEST+UP cursor 14->13->12->11->10 corridor native

UP family, batch 1: four TEST+UP advances (`0x0f002004`/`0x0f000000`/0/
nav `0x2004`) MATCH on the observed exit at 3279 steps each (3047
body — 3 steps shorter than DOWN single-step) with r25 = source-row
destination and g0=-1; post-UP releases (UP-flavored latch triple
`0x0f000000`/`0x0f002004`/`0x2004`) render via the same finishes as
their DOWN counterparts (match_count for 13/12, special-assignment
for 11/10); 12-frame UP-walk all MATCH. CC NONE exception extended to
the UP input. Next: 10->9 UP (measured, failure+probe captured),
9->8, 8->7, the 7->3 UP skip, 3->2, 2->1, 1->0, row-0 UP boundary;
then per-row edits. See `playable_test_up_walk_batch1_v0724.md`.

## v0723 TEST+DOWN cursor 13->14 and cursor-14 corridor native

Last settings row (packed bit 6): 13->14 DOWN MATCHes on the observed
exit at 3282 steps (3050 body) with r25 = row-13 destination
0x01001098; cursor-14 release + idle render via match_count
(predicted shape proven by MATCH, r25=0x01001198, 45-frame chain all
MATCH). All settings rows 7-14 now have proven stable corridors;
rows 4/5/6 are advance-skipped by construction; row 15 (EXIT) is the
only unvisited row. Next: 14->15 DOWN into EXIT (fail-closed, failure
state captured), UP family, per-row edits. See
`playable_test_down_cursor14_v0723.md`.

## v0722 TEST+DOWN cursor 12->13 and cursor-13 corridor native

Row 13 (packed bit 4): 12->13 DOWN MATCHes on the observed exit at
3282 steps (3050 body) with r25 = row-12 destination 0x01000f98;
cursor-13 release + idle render via match_count (predicted shape
proven by MATCH, r25=0x01001098, 42-frame chain all MATCH). Routing:
nav10 bypasses the packed-flag finish (guard extended). Next: 13->14
DOWN into the last settings row (fail-closed, failure state
captured), then 14->15/EXIT, UP family, per-row edits. See
`playable_test_down_cursor13_v0722.md`.

## v0721 TEST+DOWN cursor 11->12 and cursor-12 corridor native

Row 12 (packed bit 5): 11->12 DOWN MATCHes on the observed exit at
3282 steps (3050 body) with r25 = row-11 destination 0x01000e98;
cursor-12 release + idle render via match_count (predicted shape
proven by MATCH — packed-bit rows 7/8/9/12 all render stable frames
via match_count, not the packed finish; r25=0x01000f98; 39-frame
chain all MATCH). Routing: nav9 bypasses special-assignment (guard
extended). Next: 12->13 DOWN (fail-closed, failure state captured),
then 13->14, UP family, per-row edits. See
`playable_test_down_cursor12_v0721.md`.

## v0720 TEST+DOWN cursor 10->11 and cursor-11 corridor native

Row 11 (packed bit 2, but packed_bit=-1 for a5=11): 10->11 DOWN
MATCHes on the observed exit at 3282 steps (3050 body) with r25 =
row-10 destination 0x01000d98; cursor-11 release + idle render via the
special-assignment finish (predicted shape proven by MATCH,
descriptor-driven r25=0x01000e98, 36-frame chain all MATCH). Routing:
nav8 bypasses the special-assignment branch (new guard); spill chain
refactored from a 16-level nested ternary to an if/else chain
(identical order, proven by differentials). Next: 11->12 DOWN
(fail-closed, failure state captured), then rows 12-14, UP family,
per-row edits. See `playable_test_down_cursor11_v0720.md`.

## v0719 TEST+DOWN cursor 9->10 and cursor-10 corridor native

String-indexed settings row: 9->10 DOWN MATCHes on the observed exit
at 3282 steps (3050 body) with r25 = row-9 destination 0x01000c98;
cursor-10 release + idle render via the special-assignment finish
(3277 steps, string glyphs + arrow at 0x01000d98, 33-frame chain all
MATCH). The initial match_count prediction for this row was wrong and
the differential caught it pre-commit; cursor-10 keeps the
descriptor-driven r25 with the standard stable overrides. Next:
10->11 DOWN (fail-closed, failure state captured), then rows 11-14,
UP family, per-row edits. See `playable_test_down_cursor10_v0719.md`.

## v0718 TEST+DOWN cursor 8->9 and cursor-9 corridor native

Third packed-bit settings row: 8->9 DOWN MATCHes on the observed exit
at 3282 steps (3050 body, single-step path) with r25 = row-8
destination 0x01000b98; cursor-9 release + idle render via
match_count (predicted shape proven by MATCH, r25=0x01000c98,
30-frame chain all MATCH). Same routing pattern as nav5/cursor8.
Next: 9->10 DOWN into the string-indexed row (fail-closed, failure
state captured), then rows 10-14, UP family, per-row edits. See
`playable_test_down_cursor9_v0718.md`.

## v0717 TEST+DOWN cursor 7->8 and cursor-8 corridor native

Second packed-bit settings row: 7->8 DOWN (`0x0f001004`/`0x0f000000`/0/
nav `0x1004`, a5 7->8) MATCHes on the observed exit at 3282 steps
(3050 body, single-step path) with r25 = row-7 destination 0x01000a98;
cursor-8 release + idle render via match_count (predicted shape proven
by MATCH, r25=0x01000b98, 27-frame chain all MATCH). Routing: the
nav5 frame bypasses match_count (flag-gated arms) and the packed-flag
finish (new `test_nav5_entry == 0` guard — first advance from a
packed-bit row); base-combo paths unchanged. Next: 8->9 DOWN
(fail-closed, failure state captured), then rows 9-14, UP family,
per-row edits. See `playable_test_down_cursor8_v0717.md`.

## v0716 TEST+DOWN cursor 3->7 (advance-skip) and cursor-7 corridor native

Rows 4/5/6 carry the 0x200 advance-skip flag (0x5b340 row table read
from the oracle's render), so 3->7 DOWN (`0x0f001004`/`0x0f000000`/0/
nav `0x1004`, a5 3->7) skips three candidates and MATCHes on the
observed exit at 3300 steps (3068 body: +6 steps per skip iteration,
calls stay 37/43 — the skip loop is inline); cursor-7 release + idle
render via match_count (3277, 24-frame chain all MATCH). Rules: r25 =
row-3 destination 0x01000598 on nav4; cursor-7 stable r25=0x01000a98
(off-grid like row 3); stable frames at packed-bit rows take
match_count, not the packed finish (base-combo paths unchanged). All
16 row destinations now measured. Next: 7->8 DOWN (pre-measured
r25 row pins), UP family (fail-closed verified), per-row edits on
rows 7-14. See `playable_test_down_cursor7_v0716.md`.

## v0715 TEST+DOWN cursor 2->3 and cursor-3 corridor native

2->3 DOWN (`0x0f001004`/`0x0f000000`/0/nav `0x1004`, a5 2->3) takes the
observed exit (same 3282-step tail as 0->1/1->2; skips match_count only
via the exact combo) and MATCHes; cursor-3 release + stable idle render
via match_count (3277, 21-frame chain from sixth-fresh all MATCH).
Rules: r25 = row-2 destination on nav3; cursor-3 stable needs an
explicit r25 override — row 3's text destination (`0x01000598`, label
`0x0100059c`) is off the `0x100` row grid that served rows 1/2; the
a5=3 test-combo routes to match_count, base-combo difficulty path
unchanged. Next: 3->4 DOWN (row-4 destination must be measured), UP,
per-row edits; attract stays device-blocked (v0354/v0366). See
`playable_test_down_cursor3_v0715.md`.

## v0714 TEST+DOWN cursor 1->2 and cursor-2 corridor native

1->2 DOWN (`0x0f001004`/`0x0f000000`/0/nav `0x1004`, a5 1->2) takes the
observed exit (same 3282-step tail as 0->1; `a5 in {1,2}+nav` skips
match_count only via the exact combo) and MATCHes; cursor-2 release +
stable idle render via match_count (3277, chained ct5->ct9). Rules:
oracle nav decode is mask `0x08001008` (0x1004 decodes +1 like 0x1000;
admitted exactly); r25 = row-1 destination on nav2; cursor-2 needs no
r25 override (selection-based pin already rows correctly). Next:
2->3 DOWN, UP, per-row edits; attract stays device-blocked
(v0354/v0366). See `playable_test_down_cursor2_v0714.md`.

## v0713 0x28918 curve/keyframe evaluator native (counter!=1 route)

The 60-vertex evaluator runs natively via the `0x28270` call, proven
by a committed 4-row live differential from
`out/player-14288-natres.vf2snap` (F0/F1 tables, counters 0/2/30;
step/call/ret lockstep + full live-state equality at `0x28274`).
Rules: `(g11)[g12]` is a loop-invariant swap temp (any scratch
faithful); counter!=1 skips the status test (bit0 unread on route);
per-mode step census (copy 10/zero 12/skip 11/lerp 49). Fail-closed:
null table, mode 5 (no witness in 1082 snapshots), exhausted walks,
modes >6, fighter bit6 set, `0x281b0`/`0x28208` float heads,
post-`0x28274` continuation (interpreter-exact). See
`fa_player_28918_live_v0713.md`.

## v0712 TEST+DOWN navigation native (cursor 0->1, release, stable idle)

TEST+DOWN (`0x0f001004`, nav `0x1000`) advances the submenu cursor
0->1 natively (4952/4952 insns MATCH); the release triple
(`0x0f000000`/`0x0f001004`/`0x1004`) and settled idle triple render
cursor 1 via the match_count finish (3277 steps, chained t3->t6
MATCH). New reusable rule: dispatch `r14` = RAM `0x500020` frame
counter minus one (prefix bumps after loading the oracle's `g8`;
3 gate snapshots + 4 end states agree; fail-closed on zero). CC NONE
on the nav frame (keyed on input, cursor is overwritten first).
Next: cursor 1->2 DOWN (new combo, match_count exit), then per-step
to EXIT; UP/edits unmeasured. See
`playable_test_down_cursor1_v0712.md`.

## v0711 0x28184 bit-20-set siblings native; counter/curve -> 0x28918 pinned

Bit-20-set S0/S1/S2 reach `0x28268` in 11/13/15 (same +2/+4 sibling
deltas, merging a step earlier via `0x281cc`; native 10/12/14) with
complete live-state equality, retiring the unmeasured-combo refusal.
`counter != 1` (via `0x28270 call 0x28918`) and bit-20-clear
`curve != 0` (via the `0x28208` table path) both leave the head for
the 25-block float/transform function `0x28918` (also the v0707 float
path's join point); pinned in-test as oracle-`0x28944` vs native
refusal. Recovering `0x28918` from the live lift fixture is the next
28184 slice. See `fa_player_28184_bit20set_v0711.md`.

## v0710 TEST-held GAME ASSIGNMENT entry native (selector 0x11, a4=0x84)

The TEST-button frame on the GAME ASSIGNMENT cursor is fully native:
37 blocks, 5180/5180 instructions, strict MATCH through the second
scheduler. Three measured gaps closed in existing scaffolding, all
scoped to the `(input,previous)==0x0f000004 && nav==0 && a5==0` combo:
index4 gate widening (latch values unread on this path), CC-poststate
leave-intact (tail `cmpibne 1,g0` ends GREATER), and caller-frame
restore of `r14/r15` plus entry snapshots of `g1/g2/g6` and the
`0x5ff684` g1 spill slot (whole dispatch runs in sub-frames).
Siblings (nav/edit variants, TEST release) stay unsupported. 102/102
ctest green. See `playable_test_held_index4_v0710.md`.

Follow-up in the same note: the TEST-released triple
(`0x0f000000`/`0x0f000004`/released-bit2) and the settled idle triple
(`0x0f000000`/`0x0f000000`/0) take the identical path and are admitted;
submenu idles stably native. Next defined combo: TEST+DOWN
(nav `0x1000`, navigation_delta=+1 with TEST-held latches).

## v0707 0x28184 head siblings native: S1/S2 join S0 at 0x28268

The `0x28184` branch-only head is fully mapped (bit17 x bit0 x
edge==counter, counter == 1): taken-17 (S0, was native), taken-0
(S1, +2 steps, `r14` loaded), cmpobe-taken (S2, +4 steps,
`r13`/`r14` loaded) all merge through the `0x281c8`/`0x2825c`
tail to `0x28268` with complete live-state equality (6-row ROM
matrix: 5 F0 + F1 readout; tail EQUAL pinned on every fighter,
retiring the F1-only NONE hack). The float fall-through stays
unsupported with its own fail-closed pin (reference provably
reaches `0x281b0`). Two latent holes closed: status-bit0-set
`bbs` shape and bit20-set siblings (unmeasured combos now
refused). See `fa_player_28184_head_siblings_v0707.md`.

## v0706 downstream dual-base: field_0008 new; 0018/0020/0000/01b1/1200 dual

All-true `0x27ce0` guard drive runs 4811 steps into `0x179xx` caller
code touching both fighters (615 fighter-window accesses).
`field_0008` (4B R) is new, dual-base from birth (same ip `0x10e3c`).
`0018`/`0020` dual (same-ip-both R `0x1f274`/`0x1f278`, F0 RW
elsewhere), `0000` dual-base R (W F0-only), `01b1` dual-base R,
`1200` dual-base W, `01a4` fourth window. `0804` third window but
still fighter0-only; `0bdc` untouched downstream; `186c-188c`
extension recorded with struct change deferred. g7-swap F1 subject
faults at `0x28944` (measured negative, fail closed). See
`fa_player_downstream_dual_base_v0706.md`.

## v0702-v0704 fighter fields: 001c dual-base; geometry attributed; lift witness defined

`field_001c` (4B) is dual-base (coli `0x239bc` symmetric reads plus
player-corridor RW); `01a8` dual-base corroborated; `01a4` dual-base
in a third window (coli midbody tail). `0804`/`0bdc` corroborated in
the lift window but still fighter0-only. New note-only candidates:
`0c4c`/`0c4e` (27ce0 guard immediates), `0be6`, `002c`/`0034`/`0080`,
and the `186c-1880` word cluster. Geometry chain attributed exactly
(`28268 -> 28780` once; `2901c` x3; `29414` after; `27b5c` 5-station
sequence; `176a0` x16 sweep). The `0x27ce0` lift guard shape is
measured (`1aa==1 && 0c4e==1 && 1a8==word(0c4c)` else `28184` chain)
with a bounded 2x2x2 differential contract; no native physics claimed.
See `fighter_candidate_dual_base_v0702.md`,
`fa_player_geometry_call_attribution_v0703.md`,
`fa_player_lift_witness_v0704.md`.

## v0701 player corridor: nonzero entry normalized, three candidate fields added

Driving admitted mask `0x59f` at corridor entry `+0x1a4` produces the
identical 1622/4/4 stream with final `+0x1a4 == 0x200`: the 0x14288
corridor normalizes nonzero entry state, so frontier item "19ef8
nonzero-state siblings" is retired as a measured negative on top of
the v0690 mask-family proof; remaining player frontier is 0x29414
non-zero, geometry after 0x28780, and physics/hitboxes. A fresh
pre14288->0x10dcc memory trace adds provisional `field_001c` (4B),
`field_0804` (4B), `field_0bdc` (1B census) with single-corridor
provenance, upgrades 0000/01a4/01a8 to RW, and records 01aa
byte-substructure without changing its width. See
`decomp/i960/notes/fa_player_19ef8_nonzero_entry_v0701.md` and
`decomp/i960/notes/fa_player_corridor_structs_v0701.md`.

## v0700 `fa_coli` bilateral 6/6 admitted; `field_0821` matrix fully native

The last `field_0821` gap is closed: bilateral (6,6) is native with
complete live-state equality at its measured 9528/18/19. Section-split
reference shows fully standard structure (2298 regions 20/20 via the
scan-6 ordering-fail tails, 2404 31/31, non-call 9488), and the native
decomposition matches exactly (ordering-fail bodies 18/18, F0-special
-1 on the uniform shell, midbody rest identical to (2,6)), so the
v0692 fail-closed pin (gate + test) is removed and the full 49-pair
grid asserts equality. The single + bilateral `field_0821` matrix
(820 == 0) has no pins left. See
`decomp/i960/notes/fa_coli_whole_task_scan821_bilateral66_v0700.md`.

## v0699 `fa_coli` `field_0820 != 0` section battery: structure decomposed, pins preserved

Reference section splits for the test_one `f0` (9393: 2298 8/16,
2404 37/15, non-call 9369) and `both` (9528: 2298 16/16, 2404 37/31,
non-call 9496) shapes show `F0_820 = 1` costs +8 over the matrix
analogs (+6 in the F0-side 0x22404 call, +2 shell/rest remainder),
matched natively in totals and live-state with no source change
(2404a body-35 path size-exact; `both` via the measured 110-tail early
return + preserved 820-scoped +2). Residual named explicitly: the two
internal region-vs-path diffs are not instruction-diffed. See
`decomp/i960/notes/fa_coli_whole_task_820_battery_v0699.md`.

## v0698 `fa_coli` scan-821 joint refit landed; F1 scan-2 admitted, 6/6 still pinned

The v0696/v0697 joint refit is implemented and proven. The scan-0
fall-through `0x22298` child is trace-exact (body 14, 15 in-call
including `ret`), the spurious single-live +1 dispatch compensation is
removed, and the both-live +2 is removed for the measured
`field_0820 == 0` matrix (kept narrowly for `field_0820 != 0`
bilaterals, whose distinct 0x22404/shell structure the matrix battery
does not cover — the test_one `both` pin keeps its proven +2). Every
shell gate is re-derived from section-split reference data under the
measured invariant that everything-except-2298-calls is
scan-independent (9361 single / 9488 both): the bilateral F0 adjust now
covers scans {0,1,3,4,5} uniformly, the bilateral F1-special -1 is
gone, the F0-special -2 is relaxed to -1, the single-live F1 scan-5/6
adjust is gone, and the F0-single-5 -1 lives in the shell (its old
midbody pair refuted by scan-identical 0x22404 regions) instead of the
midbody. The midbody long-resolver `+1 when c_calls != 0` is removed
(the measured dispatch is cmpobe/cmpobe/mov/mov, already covered).
Single-live F1 scan 2 is admitted and lands its measured 9392/17/18
with complete live-state equality; bilateral 6/6 stays refused at the
admission gate (unmodeled 20-step scan-6 ordering-fail tail). The
`field_0820 != 0` world (native 2404a body-35/40 shapes) is explicitly
out of scope and keeps status quo ante pending its own section
battery. See
`decomp/i960/notes/fa_coli_whole_task_scan821_joint_refit_v0698.md`.

## v0696 `fa_coli` single-live inactive scans recovered; F1 scan-2 pinned fail-closed

The inactive fighter's `field_0821` is fully inert in single-live
shapes (identical absolute counters across inactive scans 0-6 on
both sides), and no native single-live gate constrains it, so every
measured cell is native with full live-state equality — except
single-live F1 scan 2 (`9392/17/18` reference, native `9393`).
Section-split traces prove its midbody children reference-exact
while the shell keeps the scan-0-shape rest +1 that the scan-0
fall-through child undercount requires; a shell correction would be
curve-fitting on identical shells, so the shape is refused at the
admission gate pending the joint refit (child 13->14, single +1->0,
rebalanced special gates). The scan-0 child decomposition itself is
now also measured. See
`decomp/i960/notes/fa_coli_whole_task_scan821_f1_single2_v0696.md`
and
`decomp/i960/notes/fa_coli_whole_task_scan821_scan0_child_decomp_v0696.md`.

## v0695 `fa_coli` whole-task residual scan mixes recovered

The v0694 residual bilateral frontier is native: whole-task trace
alignments prove the opponent-side scan-2/6 and double-special mixes run
shells instruction-identical to their admitted scan-0/scan-5 neighbors
with divergence confined to a `0x22298` call region (window deltas equal
the measured per-side rule deltas), so the measured F1-special `-1` gate
now accepts opponent scans `{2, 5, 6}` and the F0-special `-2` gate
covers any opponent scan. The whitelist admits 9530/9531/9533/9534. The
entire measured bilateral `field_0821` matrix except 6/6 is recovered
under the additive rule; 6/6 keeps its reference-exact fail-closed pin
(now enforced at the shell admission gate, since the whitelisted 9531
would otherwise accept it). See
`decomp/i960/notes/fa_coli_whole_task_scan821_residual_v0695.md`.

## v0694 `fa_coli` whole-task additive scan-821 rule; scan-3 mixes recovered

The complete bilateral `field_0821` scan matrix is measured (48 pairs x
`field_0822` sweep `{0, 1, 16, 256}` plus single-live witnesses, 502
cells) and fits the additive per-side rule `9520 + delta(F0) +
delta(F1)` with `delta = {2: +7, 5: +6, 6: +4, 0/1/3/4: +0}`
(single-live `9385 + delta(active)`) with zero misses. Whole-task traces
prove scan-3 streams instruction-identical to scan-0 on both sides (0
divergent steps) and `(2,3)` identical to `(2,0)`, so the measured
quick-tail and F0-special shell gates now admit scan 3: the bilateral
scan-3 mixes, `(2,3)`/`(6,3)` and the single-live scan-3 witnesses are
native with full live-state equality. Two compositions whose previous
accounting produced wrong-but-whitelisted totals (F1 scan 2 with F0 in
`{0,1,3,4}`; `(6,5)`) are now explicitly fail-closed; the remaining
unproven compositions — opponent-side scan-2/6 mixes without an F0-side
special, the double-special mixes, and `(6,6)` (v0692) — are pinned with
exact rule-derived reference counts AND `VF2_ERROR_UNSUPPORTED` pending
trace-backed opponent-side corrections. See
`decomp/i960/notes/fa_coli_whole_task_scan821_additive_v0694.md`.

## model2recomp-guided interrupt acknowledge 0x00000d30

The external static lifter identified 0x00000d30 as an independent interrupt
entry. Its four measured instructions are now recovered in C with a strict
entered-frame precondition: lda 0x00e80000,r4, subo 5,0,r5,
st r5,(r4), and ret, producing 0xfffffffb at the acknowledge port and
returning to the measured 0x00000040 continuation. A unit differential test
compares CPU state, procedure return accounting and mutable Model 2A state.
This is a low-level interrupt slice, not a claim about the neighboring
0x00000e10/0x00000e30 handlers; those remain unsupported until their dispatch
conditions and side effects are measured.

This document catalogs major unobserved execution paths and unrecovered
subsystems in Virtua Fighter 2 Version 2.1. The accepted clean-room corridor now
runs through the eleventh-dispatch validation corridor, but it remains one evidence-backed
sequence rather than a complete game implementation. Unsupported paths return
`VF2_ERROR_UNSUPPORTED` instead of falling back to i960 interpretation.

## v0690 `fa_player` `0x19ef8` mask family audited and continuously proven

The 49-value `state_ok` enumeration is now a declared table with the
identical accept/reject set; the residual A3 question ("derive one rule")
closed with a measured negative: the accepted set is non-monotone
(`0x11f` is a strict subset of admitted `0x59f` yet stays fail-closed), so
no subset/bitmask predicate can reproduce it and the enumeration is the
honest recovery.  Repaired three stale negative controls that used
measured masks as their supposedly-unsupported neighbor (`0x9f`,
`0x19f`, and the default sweep's `0x1f` tail), all now driving the
reserved control bit 12 that appears in no row.  Added `--mask-family`
(49 rows x 16 branch subsets + 49 controls), registered as
`vf2_player_4505_mask_family_differential`, plus a ROM-independent unit
test pinning the enumeration's shape.  See
`decomp/i960/notes/fa_player_19ef8_mask_family_audit_v0690.md`.

## v0728 `fa_game_info` positive bit-6 full symmetric matrix + compact rule

The complete positive state-8 bit-6 symmetric space was swept from a fresh
`0x164ac`-boundary scenario: all 512 bit-6-present compositions over bits
1,2,4,6,8,21,26,29,30,31, each through the 12-case matrix (uni-0, uni-1 and
bilateral distributions x countdown 0/1 x mode-bit-6 0/1) = 6144/6144
native-exact, zero diffs. The committed 15-entry high triple/quad table
proved to be exactly all C(5,3)+C(5,4) triples/quads with bit6+bit8 and no
lows, so it folded into the structured predicate as counted
three/four-high-bit arms (full-domain 2048/2048 equivalence proven by
committed `decomp/i960/tools/prove_bit6_compact.py`); the table is deleted
with no behavior change, re-proven by all 54 admitted-mask matrices plus a
64-mask excluded boundary sample on the new binary. Unilateral mixed
compositions outside the symmetric sweep stay fail-closed. See
`decomp/i960/notes/game_info_18644_positive_bit6_compact_v0728.md`.

## v0689 `fa_game_info` positive bit-6 gate is an accounting selector

The positive state-8 bit-6 predicate `measured_positive_state8_bit6_mask` was
measured against pristine `master` for the families `v0127` documents as
fail-closed: isolated/pairwise high-bit masks without bit 8, high-bit masks
mixed with low bits, and wider high-bit triples/quads. Every tested composition
matched the ROM across the three physical distributions, both countdown values
and both mode-bit-6 settings, with snapshot, counter and live-state equality.
The predicate therefore selects the mask-specific dispatcher *accounting*
corrections rather than admitting or rejecting the corridor, and no behaviour
change results from widening it. No code change was committed; the residual
question is whether the hand-written correction mask list can be replaced by a
compact predicate that preserves those corrections. The exhaustive-run driver is
`decomp/i960/tools/validate_game_info_positive_bit6_sweep.py`. See
`decomp/i960/notes/game_info_18644_positive_bit6_gate_scope_v0689.md`.

## v0693 bilateral scan mixes recovered

The bilateral mixes with fighter-0 scan 2/6 and fighter-1 scan 1/4 are
now native: `(2,1)`, `(2,4)` at `9527/18/19` and `(6,1)`, `(6,4)` at
`9524/18/19`, each across the `field_0822` sweep `{0, 1, 16, 256}` with
full live-state equality (16 cells). Whole-task instruction-trace diffs
prove each reference stream instruction-identical to its F1-scan-0
counterpart (`cmpibne 2` at `0x22334` takes for F1 scans 0, 1 and 4
alike), so the measured bilateral `-2` shell correction covers them
with no new constant and no child/whitelist change. The single-live
sub-clause is untouched; F1 scans 2/5/6 in these bilateral slots, the
symmetric F0-scan-1/4 column and nonzero scans on inactive fighters
remain fail-closed. See
`decomp/i960/notes/fa_coli_whole_task_scan821_mixes_v0693.md`.

## v0692 bilateral 6/6 measured fail-closed attribution

The bilateral `field_0821 = 6/6` shape is now precisely decomposed and
pinned fail-closed. The reference reaches `0x10dcc` at `9528/18/19`
across the `field_0822` sweep `{0, 1, 16, 256}`, with the only state
delta versus the admitted 6/0 neighbor (`9524/18/19`) being
`fighter0+0x6dc == 0xffff`. Full-trace diff proves the whole-task
streams are instruction-identical outside the first `0x22298` call:
call 1 takes the scan-6 ordering-fail tail (20 steps) where 6/0 takes
the 16-step scan-0 quick tail (`+4`), and call 2 is an identical 20-step
span in both. Native counts `9531` (`+5` children bodies 18 vs 13 plus
the `+2` bilateral shell gate keyed on F1 scan 0, against the true `+4`),
and `9531` is not whitelisted, so the composition returns
`VF2_ERROR_UNSUPPORTED`. Admitting it would need differential shell
corrections on trace-identical streams or a joint refit of the scan-0
child and every admitted scan-0 correction — both rejected. The
reference measurement and the fail-closed behavior are now pinned by
`test_bilateral_66_unsupported` (4 sweep cells). Resolving the residual
`+1` child-relative gap needs an independent trace-proven decomposition
of the scan-0 quick-tail child against the shell base. See
`decomp/i960/notes/fa_coli_whole_task_scan821_bilateral66_v0692.md`.

## v0691 `fa_coli` whole-task `field_0821 = 6` recovered

The v0689 measured scan-6 shapes are now native: `9389/17/18` (fighter-0
single live), `9524/18/19` (fighter-0 bilateral) and `9389/17/18` (fighter-1
single live), each proven across the measured `field_0822` sweep
`{0, 1, 16, 256}` with full live-state equality. Whole-task instruction-trace
diffs against the committed scan-2 and F1 scan-5 witnesses proved the
reference streams are identical except the tests skipped at `0x2232c` (three
for scan 2, two for scan 5), so the measured scan-2 shell `-2` and F1 scan-5
`-1` accounting corrections cover scan 6 as well; that residual is the v0689
`+2` attribution, now closed. The ordering-fail child admits scan 6 with body
18 and the whole-task whitelist admits both counter shapes. The measured
bilateral 6/6 shape (`9528/18/19`, first-call `0xffff` tail, final state
delta vs 6/0 is exactly `fighter0+0x6dc == 0xffff` and `+4` instructions)
remains fail-closed: the recovered children are exact for it, so the residual
`+3` is pre-existing shell/child modeling gap corrections measured on other
shapes, not new semantics to stack blindly. Other unmeasured scan values and
compositions remain fail-closed. See
`decomp/i960/notes/fa_coli_whole_task_scan821_f0_scan6_recovered_v0691.md`.

## v0689 `fa_coli` whole-task `field_0821 = 6` measured boundary (superseded)

The parked `0x221e8` snapshot with fighter-0 `field_0821 = 6` was measured
independently: `9389/17/18` (fighter-0 scan, single live) and `9524/18/19`
(fighter-0 scan, both live), confirming v0686. The ROM branch at `0x2232c`
sends `r6 == 6` straight to the `0x2233c` loop entry, skipping the three tests
scan 2 walks, and the measured zero ordering then takes the same `0x223a8`
`0xffff` tail three instructions shorter. The v0689 residual `+2` attribution
question was closed by trace diff in v0691: the reference shell/tail streams
are instruction-identical to scan 2, so the measured scan-2 shell correction
applies, and both shapes are now native. See
`decomp/i960/notes/fa_coli_whole_task_scan821_f0_scan6_v0689.md` and
`decomp/i960/notes/fa_coli_whole_task_scan821_f0_scan6_recovered_v0691.md`.

## v0688 whole-task `fa_coli` stale-empty witness `9398/17/18`

The complete `0x000221e8` → `0x00010dcc` corridor now admits one additional
ROM-backed shape: fighter 0 `field_01a4 = 0x100`, `field_0820 = 1`,
`g13 = 0x00514940`, and the measured `0x005149cc = 0xffff` setup. The first
`0x22404` contact query is a stale-slot, empty-result path; the reference
returns zero there, and the previous native gate incorrectly rejected index 1
for that specific stale-empty join. Native and reference now match the full
state at `9398` instructions, 17 procedure calls and 18 returns. Other
stale-empty combinations remain fail-closed. See
`decomp/i960/notes/fa_coli_whole_task_9398_v0688.md`.

## v0687 liftkit-guided `fa_player` `0x27ce0` gate

The optional external i960 lift was used to expose the four-load gate before
the existing `0x27d00` bridge. The equal-selector shape (`+0x1aa == 1`,
`+0xc4e == 1`, `+0xc4c == +0x1a8`) is now native-pinned: it returns at
`0x1abf8` after 9 instructions including the call, with the measured equal
condition state and full ROM-backed live-state equality. The live `0x505`
shape still takes the `+0xc4e != 1` branch to `0x27d00`; unmeasured gate
shapes remain fail-closed. The adjacent `0x27cc8` lift only corroborated the
already recovered 36-word `cvtri/stis` tail. See
`decomp/i960/notes/fa_player_27ce0_gate_v0687.md`.

## v0686 measured `field_0821 = 2` F0 neighbors

Two additional ROM-backed witnesses now cover fighter-0 `field_0821 = 2`
with fighter 1 inactive and with both bit-8 flags active. They match native C
at `9392/17/18` and `9527/18/19` respectively, including full live-state
equality through `0x10dcc`. The measured correction removes two accounting
instructions in each shape. The neighboring `field_0821 = 6` path reaches a
different midbody branch at `0x22210` and remains explicitly unsupported.
See `decomp/i960/notes/fa_coli_whole_task_scan821_f0_v0686.md`.

## v0685 measured bilateral scan composition matrix

The same fixture now covers all 16 combinations of fighter-0 and fighter-1
`field_0821` values `0/1/4/5` with both bit-8 flags set. The reference adds
one measured cluster, `9532/18/19`, when both fighters select scan-5; one
fighter selecting scan-5 produces `9526/18/19`, and all other combinations
remain `9520/18/19`. Native C matches every case through `0x10dcc` with
complete live-state equality, including the newly admitted `9532` task gate.
See `decomp/i960/notes/fa_coli_whole_task_scan821_bilateral_v0685.md`.

## v0684 measured `fa_coli` fighter-1 scan matrix

The parked whole-task fixture now also covers the mirrored 128-case domain
with fighter-1 `field_0804` bit 15, `field_0821` values `0/1/4/5`, and
`field_0822` values `0/1/16/256`. The ROM again produces the five measured
clusters and native C matches every case through `0x10dcc` with complete
live-state equality. The fighter-1 scan-5 witnesses required a separately
measured one-instruction correction in the single-live and bilateral shapes.
Other object fields and unmeasured flag/scan combinations remain fail-closed.
See
`decomp/i960/notes/fa_coli_whole_task_scan821_f1_matrix_v0684.md`.

## v0682 native game-update boundary

`vf2_game_run_native_frame` is now explicitly validation/oracle-only. The
normal `vf2_game_update` path performs an early preflight and returns
`VF2_ERROR_UNSUPPORTED` without changing frame, audio, or CPU state when an
i960 runtime is attached but the portable gameplay pipeline is absent. This
prevents the current recovered executor from becoming an accidental game-loop
dependency. A complete native fighter/match implementation remains open.

## v0683 measured `fa_coli` scan matrix

The parked whole-task fixture now covers all 128 combinations of fighter
bit-8 flags, fighter-0 `field_0804` bit 15, `field_0821` values `0/1/4/5`,
and `field_0822` values `0/1/16/256`. Every reference case reaches
`0x10dcc` and matches native C with complete live-state equality. The compact
accounting rule has five measured outcomes (`9214`, `9385`, `9391`, `9520`,
`9526`, with the existing call/return shapes). Values outside this matrix,
including simultaneous fighter-1 field variants and unmeasured scan values,
remain fail-closed. See
`decomp/i960/notes/fa_coli_whole_task_scan821_matrix_v0683.md`.

## v0681 measured bit-15/`field_0822 = 1` neighbors

The whole-task fixture now covers three further measured combinations:
fighter-1 bit 8 with fighter 0 bit 15 at `field_0804` (`9385/17/18`),
both fighters bit 8 with the same bit-15 field (`9520/18/19`), and the
both-live scan-5 form with `field_0822 = 1` (`9526/18/19`). All finish at
`0x10dcc` with full live-state equality. Other combinations remain
fail-closed until measured.

## v0680 measured scan-5 `field_0822` neighbors

The whole-task fixture now also proves the scan-5 neighbors with
`field_0822 = 16`: the fighter-0 bit-8 shape remains `9391/17/18`, and the
fighter-1 bit-8 mirror remains `9385/17/18`. Both finish at `0x10dcc` with
full live-state equality. This expands measured coverage only; unmeasured
neighboring field combinations remain fail-closed.

## v0679 measured `fa_coli` both-live bit-15 sibling

The whole-task fixture also covers the measured both-live shape with bit 8 set
on both fighters, fighter 0 `field_0804 = 0x00008000`, and fighter 0
`field_0820 = 0`, `field_0821 = 0`, `field_0822 = 0`. The first contact query
takes the measured shorter scan path and the task exits through the same
zero-contact tail. Native and ROM match at `9520/18/19` through `0x10dcc`,
including live-state equality. Other bit-15/order combinations remain
fail-closed. Evidence is recorded in
`decomp/i960/notes/fa_coli_whole_task_both_bit15_v0679.md`.

## v0678 measured `fa_coli` scan-5 sibling

The whole-task fixture now covers the measured single-live shape where fighter
0 has `field_01a4` bit 8, fighter 1 does not, fighter 0 has
`field_0820 = 0` and `field_0821 = 5`. The second `0x22298` call takes the
ordering-fail tail, stores `0xffff` at the neutral `field_06dc` offset, and
the paired `0x22404` path reaches the observed zero-contact exit. The native
task matches the ROM at `9391/17/18` through `0x10dcc`, including live-state
equality. The opposite ordering and unmeasured neighboring combinations remain
unsupported. Evidence and the reproducible fixture are recorded in
`decomp/i960/notes/fa_coli_whole_task_scan5_v0678.md` and
`tests/recovered/test_coli_whole_task_live.c`.

## v0677 player slot-walk consolidation

The measured five-slot record walk used by `fa_player` `0x270d4` and the
accepted `0x1428c` head now shares one internal C helper. The refactor preserves
the existing selector gates and does not widen the accepted state space. The
ROM-backed `0x27b5c` body remains proven only for its existing slot shapes; the
continuation frontier at `0x27cc8` and all unmeasured records remain
fail-closed.

## Latest measured player extension (v0579/v0641/v0642/v0643/v0644/v0645/v0646/v0647/v0648/v0649/v0650/v0651/v0652/v0653/v0654/v0655/v0656/v0657/v0658/v0659/v0660/v0676)

The live `fa_player` `0x19ef8` corridor now admits the measured
`+0x1a4` masks `0x0040059f`, `0x0100059f`, `0x0200059f`, `0x0400059f`,
`0x0800059f`, `0x1000059f`, `0x4000059f` and `0x8000059f`, each proven
across all 16 combinations of branch bits 5/6/21/23 with full CPU,
condition, frame, procedure and mutable Model 2A equality at `0x1428c`.
Larger unmeasured combinations remain fail-closed. Evidence is recorded in
`decomp/i960/notes/fa_player_19ef8_mask_40059f_v0578.md` and
`decomp/i960/notes/fa_player_19ef8_mask_100059f_v0579.md` plus
`decomp/i960/notes/fa_player_19ef8_high_masks_v0580.md`.

The actual bit-17 extension is `fighter+0x1a4 = 0x0002059f` (bit 17 is
`0x00020000`), not the already-covered branch-bit-21 value `0x0020059f`.
The corrected mask is native across all 16 branch-bit combinations with full
live-state equality and four calls/returns; other high-bit combinations remain
fail-closed. See
`decomp/i960/notes/fa_player_19ef8_mask_2059f_v0641.md`.

The measured bit-17+bit-19 extension `0x000a059f` is also native across all
16 branch-bit combinations with full live-state equality and four
calls/returns; other unmeasured high-bit combinations remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_mask_a059f_v0642.md`.

The bit-17+bit-20 extension `0x0012059f` is also native across all 16
branch-bit combinations with full live-state equality and four calls/returns;
other unmeasured high-bit combinations remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_mask_12059f_v0643.md`.

The bit-17+bit-18 extension `0x0006059f` is also native across all 16
branch-bit combinations with full live-state equality and four calls/returns;
other unmeasured high-bit combinations remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_mask_6059f_v0644.md`.

The bit-17+bit-22 extension `0x0042059f` is also native across all 16
branch-bit combinations with full live-state equality and four calls/returns;
other unmeasured high-bit combinations remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_mask_42059f_v0645.md`.

The bit-17+bit-24 extension `0x0102059f` is also native across all 16
branch-bit combinations with full live-state equality and four calls/returns;
other unmeasured high-bit combinations remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_mask_102059f_v0646.md`.

The bit-17+bit-26 extension `0x0402059f` is also native across all 16
branch-bit combinations with full live-state equality and four calls/returns;
other unmeasured high-bit combinations remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_mask_402059f_v0647.md`.

The bit-17+bit-27 extension `0x0802059f` is also native across all 16
branch-bit combinations with full live-state equality and four calls/returns;
other unmeasured high-bit combinations remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_mask_802059f_v0648.md`.

The bit-17+bit-28 extension `0x1002059f` is also native across all 16
branch-bit combinations with full live-state equality and four calls/returns;
other unmeasured high-bit combinations remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_mask_1002059f_v0649.md`.

The isolated bit-18 extension `0x0004059f` is also native across all 16
branch-bit combinations with full live-state equality and four calls/returns;
other unmeasured high-bit combinations remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_mask_4059f_v0650.md`.

The bit-18+bit-19 extension `0x000c059f` is also native across all 16
branch-bit combinations with full live-state equality and four calls/returns;
other unmeasured high-bit combinations remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_mask_c059f_v0651.md`.

The bit-17+bit-30 extension `0x4002059f` is also native across all 16
branch-bit combinations with full live-state equality and four calls/returns;
other unmeasured high-bit combinations remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_mask_4002059f_v0652.md`.

The bit-17+bit-31 extension `0x8002059f` is also native across all 16
branch-bit combinations with full live-state equality and four calls/returns;
other unmeasured high-bit combinations remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_mask_8002059f_v0653.md`.

The bit-18+bit-20 extension `0x0014059f` is also native across all 16
branch-bit combinations with full live-state equality and four calls/returns;
other unmeasured high-bit combinations remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_mask_14059f_v0654.md`.

The bit-19+bit-22 extension `0x0048059f` is also native across all 16
branch-bit combinations with full live-state equality and four calls/returns;
other unmeasured high-bit combinations remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_mask_48059f_v0655.md`.

The bit-19+bit-24 extension `0x0108059f` is also native across all 16
branch-bit combinations with full live-state equality and four calls/returns;
other unmeasured high-bit combinations remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_mask_108059f_v0656.md`.

The bit-20+bit-24 extension `0x0110059f` is also native across all 16
branch-bit combinations with full live-state equality and four calls/returns;
other unmeasured high-bit combinations remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_mask_110059f_v0657.md`.

The bit-20+bit-22 extension `0x0050059f` is also native across all 16
branch-bit combinations with full live-state equality and four calls/returns;
other unmeasured high-bit combinations remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_mask_50059f_v0658.md`.

The bit-20+bit-26 extension `0x0410059f` is also native across all 16
branch-bit combinations with full live-state equality and four calls/returns;
other unmeasured high-bit combinations remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_mask_410059f_v0659.md`.

The bit-20+bit-27 extension `0x0810059f` is also native across all 16
branch-bit combinations with full live-state equality and four calls/returns;
other unmeasured high-bit combinations remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_mask_810059f_v0660.md`.

The bit-20+bit-28 extension `0x1010059f` is also native across all 16
branch-bit combinations with full live-state equality and four calls/returns;
other unmeasured high-bit combinations remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_mask_1010059f_v0661.md`.

The bit-20+bit-31 extension `0x8010059f` is also native across all 16
branch-bit combinations with full live-state equality and four calls/returns;
other unmeasured high-bit combinations remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_mask_8010059f_v0662.md`.

The bit-22+bit-24 extension `0x0140059f` is also native across all 16
branch-bit combinations with full live-state equality and four calls/returns;
other unmeasured high-bit combinations remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_mask_140059f_v0663.md`.

The bit-22+bit-26 extension `0x0440059f` is also native across all 16
branch-bit combinations with full live-state equality and four calls/returns;
other unmeasured high-bit combinations remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_mask_440059f_v0665.md`.

The bit-22+bit-28 extension `0x1040059f` is also native across all 16
branch-bit combinations with full live-state equality and four calls/returns;
other unmeasured high-bit combinations remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_mask_1040059f_v0666.md`.

The bit-24+bit-26 extension `0x0500059f` is also native across all 16
branch-bit combinations with full live-state equality and four calls/returns;
other unmeasured high-bit combinations remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_mask_500059f_v0667.md`.

The bit-24+bit-27 extension `0x0900059f` is also native across all 16
branch-bit combinations with full live-state equality and four calls/returns;
other unmeasured high-bit combinations remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_mask_900059f_v0668.md`.

The measured four-high composition `0x0550059f` (bits 20, 22, 24 and 26)
is now native across all 16 branch-bit combinations with full live-state
equality and four calls/returns. Other unmeasured four-high combinations
remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_mask_550059f_v0669.md`.

The nonzero `fa_rob` `0x144b0` experiment now has a reproducible compact
boundary: with fighter0 `+0x194 = 1`, the reference reaches the first
`0x1a1e4` call at `0x1a044` after 31 instructions, setting `+0x5cc` and
`+0x60c` to zero, setting the player flag word bit 11, and storing selector
`1` to `+0x1a8`/window `+0x1aa`. The continuation after that call remains
ROM-backed and is not admitted by the recovery. See
`decomp/i960/notes/fa_player_144b0_nonzero_prefix_v0670.md`.

The selector-setup subcall is now native for the measured selector-1 shape:
`0x1a044 -> 0x1a048` returns after 167 instructions with `+0x1a4 = 0x163`,
`+0x1a8 = 1` and `+0x1aa = 1`, with full live-state equality. The generic
selector bytecode handler supplies the selector-specific state-bit update;
unmeasured selector shapes remain fail-closed. See
`decomp/i960/notes/fa_player_selector1_native_setup_v0673.md`.

The correct downstream endpoint for this nonzero `fa_rob` flow is `0x1463c`,
not the player-corridor return `0x1428c`: from the `0x1a048` snapshot the
reference reaches `0x1463c` after 3,967 additional instructions, with three
calls and four returns. The measured continuation from `0x1a048` through the
shared expansion/coprocessor corridor to `0x144b8` is now native for the exact
selector-1 live shape: 3,932 instructions, three calls and four returns,
followed by the already recovered 35-instruction return tail. Neighboring
selector-1 shapes and later successor arms remain ROM-backed. See
`decomp/i960/notes/fa_player_selector1_continuation_v0676.md`.

The measured return tail after those calls is now native: a checkpoint parked
at `0x144b8` reaches `0x1463c` in 35 instructions with full CPU and mutable
Model 2A equality. The state-16/state-27 successor branches remain explicit
unsupported controls. See
`decomp/i960/notes/fa_player_selector1_return_tail_v0674.md`.

## Latest measured game-info extension (v0581/v0582/v0583/v0584/v0585/v0586/v0587/v0588/v0589/v0590/v0591/v0611/v0617/v0618/v0619/v0620/v0621/v0622/v0623/v0624/v0625/v0626/v0627/v0628/v0629/v0630/v0631/v0632/v0633/v0634/v0635/v0636/v0637/v0638)

The latest low-family measurements extend the threshold-3 native slice to
`0x00000022`, `0x00000024`, `0x00000026`, `0x0000002a`, `0x0000002c`,
`0x0000002e` and `0x00000032`; each is `12/12 exact` across the measured distributions,
countdowns and mode-bit-6 values. The same threshold-3 slice now includes
`0x00000030` with its measured bilateral mode-bit-6 accounting split; it is
also `12/12 exact`. Threshold 4 remains fail-closed. Detailed evidence is in
`decomp/i960/notes/game_info_18644_positive_mask22_threshold3_v0634.md` and
`decomp/i960/notes/game_info_18644_positive_mask30_threshold3_v0636.md`.
The composition `0x00000038` now shares that measured correction and is also
`12/12 exact`; see
`decomp/i960/notes/game_info_18644_positive_mask38_threshold3_v0637.md`.
The adjacent composition `0x0000003c` now uses the uniform mixed-low
correction and is also `12/12 exact`; see
`decomp/i960/notes/game_info_18644_positive_mask3c_threshold3_v0638.md`.

The positive state-8 `fa_game_info` compositions `0x0000000e` (bits 1+2+3),
`0x0000001a` (bits 1+3+4), `0x00000018` (bits 3+4) and `0x0000001e`
(bits 1+2+3+4) are now native through threshold `9`. Each added 12-case
matrix covers the three measured
fighter-record distributions, both countdown values and both mode-bit-6
values; all CPU, condition, frame, procedure, counter and mutable Model 2A
state matches the reference.
The positive state-8 composition `0x0000000a` (bits 1+3) is also now native
through threshold `9`, with the existing zero-countdown correction. Threshold
`10+`, unmeasured distributions and other positive compositions remain
fail-closed. The other sibling mixed masks remain capped at threshold `8`.
See
`decomp/i960/notes/game_info_18644_positive_mask0e_threshold9_v0581.md` and
`decomp/i960/notes/game_info_18644_positive_mask1a_threshold9_v0582.md` plus
`decomp/i960/notes/game_info_18644_positive_mask18_threshold9_v0583.md` and
`decomp/i960/notes/game_info_18644_positive_mask1e_threshold9_v0584.md` plus
`decomp/i960/notes/game_info_18644_positive_mask0a_threshold9_v0585.md` and
`decomp/i960/notes/game_info_18644_positive_mask0c_threshold9_v0586.md` and
`decomp/i960/notes/game_info_18644_positive_mask14_threshold9_v0587.md` and
`decomp/i960/notes/game_info_18644_positive_mask16_threshold9_v0588.md` and
`decomp/i960/notes/game_info_18644_positive_mask1c_threshold9_v0589.md` and
`decomp/i960/notes/game_info_18644_positive_mask34_threshold9_v0590.md` and
`decomp/i960/notes/game_info_18644_positive_mask94_threshold9_v0591.md`.

The existing bit-6/bit-14 positive corridors `0x0142`, `0x4142`, `0x8142`,
`0x10142` and `0x4146` were revalidated through threshold `9` without source
changes: each completes the historical thresholds `0..2` to `120/120` exact.
The already-admitted high-family predicate therefore remains unchanged; this
is a measured frontier correction, not a speculative widening. See
`decomp/i960/notes/game_info_18644_positive_high_family_threshold9_v0611.md`.

The isolated positive state-8 mask `0x00000008` (bit 3) is now also native
through threshold `3`. Its complete 48-case matrix remains exact with the
existing two-instruction dispatcher correction; threshold `4+` and other
simple positive masks remain fail-closed. See
`decomp/i960/notes/game_info_18644_positive_mask08_threshold3_v0592.md`.

The uniform positive state-8 masks `0x00000020` (bit 5) and `0x00000080`
(bit 7) are now native through threshold `3` as well. Their combined 96-case
matrix is exact with the measured two-instruction correction; threshold `4+`
remains fail-closed. See
`decomp/i960/notes/game_info_18644_positive_masks20_80_threshold3_v0593.md`.

The isolated positive state-8 mask `0x00000010` (bit 4) is now native through
threshold `3`. Its complete 48-case matrix matches the measured `−3/+2`
dispatcher split; threshold `4+` remains fail-closed. See
`decomp/i960/notes/game_info_18644_positive_mask10_threshold3_v0594.md`.

The uniform positive state-8 masks `0x00000002` (bit 1) and `0x00000004`
(bit 2) are now native through threshold `3`. Their combined 96-case matrix
is exact with the measured two-instruction correction; threshold `4+` remains
fail-closed. See
`decomp/i960/notes/game_info_18644_positive_masks02_04_threshold3_v0595.md`.

The isolated positive state-8 mask `0x00000100` (bit 8) is now native through
threshold `3`, reusing its measured distribution-specific dispatcher join.
Its complete 48-case matrix is exact; threshold `4+` remains fail-closed. See
`decomp/i960/notes/game_info_18644_positive_mask100_threshold3_v0596.md`.

The positive state-8 pair mask `0x00000006` (bits 1+2) is now native through
threshold `3` with its uniform +2 dispatcher correction. Its complete 48-case
matrix is exact; threshold `4+` remains fail-closed. See
`decomp/i960/notes/game_info_18644_positive_mask06_threshold3_v0597.md`.

The positive state-8 pair mask `0x00000012` (bits 1+4) is now native through
threshold `3` with its measured `−3/+2` dispatcher split. Its complete 48-case
matrix is exact; threshold `4+` remains fail-closed. See
`decomp/i960/notes/game_info_18644_positive_mask12_threshold3_v0598.md`.

The positive state-8 mask `0x00000102` (bits 1+8) is now native through
threshold `3`, retaining its measured unilateral/bilateral dispatcher joins.
Its complete 48-case matrix is exact; threshold `4+` remains fail-closed. See
`decomp/i960/notes/game_info_18644_positive_mask102_threshold3_v0599.md`.

The positive state-8 mask `0x00000104` (bits 2+8) is now native through
threshold `3`, retaining its measured unilateral/bilateral joins. Its complete
48-case matrix is exact; threshold `4+` remains fail-closed. See
`decomp/i960/notes/game_info_18644_positive_mask104_threshold3_v0600.md`.

The positive state-8 mask `0x00000110` (bits 4+8) is now native through
threshold `3`, reusing its measured bit-8 distribution-specific joins. Its
complete 48-case matrix is exact; threshold `4+` remains fail-closed. See
`decomp/i960/notes/game_info_18644_positive_mask110_threshold3_v0601.md`.

The positive state-8 mask `0x00000114` (bits 2+4+8) is now native through
threshold `3`, retaining its measured unilateral/bilateral joins. Its complete
48-case matrix is exact; threshold `4+` remains fail-closed. See
`decomp/i960/notes/game_info_18644_positive_mask114_threshold3_v0602.md`.

The positive state-8 masks `0x00000106`, `0x00000112` and `0x00000116` are now
native through threshold `3`, retaining their shared distribution-independent
joins. The combined 144-case matrix is exact; threshold `4+` remains
fail-closed. See
`decomp/i960/notes/game_info_18644_positive_masks106_112_116_threshold3_v0603.md`.

The measured threshold-3 slice of mask `0x00000120` (bits 5+8) is now native
for unilateral records with mode bit 6 clear: all four countdown/distribution
cases are exact using the existing `−9/+2` correction. Bilateral records and
mode-bit-6-set cases remain fail-closed. See
`decomp/i960/notes/game_info_18644_positive_mask120_threshold3_unilateral_v0604.md`.

The same measured unilateral, mode-bit-6-clear threshold-3 slice is now
native for mask `0x00000128` (bits 3+5+8): `4/4` exact with the `−9/+2`
correction. Bilateral and mode-bit-6-set controls remain fail-closed. See
`decomp/i960/notes/game_info_18644_positive_mask128_threshold3_unilateral_v0605.md`.

The same threshold-3 unilateral, mode-bit-6-clear slice is now native for
mask `0x00000180` (bits 7+8): `4/4` exact with the `−9/+2` correction.
Bilateral and mode-bit-6-set controls remain fail-closed. See
`decomp/i960/notes/game_info_18644_positive_mask180_threshold3_unilateral_v0606.md`.

The same threshold-3 unilateral, mode-bit-6-clear slice is now native for
mask `0x00000188` (bits 3+7+8): `4/4` exact with the `−9/+2` correction.
Bilateral and mode-bit-6-set controls remain fail-closed. See
`decomp/i960/notes/game_info_18644_positive_mask188_threshold3_unilateral_v0607.md`.

The same threshold-3 unilateral, mode-bit-6-clear slice is now native for
`0x000001a0` (bits 5+7+8) and `0x000001a8` (bits 3+5+7+8): each is `4/4`
exact with the `−9/+2` correction. Bilateral and mode-bit-6-set controls remain
fail-closed. See
`decomp/i960/notes/game_info_18644_positive_masks1a0_1a8_threshold3_unilateral_v0608.md`.

The no-bit-8 high masks `0x00000028`, `0x00000088`, `0x000000a0` and
`0x000000a8` are now native through threshold `3` with their uniform +2
dispatcher correction. The combined 192-case matrix is exact; threshold `4+`
remains fail-closed. See
`decomp/i960/notes/game_info_18644_positive_masks28_88_a0_a8_threshold3_v0609.md`.

The measured threshold-3 unilateral, mode-bit-6-clear slice of mask
`0x00000108` (bits 3+8) is now native: `4/4` exact with the `−9/+2`
correction. Bilateral and mode-bit-6-set cases remain fail-closed. See
`decomp/i960/notes/game_info_18644_positive_mask108_threshold3_unilateral_v0610.md`.

The v0168 boundary audit removed the two remaining single-instruction oracle
handoffs in `native-second-dispatch`: the `ret` stubs at `0x0004bab4` and
`0x000020ec` are now recovered bridges. The strict post-scheduler corridor is
therefore 1,270,824 recovered instructions with zero interpreted instructions,
and the modular return boundaries remain exact through the repeated third to
sixth dispatch validations plus the eleventh-dispatch continuation (the strict
sixth-dispatch base now ends at the tenth `fa_game_info` entry with `8`
repeated scheduler entries, so dispatches 7-10 are covered per-block inside
the sixth command and `native-nth-dispatch 11` proves one further 37-block /
2,166-instruction cycle exact). v0347 measured MATCH through dispatch 40
and pins dispatch 12 in CTest; see `decomp/i960/notes/tracks_bcd_v0347.md`.

## 0. Display / first screen landmark (v0353)

The natural cold-boot corridor now has measured first display states:

- post-boot diagnostic tile plane at the runtime checkpoint `0x0004aff8`
  (`BACKUP RAM IS BROKEN.` at tile `0x010008aa`, `I/O Initialize ...` at
  `0x01000c28`) — recovered C plus unit pins;
- settled sixth-dispatch park `0x0001645c` with frame selector `0x11`
  (TEST MENU family) under `native-sixth-dispatch` MATCH.

Still open for a literal Sega attract screen: no ASCII `SEGA` tile appears on
this trajectory; polygon/TGP attract content and the EXIT TEST MODE →
warm-boot → attract continuation remain explicit boundaries. Diagnostic
selector-17 workers require the frame-dispatch boundary (`0x0000a6c0` /
main-final-cluster), not a `fa_game_info` IP.

See `decomp/i960/notes/display_landmark_v0353.md`.

### v0360 SEGA warning screen (measured + native unit pin)

Frame **selector 0** at `0xa804` draws the Model 2 legal signature when
COUNTRY==0 and the latch at `0x59cfe0` does **not** match
`{0x52455320,0x4e4c2053,0x4e204544,0x20514555}`. ROM strings include
**`SEGA ENTERPRISES,LTD.`** at `0x0000aaad`. Natural witness:
`park-after-irq` → one frame **15853** instructions, selector **1**,
countdown **640**, styled glyphs at `0x01000332..0x01001650`. Warm parks
holding the latch take the **34-insn** path to selector 2 and skip SEGA
(explains v0353–v0356; `0x80xx`-only decoders also miss `0x89xx` glyphs).
Game-attract 3D logo after warm sel 2/3→`0x11` TEST MENU remains open.
See `decomp/i960/notes/sega_warning_screen_v0360.md`.

### v0361 attract sel2/3 → TEST MENU (measured fail-closed)

Natural chain after the SEGA warning: countdown sel1 → sel2 (`0xab0c`) →
sel3 (`0xacf8`, phase table 0–17) → handoff phases 12–15 to selector 16
(`0x10a0c`, recovered `++sel` + `a4=0x0b`) → **TEST MENU 0x11**. Same
terminal state when forcing selectors 4–15 on that park. Geometry/light
streams still identical to TEST baseline; texture-ram hash changes without
a unique SEGA mesh witness. Game-title attract remains closed until a
machine state is measured that does not take the 0x10/0x11 handoff.
See `decomp/i960/notes/attract_sel3_to_testmenu_v0361.md`.

### v0362 attract nav-gate `0xa748` + `teste` frontier (measured)

Scheduler helper `0xa748` forces **frame selector 16** when work `0x500704`
has **bit 26 or bit 2** set (oracle `stib` at `0xa76c` from sel 2). Natural
parks often show `0x500704=0x0f000000` (bit 26), which explains the
sel2→0x10→0x11 TEST chain independent of sel3 phases. Clearing `0x500704`
each `resume-trace` frame from `sega-after-cd` measures attract **sel 3 /
phase 3** (geometry/buffer hashes change; tiles clear; not TEST). The
reference executor then fails closed at **COBR `teste` @ `0x00019024`**
(fighter/object attract body). Game-title 3D logo remains unwitnessed.
See `decomp/i960/notes/attract_nav_gate_teste_v0362.md`.

### v0364 COBR `teste` admitted + attract TGP FIFO (measured)

Reference executor now implements architectural COBR `test*` (0x20–0x27)
as `dest = cc ? 0xffffffff : 0`. Attract with `0x500704` cleared advances
past `0x19024` (sel 3 / phase 3, countdown 256→253); long park shows
texture-ram first-64k non-zero (**4360**) versus TEST baseline **0**.
`--memory-trace` measures **1157** copro FIFO writes at `0x00884000`
during that attract body (function codes + IEEE-like words). Game-title
3D logo mesh still unwitnessed. See `decomp/i960/notes/teste_attract_tgp_v0364.md`.

### v0365 attract phases 3–8 + FIFO differential (measured fail-closed logo)

With `0x500704` held clear, the reference oracle drains selector-3
phase-3 countdown (~1 per frame, 256→0), then reaches phases **4, 5,
6, 7, 8** without entering TEST MENU. Phase 8 remains in an object/task
loop at `0x4c7xx`. Texture-ram first-64k non-zero rises **0 → 4360 →
~10154** on attract parks versus **0** on `sixth-fresh` TEST. Copro
FIFO writes at `0x00884000`: **1157–2016** (attract) vs **9** (TEST).
No named SEGA/title 3D mesh witness (tiles empty; FIFO not correlated
to a unique object). Logo 3D recovery stays fail-closed.
See `decomp/i960/notes/attract_long_fifo_v0365.md`.

### v0366 attract phases 3–14 + video ready latch (measured)

Selector-3 attract phases **3 through 14** are reachable in the
reference oracle when `0x500704` gate bits stay clear and measured
counters are stepped. Phase workers 8/9/14 implement ROM: nonzero
`[0x500834]+0x50` decrements; when zero, `0x00550000==1` **returns**
(video-ready wait; natural post-phase-7 is 1 per v0026); else
`balx 0x00009444` text thunk. Static writes to `0x550000` sit at
`0x4b414` / `0x4b83c` / `0x4ba14` (video command submit). Phase 14
stalls after re-arming ready=1; coli object spin at `0x224xx` stops
frame-dispatch visits. Texture attract ~10154 nz vs TEST 0; still no
named 3D logo mesh. See
`decomp/i960/notes/attract_phases_ready_gate_v0366.md`.

### v0367 video-ready clear `0x4bfc4` + FIFO/texture correlation

ROM stores `0x00550000=1` at `0x4b414`/`0x4b83c`/`0x4ba14` and
clears it at **`0x4bfc4`** only when `r14==0` and texture counter2
(`0x005502e0`) is zero. Recovered `execute_texture_final_status_call`
(`0x4bf90`) implements the same clear when counters
`0x5502c0/d0/e0` are all zero. Portable `model2a`/`vf2_tgp` do **not**
auto-clear the latch on video completion. Attract phase-14 parks show
`ready=1` with counters already 0 (clear path not taken in the object
spin); selector-3 phase14 ROM/C worker does **not** store `phase+1`.
Measured FIFO/texture delta: attract **1157–2016** copro FIFO writes
and texture-64k nz **~10154** versus TEST **9** / **0**. Named 3D
logo mesh remains unwitnessed. See
`decomp/i960/notes/ready_clear_fifo_corr_v0367.md`.

### v0368 oracle pin texture final-status `0x4bf90`

Controlled probe from an attract phase-14 park sets IP to
`0x0004bf90` and stops at `0x0004bfdc`. Measured: all texture counters
zero and `0x550000=1` → **12** instructions, ready **cleared to 0**;
nonzero counter0 or counter2 → ready **stays 1** (6 / 10 steps).
Board `0x508000` bit 9 set skips `call 0x4d25c`. Recovered C unit
already pins the same clear at **13** counts including `ret`.
After a measured clear, selector-3 phase14 still does not store
`phase+1`; named 3D logo remains unwitnessed.
See `decomp/i960/notes/final_status_pin_v0368.md`.

### v0369 sel3 tail oracle + phase14/15 fail-closed (measured)

From the attract phase-14 park with `0x550000` cleared, the oracle
measures phase-14 not-ready at **11** instructions to thunk
`0x00009444` and does **not** store `phase+1` (400k-step resume stays
phase **0x0e** in the `0x4c7xx` object spin). Forced workers measure
phase **15→16** (u16 mask 1, task countdown armed **128**), **16→17**,
and **17→0**. ROM phase-15 special clusters fire when the u16 mask is
**0x700 / 0x540 / 0x380 / 0x1c0** and blit `0x8f1c` descriptors from
main_data (e.g. `0x02a69cd2` 7×26 → tile glyphs **0x88xx** at
`0x01000124`); that payload is sequential glyph indices, **not** a
named SEGA 3D mesh. Recovered C now returns `VF2_ERROR_UNSUPPORTED`
for those special masks and for the phase-14 not-ready thunk path.
Named 3D logo remains unwitnessed. See
`decomp/i960/notes/attract_tail_phase15_masks_v0369.md`.

### v0370 phase store map + final-status `0x4d25c` bit9 clear (measured)

ROM maincpu contains **91** absolute `ldib`/`stib` sites for
`0x00500030`. Selector-3 advance uses the measured `phase+1` epilogue
in workers 3–13/15/16; phase14 (`0xc0a4`) has **no** phase store.
Oracle memory-trace of 80k attract instructions with ready=0 records
**zero** writes to `0x500030` (wrapper only snapshots `0x500031/34`).
Text thunk `0x7fc0` blits C-strings as tile glyphs `0x80xx`. With
texture counters zero and board `0x508000` bit 9 **clear**, oracle
final-status takes **13** instructions to status-tail **`0x4d25c`**
(mode byte `0x50002b=0x03` → thunk dest `0x010000e2`); the probe park
entered the tail with ready already 1 (not a tail re-arm). Dispatch C
recovers status-tail modes `0x0c`/`0x0d` (dual thunk); the non-dispatch
helper still fail-closes those modes. Named 3D logo remains
unwitnessed. See `decomp/i960/notes/phase_stores_status_tail_v0370.md`.

### v0371 status-tail oracle (real ROM) + attract thunk (measured)

From the attract park, oracle `0x4d25c → 0x4d2bc` measures mode
**0x03** at **156** instructions (tile writes only at `0x010000e2`),
mode **0x0c** at **305** and mode **0x0d** at **307** (writes at
special `0x010040e2` **and** common `0x010000e2`; the **+2** delta
matches the recovered unit pin). ROM payloads at `0x4d28c`/`0x4d2ac`
are fifteen `0x20` bytes plus NUL, blitted as glyphs **`0x8020`**.
Phase-14 not-ready thunk: **11** steps to `0x9444` and **15** to
`0x9468` with no tile writes on this park. Unit
`run_common_only_spaces` pins the mode-3 common-only path. Named 3D
logo remains unwitnessed. See
`decomp/i960/notes/status_tail_oracle_v0371.md`.

### v0372 attract submits polygon-ROM objects (measured, logo name open)

Oracle attract phase-5 memory-trace **reads** the TGP object table at
`0x020e0004` (ids **0x148**, **0x088**, **0x145**, family `0x144–0x152`)
and **writes** their word0 values to geo/FIFO `0x800010`/`0x804000`
(e.g. `0x000b026a` = id **0x148**). Helper **`0x7c60`** and task
**`fa_pol_test` `0x21a00`** produce the same FIFO words (`0x800101`,
`0x1800303`, `0x3000606`, `0x1a003434`) on the oracle. Table `w2` with
bit `0x00800000` addresses **polygons.bin** as a **word index**
(`vf2_tgp_read_polygon_word`); id 0x148 → word `0x40430`, dimensions
`w3=0x014a0164`. No `SEGA`/`LOGO`/`TITLE` ASCII in main_data or
polygons.bin. Host-side triangle decode of measured offsets produces
3D fragments (e.g. 384 tris at id `0x1cb`) but **no named SEGA logo
mesh**. Named 3D logo remains unwitnessed; do not invent a mesh name.
See `decomp/i960/notes/attract_poly_objects_v0372.md`.

Helper **`0x00007c60`** is now recovered in C as
`vf2_recovered_polygon_object_submit` (`src/recovered/polygon_object_submit.c`).
Covered: gate `0x50101c > 0x501018 → ret`; FIFO preamble `0x1a003434` via
`(g11)[g12]`; table `ldq` at `0x020e0004[g0*16]`; `st w0 → g10+0x10`;
`stq` via `(g10)[g12]` with r11 forced to `-1`; optional `g1` path
(`r9 += (w3>>16)*4`, `0x5010d0 += w3_low`); `0x501010++` and
`0x50101c += w3_low`. Fail-closed when the table read is unavailable.
Unit + ROM-backed differential pin `0x148→0x000b026a` and
`0x88→0x0008e6de`. Nearby helpers `0x7d14`/`0x7d6c`/`0x7e50`
and inlined sibling `0x1962c` remain **unsupported**. FIFO color
immediates and `display_command_emit` ids are **not** part of this body.

### v0375 host mesh pipeline + TGP transforms absent (measured, fail-closed logo)

Host analysis tools only (no recovered-C semantics change): multi-view
raster `tools/python/render_mesh_host.py` and object-table rank
`tools/python/rank_poly_objects.py` over **4096** poly-ROM ids at
`0x020e0004`. Dense meshes are overwhelmingly **skip3**-coherent
(`tgp.c` `geometry_mode&3<2`; ex. `0x5c7=515` tris, `0x1cb/0x33e=384`);
attract family `0x88/0x140–0x157` stays low-density under host float-link
(best both_agree: `0x148` 10/9). Streaming of attract/boot FIFO+geo
traces measures **0** accepted TGP class-**0x09/0x0b/0x0c** (focus/matrix/
translate) commands after protocol false-class filtering — class bits on
FIFO word0 collide with color immediates (`0x14802929`, …). Measured
host-usable Work-RAM only: display triple `(6.0f, 4.7f, 18.5f)` at
`*(u32*)0x50084c+0x54`, camera-scale globals `0x501084/0x501088=600.0f`.
`vf2probe --max-steps 0` is **not** a park freeze. Named 3D logo mesh
remains **unwitnessed**. See
`decomp/i960/notes/render_mesh_host_v0375.md`,
`object_rank_v0375.md`, `fifo_transforms_v0375.md`.

### v0376 camera store IPs + host views (measured, matrix still absent)

Live store IPs for Work-RAM camera/display state (probe BEFORE/AFTER):
display triple `(6.0f, 4.7f, 18.5f)` written at **`0x31024`** in
`display_transform_defaults@0x31004`; camera scale `600.0f` at
**`0x1d34c`/`0x1d35c`** in `fa_camera@0x1d320`; aperture cursor
`0x5001e4` stored at **`0x31094`** (`display_command_emit@0x31040`
serializes the triple into aperture `0x0090e000[cursor]` — not geo 3x4).
FIFO word **`0x0b001616`** is a **copro arithmetic tag** (class bits
`0x16`, not TGP `0x0b`) paired with `600.0f` → camera task+0x5c/60
(`223.2f`/`172.8f`) — **do not promote to matrix opcode**. TGP
class-09/0b/0c stream commands remain **absent** (reconfirmed on
geo-port 928 writes + snap geometry windows). Host re-render
`render_mesh_host.py` gains analysis views composing measured
Work-RAM only under auto-fit (silhouette-identical to iso-xy until a
non-uniform matrix exists) and optional `--view tgp` JSON hook
(`confidence=absent`). Contact-sheet column-count bug fixed. Named
3D logo still **unwitnessed**. See
`decomp/i960/notes/tgp_camera_state_v0376.md`,
`host_render_views_v0376.md`.

### v0377 pol_test packet boundary + matrix ports + phase5 scene

**P1 (packet):** `fa_pol_test@0x21a00` path A gold FIFO measured
`0x800101,0x1800303,0x3000606` + floats + helper `0x1a003434` +
close `0x1000202`; helper `0x7f24` palette-like geo words from
`0x501400`. Per-id submit writes only object-table **w0/w1/w2** and
`r11=-1` — **polygon-ROM vertex floats never appear on i960 geo/FIFO
writes**. TGP consumes poly ROM via `w2` address outside the guest
oracle. Host `skip3_float_link` remains an **unproven** hypothesis
(hex-calibrated on id `0x97d` attr `0xe1001601`); vertex-stream
decode **ABSENT/UNPROVEN** — fail-closed for recovered C.
See `decomp/i960/notes/packet_format_p1_v0377.md`.

**P2 (matrix ports):** Eleven ports checked (aperture `0x0090e000`,
display object, camera task, work-RAM `0x500000–0x520000`, TGP
function `0x00880000`, upload `0x00980000`, geo control/program,
copro FIFO): **no measured TGP 3x4 matrix / focus**. Aperture holds
display triple only; camera `+0x5c/60` are FIFO arith scratch.
`out/attr-transform/measured_view.json` stays
`confidence=absent`. See `matrix_ports_p2_v0377.md`.

**P3 (scene):** Streaming `fifo-phase5.jsonl` yields **336** object
events / **112** unique ids; host multi-object layout labeled
`no_scene_matrix`; FIFO `0xAABBCCDD` family treated as
`protocol_tag` (not game palette). See `scene_phase5_p3_v0377.md`.
Named 3D logo remains **unwitnessed**.

### v0378 `fa_pol_test` path A + helper `0x7f24` recovered in C

`vf2_recovered_pol_test_path_a` (`src/recovered/pol_test_path_a.c`)
covers the measured path-A body: gate `mode 0x00530150 >= 2`
(`cmpoble 2, r14`; mode < 2 stays `VF2_ERROR_UNSUPPORTED`), palette
pack `0x7f24` (six words `(sext(hi)<<16)+(0x17f-sext(lo))+*(u32*)0x5013f0`
to `(g10)[g12]`), FIFO prelude/interstitial/close immediates, loop
submits via reused `vf2_recovered_polygon_object_submit`
(`0x986` unless mode==3, final always `0x985`, `g1=0`), instruction
pins 163/162/127 for mode=2/3-count=1 and mode=2-count=0. Oracle
re-measured: task traces stop `0x21b00` at 162/161 steps and the
15-word gold FIFO appears verbatim on the reference memory-trace.
Path B (`0x97f/0x97e/0x97d` ids, `0x3f428f5c…` immediates), palette
semantics, vertex stream and scheduler dispatch of `fa_pol_test`
remain unsupported. New guest-edge inventory (`explore_geo_edges.py`)
reclassifies exactly one multi-word geo-stream push outside `0x7c60`:
`0x19684` (`st`/`stq` w0/w1/w2/`-1` shape); TGP class-`0x07/09/0b/0c`
writes stay at **0**, and object-table `w2` consumption stays outside
the guest oracle. See `decomp/i960/notes/pol_test_path_a_v0378.md`,
`geo_edge_coverage_v0378.md`, `tgp_w2_consumption_v0378.md`.

### v0354 EXIT TEST MODE → warm-boot attract (measured)

From the sixth-dispatch park at frame-dispatch `0x0000a6c0`, forcing phase
`0x8b` measures the recovered EXIT TEST MODE first visit at **13,286**
instructions (tile `EXIT TEST MODE`, countdown 320, `a5=0xff`) and the
terminal path at **13,194** instructions into boot entry `0x000000b0`.
Warm boot then takes the **valid-backup** CRC path (not `BACKUP RAM IS
BROKEN`), advances frame selector **0 → 2 in 34 instructions**, passes
selector `0x10` (tile clear `0x8ef0` + redraw `0x7fc0`), and **returns to
TEST MENU** (selector `0x11`) while arming `fa_coli` `0x000221e8`.
No ASCII `SEGA` tile appears on this trajectory; polygon/TGP attract with a
different game/config state remains the open Sega-logo frontier.
Unit pin: `test_frame_dispatch_selector0_signature_fast_path`.

### v0355 input-driven display (measured, negative for Sega tile)

Strict `vf2cycles` from the sixth MATCH park: COIN+START keeps TEST MENU;
PUNCH naturally enters EXIT TEST MODE, runs the countdown to zero under
native lockstep (**332 cycles MATCH**), and redraws TEST MENU. Geometry
FIFO and buffer-ram payloads are identical across those parks (color ramp,
not a unique logo mesh). No ASCII `SEGA` tile on this input-driven path.

### v0356 attract + player `0x27cc8` corridor (measured)

Factory-like backup does not unlock attract/Sega tiles. The standard
`0x4505` player drive from sixth reaches `0x270d4` in 1,749 instructions and
`cvtri` at `0x00027cc8` in 1,709 more (3,458 total, matching the v0352
trace). Wrapper `0x270d4` issues five measured `0x27b5c` calls; the C helper
already covers that body on the `0x1428c` path. Admitting `0x270d4` remains
open pending a live five-slot final-state pin.
See `decomp/i960/notes/attract_player_27cc8_v0356.md`.

### v0357 `0x27b5c` valid vs degenerate (measured + fail-closed)

Zero record/scratch (sixth/punch) is the cvtri-fault shape; C now refuses
it. Parks `player-1428c-*` with record `0x0201c2fc` run `0x270d4 → 0x2712c`
in **9,378** instructions filling five scratch slots. Byte-exact slot pin
against the C expander remains open.

### v0358 five-slot pin blocked on COBR condition codes

Record selectors at main_data `0x0201c2fc` are `{0x0505,0x0039,0x00f1,
0x00e7,0x00af}`. The `0x27b5c` second loop dispatches with `cmpobl`+`be`.
Making COBR `cmpo*` update `compare_result` (hardware-faithful) measures
`0x270d4→0x2712c` at **9,235** instructions and makes recovered C match
oracle on all five slots — but breaks corridor MATCH on `fa_kill_osage`
and phase17/bridge differentials that calibrated stale CC. Executor keeps
legacy COBR (no CC write); `0x270d4` stays `VF2_ERROR_UNSUPPORTED`.
Reopen after a dedicated CC recalibration campaign.
See `decomp/i960/notes/player_270d4_slot_pin_v0358.md`.

### v0359 COBR CC recalibration + `0x270d4` admitted

Executor COBR `cmpo*`/`cmpi*` now set `compare_result` and AC condition
bits together. Recovered exits pin measured last-cmpo CC for `fa_kill_osage`,
`fa_osage0/1`, and first-sweep scheduler finish (GREATER at `0xa014`).
`native-first-dispatch` and `native-sixth-dispatch` MATCH. Player wrapper
`0x270d4` is native-admitted: five-slot ROM pin at **9235** insns,
cursors `g3=0x520630 g5=0x50ea98 g6=0x50e2d0`. Degenerate
record/scratch remains fail-closed.

### v0380 `phase17_zero` per-path CC pinned (202/202 green)

The `phase17_zero` differential failed on final `compare_result` only
(native EQUAL/NONE vs oracle LESS/GREATER/EQUAL per path). A 682k-step
reference trace grouped all cases into 12 tail shapes sharing one
compare-free common tail (`ret @ 0xa6f4 → 0x1004`); each native exit
now replicates its measured last compare with AC bits in lockstep:
word-scan exit (unsigned order vs `0xffffff`), fa_control0 tail as a
function of live mode byte `*(0x50002b)`, preamble
(`cmpobe 0, *0x5000a6`), rect countdown exit, index8 tail on the
pre-update `player0+0x158` field, and per-next transition tails.
Along the way: in the `vf2_i960_run` path `executor.c` compiles with
`vf2_i960_step=vf2_i960_step_legacy`, so legacy COBR semantics apply
(`cmpo/cmpi` incl. branch variants write CC; `bbs/bbc` never do —
3312 executions, zero CC changes). Full `ctest` 62/62 with no corridor
regressions. See
`decomp/i960/notes/phase17_cc_pins_v0380.md`.

## 1. Scheduler and task execution

Recovered scanning uses live registry strides, skips inactive descriptors and
handles the observed changing final active task. Still uncovered:

- dynamic task creation and deletion;
- abnormal task exits and error paths;
- corrupt or structurally different task registries;
- alternate priorities, preemption and interrupt-driven scheduling orders; and
- scheduler/task combinations not reached by the accepted repeated corridor.

## 2. Gameplay (`fa_game_info` and related gates)

The accepted corridor includes active input/state selector fast paths,
the player-update bit-14 exit and their observed sequence gates. Still missing:

The reference i960 executor now covers the conditional range comparisons and
single-precision integer/real conversions encountered when the fighter-state
bit-31 path is forced. The `fa_game_info` dispatcher and its post-call tail are
recovered in C. Both observed `0x18144` invocations now recover the
118-instruction prefix through `0x18538` plus the observed `0x17b68`
`ld`/`bbc`/`ret` helper, both observed `0x18d44` floating-port paths, and the
`0x18c64`/post-call suffix through `0x18640`, and both observed `0x18644`
shared-fighter corridors returning at `0x164b0` and `0x164c4`; unobserved
branches remain explicit ROM-backed boundaries and remain unrecovered as
native C. The observed state-4/bit-15 and non-state-4 bit-15 prefixes are now native. Controlled bit-14/15/16/6 probes now cover the `0x181c0` through
`0x184ec` conditional body; the observed bit-4/6/8/14/15/16 dependent `0x18644`
flag-accumulation paths are native. The ROM-backed state-4 fixture matrix now
matches all 192 cases for flag bits 6, 14, 15 and 16 at both non-negative and
negative thresholds; the complete negative matrix is native, removing the
dispatcher fallback for this four-bit state-4 corridor. The ROM-backed state-8
fixture matrix now
matches all 96 cases for flag bits 1, 2 and 4, and all 192 cases when flag bit
8 is included as the fourth dimension, covering isolated, asymmetric and
bilateral distributions with both countdown and mode-bit-6 settings. With
high bits 21, 26, 29, 30 and 31 appended, both threshold endpoints (`-1` and
`0`) match the complete 3,072-case matrix (256 masks × 12 distributions).
The
low-result branch now applies the same `+0x5b6` update rule as the
high-result branch when `r9 > threshold`. The state-8 negative matrix is also
native and exact for all 192 combinations of bits 1, 2, 4 and 8. State-8
negative cases composed of bits 1, 2, 4, 8, 21, 26, 29, 30 and 31 are now
admitted to the native path and match the complete 3,072-case matrix
(256 masks × 12 distributions) exactly. This includes every isolated,
asymmetric and bilateral distribution, both countdown values, both mode-bit-6
values and all high-bit/low-bit combinations. At non-negative thresholds, the
same high-bit fixture family is exact across the complete matrix as well,
including masks 248..255.
State-8 bit 6 is now admitted for the negative threshold: with the same
nine-bit set, its full ten-bit matrix matches 12,288 fixtures (1,024 masks ×
12 distributions) exactly. On the positive threshold, the recovered child
matches the complete no-bit-8 submatrix for bits 1/2/4/6 (192 fixtures), plus
the eight tested masks containing bit 6, bit 8 and all five high bits,
covering every subset of low bits 1/2/4 (96 more fixtures). Positive bit-6
compositions outside the measured slices remain unproven or explicit
boundaries. The measured
positive `0x140` (state bit 8 + bit 6) and `0x142` (state bit 8 + bits 1 + 6)
fighter-state compositions are additionally exact across all three physical
distributions, both countdown values and both mode-bit-6 settings (24 more
fixtures total). The measured positive `0x144` composition (state bit 8 + bits
2 + 6) is also exact across its 12 distributions/countdown/mode cases. The
measured positive `0x150` composition (state bit 8 + bits 4 + 6) is also exact
across its 12 distributions/countdown/mode cases. The measured positive
`0x146` composition (state bit 8 + bits 1 + 2 + 6) is now exact across its
12-case matrix, and the neighboring `0x152`, `0x154` and `0x156` compositions
are exact as well. The measured positive high-bit composition `0x4140` (state
bit 8 + bits 6 + 14) is also exact across its 12-case matrix, including its
bilateral order-dependent joins. The adjacent positive `0x8140` composition
(state bit 8 + bits 6 + 15) is now exact across its 12-case matrix as well.
The adjacent positive `0x10140` composition (state bit 8 + bits 6 + 16) is
also exact across its 12-case matrix. Other positive high-bit compositions
remain unproven or explicit boundaries. The measured triple `0x0c140` (state
bit 8 + bits 6 + 14 + 15) is now exact across its 12-case matrix as well.
The measured triple `0x14140` (state bit 8 + bits 6 + 14 + 16) is now exact
across its 12-case matrix as well.
The measured triple `0x18140` (state bit 8 + bits 6 + 15 + 16) is now exact
across its 12-case matrix as well.
The measured all-high composition `0x1c140` (state bit 8 + bits 6 + 14 + 15 +
16) is now exact across its 12-case matrix as well.
The measured cross-family composition `0x204140` (state bit 8 + bits 6, 14
and 21) is now exact across its 12-case matrix as well.
The measured cross-family composition `0x208140` (state bit 8 + bits 6, 15
and 21) is now exact across its 12-case matrix as well.
The measured cross-family composition `0x210140` (state bit 8 + bits 6, 16
and 21) is now exact across its 12-case matrix as well.
The measured cross-family composition `0x20c140` (state bit 8 + bits 6, 14,
15 and 21) is now exact across its 12-case matrix as well.
The measured cross-family composition `0x214140` (state bit 8 + bits 6, 14,
16 and 21) is now exact across its 12-case matrix as well.
The measured cross-family composition `0x218140` (state bit 8 + bits 6, 15,
16 and 21) is now exact across its 12-case matrix as well.
The measured cross-family composition `0x21c140` (state bit 8 + bits 6, 14,
15, 16 and 21) is now exact across its 12-case matrix as well.
The measured bit-14 cross-family extensions `0x4004140` (high bit 26),
`0x20004140` (high bit 29), `0x40004140` (high bit 30) and `0x80004140`
(high bit 31) are now native and exact across their 12-case matrices. The
admission is limited to one of these four single high bits; their measured
first-order, second-order and bilateral countdown/mode joins share the
validated accounting rule, while multi-high extensions remain unsupported.
The measured bit-15 extensions `0x4008140` (high bit 26), `0x20008140`
(high bit 29), `0x40008140` (high bit 30) and `0x80008140` (high bit 31),
and the corresponding bit-16 extensions `0x4010140`, `0x20010140`,
`0x40010140` and `0x80010140`, are now native and exact across their
12-case matrices. Each admission is limited to one of the four measured
single high bits; bit-15 uses the validated first-order, second-order and
bilateral accounting rule, while bit-16's measured correction is limited to
the bilateral countdown/mode joins. Multi-high extensions remain unsupported.
The corresponding bit-14 + bit-15, bit-14 + bit-16, bit-15 + bit-16 and
bit-14 + bit-15 + bit-16 cross-family extensions with each of high bits 26,
29, 30 and 31 are now native and exact across their 12-case matrices as
well. Each admission is limited to one measured single high bit; the
countdown/mode corrections are separately measured for each of the four
fighter-bit compositions. Multi-high extensions remain unsupported.
For the bit-14 + bit-16 and bit-15 + bit-16 compositions, all six pairwise
masks from high bits 26, 29, 30 and 31 are now native and exact across their
12-case matrices as well. These twelve pair admissions are limited to the
measured pairs and reuse the corresponding single-high accounting rules;
larger multi-high combinations remain unsupported.
The four measured high-bit triples for each of the bit-14 + bit-16 and
bit-15 + bit-16 compositions are now native and exact across their 12-case
matrices as well: `0x64014140`, `0xa4014140`, `0xc4014140`, `0xe0014140`,
`0x64018140`, `0xa4018140`, `0xc4018140` and `0xe0018140`. Admission is
limited to these eight measured triples and reuses the corresponding pair
accounting rules; larger high-bit combinations remain unsupported.
The two measured all-four-high extensions `0xe4014140` (bit-14 + bit-16)
and `0xe4018140` (bit-15 + bit-16) are also native and exact across their
12-case matrices. Admission is limited to these two masks and reuses the
corresponding triple accounting rules; other larger or high-bit-21
combinations remain unsupported.
The measured bit-14 + bit-16 high-bit-21 pair extensions `0x04214140`,
`0x20214140`, `0x40214140` and `0x80214140`, and the corresponding bit-15
+ bit-16 extensions `0x04218140`, `0x20218140`, `0x40218140` and
`0x80218140`, are now native and exact across their 12-case matrices. Their
admission is limited to one measured pair of bit 21 with 26, 29, 30 or 31;
larger high-bit-21 combinations remain unsupported.
All six bit-15 + bit-16 high-bit-21 triples are also measured exact across
their 12-case matrices: `21+26+29`, `21+26+30`, `21+26+31`, `21+29+30`,
`21+29+31` and `21+30+31` (masks `0x24218140`, `0x44218140`, `0x84218140`,
`0x60218140`, `0xa0218140` and `0xc0218140`). This is evidence for the
existing corridor only; other positive compositions remain unsupported.
For the bit-14 + bit-15 composition specifically, all six pairwise masks from
high bits 26, 29, 30 and 31 (`26+29`, `26+30`, `26+31`, `29+30`, `29+31` and
`30+31`) are now native and exact across their 12-case matrices as well. The
pair admission is limited to those six measured masks and reuses the measured
bit-14 + bit-15 accounting rule; pairs involving high bit 21 and larger
multi-high combinations remain unsupported.
The four measured bit-14 + bit-15 pairs combining high bit 21 with one of
high bits 26, 29, 30 or 31 are now native and exact across their 12-case
matrices as well. Their admission is limited to those four masks and uses the
same measured accounting rule; larger multi-high combinations remain
unsupported.
All six bit-14 + bit-15 high-bit-21 triples are now native and exact across
their 12-case matrices: `21+26+29` (`0x2420c140`), `21+26+30`
(`0x4420c140`), `21+26+31` (`0x8420c140`), `21+29+30` (`0x6020c140`),
`21+29+31` (`0xa020c140`) and `21+30+31` (`0xc020c140`). Each uses an
isolated, measured `0x164c4` accounting rule; other positive compositions
remain explicit unsupported boundaries.
The existing shared corridor has also been measured for the bit-14 + bit-15
 + bit-16 composition with high-bit combinations `21+26`, `21+29`, `21+30`,
 `21+31`, `21+26+29` and `21+26+29+30+31` (masks `0x421c140`, `0x2021c140`,
 `0x4021c140`, `0x8021c140`, `0x2421c140` and `0xe421c140`). Each completed
 its 12-case positive-threshold matrix exactly, including both countdown and
 mode-bit-6 variants. This records measured coverage of the common corridor;
 other unmeasured high-bit compositions remain explicit boundaries.
The complete `0x1645c` dispatcher now also has strict full-task coverage for
state 8 with isolated bit 14: all three fighter-record distributions and both
countdown/mode-bit-6 settings match the reference. The bilateral distribution
uses one measured dispatcher-instruction accounting correction; unilateral
records retain the ordinary count. Other positive dispatcher compositions
remain explicit boundaries until their full-task accounting is measured.
The same dispatcher now admits the six measured state-8 field masks
`0x0421c000`, `0x2021c000`, `0x4021c000`, `0x8021c000`, `0x2421c000` and
`0xe421c000` (bit-14 + bit-15 + bit-16 with the measured high-bit-21
compositions). Each mask matches all three fighter-record distributions and
both countdown/mode-bit-6 settings at threshold `0`; the bilateral controls
also match thresholds `1` and `2`. The bilateral cases use the measured
two-instruction accounting correction.
Other positive dispatcher compositions remain explicit boundaries.
The complete dispatcher also now admits state 8 with bits 6+14+21, field mask
`0x00204000`. Its three fighter-record distributions match both countdown/mode
settings at threshold `0`, and all three distributions match both mode values
at thresholds `1` and `2`. The measured accounting relation includes a fixed
bilateral join plus distribution-specific countdown/mode terms; other positive
bit-6 compositions remain explicit boundaries.
The adjacent state-8 bit-6+bit-15+bit-21 field mask `0x00208000` is also
admitted. Its three distributions match both countdown/mode settings at
threshold `0`, and all three distributions match both mode values at
thresholds `1` and `2`; its accounting uses the separately measured
unilateral and bilateral countdown corrections.
The corresponding state-8 bit-6+bit-16+bit-21 field mask `0x00210000` is
also admitted. It matches the same three distributions, countdown/mode
settings and thresholds `0..2`; only the bilateral distribution requires the
measured one-instruction join correction.
The compound state-8 bit-6+bit-14+bit-15+bit-21 field mask `0x0020c000`
is also admitted. All three distributions match both countdown/mode settings
at threshold `0`, and both mode values at thresholds `1` and `2`; its native
child requires the measured distribution-specific accounting terms and the
bilateral base join.
The sibling state-8 bit-6+bit-14+bit-16+bit-21 field mask `0x00214000` is now
admitted as well. All three distributions match both countdown/mode settings
at thresholds `0`, `1` and `2`; its native child uses the measured
distribution-specific mode/countdown joins, while thresholds outside the
measured nonnegative range remain explicit boundaries.
The sibling state-8 bit-6+bit-15+bit-16+bit-21 field mask `0x00218000` is now
admitted too. All three distributions match both countdown/mode settings at
thresholds `0`, `1` and `2`; only the bilateral distribution requires the
measured two-instruction dispatcher join.
The all-three state-8 bit-6+bit-14+bit-15+bit-16+bit-21 field mask
`0x0021c000` is now admitted. All three distributions match both
countdown/mode settings at thresholds `0`, `1` and `2`; like its adjacent
bit-14/bit-16 and bit-15/bit-16 siblings, it uses a measured bilateral
two-instruction join.
The measured state-8 bit-14+bit-16+high-bit-26 field mask `0x04214000` is
also admitted. All three distributions match both countdown/mode settings at
thresholds `0`, `1` and `2`; its native child and dispatcher use the measured
bit-14/bit-16 high-bit accounting joins, while other high-bit compositions
remain explicit boundaries.
The adjacent state-8 bit-14+bit-16+high-bit-29 field mask `0x20214000` is
also admitted. All 36 combinations across the three fighter-record
distributions, countdown `0/1`, mode bit 6 clear/set and thresholds `0..2`
match the reference at `0x10dcc`, including the full CPU/memory snapshot and
instruction/call/return counters. Its dispatcher uses the measured
bit-14/bit-16 accounting joins and the measured condition-state postcondition;
other high-bit compositions remain explicit boundaries.
The next adjacent state-8 bit-14+bit-16+high-bit-30 field mask `0x40214000`
is admitted under the same measured threshold range. Its 36-case matrix also
matches the full reference snapshot and instruction/call/return counters;
the native child uses the shared bit-14/bit-16 accounting joins and the same
condition-state postcondition. Other high-bit compositions remain explicit
boundaries.
The corresponding state-8 bit-14+bit-16+high-bit-31 field mask `0x80214000`
is now admitted under the same measured threshold range. Its 36-case matrix
also matches the full reference snapshot and instruction/call/return counters;
the native child uses the shared bit-14/bit-16 accounting joins and the same
condition-state postcondition. Other high-bit compositions remain explicit
boundaries.
The first measured high-bit pair, bit-14+bit-16 with high bits 26 and 29,
uses field mask `0x64014000` and is now admitted as well. Its 36-case matrix
matches the full reference snapshot and instruction/call/return counters; it
uses the shared distribution accounting, while all three distributions leave
the measured `NONE` condition-state postcondition. Other high-bit pairs remain
explicit boundaries.
All six full-dispatch state-8 bit-14+bit-16 compositions admitted so far
(`0x04214000`, `0x20214000`, `0x40214000`, `0x80214000`, `0x64014000` and the
new bit-21 triple `0x44214000`) have been re-measured and re-admitted under
the committed `validate_game_info_full_dispatch.py` calibrated task-entry
fixture, which is now the single measurement harness for this corridor. The
earlier dispatcher-accounting constants and NONE/EQUAL condition splits for
the first five masks came from an earlier ad-hoc fixture lineage and did not
reproduce; every one of the six 36-case matrices (three fighter-record
distributions, countdown `0/1`, mode bit 6 clear/set, thresholds `0..2`) now
matches the full reference snapshot, architecture signature and all counters
exactly under one shared measured rule: unilateral accounting `+3 + mode6`
and bilateral accounting `+5 + 2*mode6` instructions, an EQUAL/LESS final
condition state keyed on the countdown byte (left naturally by the isolated
high-26 mask), and measured stale-historical-frame postconditions in the
frame slot beyond the final call depth. Unadmitted neighbours such as
`0x60214000` and out-of-range threshold `3` still fail closed.
Seven further no-bit-21 pair/triple compositions (`0x24014000`,
`0x44014000`, `0x84014000`, `0x60014000`, `0xA0014000`, `0xC0014000` and
`0xA4014000`) are now admitted through the same unified measured rule, each
with its complete 36-case matrix exact, followed by every remaining
bit-14+bit-16 state-8 composition: the isolated high bits without bit 21
(`0x04014000`, `0x20014000`, `0x40014000`, `0x80014000`), the remaining
bit-21 pairs and triples (`0x24214000`, `0x84214000`, `0x60214000`,
`0xA0214000`, `0xC0214000`), the quads (`0xE4014000`, `0x64214000`,
`0xA4214000`, `0xC4214000`, `0xE0214000`), the full quint `0xE4214000` and
the base-only mask `0x00014000`. The whole family — all 32 high-bit subsets
over bits 21/26/29/30/31 on the bit-14+bit-16 base — now matches the
reference exactly across its 36-case matrices under one shared accounting
rule, natural condition-state tail and shared stale-frame postconditions;
the fallback ROM-child path had hidden this join behind a different raw
baseline (see
`decomp/i960/notes/game_info_1645c_full_state8_family_completion_v0123.md`).
Outside-family compositions such as `{14,15}` or `{15,16}` bases and
thresholds above 2 still fail closed.
The bit-14+bit-15 state-8 base family is now admitted as well: all 28
compositions over the `0x...C000` base — the base-only mask, every high-bit
subset over bits 21/26/29/30/31, and the previously stale `0x0020C000` —
match their complete 36-case matrices exactly under one measured per-record
rule (`nrecords * (3 - 4*countdown + mode6)` dispatcher instructions),
natural condition-state tail and shared stale-frame postconditions.
A full audit of every remaining legacy full-dispatch admission against the
committed harness found eleven masks whose predicates still carried
superseded fixture-lineage constants: the two-bit bit-21 compounds
`0x00204000`, `0x00208000`, `0x00210000`, `0x00218000` and all seven
measured bit-14+bit-15+bit-16 compositions (`0x0021C000`, `0x0421C000`,
`0x2021C000`, `0x4021C000`, `0x8021C000`, `0x2421C000`, `0xE421C000`).
Their re-measured accounting is genuinely distribution-asymmetric (for
example `0x0421C000` f0-only versus f1-only differ by 5 instructions in the
mode-bit-6 cells) and is not yet recovered, so those admissions are retired
and the masks fail closed until properly re-measured. Every state-8
full-dispatch admission now remaining in the tree is proven directly under
the committed validator (see
`decomp/i960/notes/game_info_1645c_full_state8_bit14_15_family_and_audit_v0124.md`).
All eleven masks have now been re-admitted from measured data. The seven
bit-14+bit-15+bit-16 base compositions (`0x0021C000`, `0x0421C000`,
`0x2021C000`, `0x4021C000`, `0x8021C000`, `0x2421C000`, `0xE421C000`)
retain the v0125 measured per-fighter accounting (fighter-0 side `3`, or `2`
when countdown/mode6 is set; fighter-1 side
`3 + 5*mode6 + 4*cd − 4*cd*mode6`; bilateral the exact sum except the
isolated 21-only mask, whose bilateral table is `{4, 8, 7, 8}`). The four
bit-21 compounds are independently measured: `0x00204000` and `0x00208000`
retain their v0125 tables (including the measured stale `r15=0` postcondition
for `0x00208000`), while v0126 closes the last architectural gap for
`0x00210000` and `0x00218000`. The recovered `0x18644` child now performs the
reference read/modify/write that sets bit 15 of the 16-bit field at
`fighter + 0xb24` for those exact active masks, preserving all other bits.
Their measured dispatcher deficits are `+4` unilateral / `+7` bilateral for
`0x00210000` and `+4` unilateral / `+8` bilateral for `0x00218000`. See
`decomp/i960/notes/game_info_1645c_full_state8_bit14_15_16_recalibration_v0125.md`
and `decomp/i960/notes/game_info_1645c_full_state8_bit16_compounds_v0126.md`.
The bit-14 + bit-16 triple-high extension `0x24214140` (21+26+29) is now
native and exact across its 12-case matrix. Its correction is isolated to the
measured `0x164c4` return corridor; the neighboring 21+26+30 composition still
measures only 3/12 exact and remains unsupported.
The corresponding bit-14 + bit-16 extension `0x44214140` (21+26+30) is now
native and exact across its 12-case matrix as well, with the same isolated
return-corridor accounting. The neighboring 21+29+30 composition remains a
3/12 control and is still unsupported.
The third measured extension `0x84214140` (21+26+31) is now native and exact
across its 12-case matrix; the other high-bit triples were still unmeasured at
that point.
The measured extension `0x60214140` (21+29+30) is now native and exact across
its 12-case matrix. Its neighboring 21+29+31 control remains 3/12, preserving
the explicit boundary for the unmeasured triple.
The final bit-14 + bit-16 high-bit-21 triples `0xc0214140` (21+30+31) and
`0xa0214140` (21+29+31) are now native and exact across their 12-case
matrices. This completes all six combinations of bit21 with two of high bits
26, 29, 30 and 31 for this family; other positive compositions remain
unsupported.
The measured bit-14 + bit-15 triple-high extensions `0x6400c140`,
`0xa400c140`, `0xc400c140` and `0xe000c140` (high-bit triples 26+29+30,
26+29+31, 26+30+31 and 29+30+31) are now native and exact across their
12-case matrices. Admission is limited to these four measured triples and
reuses the same accounting rule; other triple-high and larger combinations
remain unsupported.
The measured positive isolated bit-6/high-bit masks `0x200140` (bit 21),
`0x4000140` (bit 26), `0x20000140` (bit 29), `0x40000140` (bit 30) and
`0x80000140` (bit 31) are each exact across their 12-case matrices. The
aggregate masks `0x24000140` (bits 26+29) and `0xe4200140` (bits
21+26+29+30+31) are exact across their 12-case matrices as well.
All ten pairwise combinations of high bits 21, 26, 29, 30 and 31 with state
bit 8 and fighter bit 6 are exact across their 12-case matrices too: masks
`0x4200140`, `0x20200140`, `0x40200140`, `0x80200140`, `0x24000140`,
`0x44000140`, `0x84000140`, `0x60000140`, `0xa0000140` and
`0xc0000140`. These ten pairwise matrices contain 120 measured fixtures;
the 26+29 matrix was already counted in the aggregate evidence above, so the
nine newly added matrices extend the measured positive family to 360 unique
cases. Other positive high-bit compositions remain explicit boundaries.
All ten high-bit triples and all five high-bit quads over bits 21, 26, 29,
30 and 31 with state bit 8 and fighter bit 6 are now ROM-measured through the
full `0x1645c` dispatcher as well. Each mask is exact across 36 fixtures
covering the three fighter distributions, countdown 0/1, mode bit 6 clear/set
and thresholds 0..2 (540 fixtures total). Together with the existing singles,
pairs and all-five-high mask, every non-empty high-bit subset is now admitted
for the no-low-bits positive bit-6+bit-8 family; unmeasured low-bit mixes remain
fail-closed.
The controlled probes
now cover `g0 == 0`, `g0 == 1`, `g0 == 2` and `g0 == 3`; the shared
`0x18e08`/`0x18e00` command-port helper body and a controlled low-result
`0x18644` threshold outcome are also covered. The `0x18978..0x189a4` high-state flag tail is native as well: bits 26..29 use the measured progress/limit gate and bits 30..31 are accumulated unconditionally. The following shared `0x189a8..0x189bc` CHKBIT/ALTERBIT tail is native too, including its observable condition-code result and bit-3 accumulation. The type-22 tail now covers both the progress mismatch and the coherent equal-progress `0x18bd4` call path, including the generic `0x1ab34` type-record resolver and the measured bit-2-clear `0x18b58` branch. Unobserved downstream comparisons and other conditional branches remain ROM-backed or unsupported.

The same bridge now covers the following `fa_player` task entry at
`0x00013f08`. Its observed 842-instruction bootstrap through the first nested
call at `0x00014288`, followed by the accepted 1,652-instruction `0x19ef8`
corridor through `0x0001428c` and the downstream geometry expansion through
`0x000142c0`, followed by the small setup corridor through `0x00014310`, the
observed preamble through `0x000143e4` and its state-neutral prefix through
`0x000143fc`, the observed `0x0001ab74` entry prefix through `0x0001abf4`,
the `0x00027ce0` entry prefix through `0x00027d00`, the immediate calls to
`0x00028184` and `0x00028780`, the observed prefix through `0x00028268` and
the accepted `0x00028780` geometry body and the measured
`0x00027d90`/`0x00027dcc`/`0x00027fa0 -> 0x0002901c` and
`0x00028174 -> 0x00029414` calls and the measured `0x00014400 -> 0x00017710`,
`0x00014404 -> 0x0001791c`, `0x00014408 -> 0x0004b640`,
`0x00014414 -> 0x00016504` and `0x00014418 -> 0x000180bc` chain, is native C and matches the ROM
endpoint exactly; later player branches remain explicit original-i960
continuations. A real sixth-entry snapshot therefore
advances through both fighter task records and back to the main loop while
retaining clearly marked ROM-backed boundaries.

- character and arena selection;
- the complete match state machine, timeout and game-over transitions;
- fighter physics, hitboxes, hurtboxes, collision, damage and combos;
- ring-out and arena-boundary handling;
- CPU opponent decision logic; and
- evidence-backed portable fighter/object structures above raw addresses.

The accepted `0x19ef8` corridor now runs the recovered `0x1a1e4`
selector-setup interpreter (`player_selector_execute_setup`) instead of
the previous manual record stores; the `0x505`/`0x284` caller guard and
the post-interpreter `+0x1a8`/`+0x1aa` stores remain (v0294). Measured
next player targets after the coli closure are recorded in
`decomp/i960/notes/fa_player_next_targets_v0292.md`.

Status (v0389): the live `0x505` selector-`0x19ef8` corridor
`0x14288 → 0x1428c` is pinned ROM-backed at 1622 steps / 4 calls /
4 rets from the parked `out/pre14288.vf2snap` entry (`+0x1a4 == 0`,
CC=NONE, `g0 == 0x505`): opcode-1 `0x1a408` copies + post-addo cursor
`0x200e8b3`, mode-dispatched 20x3 expansion (5/52/3 histogram),
`g2 = table + 27` census advance, census-outer-17 float arm
(`0x29724[5] = 0x16e`, triple `0, 0, 0x46800013 → 0, 0, 0x4000`,
`+0xbdc = 0x20`). The forced-g0 `0x4505` shape never occurs live and
stays fail-closed. The shared opcode-8 fix (no fighter stores; the
`0x1a408` copies belong to opcode 1) keeps planar rotation tests
green. See `decomp/i960/notes/player_19ef8_live_v0389.md`. The frozen
`0x1428c` head (setbit-26 + `27b5c` fanout) is the next boundary.

Status (v0390): the measured `0x1428c → 0x142c0` head is native at
9247 steps / +6 calls / +6 rets (10869 total with the corridor, +10/+10
on base/boot/natres parks): setbit-26 store (F0 `0x800 → 0x4000800`,
no CC write), `call 0x270d4` five-slot wrapper off record `0x0201c2fc`
(selectors `0x0505/0x0039/0x00f1/0x00e7/0x00af`, 9235/+5/+5, exits
EQUAL via the cmpdeco tail), and the 7-insn `0x1429c → 0x142c0` tail
(`+0x10 = 0x501500`, `+0x0c = 0x142f4`, `g0 = +0x640`, `g1 = +0x04`,
`g2 = +0x1b0`). Entry gated on record `0x0201c2fc` + entry F0
`0x800`; zero record/scratch and unmeasured selectors stay
fail-closed. See `decomp/i960/notes/player_1428c_head_v0390.md`. The
next boundary is the `0x142c0` geometry-expansion body (`call 0x4b838`);
`hybrid_execute_player_142c0` is native-chained (passes
`native-sixth-dispatch`) and the partial `resume-trace` witness from
`at142c0-a.vf2snap` (56 steps, +3 calls, +3 rets) is recorded; a
focused byte-exact fixture (five-slot payload + float triple vs
`player_270d4_slot_pin_v0358.md` style) remains open. See
`decomp/i960/notes/player_142c0_v0391.md`.

Status (v0537): the second measured player shape, `pre14288-natres`, is now
native through the same boundary. Its corridor reaches `0x1428c` in
`1622/+4/+4` with full state equality after the measured late clear of
`player+0xbdd`; its exact head F0 word is `0x80000882`, and the five-slot
geometry head reaches `0x142c0` in `10869/+10/+10` with full equality. The
existing base shape `0x00000800` remains covered. Other F0 words, zero
record/scratch and unmeasured slot selectors remain fail-closed. See
`decomp/i960/notes/player_natres_142c0_v0537.md`.

Status (v0538): the measured `pre14288-boot` shape is now native through the
same boundary. It reaches `0x1428c` in `1622/+4/+4` and `0x142c0` in
`10869/+10/+10` with full state equality. This shape enters with local-frame
depth zero, `player+0xbd8 == 0` and selector branch base zero; the oracle's
measured transient scratch base is `0x520000`, with record
`0x0201c2fc`, selectors `0x0505/0x0039/0x00f1/0x00e7/0x00af` and head F0
`0x00000800`. These exceptions are gated to the measured `0x505` /
`0x00510980` shape. Other zero-frame, zero-scratch, branch-base and selector
compositions remain fail-closed. See
`decomp/i960/notes/player_boot_142c0_v0538.md`.

Status (v0539): the `fa_rob` `0x14640` compare-prefix now admits the measured
bit-4-clear greater sibling. With `+0x654 != 0`, neutral state byte,
`+0x1aa=2`, `+0x62a=1` and flags `0x04200000`, the generic dispatcher reaches
the `0x146d8` return in 15 instructions including the consumed ret (14 in
the direct tail), with full live-state equality. Other greater relations and
unmeasured bit/state compositions remain fail-closed. See
`decomp/i960/notes/fa_player_14640_bit4clear_greater_v0539.md`.

Status (v0540): the same compare-prefix now also admits the measured state-13
greater witness with bit 4 clear and `(s16(+0x1aa),s16(+0x62a))=(2,1)`. The
state tail clears `+0x654` and reaches `0x146d8` in 16 instructions (17 with
the consumed return); other greater state/flag compositions remain
fail-closed. See `decomp/i960/notes/fa_player_14640_bit4clear_state13_v0540.md`.

Status (v0559): the live `0x505` `fa_player` `0x19ef8` corridor now admits
the measured nonzero entry-state bits 5, 6, 21 and 23 in `fighter+0x1a4`.
Singletons reach `0x1428c` in 1631/1627/1634/1624 instructions respectively
(the zero-state baseline is 1622); all 15 nonzero combinations are also exact,
as are all 28 remaining state-bit singletons. Each remaining singleton was
also composed with all 16 subsets of the four branch bits: 448 mixed cases
match full live state. Bit 5 sets final `+0x1a4` bit 7, bit 21 toggles the
player-word bit 6, and bit 23 copies `0x0050a010` to player `+0x1c`. Every
measured combination containing one, two or three additional non-branch bits is now
also admitted; the 378-pair × 16-branch matrix adds 6048 full live-state
comparisons. The complete three-bit family adds 3276 × 16 exact comparisons
across every subset of branch bits 5/6/21/23. Words with four or more
non-branch bits remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_state_flags_v0550.md`.

Status (v0560): the measured selector `0x284` sibling of the same
`0x19ef8` corridor is now native for the depth-zero `0x00510980` park. Its
setup stream is opcode 1 followed by terminator 0 at `data+0x0b`; the
expansion census is `33×06, 15×04, 9×03, 3×01`, with the measured 33-byte
long-arm stream and float cursor `table+0xbcc`. The corridor reaches
`0x1428c` in 1804 instructions with 4 calls/returns and full live-state
equality. Other selector values, entry shapes and unmeasured stream siblings
remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_selector284_v0560.md`.

Status (v0561): the measured `fa_rob` `0x1442c` state-25/state-25 successor
now reaches the existing `0x144b0` neutral tail. With the measured
`+0x194/+0x1aa/+0x858/+0x808` shape, the integrated witness matches 98
instructions, 3 calls/returns, the `0x1463c` boundary and full live-state
equality; the final `0x14560` compare is LESS for state 25. Equal/greater
`r13` shapes and other unmeasured state compositions remain fail-closed. See
`decomp/i960/notes/fa_player_1442c_state25_state25_v0561.md`.

Status (v0562): the same measured `0x1442c` state-25 arm now admits the
state-22 successor. The integrated witness also matches 98 instructions,
3 calls/returns, the `0x1463c` boundary and full live-state equality; its
final `0x14560` compare is LESS. No additional state family is inferred from
this single witness. See
`decomp/i960/notes/fa_player_1442c_state25_state22_v0562.md`.

Status (v0563): the measured state-25 successor sweep now covers
`17..23,25..26,28..31` in the integrated `0x1442c` fixture. Every case
matches full live state and 3 calls/returns; all cases take the LESS compare
tail, with 98 instructions except successor 28 at 92. Successors 24 and 27
retain their separately recovered 105/126-instruction arms. States outside
this measured family remain fail-closed. See
`decomp/i960/notes/fa_player_1442c_state25_successor_family_v0563.md`.

Status (v0564): the same integrated fixture now proves the complete bounded
successor-byte sweep `fighter1 +0x197 = 1..31` for `fighter0 +0x197 = 25`.
Successor 16 takes 144 instructions, 24 takes 105, 27 takes 126, and 28
takes 92; every other measured successor takes 98. All 31 cases match full
CPU/condition/procedure/Model 2A state at `0x1463c`. Values outside this
bounded sweep and other fighter fields remain fail-closed. See
`decomp/i960/notes/fa_player_1442c_state25_successor_sweep_v0564.md`.

Status (v0566): the live `0x19ef8` corridor now admits the measured
non-branch state mask `fighter+0x1a4 = 0x0000000f` (bits 0,1,2,3) across all
16 subsets of branch bits 5,6,21,23. Every case matches full live state and
four calls/returns; the corridor counts range from 1622 to 1650 according to
the measured branch corrections. Other quadruple masks and five-or-more
non-branch bits remain explicit fail-closed boundaries. See
`decomp/i960/notes/fa_player_19ef8_quadruple_0f_v0566.md`.

Status (v0567): the same corridor also admits measured non-branch mask
`fighter+0x1a4 = 0x00000017` (bits 0,1,2,4) across all 16 subsets of branch
bits 5,6,21,23. Every case matches full live state and four calls/returns;
the unrelated bit-7 extension remains an explicit fail-closed control. Other
quadruple masks and five-or-more non-branch bits remain unsupported. See
`decomp/i960/notes/fa_player_19ef8_quadruple_17_v0567.md`.

Status (v0568): the measured four-bit family is complete for masks `0x1b`
(bits 0,1,3,4), `0x1d` (bits 0,2,3,4) and `0x1e` (bits 1,2,3,4). Each mask
matches all 16 branch-bit compositions with full live-state equality and four
calls/returns; bit-7 extensions remain explicit unsupported controls. Other
quadruple masks remain fail-closed. See
`decomp/i960/notes/fa_player_19ef8_quadruple_family_v0568.md`.

Status (v0569): the same corridor admitted the measured five-bit low mask
`fighter+0x1a4 = 0x0000001f` (bits 0..4) across all 16 subsets of branch bits
5,6,21,23. Every case matched full live state and four calls/returns; adding
bit 7 (`0x9f`) was an explicit unsupported control at that revision. Other
five-bit and larger compositions remained fail-closed. See
`decomp/i960/notes/fa_player_19ef8_five_low_v0569.md`.

Status (v0570): the measured extension `fighter+0x1a4 = 0x0000009f` (bits
0..4 and 7) is now native across all 16 subsets of branch bits 5,6,21,23.
Every case matches full live state and four calls/returns; bit 8 (`0x19f`)
was an explicit unsupported control at that revision. See
`decomp/i960/notes/fa_player_19ef8_mask_9f_v0570.md`.

Status (v0571): the measured extension `fighter+0x1a4 = 0x0000019f` (bits
0..4, 7 and 8) is now native across all 16 subsets of branch bits 5,6,21,23.
Every case matches full live state and four calls/returns; bit 10 (`0x59f`)
was an explicit unsupported control at that revision. See
`decomp/i960/notes/fa_player_19ef8_mask_19f_v0571.md`.

Status (v0572): the measured extension `fighter+0x1a4 = 0x0000059f` (bits
0..4, 7, 8 and 10) is now native across all 16 subsets of branch bits
5,6,21,23. Every case matches full live state and four calls/returns; bit 12
(`0x1059f`) was an explicit unsupported control at that revision. See
`decomp/i960/notes/fa_player_19ef8_mask_59f_v0572.md`.

Status (v0573): the measured extension `fighter+0x1a4 = 0x0001059f` (bits
0..4, 7, 8, 10 and 12) is now native across all 16 subsets of branch bits
5,6,21,23. Every case matches full live state and four calls/returns; bit 14
(`0x5059f`) was an explicit unsupported control at that revision. See
`decomp/i960/notes/fa_player_19ef8_mask_1059f_v0573.md`.

Status (v0574): the measured extension `fighter+0x1a4 = 0x0005059f` (bits
0..4, 7, 8, 10, 12 and 14) is now native across all 16 subsets of branch
bits 5,6,21,23. Every case matches full live state and four calls/returns; bit
15 (`0x8059f`) was an explicit unsupported control at that revision. See
`decomp/i960/notes/fa_player_19ef8_mask_5059f_v0574.md`.

Status (v0575): the measured extension `fighter+0x1a4 = 0x0008059f` (bits
0..4, 7, 8, 10, 12, 14 and 15) is now native across all 16 subsets of branch
bits 5,6,21,23. Every case matches full live state and four calls/returns; bit
16 (`0x18059f`) was an explicit unsupported control at that revision. See
`decomp/i960/notes/fa_player_19ef8_mask_8059f_v0575.md`.

Status (v0576): the measured extension `fighter+0x1a4 = 0x0018059f` (bits
0..4, 7, 8, 10, 12, 14, 15 and 16) is now native across all 16 subsets of
branch bits 5,6,21,23. Every case matches full live state and four
calls/returns; bit 17 (`0x20059f`) remains an explicit unsupported control.
See `decomp/i960/notes/fa_player_19ef8_mask_18059f_v0576.md`.

Status (v0578–v0580): the same corridor now also admits the independently
measured masks `0x0040059f`, `0x0100059f`, `0x0200059f`, `0x0400059f`,
`0x0800059f`, `0x1000059f`, `0x4000059f` and `0x8000059f`. Each has exact
full-state equality across all 16 branch-bit compositions. The `0x2000059f`
value is the already-covered bit-21 branch composition, not a new non-branch
mask. Other larger combinations remain explicitly unsupported. See
`decomp/i960/notes/fa_player_19ef8_high_masks_v0580.md`.

Status (v0551/v0581): the measured positive state-8 `fa_game_info` composition
`0x0000000e` (bits 1+2+3) is now native through threshold `9`. Its complete
three-distribution/countdown/mode matrix through threshold `8` is `108/108`
exact, and the added threshold-9 slice is `12/12` exact, with a measured
two-instruction positive correction at zero countdown. Threshold `10+`,
unmeasured flag distributions and other positive compositions remain explicit
`VF2_ERROR_UNSUPPORTED` boundaries. See
`decomp/i960/notes/game_info_18644_positive_mask0e_v0551.md`.

Status (v0392): the `0x142c0` body now has a focused ROM-backed
differential fixture (`vf2_player_142c0_live_differential`) restoring
`out/pre14288.vf2snap`, stepping the reference through the full
corridor + head + body to `0x14310` (10925 / +13 / +13) and asserting
full live-state equality against the native wrappers. The focused
comparison exposed and fixed a register-modeling error the coarser
`native-sixth-dispatch` did not catch: at the `0x14310` boundary the ROM
leaves `r15 == phase` (byte `0x0050002b`, loaded at `0x142c4`) and
`r14 == frame_phase` (byte `0x00530005`, loaded at `0x142f4`); the
recovery previously wrote `registers[15]` from `g0`/`table_last_value`.
See `decomp/i960/notes/player_142c0_v0392.md`.

Status (v0664): the same live `0x142c0` fixture now also exercises the
measured `g1 == 1` sibling. The reference and native body both return at
`0x14310` after 55 body instructions, +3 calls / +3 returns, with full
live-state equality; the original `g1 == 0` case remains covered at 56
instructions. See `decomp/i960/notes/player_142c0_g1_one_v0664.md`.

Status (v0393): the fa_rob fighter-exchange body `0x1442c` (called at
`0x14388` when `+0x04(g7) == 0`) is native for the measured live fast
path, together with its two `0x14640` no-op helper calls. Restoring
`out/park-1442c.vf2snap` (driven from `pre14288`), the reference reaches
`0x1463c` in 51 steps / +2 calls / +2 rets; the native wrapper matches
full live state byte-exact and clears both fighters' `+0x198`. This is
the first native block of the collision/state-exchange function that
follows the recovered player corridor. The heavy collision arms
(`0x144b0`/`0x14518`/`0x14570`), non-no-op `0x14640` branches, and the
`+0x04(g7) != 0` shape remain fail-closed (see
`decomp/i960/notes/fa_player_1442c_live_v0393.md`).

Status (v0394): the fa_rob `0x14640` collision/state helper now has a
second measured sibling native: `+0x194 != 0` (`mov 0,r15;
st r15,+0x654(g7)`, CC = LESS, 14 steps / +1 return), alongside the v0393
no-op (`+0x194 == 0`, CC = EQUAL, 12 steps). The shared gates
(`+0x198 == 0`, `+0x654 == 0`, `+0x197` not 27/28, `(g7)` bit 4 clear)
dispatch to both measured exits. `vf2_player_1442c_live_differential`
now runs both ROM-backed cases byte-exact (51 / +2 / +2 and
14 / +0 / +1). The other `0x14640` gates remain fail-closed (see
`decomp/i960/notes/fa_player_14640_sibling_v0394.md`).

Status (v0395): the fa_rob `0x144b0` state-25 collision arm is native
(entered at `0x144b0` when fighter0 `+0x197 == 25`). On the measured live
shape (fighter0 `+0x197 == 25`, fighter1 `+0x197 == 0`, fighter0
`+0x194 == 0`) it runs the `0x19ef8` g0==0 zero-path, the
collision/state-exchange body, and the `0x14628` common exit; span 53
instructions to `0x1463c` with +1 call / +1 return. `vf2_player_1442c_live`
now runs all three ROM-backed cases byte-exact (fast path 51 / +2 / +2,
sibling 14 / +0 / +1, state-25 53 / +1 / +1). The `0x14640` state-25 helper
path (needed for full-`0x1442c` integration) and the other `0x1442c` heavy
arms (`0x14510`/`0x1453c`/`0x14570`) remain fail-closed (see
`decomp/i960/notes/fa_player_144b0_state25_v0395.md`).

Status (v0397): the `0x144b0` cmpobl-not-taken sibling is native. When
`0x1450c cmpobl r13, r3` does not take (`r13 > r3` unsigned, measured with
fighter1 `+0x808 == 1` / `+0x1aa == 100`), the arm stores `r5` to
`+0x194(f1)` at `0x14510`, branches to the `0x14628` common exit and clears
both `+0x198` (47 steps / +1 / +1, CC = GREATER, `+0x654`/`+0x62a` and the
state chain skipped). The slice also corrects two latent modeling errors
that cancel on the all-zero v0395 pin: ROM `ldos` zero-extends and
`subi r13, r14, r4` computes `+0x808(f1) - +0x858(f0)`. The cmpobl-equal
point is now native too (v0401: `r13 == r3 == 0` via fighter1 `+0x1aa == 0`,
same 47-step fall-through with CC = EQUAL).
The other `0x1442c` heavy arms (`0x1453c`/`0x14570`)
remain fail-closed; the `0x14474` arm is now native for all three
measured entries:
direct (fighter0 `+0x197 == 24`, fighter1 `+0x19f` in {25, 22},
54/55 steps) and swapped (fighter1 `+0x197 == 24`, fighter0 `+0x19f`
in {25, 22}, 57/58 steps via the `0x1446c` swap). Both leave CC =
EQUAL, store `0x01000000` to `+0x194` of the `g8` fighter and clear
bit 0 of its `+0x1a4` (the `0x14640` call on the `+0x197 == 24` side
takes the `+0x194 != 0` sibling since `+0x197` is its high byte).
The both-`== 24` shape is now native too on the f0-priority direct
path (56/57 steps, prefix both siblings 15+15).
Every other `+0x19f` value on all three `0x14474` entries is now
native as well (v0402): the `0x14498` escape restores `g7/g8` and runs
the neutral `0x144a0 -> 0x14528 -> 0x14548 -> 0x14560 -> 0x14628` exit
with no `+0x194`/`+0x1a4` stores (57 direct / 60 swapped / 59 both-24
steps; last compare GREATER for neutral f1, LESS for `r8 == 24`).
Non-neutral downstream states stay fail-closed
(see `decomp/i960/notes/fa_player_144b0_sibling_v0397.md`,
`decomp/i960/notes/fa_player_144b0_equal_v0401.md`,
`decomp/i960/notes/fa_player_14474_arm_v0398.md`,
`decomp/i960/notes/fa_player_14474_swapped_v0399.md`,
`decomp/i960/notes/fa_player_14474_both24_v0400.md` and
`decomp/i960/notes/fa_player_14498_escape_v0402.md`).
Status (v0403, measurement only): the `0x1453c` arm head
(`+0x197(g7) = 16`, 3 steps to `0x14570`) is scoped but not recovered:
the tail faults in `0x1ab34` at `0x1ab4c` for the parked `+0x194` low
half 0 and needs a type-5 record index not yet measured; the f1 == 27
swap and `0x14548..0x1456c` tail joins stay fail-closed (see
`decomp/i960/notes/fa_player_1453c_tail_blocked_v0403.md`).
Status (v0404): the `0x1453c` state-27 arm is now recovered as the
standalone `hybrid_execute_player_1453c` (type-5 walk via `+0x194(g7)`,
52 steps / +1 call / +1 return to `0x1463c`).  The v0403 blocker is
resolved by mining the `0x0200d34c` type-5 chains for a valid index
(`0x73`).  The walker is modelled through `vf2_hybrid_coli_1ab34_execute`,
so frame linkage and call/return counters match the reference exactly; a
type-5 walk miss and the unmeasured scaling/text branches stay fail-closed.
Pinned by `vf2_player_1453c_live_differential`.  The arm is validated at
the `0x14528` synthetic entry and is not yet wired into the `0x1442c`
body dispatch (see reachability note); the separate `0x14640` state-27
type-15 walk and the f1 == 27 swap path remain explicit boundaries (see
`decomp/i960/notes/fa_player_1453c_state27_v0404.md`).
Status (v0415): the measured f1 == 27 swap path at `0x14530..0x14538` is
now native too. From the `0x14528` head with `r7 != 27`, `r8 == 27`, and a
valid type-5 index in the second fighter's `+0x194`, the recovery performs
the three-register swap and matches the ROM through `0x1463c` in 56
instructions / +1 call / +1 return. The expanded
`vf2_player_1453c_live` fixture proves both direct (52-step) and swapped
shapes with full live-state equality. Other `0x1453c` scaling/text/walker
variants and the broader `0x1442c` heavy-arm dispatch remain explicit
boundaries. See
`decomp/i960/notes/fa_player_1453c_swap_v0415.md`.
Status (v0416): the measured `0x14570` state-16 joins are native as well:
`(r7,r8)=(16,0)` reaches `0x1463c` in 52 instructions, `(0,16)` in 55, and
`(16,16)` takes the measured `0x500028` bit-0 gate for 54 instructions
without the swap or 58 with the swap. The six-case
`vf2_player_1453c_live` fixture proves these joins together with the two
state-27 cases, including full live-state equality, and
`vf2_player_1442c_state16_live` proves both-state-16 integration through the
real body (100/104 instructions). Other state combinations, scaling/text/walker
variants and the remaining `0x1442c` heavy-arm dispatch remain explicit
boundaries. See
`decomp/i960/notes/fa_player_1453c_state16_v0416.md`.
Status (v0417): the measured direct state-16 first-scaling arm is native when
`+0x1a4(g8)` bit 0 is set. It scales the type-5 record byte, selects the
`0x1b979` table and reaches `0x1463c` in 55 instructions. The expanded
`vf2_player_1453c_live` fixture proves this shape with full live-state
equality; scaled swapped/state-27 variants and the later scaling/text arms
remain explicit boundaries. See
`decomp/i960/notes/fa_player_1453c_scaling_v0417.md`.
Status (v0418): the direct state-16 `0x145c0` second gate is native for the
measured `+0x3351` bit-6-set and `g8` bit-29-clear composition. It reaches
`0x1463c` in 54 instructions, two more than the short tail, and preserves the
same record-byte result. The eight-case `vf2_player_1453c_live` fixture proves
this alongside the prior state-27/state-16 shapes; other second-gate and
later scaling/text compositions remain explicit boundaries. See
`decomp/i960/notes/fa_player_1453c_second_gate_v0418.md`.
Status (v0419): the direct state-16 later scaling arm is native for the
measured `+0x3351` bit-6-set and `g8` bit-29-set composition. The ROM takes
the `0x145cc..0x145d4` `shro`/`addo`/table-select sequence and reaches
`0x1463c` in 57 instructions. The nine-case `vf2_player_1453c_live` fixture
proves this with full live-state equality; swapped/state-27 scaling and the
text branch remain explicit boundaries. See
`decomp/i960/notes/fa_player_1453c_later_scaling_v0419.md`.
Status (v0420): the direct state-16 board-bit-9-clear text tail is native for
the measured short composition. The ROM calls `0x7fc0` with source
`0x1b970` and destination `0x010006e8`, writes eight glyph shorts, and reaches
`0x1463c` in 126 instructions with two calls/returns. The ten-case
`vf2_player_1453c_live` fixture proves this with full live-state equality;
scaled/swapped text variants remain explicit boundaries. See
`decomp/i960/notes/fa_player_1453c_text_v0420.md`.
Status (v0421): the first-scaling bit-0 arm is native across the measured
state-27/state-16 matrix: direct/swapped state 27 takes 55/59 instructions,
swapped state 16 takes 58, and both-state-16 direct/swapped takes 57/61.
The fifteen-case `vf2_player_1453c_live` fixture proves these with full
live-state equality and one call/return each. Other scaling compositions and
scaled text variants remain explicit boundaries. See
`decomp/i960/notes/fa_player_1453c_scaling_matrix_v0421.md`.
Status (v0422): the `0x145c0` bit-6 second gate is native across the measured
state-27/state-16 matrix when g8 bit 29 is clear: direct/swapped state 27
takes 54/58 instructions, swapped state 16 takes 57, and both-state-16
direct/swapped takes 56/60. The twenty-case `vf2_player_1453c_live` fixture
proves these with full live-state equality and one call/return each;
bit-29-set and mixed scaling combinations remain explicit boundaries. See
`decomp/i960/notes/fa_player_1453c_second_gate_matrix_v0422.md`.
Status (v0423): the bit-29 later-scaling arm is native across the measured
state-27/state-16 matrix with `+0x3351` bit 6 set: direct/swapped state 27
takes 57/61 instructions, swapped state 16 takes 60, and both-state-16
direct/swapped takes 59/63. The 25-case `vf2_player_1453c_live` fixture
proves these with full live-state equality and one call/return each; mixed
first/later scaling and scaled text remain explicit boundaries. See
`decomp/i960/notes/fa_player_1453c_later_scaling_matrix_v0423.md`.
Status (v0424): the mixed first/later scaling matrix is native. With first
scaling enabled and the second gate taken, direct/swapped state 27 reaches
57/60 (bit 29 clear) and 60/64 (bit 29 set), swapped state 16 reaches 60/63,
and both-state-16 direct/swapped reaches 59/62 and 63/66. The 35-case
`vf2_player_1453c_live` fixture proves these with full live-state equality;
mixed scaled text remains an explicit boundary. See
`decomp/i960/notes/fa_player_1453c_mixed_scaling_v0424.md`.
Status (v0429): the board-bit-9-clear text tail now covers the measured
unscaled state-27/state-16 direct, swapped and both-state-16 joins, plus
direct state-16 first-scaling, second-gate and later-scaling variants. The
expanded fixture proves 126/130/129/128/132/129/128/131-step shapes with two
calls/returns and full live-state equality. Other text compositions remained
explicit boundaries at that earlier checkpoint. See
decomp/i960/notes/fa_player_1453c_text_matrix_v0429.md.
Status (v0430): the board-bit-9-clear text tail now covers all 35 accepted
0x1453c/0x14570 state/scaling shapes, including swapped, both-state-16 and
mixed first/later-scaling paths. Every text variant adds 74 instructions and
one call/return to its corresponding short path; the expanded fixture proves
full live-state equality. Other 0x1453c walker misses and unrecognized state
shapes remain explicit boundaries.
Status (v0433): the `0x144b0` state-25 arm now admits the measured
state-16 successor. When the `0x1450c cmpobl` takes (`r13 < r3`), the
`0x14560` fall-through swaps into the recovered `0x14570` type-5 body;
the direct arm matches 99 instructions with two calls/returns, and the
integrated `0x1442c` path matches 144 instructions with four calls/returns.
The focused live fixture proves exact CPU/machine equality for both forms.
Other state-25 successors and unmeasured `0x144b0` compositions remain
explicit boundaries (see
`decomp/i960/notes/fa_player_144b0_state16_v0433.md`).
Status (v0434): the same state-25 arm now admits the measured state-24
successor for the neutral `0x19f` miss. The `0x14474`/`0x14498` prefix
reaches `0x144b0`, and the direct/integrated fixtures prove 53/105
instructions with one/three calls and returns plus exact live-state equality.
Other state-24 `0x14474` compositions remain explicit boundaries (see
`decomp/i960/notes/fa_player_144b0_state24_v0434.md`).
Status (v0435): the integrated state-25/state-24 arm also admits the measured
`0x14474` writes for fighter0 `+0x19f == 25` and `22`. The two witnesses prove
59/60 instructions with two calls/returns and exact live-state equality;
other state-24 compositions remain explicit boundaries (see
`decomp/i960/notes/fa_player_1442c_state25_state24_1474_v0435.md`).
Status (v0436): the integrated state-25/state-27 setup is native through the
measured state-27 helper, which clears fighter1 `+0x194` before the state byte
is re-read. The neutral continuation now proves 126 instructions with four
calls/returns and exact live-state equality. Direct state-27 entry at
`0x144b0` is now also native for the measured direct state-25/state-27
successor: 100 instructions with two calls/returns and exact live-state
equality. Other direct state-25 compositions remain explicit boundaries (see
`decomp/i960/notes/fa_player_144b0_state27_v0440.md`).
Status (v0405): the `0x14640` state-27 arm is now native as the standalone
`hybrid_execute_player_14640_state27` (type-15 walk via `+0x194(g7)`,
41 steps / +1 call / +1 return to the `0x146c4` ret).  It requires
`+0x198 == 0`, `+0x654 == 0` and `+0x197 == 27` on fighter g7, stores
`r4 = s16(+1(rec)) - 1` into `+0x62a(g7)`, moves the original full
`+0x194(g7)` u32 into `+0x654(g7)` and clears `+0x194(g7)`; bit 20 of
`0x500068` must be clear and the type-15 walk must hit.  The arm is
dispatched from `hybrid_execute_player_14640` when `+0x197 == 27` and is
then wired through the `0x146c4` ret, so the full `0x1442c` f0 == 27 flow
is natively reachable.  Final reference `compare_result` is NONE.  Pinned
by `vf2_player_14640_state27_live_differential`.  The state-28
(`0x1469c`) sibling remains an explicit boundary (see
`decomp/i960/notes/fa_player_14640_state27_v0405.md`).
Status (v0406): the `0x14640` state-28 arm is now native as the standalone
`hybrid_execute_player_14640_state28` (no walker, 13 steps / +0 call / +0
return to the `0x146c4` ret).  It requires `+0x198 == 0`, `+0x654 == 0`
and `+0x197 == 28` on fighter g7, adds 3 to `s16(+0x1aa(g7))` and stores
the u16 back, clears `+0x194(g7)`, leaves `r15 = 0` and `r3` the new
`+0x1aa` value.  The arm is dispatched from `hybrid_execute_player_14640`
when `+0x197 == 28` and is then wired through the `0x146c4` ret, so both
the state-27 and state-28 f0 flows are natively reachable.  Final
reference `compare_result` is EQUAL.  Pinned by
`vf2_player_14640_state28_live_differential`.  The `+0x654 != 0`
`+0x1aa`/`+0x62a` compare arm and the `+0x197` not 27/28 neutral tail
(`0x146b0`/`0x146c8`/`0x146dc`) remain explicit boundaries (see
`decomp/i960/notes/fa_player_14640_state28_v0406.md`).
Status (v0407): the `0x14640` bit-4-set neutral arm is now native as the
standalone `hybrid_execute_player_14640_bit4set` (no walker, 12 steps /
+0 call / +0 return to the `0x146c4` ret).  It requires `+0x198 == 0`,
`+0x654 == 0`, `+0x197` not 27/28/13 and bit 4 of `(g7)` SET; it clears
`+0x194(g7)` and leaves `r15 = 0`, `r3 = +0x197`.  The arm is dispatched
from `hybrid_execute_player_14640` when bit 4 of `(g7)` is set and
`+0x197` not 27/28/13, and is then wired through the `0x146c4` ret.  Final
reference `compare_result` is GREATER.  Pinned by
`vf2_player_14640_bit4set_live_differential`.  The `r3 == 13` sibling
(which takes the `0x146c8` tail), the `+0x654 != 0` `+0x1aa`/`+0x62a`
compare arm and the `r198 != 0` escape remain explicit boundaries (see
`decomp/i960/notes/fa_player_14640_bit4set_v0407.md`).
Status (v0408): the `0x14640` escape arm is now native as the standalone
`hybrid_execute_player_14640_escape` (no walker, 5 steps / +0 call / +0
return to the `0x146e8` ret).  It requires `+0x198 != 0` on fighter g7
(the `0x14644 cmpobne 0, r3` jumps directly to `0x146dc`), stores r3
(= the `+0x198` value) to `+0x194(g7)`, clears `+0x654(g7)` and leaves
`r15 = 0`, `r3 = +0x198`.  The arm is dispatched from
`hybrid_execute_player_14640` when `+0x198 != 0` and is then wired through
the `0x146e8` ret.  Final reference `compare_result` is LESS.  Pinned by
`vf2_player_14640_escape_live_differential`.  The `+0x654 != 0`
`+0x1aa`/`+0x62a` compare arm (which can also jump to this same
`0x146dc` escape) remains an explicit boundary (see
`decomp/i960/notes/fa_player_14640_escape_v0408.md`).
Status (v0409): the `0x14640` compare-prefix arm is now native as the
standalone `hybrid_execute_player_14640_compare` (no walker, 15 steps /
+0 call / +0 return to the `0x146c4` ret).  It requires `+0x198 == 0`,
`+0x654 != 0` (the `0x1464c cmpobe 0, r3` not taken) and
`s16(+0x1aa) > s16(+0x62a)` (the `0x14658 cmpobe r13, r14` not taken) on
fighter g7; on the measured `+0x197` not 27/28/13, bit-4-set shape it
clears `+0x194(g7)` and leaves `r15 = 0`, `r3 = +0x197`,
`r13 = s16(+0x1aa)`, `r14 = s16(+0x62a)`.  The arm is dispatched from
`hybrid_execute_player_14640` when `+0x654 != 0` and is then wired through
the `0x146c4` ret.  Final reference `compare_result` is GREATER.  Pinned
by `vf2_player_14640_compare_live_differential`.  The
`s16(+0x1aa) <= s16(+0x62a)` escape jump and the compare-prefix
state-27/state-28/bit-4-clear siblings remain explicit boundaries (see
`decomp/i960/notes/fa_player_14640_compare_v0409.md`).
Status (v0410): the `0x14640` compare-prefix escape arm is now native as
the standalone `hybrid_execute_player_14640_compare_escape` (no walker,
10 steps / +0 call / +0 return to the `0x146e8` ret).  It requires
`+0x198 == 0`, `+0x654 != 0` (the `0x1464c cmpobe 0, r3` not taken) and
`s16(+0x1aa) == s16(+0x62a)` (the `0x14658 cmpobe r13, r14` taken to
`0x146dc`) on fighter g7; it stores r3 (= the `+0x654` value, distinct
from the v0408 `+0x198` escape) to `+0x194(g7)` and clears `+0x654(g7)`,
leaving `r15 = 0`, `r3 = +0x654`, `r13 = s16(+0x1aa)`,
`r14 = s16(+0x62a)`.  The arm is dispatched from `hybrid_execute_player_14640`
when `+0x654 != 0` and `s16(+0x1aa) == s16(+0x62a)` and is then wired
through the `0x146e8` ret.  Final reference `compare_result` is EQUAL.
Pinned by `vf2_player_14640_compare_escape_live_differential`.  The
`s16(+0x1aa) < s16(+0x62a)` fall-through and the compare-prefix
state-27/state-28/bit-4-clear siblings remain explicit boundaries (see
`decomp/i960/notes/fa_player_14640_compare_escape_v0410.md`).
Status (v0425): the `0x14640` state-27 compare-prefix sibling is native for
the measured signed-less shape. With `+0x654 != 0`, `+0x1aa < +0x62a`,
`+0x197 == 27`, a valid type-15 walk and board bit-20 clear, it reaches
`0x146c4` in 44 instructions with one call/return; the original `+0x654 == 0`
shape remains 41 instructions. The expanded state-27 fixture proves both
with full live-state equality and generic dispatch reaches the new arm.
Other compare-prefix state-28/bit-4-clear and non-less relations remain
explicit boundaries. See
`decomp/i960/notes/fa_player_14640_state27_compare_less_v0425.md`.
Status (v0426): the `0x14640` state-28 compare-prefix sibling is native for
the measured signed-less shape. With `+0x654 != 0`, `+0x1aa < +0x62a` and
`+0x197 == 28`, it reaches `0x146c4` in 16 instructions; the original
`+0x654 == 0` shape remains 13 instructions. The expanded state-28 fixture
proves both with full live-state equality and generic dispatch reaches the
new arm. Other compare-prefix relations remain explicit boundaries. See
`decomp/i960/notes/fa_player_14640_state28_compare_less_v0426.md`.
Status (v0427): the neutral bit-4-clear less-than tail now admits the
measured nonzero `+0x194` sibling. With `+0x654 != 0` and signed
`+0x1aa < +0x62a`, it reaches `0x146d8` in 16 instructions and clears
`+0x654`; the zero `+0x194` shape remains 14 instructions. The neutral
bit-4-set sibling returns at `0x146c4` in 15 instructions. The compare-less
fixture now proves neutral zero, state 13, neutral nonzero and neutral
bit-4-set cases with full live-state equality. Other less-than compositions
remain explicit boundaries.
See `decomp/i960/notes/fa_player_14640_compare_less_nonzero_v0427.md`.

Status (v0428): the measured compare-prefix arms now accept both signed
directions when `+0x1aa` and `+0x62a` are unequal. State 27 and state 28 retain
their 44/16-step compare-prefix tails, while the neutral/state-13 fixture
covers the existing 14/16/15/17-step shapes for the greater witnesses as
well. Equality remains routed to the dedicated escape arm; bit-20 board
shifts, other state compositions and unmeasured siblings remain explicit
boundaries. See the three live fixtures and the v0428 evidence note.

Status (v0431): the compare-prefix equality tail is now dispatched for state
27 and state 28 as well. Both measured shapes take the shared 10-instruction
`0x146dc` tail and return through the helper frame in 11 total instructions /
+1 return; `vf2_player_14640_compare_escape_live` proves the generic dispatch
and full live-state equality. Unmeasured bit-20 shifts and other state
compositions remain explicit boundaries.

Status (v0432): the state-27 type-15 arm now admits the measured board-bit-20
shift at `0x14684`. The compare-prefix witness reaches `0x146c4` in 45
instructions / +1 call / +1 return, one instruction beyond the clear-bit-20
shape; `vf2_player_14640_state27_live` proves the full live-state result.
Other board shifts and state compositions remain explicit boundaries.
Status (v0437): the state-13 neutral tail now admits the measured bit-4-clear
shape alongside the existing bit-4-set path. Both reach `0x146d8` with exact
live-state equality: 13 instructions for bit 4 clear and 14 for bit 4 set,
with no calls or returns. Other state-byte and flag compositions remain
explicit boundaries (see
`decomp/i960/notes/fa_player_14640_state13_bit4_clear_v0437.md`).

Status (v0438): the `0x14528` state-24/state-16 swapped join now admits the
measured `r7 == 24`, `r8 == 16` shape. It takes the existing `0x14564..0x1456c`
swap into the shared type-5 body and matches the ROM in 55 instructions with
one call/return and exact live-state equality; the board-bit-9-clear text
variant matches at 129 instructions with two calls/returns. Other unmeasured
state/scaling combinations and walker misses remain explicit boundaries (see
`decomp/i960/notes/fa_player_1453c_state24_v0438.md`).

Status (v0439): the same `0x14528` fall-through now admits the measured
state-28/state-16 swapped shape (`r7 == 28`, `r8 == 16`). The shared body
matches the ROM in 55 instructions with one call/return and in 129
instructions with the board-bit-9-clear text tail and two calls/returns.
Other unmeasured state/scaling combinations and walker misses remain
explicit boundaries (see
`decomp/i960/notes/fa_player_1453c_state28_v0439.md`).

Status (v0441): a bounded reference sweep of `r7=0..31` with `r8 == 16`
measures the same 55-instruction swapped body for every value except the
dedicated `r7 == 16` and `r7 == 27` arms. Native C now admits that measured
state-byte family; the live fixture proves state 26 and its text-tail sibling
at 55/129 instructions with one/two calls and returns. Values above 31,
other state/scaling compositions and walker misses remain fail-closed (see
`decomp/i960/notes/fa_player_1453c_state16_family_v0441.md`).

Status (v0442): the same bounded dispatch sweep with `r8 == 0` measures a
9-instruction neutral exit for every `r7=0..31` value except the dedicated
state-16 and state-27 arms. Native C now admits that measured neutral family;
the live fixture proves state 26 with zero calls/returns and exact live-state
equality. Values above 31 and other `r8` combinations remain explicit
fail-closed boundaries (see
`decomp/i960/notes/fa_player_1453c_neutral_family_v0442.md`).

Status (v0443): a bounded reference sweep with `r7 == 16` and `r8=0..31`
measures the same 52-instruction direct type-5 body for every value except
the dedicated `r8 == 16` and `r8 == 27` arms. Native C now admits that
measured direct family; the live fixture proves `r8 == 26` and its text-tail
variant with exact live-state equality. Values above 31 and other state-byte
combinations remain explicit fail-closed boundaries (see
`decomp/i960/notes/fa_player_1453c_state16_direct_family_v0443.md`).

Status (v0444): a second full bounded row with `r8 == 1` confirms the same
9-instruction neutral exit for every `r7=0..31` value except `r7 == 16` and
`r7 == 27`. Native C now admits the measured bounded cross-product where both
state bytes are in `0..31` and neither is 16/27; the fixture proves the
state-26/state-1 witness with exact live-state equality. Values above 31 and
dedicated 16/27 combinations remain explicit boundaries (see
`decomp/i960/notes/fa_player_1453c_neutral_cross_product_v0444.md`).

Status (v0445): the integrated `0x1442c` row with fighter 0 state 16 and
fighter 1 state 26 now reaches the direct state-16 type-5 body in 98
instructions with three calls/returns and exact live-state equality. Native C
admits the measured bounded ordinary subset (`f1=0..31` excluding 16, 24, 25
and 27); those special successors and unmeasured state-16 rows remain
explicit boundaries (see
`decomp/i960/notes/fa_player_1442c_state16_ordinary_v0445.md`).

Status (v0446): the integrated state-16/state-27 row is now covered by the
existing post-helper both-state-16 join. The live fixture proves 126
instructions with four calls/returns and exact live-state equality; the
state-24 special continuation remains an explicit boundary (see
`decomp/i960/notes/fa_player_1442c_state16_state27_v0446.md`).

Status (v0447): the integrated state-16/state-24 neutral `+0x19f` miss now
reaches the direct state-16 type-5 body in 105 instructions with three
calls/returns and exact live-state equality. The state-24 `+0x19f` 25/22
write arms and other state-16 compositions remain explicit boundaries (see
`decomp/i960/notes/fa_player_1442c_state16_state24_v0447.md`).

Status (v0448): the integrated state-16/state-24 `+0x19f` write arms now
admit the measured values 25 and 22, matching 59/60 instructions with two
calls/returns and exact live-state equality. Other state-24 flag, scaling and
write compositions remain explicit fail-closed boundaries (see
`decomp/i960/notes/fa_player_1442c_state16_state24_writes_v0448.md`).

Status (v0449): the integrated state-16/state-25 row now admits the measured
zero-selector composition: fighter 0 `+0x194` low halfword `0x6f`, `0x73` or
`0x74`, fighter 1 `+0x194` low halfword zero. The swapped `0x19ef8` zero path
and direct state-16 type-5 tail match in 144 instructions with four
calls/returns and exact live-state equality. Nonzero selectors, other type
indices and sibling compositions remain explicit fail-closed boundaries (see
`decomp/i960/notes/fa_player_1442c_state16_state25_v0449.md`).

Status (v0450): the same integrated row now admits the measured type-8
terminator compositions at fighter 0 low-halfword indices `0x110` and
`0x2cf`. The `0x1ab34` walker returns `g0 == 0`, and the recovered tail
matches in 161/147 instructions with four calls/returns and exact live-state
equality. Other walker misses remain explicit fail-closed boundaries (see
`decomp/i960/notes/fa_player_1442c_state16_state25_walker_miss_v0450.md`).

Status (v0451): the measured `fa_coli` `0x225cc` bit-16 scan-4 witness is now
native through the shared `0x22e24` join. With `g8 + 0x1a4 == 0x00010000`,
`g7 + 0x821 == 4`, and the measured bit-22-clear `g7 + 0x1a4` value, the
`0x22c88` bbs-16 edge matches 217 instructions and exact live state. Other
bit-16 compositions remain explicit fail-closed boundaries (see
`decomp/i960/notes/fa_coli_225cc_bit16_scan4_v0451.md`).

Status (v0452): the measured bit-22-set sibling is now native for the exact
`g7 + 0x1a4 == 0x00400100` flag word. The scan-4/bit-16 path reaches the
g0=5 `0x22d8c` tail and matches 108 instructions with exact live state;
other g7 flag compositions remain explicit fail-closed boundaries (see
`decomp/i960/notes/fa_coli_225cc_bit16_bit22_v0452.md`).

Status (v0453): the same scan-4/bit-16 path now admits the measured g7 flag
family `(flags & bit22) != 0 && (flags & bit4) == 0`. The added witnesses
`0x00400000`, `0x00400001`, `0x00410100` and `0x00c00100` all match the
108-instruction v0452 continuation and full live state; bit-4-set and other
unmeasured compositions remain explicit boundaries (see
`decomp/i960/notes/fa_coli_225cc_bit16_bit22_family_v0453.md`).

Status (v0454): the same route now admits the measured bit-4/bit-12 selector
combinations under g7 bit 22. New witnesses `0x00400010`, `0x00401000` and
`0x00401010` match the oracle at 110, 108 and 122 instructions respectively,
with full live-state equality; unmeasured data-dependent siblings remain
fail-closed (see
`decomp/i960/notes/fa_coli_225cc_bit16_bit22_selectors_v0454.md`).

Status (v0455): the scan-4/bit-16 route now admits the measured g8 selector
family containing only bits 11, 12 and 16. New witnesses `0x00010800`,
`0x00011000` and `0x00011800` match the oracle at 110, 108 and 110
instructions with full live-state equality; other g8 flag bits remain
explicit boundaries (see
`decomp/i960/notes/fa_coli_225cc_bit16_bit11_v0455.md`).

Status (v0456): the exact g8 bit-15/bit-16 word `0x00018000` is now native
on scan 4 with the measured g7 bit-22 word. The `bbs 15` edge skips the
`bbc 16` instruction, producing a 107-instruction continuation with exact
live-state equality; other bit-15 compositions remain explicit boundaries
(see `decomp/i960/notes/fa_coli_225cc_bit16_bit15_v0456.md`).

Status (v0457): five additional exact g8 bit-15/bit-16 selector words are
now native on the same scan-4 route: `0x00018800`, `0x00019000`,
`0x00019800`, `0x00018001` and `0x00018010`. They match 109, 107, 109,
107 and 107 instructions respectively with full live-state equality; the
bit-4 word uses the measured two-instruction direct g0=5 correction. Other
bit-15 compositions remain explicit boundaries (see
`decomp/i960/notes/fa_coli_225cc_bit16_bit15_selectors_v0457.md`).

Status (v0458): eleven further low-selector words are now native:
`0x00018004`, `0x00018005`, `0x00018801`, `0x00018804`, `0x00018805`,
`0x00019001`, `0x00019004`, `0x00019005`, `0x00019801`, `0x00019804` and
`0x00019805`. The 17-word measured set matches the ROM at 107 or 109
instructions with full live-state equality; unmeasured compositions remain
explicit boundaries (see
`decomp/i960/notes/fa_coli_225cc_bit16_bit15_low_cross_v0458.md`).

Status (v0459): fifteen additional bit-4 selector words are now native:
`0x00018011`, `0x00018014`, `0x00018015`, `0x00018810`, `0x00018811`,
`0x00018814`, `0x00018815`, `0x00019010`, `0x00019011`, `0x00019014`,
`0x00019015`, `0x00019810`, `0x00019811`, `0x00019814` and
`0x00019815`. The 32-word measured set remains exact at 107 or 109
instructions with full live-state equality; other compositions remain
explicit boundaries (see
`decomp/i960/notes/fa_coli_225cc_bit16_bit15_bit4_cross_v0459.md`).

Status (v0460): eight additional compact selector words are now native:
`0x00018002`, `0x00018020`, `0x00018040`, `0x00018080`, `0x00018200`,
`0x00018400`, `0x0001c000` and `0x00038000`. They match the ROM at 107
instructions with full live-state equality; `0x0001c000` uses the measured
three-instruction correction. The bit-3 `0x00018008` sibling remains
fail-closed because its downstream branch is not recovered, while bit-8 and
bit-13 variants remain deferred (see
`decomp/i960/notes/fa_coli_225cc_bit16_bit15_bit_selectors_v0460.md`).

Status (v0461): the exact bit-8 sibling `g8 + 0x1a4 = 0x00018100` is now
native on scan 4 with `g7 + 0x1a4 = 0x00400100`. Its compact `0x22a28`
route writes `g7 + 0x194 = 0x14000004`, joins at `0x22bc0`, and matches the
ROM at 103 instructions with full live-state equality. Other bit-8 and
bit-13 compositions remain explicit boundaries (see
`decomp/i960/notes/fa_coli_225cc_bit16_bit15_bit8_v0461.md`).

Status (v0462): the exact bit-3 sibling `g8 + 0x1a4 = 0x00018008` is now
native on scan 4 with `g7 + 0x1a4 = 0x00400100`. The outer bit-3 gate admits
only this measured word; its bit-16 edge skips the downstream `bbc 14` mask
and reaches the common `0x22bc0`/direct g0=5 tail. The ROM-backed fixture
matches 107 instructions with full live-state equality. Other bit-3 words
remain explicit boundaries (see
`decomp/i960/notes/fa_coli_225cc_bit16_bit15_bit3_v0462.md`).

Status (v0463): the exact bit-13 sibling `g8 + 0x1a4 = 0x0001a000` is now
native on scan 4 with `g7 + 0x1a4 = 0x00400100`. It follows the measured
bit-13 `0x22744`/`0x22808`/`0x22848` route and matches 217 instructions with
full live-state equality, including final `g0 = 0x000000ee`. Other bit-13
compositions remain explicit boundaries (see
`decomp/i960/notes/fa_coli_225cc_bit16_bit15_bit13_v0463.md`).

Status (v0464): eight exact bit-13 selector siblings are now native:
`0x0001a001`, `0x0001a004`, `0x0001a010`, `0x0001a020`, `0x0001a040`,
`0x0001a080`, `0x0001a200` and `0x0001a400`. They follow the v0463 route
and each matches 217 instructions with full live-state equality, including
final `g0 = 0x000000ee`; other bit-13 compositions remain explicit
boundaries (see
`decomp/i960/notes/fa_coli_225cc_bit16_bit15_bit13_selectors_v0464.md`).

Status (v0465): the exact bit-3/bit-13 sibling `g8 + 0x1a4 = 0x0001a008`
is now native on scan 4 with `g7 + 0x1a4 = 0x00400100`. It matches 125
instructions with full live-state equality; other bit-3/bit-13 compositions
remain explicit boundaries (see
`decomp/i960/notes/fa_coli_225cc_bit16_bit15_bit13_bit3_v0465.md`).

Status (v0466): four exact bit-13 selector siblings are now native:
`0x0001a100`, `0x0001a800`, `0x0001b000` and `0x0001e000`. They follow the
v0463 route and each matches 217 instructions with full live-state equality,
including final `g0 = 0x000000ee`; other bit-13 compositions remain explicit
boundaries (see
`decomp/i960/notes/fa_coli_225cc_bit16_bit15_bit13_more_selectors_v0466.md`).

Status (v0467): four exact bit-3/bit-13 scan-4 compositions are now native:
`0x0001a108` (121 instructions), `0x0001a808` (127), `0x0001b008` (125) and
`0x0001e008` (125), all with `g7 + 0x1a4 = 0x00400100`. The first takes the
measured compact bit-8 route; the latter three take the measured `+0x804`
bit-8 route, with `0x1e008` also taking the bit-14 direct-tail adjustment.
All four match full live state; other bit-3/bit-13 compositions remain
explicit boundaries (see
`decomp/i960/notes/fa_coli_225cc_bit16_bit15_bit13_bit3_more_v0467.md`).

Status (v0468): eight additional exact bit-3/bit-13 low-selector words are
now native: `0x0001a009`, `0x0001a00c`, `0x0001a018`, `0x0001a028`,
`0x0001a048`, `0x0001a088`, `0x0001a208` and `0x0001a408`. All use
`g7 + 0x1a4 = 0x00400100`, scan 4, match 125 instructions and compare equal
in full live state. Other bit-3/bit-13 compositions remain explicit
boundaries (see
`decomp/i960/notes/fa_coli_225cc_bit16_bit15_bit13_bit3_low_v0468.md`).

Status (v0469): four exact bit-13 scan-4 words without the prior bit-15/bit-16
pair are now native: `0x00002000`, `0x00002001`, `0x00002010` and
`0x0000a000`. With `g7 + 0x1a4 = 0x00400100`, each matches 217 instructions
and full live state through `0x00022294`. Other bit13-only scan-4
compositions remain explicit boundaries (see
`decomp/i960/notes/fa_coli_225cc_bit13_scan4_v0469.md`).

Status (v0470): eight exact bit16+bit13 scan-4 selectors are now native:
`0x00012000`, `0x00012001`, `0x00012004`, `0x00012010`, `0x00012020`,
`0x00012040`, `0x00012080` (218 instructions each) and bit3 sibling
`0x00012008` (126 instructions). All use `g7 + 0x1a4 = 0x00400100` and
compare equal in full live state; other bit16+bit13 compositions remain
explicit boundaries (see
`decomp/i960/notes/fa_coli_225cc_bit16_bit13_v0470.md`).

Status (v0471): nine additional bit16+bit13 high-selector words are now
native: standard selectors `0x00012800`, `0x00013000`, `0x00016000`,
`0x00012810`, `0x00013010` and `0x00016010` match 218 instructions; bit3
siblings `0x00012808`, `0x00013008` and `0x00016008` match 128, 126 and 126
instructions respectively. All use `g7 + 0x1a4 = 0x00400100` and compare
equal in full live state. Other compositions remain explicit boundaries (see
`decomp/i960/notes/fa_coli_bit16_bit13_high_v0471.md`).

Status (v0472): ten further bit16 scan-4 selectors are now native:
`0x00014000`, `0x00014008`, `0x00014800`, `0x00015000` and `0x00015800`
match 108, 108, 110, 108 and 110 instructions; `0x00016800`,
`0x00017000` and `0x00017800` match 218 instructions; and the bit-15
siblings `0x0001d000` and `0x0001f000` match 107 and 217 instructions.
The measured three-instruction direct-tail corrections and `g0 = 0xee`
propagation are retained only for the measured words. Other compositions
remain explicit boundaries (see
`decomp/i960/notes/fa_coli_bit16_bit13_high_v0472.md`).

Status (v0473): sixteen additional selectors are now native on the same
scan-4 route. `0x00014001`, `0x00014004`, `0x00014010`, `0x00014020`,
`0x00014040` and `0x00014080` match 108 instructions; `0x00014808` and
`0x00014810` match 110; `0x00015008` and `0x00015010` match 108;
`0x00015808` and `0x00015810` match 110; `0x0001d008` and `0x0001d010`
match 107; and `0x0001f008` and `0x0001f010` match 125 and 217.
The measured three- and five-instruction direct-tail corrections are kept
word-specific, and all cases compare equal in full live state. Other
compositions remain explicit boundaries (see
`decomp/i960/notes/fa_coli_bit16_bit13_high_v0473.md`).

Status (v0474): the `fa_rob` `0x1453c/0x14570` type-5 walker now admits two
measured miss continuations: fighter `+0x194 == 1` reaches the common return
in 62 instructions and `+0x194 == 2` in 69 instructions. Both compare equal
in full CPU/memory state with one nested call and return. Other walker misses
remain explicit fail-closed boundaries (see
`decomp/i960/notes/fa_player_1453c_type5_miss_v0474.md`).

Status (v0475): the same direct state-27 fixture now proves the complete
selector sweep `+0x194 == 1..32`. This adds the measured miss selectors
`1..12`, `16..21`, `23..24`, `26`, `28..29`, and `31..32`; the seven
type-5 hits in the range remain covered by the existing record path. All 32
cases compare equal in full CPU/memory state, with one nested call and return
for the short tail. Misses outside this bounded sweep remain explicit
fail-closed boundaries (see
`decomp/i960/notes/fa_player_1453c_type5_miss_v0475.md`).

Status (v0479): the direct state-27 `0x1453c/0x14570` type-5 recovery now
covers the measured selector range `+0x194 == 1..128`. The added `33..128`
cases include measured type-5 hits and misses; all 96 compare equal in full
CPU/memory state at `0x1463c`. Misses outside this bounded range remain
explicit fail-closed boundaries (see
`decomp/i960/notes/fa_player_1453c_type5_miss_v0479.md`).

Status (v0489): the `fa_rob` `0x14640` state-27 type-15 miss recovery now
covers the complete measured selector range `+0x194 == 1..256`. The new
selectors `129..256` are all reference-measured misses (`g0 == 0`) and match
the native tail with exact instruction counts and full live-state equality,
including one nested call and return. Misses outside the measured range
remain explicit fail-closed boundaries. See
`decomp/i960/notes/fa_player_14640_type15_miss_v0489.md`.

Status (v0492): the same type-15 miss recovery now covers the measured
selector range `+0x194 == 1..512`. Selectors `257..512` reach `0x146c4`
through the zero-record tail with exact reference/native instruction counts,
one nested call and return, and complete live-state equality. Selectors
outside `1..512` remain explicit fail-closed boundaries. See
`decomp/i960/notes/fa_player_14640_type15_miss_v0492.md`.

Status (v0554): the same type-15 miss recovery now covers the measured
selector range `+0x194 == 1..1359`. Selectors `1025..1359` also reach
`0x146c4` through the existing zero-record tail with exact reference/native
instruction counts, one nested call and return, and complete live-state
equality. Selectors outside `1..1359` remain explicit fail-closed boundaries;
selector `1360` is a measured invalid-table negative control. See
`decomp/i960/notes/fa_player_14640_type15_miss_v0529.md`.

Status (v0490): the sibling `fa_rob` `0x1453c/0x14570` type-5 miss recovery
now covers the complete measured selector range `+0x194 == 1..256`. The new
selectors `129..256` all reach `0x1463c` through one nested `0x1ab34` call and
return, with exact reference/native instruction counts and full live-state
equality. Misses outside the measured range remain explicit fail-closed
boundaries. See
`decomp/i960/notes/fa_player_1453c_type5_miss_v0490.md`.

Status (v0491): the same type-5 miss recovery now covers the measured selector
range `+0x194 == 1..512`. Selectors `257..512` also reach `0x1463c` through
one nested call and return with exact instruction-count and full live-state
equality. Selectors outside `1..512` remain explicit fail-closed boundaries.
See `decomp/i960/notes/fa_player_1453c_type5_miss_v0491.md`.

Status (v0553): the same type-5 miss recovery now covers the measured
selector range `+0x194 == 1..1359`. Selectors `1025..1359` also reach
`0x1463c` through the existing zero-record tail with exact instruction-count
and full live-state equality. Selectors outside `1..1359` remain explicit
fail-closed boundaries; selector `1360` is a measured invalid-table negative
control. See
`decomp/i960/notes/fa_player_1453c_type5_miss_v0528.md`.

Status (v0476): the `fa_rob` `0x14640` state-27 type-15 walker now admits
the complete measured miss sweep `+0x194 == 1..32`. Every selector reaches
the `0x146c4` return through the zero-record arithmetic tail; all 32 cases
compare equal in full CPU/memory state with one nested call and return.
Unmeasured type-15 misses remain explicit fail-closed boundaries (see
`decomp/i960/notes/fa_player_14640_type15_miss_v0476.md`).

Status (v0477): the same `0x14640` state-27 type-15 miss recovery now
covers the complete measured selector sweep `+0x194 == 1..64`. All 64
zero-record cases reach `0x146c4` and compare equal in full CPU/memory state,
with one nested call and return. Misses outside this bounded sweep remain
explicit fail-closed boundaries (see
`decomp/i960/notes/fa_player_14640_type15_miss_v0477.md`).

Status (v0478): the `0x14640` state-27 type-15 recovery now covers the
measured selector range `+0x194 == 1..128`. The added `65..128` cases contain
63 misses and one type-15 hit (`115`); all 64 compare equal in full
CPU/memory state at `0x146c4`. Misses outside this range remain explicit
fail-closed boundaries (see
`decomp/i960/notes/fa_player_14640_type15_miss_v0478.md`).

Status (v0298): `0x29414` types 6/8/10 are now native for both the
bit-19-clear float tail and the measured bit-19-set siblings. The
`+0x1aa` window uses unsigned compares (`r12 > 20` → path B at
`0x294f8`, `r12 <= 10` → float tail, else path A at `0x294ac..0x294f4`
with indexed `(g11)[g12]` stores and optional halfword adds). Path B
early-returns without storing `+0xc50` on board bit 5, a missing
`+0x614 & 0x9000` mask, or `50 < window`. The unreachable-from-this-entry
constant set at `0x29454` remains unmeasured. Type 0 zero-path is
unchanged. `0x19ef8` flag-bit siblings stay deferred because pure
interpretive replay from the parked snapshot still faults at `0x2704c`;
the hybrid `0x14288` mid-corridor continuation and `vf2probe --set-ip`
enable the next live-context drive (see
`decomp/i960/notes/fa_player_29414_bit19_v0297.md`,
`decomp/i960/notes/fa_player_29414_types_v0296.md`,
`decomp/i960/notes/fa_player_19ef8_29414_defer_v0295.md` and
`decomp/i960/notes/fa_player_drive_base_v0293.md`).

Status (v0298): the `0x180bc` player flag tail and the `0x1441c`
epilogue are native. On the measured warm shape the first-dispatch
player task therefore finishes without `hybrid_execute_interpreted_task`
from `0x180bc`. `hybrid_execute_interpreted_until` already routes
`0x28178`/`0x17710`/`0x1791c`/`0x4b640` through
`vf2_hybrid_i960_run_tail` semantic layers (see
`decomp/i960/notes/fa_player_180bc_v0298.md`). Post-`0x28780`
geometry through `0x2826c`/`0x27d90` remains native; physics/hitboxes
and an input-driven pin distinct from PUNCH remain later dedicated
work.

Status (v0301): the input-17 endurance pin covers **two** extra cycles.
Selector-17 phase `0x8a` / `bit7_index10` admits the measured match-latch
sibling `input=previous=0x0f002100` for state0 (1677/33, `r14=6`,
GREATER, header `LOSE(%)`) and state1 navigation==0 (36756/1438,
`r14=7`, EQUAL).
`vf2cycles --input 17 --cycles 2` from `in17-c1` is **2/2 MATCH**
(74 blocks / 42,696 insns, both `0x1645c`), complementary to PUNCH.
A third cycle fails closed on a later frame (`r14` 8 vs 7). The
park-only latch shape and match-latch state1 exit remain fail-closed
(see `decomp/i960/notes/fa_player_input17_index10_v0299.md`).

Status (v0301c): the cycle-3 work-ram residual is closed. Match-latch
index10 state1 stores measured `r20` (`0x00560000`) at `0x005ff600`.
`vf2cycles --input 17 --cycles 64` from `in17-c1` is **64/64 MATCH**
(2368 blocks / 2,428,988 insns, both `0x1645c`). Park-only latch and
navigation!=0 siblings remain fail-closed.

Status (v0302): campaign Fase 7 taint/layout items are closed.
`tools/python/taint.py` on the v0297 `0x29414` traces reports
`branch 0x0002949c depends on fighter0 + 0x01a4 bit 19`. Window
compares at `0x294a4`/`0x294a8` do not inherit `+0x1aa` taint in the
current heuristic (halfword load); that dependency remains memory- and
recovery-backed. `include/vf2/fighter_candidate.h` now also carries
coli mid-body bilateral offsets and the `0x29414` g7 corridor offsets
with neutral `field_XXXX` names only. Physics/hitbox/damage and
`0x19ef8` flag-bit siblings remain unrecovered (see
`decomp/i960/notes/taint_29414_v0302.md` and
`decomp/i960/notes/fighter_candidate_layout_v0302.md`).

Status (v0303): `0x22404` bit-8-set with non-empty mask after
`andnot` (`g0 = 1`, body 72 on the measured one-hit scan) is native,
including the polygon FIFO via `(g11)[g12]`. Slot-1 scan, the
`g8+0x26 != 0` FIFO cursor branch, and the `0x225cc` resolver remain
fail-closed; the coli mid-body tail still requires both contact
results zero (see `decomp/i960/notes/fa_coli_contact_g0_v0303.md`).

Status (v0304): `0x225cc` compact bit-3 sibling is native (12 insns,
counter++/-- net zero). Mid-body tail admits first-contact `g0=1`
with a warm second contact when `g8+0x1a4` bit 3 selects the compact
exit (measured 132/5/6). The 248-insn `0x225cc` body, the `0x18bd4`
shortcut, and second-contact `g0!=0` remain fail-closed (see
`decomp/i960/notes/fa_coli_225cc_bit3_v0304.md`).

Status (v0305): mid-body tail also admits the reverse sibling — first
contact warm, second contact `g0=1` — via the no-restore jump to
compact `0x225cc` (measured 130/5/6, final `g7=fighter1`,
`g8=fighter0`). Both-non-zero cascade at `0x22244`, slot-1 scan, and
the long `0x225cc` body remain fail-closed (see
`decomp/i960/notes/fa_coli_second_contact_v0305.md`).

Status (v0306): `0x22404` slot-1 15-trip scan is native (body 133).
Both contacts can hit when they use different slots; the cascade
early-out at `0x22258` (fighter1 `+0x804` bit 15) is native
(measured 255/5/6). The `0x2227c` tie-break (long `0x225cc` twice),
other cascade arms, and the long `0x225cc` body remain fail-closed
(see `decomp/i960/notes/fa_coli_cascade_v0306.md`).

Status (v0307): cascade pair-greater `cmpobg` (`f1+0x822 > f0+0x822`)
is native (258/5/6). `bl`/`bg` after non-taken `cmpob*` do not
inherit the compare in the reference executor; those arms and the
tie-break remain fail-closed (see
`decomp/i960/notes/fa_coli_cascade_pair_v0307.md`).

Status (v0308): `g8+0x26 != 0` FIFO cursor in `0x22404` is native
(one-hit slot-0 body 79). Long `0x225cc`, `0x18bd4`, and the
`0x2227c` tie-break remain fail-closed (see
`decomp/i960/notes/fa_coli_fifo_cursor_v0308.md`).

Status (v0309): live hybrid `0x19ef8` bit-5 from `punch10` still
fails closed at `0x16464` with zero compared blocks; reference park
replay cannot leave the `0x10fa0` wait. `frontier.py` now ranks call
edges with function attribution (see
`decomp/i960/notes/fa_player_19ef8_live_v0309.md`).

Status (v0310): coli helper `0x23238` early-out (`g0 != 0x2ce`) is
native (body 2). Float-threshold path and the long `0x225cc` parent
remain fail-closed (see `decomp/i960/notes/fa_coli_23238_v0310.md`).

Status (v0311): coli helper `0x230d4` bit-26 compact path is native
(body 15). Bit-26-clear long path remains fail-closed (see
`decomp/i960/notes/fa_coli_230d4_v0311.md`).

Status (v0312): coli table-walk helper `0x1ab34` is native (miss body
16, match body 6). Long `0x225cc` parent remains fail-closed (see
`decomp/i960/notes/fa_coli_1ab34_v0312.md`).

Status (v0313): coli helper `0x23238` float-threshold path is native
(bodies 2/6/10/11). Long `0x225cc` parent remains fail-closed (see
`decomp/i960/notes/fa_coli_23238_float_v0313.md`).

Status (v0314): coli long body `0x225cc` is native on the v0288 drive
(249/4/5 including completed ret). Integrates `0x230d4` long,
`0x23238` ×2, `0x1ab34` miss, and the float tail. Compact bit-3
sibling unchanged. `0x2227c` tie-break, `0x18bd4` shortcut, and
unmeasured flag siblings remain fail-closed (see
`decomp/i960/notes/fa_coli_225cc_long_v0314.md`).

Status (v0381): the live-midbody shape (`g8+0x1a4 = 0`,
`g7+0x1a4 = 0x100`, no `0x18bd4` shortcut) is native with full
live-state equality (240 steps, 4 nested calls, final CC + `g1`
pinned; new ROM-backed `vf2_coli_225cc_live` fixture). Three
corrections along the way: relaxed over-narrow `g8+0x6d4 == 0xffff`
gate (half feeds only the mask), replaced the unreachable
`0x22628` scanbit-pack arm (`be` always taken at `r11 == 0`;
single-predecessor CFG + CC semantics in both executors) and admitted
float-tail `r9 == 0` (`0.0/24.0`, bit-exact differential). Synthetic
pins move by exactly −9 with FIFO floats recomputed from the
corrected `r9 = 0.0` chain. See
`decomp/i960/notes/fa_coli_225cc_live_v0381.md`.

Status (v0382): `0x22404` live first-contact stale slot is native
(body 77, `g0 = 1`, final CC pinned; new ROM-backed
`vf2_coli_22404_live` fixture). The stale slot falls through `cmpobe`
to `bal 0x225bc` (+5 pending-clear rejoin); all other gates hold, and
stale+empty plus stale slot 1 stay fail-closed. Required an oracle
fix: the arch wrapper re-decided `bo`/`bno` from stale AC, spinning
any scanbit-miss shape unless AC agreed by luck — now scoped to the
integer-compare domain, scanbit domain left to legacy (no pin moves
anywhere, 66/66). See
`decomp/i960/notes/fa_coli_22404_live_v0382.md`.

Status (v0499): the measured stale slot-1 non-empty scan is native. With
`g7+0x4 == 1`, stale `g13+0x8e == 0xffff`, the existing slot-1 15-trip
mask, and unchanged live gates, the reference/native body returns in 139
instructions with complete CPU, condition, procedure and memory equality.
Other stale+empty and unmeasured slot compositions remain fail-closed. See
`decomp/i960/notes/fa_coli_22404_stale_slot1_v0499.md`.

Status (v0500): the measured stale slot-1 table-index-0 empty tail is native.
It writes zero to `g8+0x6d4`, returns with `g0 = 0` in 35 instructions, and
matches complete CPU, condition, procedure and memory state. Other stale-empty
combinations remain explicitly fail-closed. See
`decomp/i960/notes/fa_coli_22404_stale_slot1_empty_v0500.md`.

Status (v0501): the corresponding stale slot-0 table-index-0 empty tail is
native with the same 35-instruction return, `g0 = 0`, equal condition state,
and complete live-state equality. Other stale-empty combinations remain
explicitly fail-closed. See
`decomp/i960/notes/fa_coli_22404_stale_slot0_empty_v0501.md`.

Status (v0502): the stale slot-0 empty-result family is extended to the
measured table indices 2 and 5. They return in 41 and 47 instructions with
`g0 = 0` and complete live-state equality. The native guard admits only the
measured selector set `{0, 2, 5}` together with the empty result; unmeasured
stale combinations remain fail-closed. See
`decomp/i960/notes/fa_coli_22404_stale_slot0_empty_v0502.md`.

Status (v0383): coli mid-body tail whole-tail live (first-hit-second-warm
long) is native (371 steps, 9 calls / 10 rets, final CC + `g1` pinned;
new ROM-backed `vf2_coli_midbody_tail_live` fixture via the measured
snapshot base). The v0304 branch now forwards long-body counts/CC/G1
and correctly reports `4,4`/`5,5`/`9,9` nested (warm/compact/long).
Whole-task `0x221e8 -> 0x10dcc` composition (prefix+shell+tail,
measured 9529/21/22) is the explicit next slice and stays fail-closed
at the task gate (`9214/18/19`, `9528/18/19`, `9393/17/18`). See
`decomp/i960/notes/fa_coli_midbody_tail_live_v0383.md`.

Status (v0384): coli g3-scan `0x238a4` live (single fighter `+0x1a4`
bit8) is native (first `136`/`g3=0x18`/`CC=EQUAL`, second `5`,
mirrored `5`/`134`/`g3=0`/`CC=EQUAL`; new ROM-backed
`vf2_coli_238a4_live` fixture via `coli-parked-221e8`). Flag builder
`0x233d0` now allows `xor bit8` with `0x820==1` check (live `g6=2`
vs warm `0`).  Shell `0x23524` now counts `b238+1` per `0x238a4`.  Whole-task
gate now allows `9385/17/18` (mirrored `f1`) alongside `9393` at the
helper level. See `decomp/i960/notes/fa_coli_238a4_live_v0384.md`.

Status (v0385): coli whole-task live single-fighter (f0 `9393/17/18`,
f1 `9385/17/18`) is native with full live-state equality. Flag
builder `0x233d0` live is `53` steps (`g6=2`, table `0x2330c` for f0
vs `0x23324` for f1, `0xFFFFDFFC` at `g13+0xb4/0xb8`, `g13+0x88=3`);
both-live `g6=4` keeps warm table `0x232c4`/`44`. Shell `0x23524`
live threshold at `0x236b0` (`r3==4294959100`, `g6==2`) takes the
`0x236c4` path (26 vs 17, calls 12 vs 13) and leaves the six cluster
words at `0xd4..0xe8` and fighter `+0x18/+0x20` as `0xFFFFDFFC`
(`4294959100`). Whole-task `9393`/`9385` now pass the task gate with
`EQUAL` and `+1`/`+2` counted compares. New ROM-backed
`vf2_coli_whole_task_live` fixture via `coli-parked-221e8`. See
`decomp/i960/notes/fa_coli_whole_task_live_v0385.md`.

Status (v0386): coli whole-task live both-fighters `9528/18/19`
is native with full live-state equality (f0 `9393`, f1 `9385` remain).
Flag builder `g6=4` (both xor `0` / and `1` → warm `44`);
shell second `0x238a4` is long `134` (`g3=0`, fighter1 byte `0` with
`half 0/0`) vs single `5`, so shell `9418` (`9411` body) vs single
`9307` (`9300`); threshold stays warm `17` (both `r3==0`, `g6==4`)
so cluster `0xd4..0xe8` and fighter `+0x18/+0x20` stay `0`.
Midbody tail `110` (`107` body + `EQUAL` `+2`) vs warm `56` /
single `86`; six halfword stores `fighter+0x6dc`, `g13+0xc/0xe`,
`fighter+0x8d4` and `0x0051498c..0xe` (`e8 21 02`) as measured.
Task gate now allows `9528` alongside `9393`/`9385` with `EQUAL`
and `+2` counted compares. Fixture `vf2_coli_whole_task_live`
extended to three modes via `coli-parked-221e8`. See
`decomp/i960/notes/fa_coli_whole_task_both_live_v0386.md`.

Status (v0733d): the `0x23524` shell now has its own ROM-backed
reference-vs-native differential, `vf2_coli_23524_live_differential`, over three
legs measured from `coli-parked-221e8` (7 steps to the entry, `0x22210` as the
boundary — see the `bx (g14)` trampoline note below).

- **The `g3` propagation TODO is resolved as void.** The shell's last write to
  `g3` in its own extent is `0x238a4`'s unconditional `mov 0, g3` at `0x238a8`,
  called by both admitted paths before the reads at `0x235b8`/`0x235c8`. The
  children do set it (`g3=0x0000fffe`, `g4=0xffffffff` measured mid-shell at
  `0x2359c`) and the shell discards both — `g4` by the ROM's own
  `ld (g11)[g12], g4` at `0x23600`. `hybrid.c:31308` was correct.
- **The `g6`-bit-0 refusal is load-bearing, not caution.** Bit 18 of either
  fighter's `+0x1a4` sets `g6` bit 0 (`0x233fc`/`0x23400`), and that leg skips
  `0x238a4` entirely, so `0x0000fffe`/`0xffffffff` survive to the return. The
  fixture asserts the reference registers before the refusal, so a refusal that
  stopped being necessary fails instead of passing quietly.
- **Still unrecovered, and now named:** `g14` (`0x23648` vs `0x22428`) on both
  admitted legs, plus — **on the live single-fighter leg only** —
  `compare_result` (`GREATER` vs the native's warm `EQUAL`) and
  `arithmetic_control` bit 1 (`0x3f001001` vs `0x3f001002`). `g14` is
  path-dependent (`bal 0x23694` vs `b 0x23648`), so no constant is correct for
  all three legs. **No C was changed**; the fixture asserts the divergence set per
  leg, so the warm leg's exact condition state stays visible.
  **v0733e corrected this entry:** an earlier revision of this file claimed
  `compare_result`/`arithmetic_control` diverged on *every* leg and were
  "unpinnable". That was an artifact of a fixture that stepped the reference with
  a hand-rolled `vf2_i960_step` loop instead of `vf2_i960_run`. Drive the
  reference with `vf2_i960_run`, as `vf2probe` and the differential tooling do.
- **`vf2i960 function` is wrong for this block again:** it reports
  `end=0x2364c`, which is `0x235a4`'s callee. Real boundary is `0x22210` at
  `9151` insn / 14 returns, matching the v0386 whole-task pin. Stopping at
  `0x23648` measures `9150` and invents a +1 defect in a correct recovery.
- **Root cause found (v0733f):** `CMakeLists.txt:112-115` compiles
  `src/i960/executor.c` with `vf2_i960_step=vf2_i960_step_legacy`, so
  `vf2_i960_run` — and therefore `vf2probe`/`vf2cycles` — calls the **legacy**
  stepper and never applies `arch_fix_direct_compare`, while every hand-stepping
  caller gets the **arch** stepper that does. The whole divergence comes from
  `bbs 5, r15` at `0x221f0` (`r15 = [0x00508000] = 0x8a00`, bit 5 clear).
  **The two entry points are not interchangeable.** Neither side is established
  as arch-correct — real i960 `BBT` gives *equal* on a clear bit, the repo's
  `arch_fix_direct_compare` uses clear→`NONE` — and removing the macro is not
  done, because it is a repo-wide semantic change needing the variant-tree
  measurement first. **Measured (v0733g): 19 of 119 tests fail with the macro
  removed, every one on `compare_result` only** — the recovery was written
  against the legacy path, so the macro is load-bearing and stays.

See `decomp/i960/notes/coli_shell_contract_v0733d.md` and
`decomp/i960/notes/executor_harness_cc_divergence_v0733e.md`.

Status (v0565): the measured both-bit-8/scan-5 sibling is native with full
live-state equality at `9526/18/19`. Fighter0 `+0x821=5`, `+0x822=0` and
`+0x804=0` select the `0x22298 -> 0x22338` ordering-miss arm, which stores
`0xffff` at the second fighter's `+0x6dc`; both `0x22404` contacts then take
their empty exits. The `0x238a4` generic scan now tests the table bit indexed
by each `0x23284` byte, matching the original `bbc r7,r3` operand order.
The fixture now covers four whole-task modes; unmeasured scan/flag shapes,
non-empty contacts and the remaining cascade/resolver arms remain
fail-closed. See
`decomp/i960/notes/fa_coli_whole_task_both_high_v0565.md`.

Status (v0315): mid-body `0x2227c` tie-break is native (double
`0x225cc`, compact-both 282/7/8). `0x18bd4` shortcut remains DEFER
(v0291). Unmeasured long-body flag siblings remain fail-closed (see
`decomp/i960/notes/fa_coli_tiebreak_2227c_v0315.md`).

Status (v0316): `0x225cc` type-22 shortcut `0x18bd4` is native
(first-hit type-5 unit shape 53/3/4; integrates `0x1ab34` and
`0x18b58` bit-2-clear). `0x18b58` bit-2-set, `notbit 15`, and type-5
miss remain fail-closed (see
`decomp/i960/notes/fa_coli_18bd4_type22_v0316.md`).

Status (v0317): `0x18b58` bit-2-set FIFO path is native (bodies
2/29/13). Type-22 shortcut with `g7` bit 2 set completes 80/3/4.
`notbit 15` (`g8+0x19c` bit 15) is native (type22 first-hit 54/3/4).
Type-5 miss remains fail-closed (see
`decomp/i960/notes/fa_coli_18b58_fifo_v0317.md` and
`fa_coli_18bd4_notbit15_v0317.md`).

Status (v0493): the type-22 `0x18bd4` shortcut now admits the measured
type-5 walker miss at selector `g8+0x19c == 1`.  The parked live snapshot
reaches `0x10dcc` in 71 instructions with three calls and five returns, and
the native/reference comparison is equal across CPU registers, condition
state, procedure state and Model 2A memory.  Other type-5 misses remain
explicitly fail-closed (see
`decomp/i960/notes/fa_coli_225cc_type22_miss_v0493.md`).

Status (v0530): the same shortcut now admits all 55 measured type-5 walker
misses in selector range `g8+0x19c == 1..64`:
`1..12, 16..21, 23..24, 26, 28..29, 31..35, 37..64`.  The existing
`0x1ab34` body supplies the selector-dependent type-8 walk count, while the
zero-record tail remains exact; every case reaches `0x10dcc` with three calls,
five returns and full live-state equality.  The nine measured hits
(`13,14,15,22,25,27,30,36,43`) still differ in the unmodeled `g0` resolver
return, and index 0 still fails before the miss branch.  See
`decomp/i960/notes/fa_coli_225cc_type22_miss_v0530.md`.

Status (v0531): the type-5 hit return is now threaded through the shortcut.
The complete selector interval `g8+0x19c == 1..64` matches the reference,
including the nine measured `g0` record pointers and the 55 zero-record
misses, with exact CPU/condition/procedure/Model 2A state equality. Selector
0 remains fail-closed because the reference faults during the table walk. See
`decomp/i960/notes/fa_coli_225cc_type22_g0_v0531.md`.

Status (v0533): the same live type-22 corridor is now proven for the complete
selector interval `g8+0x19c == 1..256`. All 256 cases reach `0x10dcc` with
three calls, five returns and exact CPU/condition/procedure/Model 2A state
equality, including selector-dependent walker lengths and hit `g0` pointers.
Selector 0 remains fail-closed; values above 256 and other compositions are
unmeasured. See `decomp/i960/notes/fa_coli_225cc_type22_sweep_v0533.md`.

Status (v0534): the live type-22 corridor is now proven through selector
`g8+0x19c == 1..512`. All 512 cases match the reference with exact
CPU/condition/procedure/Model 2A state in normal and sanitizer builds. Selector
0 remains fail-closed; values above 512 and other compositions are
unmeasured. See `decomp/i960/notes/fa_coli_225cc_type22_sweep_v0534.md`.

Status (v0535): the live type-22 corridor is now proven through selector
`g8+0x19c == 1..1024`. All 1,024 cases match the reference with exact
CPU/condition/procedure/Model 2A state in normal and sanitizer builds. Selector
0 remains fail-closed; values above 1024 and other compositions are
unmeasured. See `decomp/i960/notes/fa_coli_225cc_type22_sweep_v0535.md`.

Status (v0536): the same corridor additionally admits 35 individually measured
returned selectors in the mixed high interval `1345..1408`. Each reaches
`0x10dcc` and matches the reference with exact CPU/condition/procedure/Model 2A
state. The four returned selectors `1361`, `1378`, `1395` and `1405` still
encounter unsupported record-chain shapes in the C walker, while the other
interleaved high selectors do not return from the oracle walker; none are
silently admitted. See
`decomp/i960/notes/fa_coli_225cc_type22_high_returns_v0536.md`.

Status (v0318): long-body `g7+0x1a4` bits 4+12 scale sibling is
native (263 on the v0288 drive). `g8+0x1a4` bit 13 early-join is
native when `+0x5b8` bit 0 is set (251). Bit 4 without bit 12 (251)
and bits 4+12 with `bbs 15` taken (256) are native. Deeper bit-13
arms and remaining long-body flag siblings fail closed (see
`decomp/i960/notes/fa_coli_long_b4b12_v0318.md`,
`fa_coli_long_b13_v0318.md` and `fa_coli_long_b4_bbs15_v0318.md`).

Status (v0319): long-body `r11 != 0` packing and the
`0x439ac`/`0x43888` diagnostic cascade arm are native (unit shape
`r11b=1` 302/7/8). `0x439ac` multi-trip and `0x43888` branch-byte
sibling remain fail-closed (see
`decomp/i960/notes/fa_coli_long_r11_v0319.md`).

Status (v0320): diagnostic cascade completed. `0x439ac` multi-trip
scan, `count>=4` early-out and table match are native. `0x43888`
store effects (`33`/`0x421` + ring), gate&12 branch-byte siblings and
the bit-20 subtract plus `0x22e74` `shli` are native (unit shapes
302/291/295/306/285/305/309). Bit-20 non-match and the diagnostic-arm
gates `bit 18` / `+0x823` / `r11>=20` remain fail-closed (see
`decomp/i960/notes/fa_coli_diag_v0320.md`).

Status (v0321): diagnostic-arm gates native. `g7+0x1a4` bit 18 skip
(247), r11=20 r4-offset (305), `g8+0x1b1==9` second pair (354) and
`g7+0x823` table-walk loop (353). `g7+0x820` table select corrected
(`0x230bc` when not 5/6). r11≥40, bit-20 non-match and remaining
long-body flag siblings fail closed (see
`decomp/i960/notes/fa_coli_diag_gates_v0321.md`).

Status (v0322, measurement): `g8+0x1a4` bit 16 with `g7+0x821==0`
exits the long body at `0x230a0` in 15 steps (counter--). Bit 14
(289), bit 4 (301) and `g7+0x828` bit 14 (293) measured. Not yet
recovered — a flags-region insert broke the warm body count (see
`decomp/i960/notes/fa_coli_early_exit_v0322.md`).

Status (v0323): early exit at `0x230a0` is native for `g8+0x1a4`
bits 3/15/16 with the measured `g7+0x821` gate (unit bit16 **16**).
Warm `+2 +4` accounting preserved. Bit 14/4 at `0x22c84` and
`g7+0x828` bit 14 remain fail-closed (see
`decomp/i960/notes/fa_coli_early_exit_v0323.md`).

Status (v0324): `g8+0x1a4` bit 14 is native on the long body
(cascade `0x22b44` skip-mask + post-diagnostic `0x22dd4` counter++,
unit **289**). Bit 4/26 and `g7+0x828` bit 14 remain fail-closed
(see `decomp/i960/notes/fa_coli_long_b14_v0324.md`).

Status (v0325): `g7+0x828` bit 14 joins at `0x22e24` (unit **286**).
Bits 10/8 and `r11>=40` remain fail-closed (see
`decomp/i960/notes/fa_coli_long_828b14_v0325.md`).

Status (v0326): `0x43888` bit-20 non-match is native (`cmpobne`
taken, unit **307**). `r11>=40` / `cmpoble 30` and remaining
`+0x828` bits fail closed (see
`decomp/i960/notes/fa_coli_43888_b20nm_v0326.md`).

Status (v0327): `r11>=30` cmpoble gate joins at `0x22e24` (unit
**299**). `r11>=40` diagnostic-arm r4-offset and remaining siblings
fail closed (see `decomp/i960/notes/fa_coli_long_r11_30_v0327.md`).

Status (v0328, measurement): `g8+0x1a4` bit 4 has four sites
(cascade `0x22b7c` r11-transform, post-diag `0x22c98` join,
`0x22e44` g0=0x2ce, miss-tail offsets `0x1c`/`0x10`). Probe 301.
Not recovered — the four sites interact and the unit test still
fail-closes (see `decomp/i960/notes/fa_coli_long_b4_v0328.md`).

Status (v0329): `g7+0x828` bits 10/8 are native (unit **295**/**291**).
Bit 4, `r11>=40` and bit-13 profundo remain fail-closed (see
`decomp/i960/notes/fa_coli_long_828b10b8_v0329.md`).

Status (v0330): `g8+0x1a4` bit 26 is native on the long body
(post-diag `bbs 26 taken` → `0x22e24` join + `0x230d4` compact,
unit **263**). Bit 4 and bit-13 profundo remain fail-closed (see
`decomp/i960/notes/fa_coli_long_b26_v0330.md`).

Status (v0331): `r11>=40` diagnostic-arm shape is native (unit
**300**; r4=8 + `cmpoble 30` join). Bit 4 and bit-13 profundo remain
fail-closed (see `decomp/i960/notes/fa_coli_long_r11_40_v0331.md`).

Status (v0332): `g8+0x1a4` bit 4 is native on the long body (4
sites: cascade `0x22b7c` r11*3>>1 + g0=0x23d6b, post-diag `0x22e24`
join, `0x22e48` g0=0x2ce, miss-tail offsets `0x1c`/`0x10`). Unit
**301**. Bit-13 profundo remains fail-closed (see
`decomp/i960/notes/fa_coli_long_b4_v0332.md`).

Status (v0333): bit-13 profundo (`+0x5b8` bit 0 clear, bit 3 clear,
scan ∉ {2,5,6}, +0x828 bit 9 clear) is native via the `0x22808`
alt tail → float tail (unit **223**). Bit-13 sub-paths (bit 3,
scan 2/5/6, +0x828 bit 9) remain fail-closed (see
`decomp/i960/notes/fa_coli_long_b13profundo_v0333.md`).

Status (v0334, measurement): bit-13 sub-paths measured. Scan 2/5/6
(310) and `+0x828` bit 9 clear (317) join the warm cascade; code
implemented but unit-test shapes need dedicated setup. Bit 13 +
bit 3 set is the v0323 early-exit (12). `0x22744` and `0x22794`
(bit 12 set) remain fail-closed (see
`decomp/i960/notes/fa_coli_long_b13subpaths_v0334.md`).

Status (v0335): `0x22794` scale transform is native (`r11>>=1`,
`r9*=0.5`, `r8=1`, cascade at `0x22918`). Probe 263. `0x22744`
(bit 3 + scan≠{2,5,6}) and `0x227dc` remain fail-closed (see
`decomp/i960/notes/fa_coli_long_b13_22794_v0335.md`).

Status (v0336): bit-13 + bit 3 sub-paths native. `0x22744` (scan
2/5/6 → shared path), `0x22778` (scan∉{2,5,6} → bit 12 scale /
scan==1 `0x227ac` scale / else cascade), `0x227dc` fail-closed
(needs type-5 record). `0x227c4` remains fail-closed (see
`decomp/i960/notes/fa_coli_long_b13_b3_v0336.md`).

Status (v0337): `0x227c4` is native (diag pair + g0=1 + alt tail
join at `0x22848`). Probe 219. `0x227dc` remains fail-closed
(needs type-5). See `decomp/i960/notes/fa_coli_long_b13_227c4_v0337.md`.

Status (v0338): `g7+0x1a4` bit 22 is native at all four `0x22e24`
join sites (probe 305). `g7+0x821=3` already works (probe 301).
Board bit 9 clear on bit-14 hits `call 0x502a4` (correctly
fail-closed). See `decomp/i960/notes/fa_coli_long_g7b22_v0338.md`.

Coli campaign summary (v0330–v0338): all main `g8+0x1a4` flag
bits (3/4/8/10/13/14/16/18/26), the diagnostic cascade, bit-13
profundo alt tail, bit-13 sub-paths (`0x22744`/`0x22778`/`0x22794`/
`0x227ac`/`0x227c4`), and `g7+0x1a4` bit 22 are native. Remaining:
`0x22d8c` g0=5 and sibling continuations, `0x227dc` (type-5), and
`0x502a4` (board bit 9). The measured bit-16 scan-4 edge through
`0x22d8c`/`0x22e24` is now covered by v0451/v0452; other bit-16
compositions remain fail-closed. See
`decomp/i960/notes/fa_coli_campaign_final.md`.

Status (v0339): the `0x22d8c` bbs-11 edge is native at all four
`0x22e24` join sites (`g7+0x1a4` bit 22 set, `g8+0x1a4` bit 11 set,
bit 4 clear): `mov 5, g0`, `0x230d4` g0=5 fork (`cmpobne 5` nt,
`r3 = 42` via bbc-11 nt, shared `0x231ec` tail, `0x23238`
early-out), `0x22d9c` tail (`g8+0x198 = g0 + 0x0c010000`,
caller-r11 halfword at `g8+0x5de`), `0x23070` skip of `0x18a54`,
ret at `0x230b8` (unit **149**). Other `0x22c88` bbs-16 compositions, the
g0=5 fork siblings (r3=40, bit-25-set table return, branch-byte-set,
bbc-20-nt, `0x18a54` call), `0x227dc` and `0x502a4` remain
fail-closed. The separate v0451 bit-16 scan-4 witness reaches the shared
join through `bbc 22`; the measured bit-22-set sibling is covered by v0452,
while other flag compositions remain fail-closed. See
`decomp/i960/notes/fa_coli_22d8c_g05_v0339.md`,
`decomp/i960/notes/fa_coli_225cc_bit16_scan4_v0451.md` and
`decomp/i960/notes/fa_coli_225cc_bit16_bit22_v0452.md`.

Status (v0340): `0x227dc` is native for the miss shape
(`g8+0x1a4` bits 13+3, scan 1, `g7+0x844` bit 30,
walkable `g7+0x848` index → type-8 miss): `ld/st/mov 5/call
0x1ab34`, `g8+0x198 = index`, `g7+0x198 = 0x11000000`,
`g7+0x822 = low byte`, ret (unit **87**). The wrapper admits
scan==1 only for bit13+bit3, no bits 15/16, `0x844` bit 30 set;
the early bit-3 gate is scan-aware (`+3` for scan-1). A type-5
match, `0x848 = 0` (reference faults), the `0x22c88` edge,
`0x502a4`, and all other scan!=0 entries remain fail-closed.
Notably the wrapper had rejected scan!=0 since v0304, so the
v0334/v0336 scan!=0 long-body code was unreachable until now.
See `decomp/i960/notes/fa_coli_227dc_miss_v0340.md`.

Status (v0503): the measured type-5 match sibling at `0x227dc` is native.
With the existing bit-13/bit-3, scan-1 and bit-30 gates, table index 1 is
changed to a type-5 record at `0x02014d75`; the reference and native paths
return in 61 instructions with `g0 = 0x02014d75`, `g1 = 5`, equal condition
state and complete captured-state equality. Other match compositions remain
fail-closed. See `decomp/i960/notes/fa_coli_227dc_match_v0503.md`.

Status (v0532): the same measured record is now proven through the controlled
selector interval `g7+0x848 == 1..64`, with each main-data selector entry
pointing to `0x02014d6d` and its type byte changed to 5. All 64 cases return
in 61 instructions with exact `g0`, `g1`, condition, procedure and Model 2A
state equality. Selector 0, other records and unmeasured flag/scan
compositions remain fail-closed. See
`decomp/i960/notes/fa_coli_227dc_match_v0532.md`.

Status (v0341, measurement): the `0x502a4` balx is deferred with
evidence. Two ROM sites call it: `0x22948` (cascade, board bit 9
only) and `0x22e04` (bit-14 `0x22dd4` path). The reference
executes into `0x502a4`/`0x502c0`/`0x508c4` and halts on
unimplemented `dmovt` at `0x508d4` (81 steps). Unblock = implement
`dmovt` from the i960 manual + unit test, then attribute the
subtree. Both sites correctly fail-closed.
See `decomp/i960/notes/fa_coli_502a4_defer_v0341.md`.

Status (v0342, measurement): the `0x19ef8` selector-bit14 clrbit
block is measured (20 steps: `+0x1a4` bits 5/6/21 cleared in r7,
`+0xbe4 = 1`) and the mutated path rejoins warm exactly
(985-step identity diff, +5 insert only; g0 self-masks at
`0x1a034`; `+0x1a4` copy/overwrite handled generically). Recovery
deferred: the only player-entry park has degenerate floats and
warm faults identically at `0x2705c cvtri`, so the tail, counts
(predicted `1657`) and final state are unprovable until a
live-valid park exists. The v0309 `+0`-word bit-5 drive has no
clearing mechanism and stays fail-closed.
See `decomp/i960/notes/fa_player_19ef8_prologue_v0342.md`.

Status (v0343): the bit-30-clear scan-1 leaves are native. `+0x828`
empty takes `0x227ac` (unit **275**), bit 12 takes `0x22794`
(unit **271**), bit 13 takes `0x227c4` into the alt tail with
`g0 = 1` (unit **224**). The wrapper admits scan==1 + bit13 +
no bits 15/16 without the `0x844` condition. Executing the
previously-dead code fixed: `0x230d4` bit-3 `r9 += 4`, the
`0x22788` scan re-read, `g0` threading into the alt-join
`0x230d4` call, `r9 += r5` (was `r9 = r5`), the float-tail
`divr` polarity (`r9/r4`), and the `b 0x22848` count. The four
shapes cover the whole admitted gate (only `+0x828` bits 12/13
are tested downstream).
See `decomp/i960/notes/fa_coli_22744_leaves_v0343.md`.

Status (v0344-B/C, helper + site-A wiring): `coli_502a4_body` +
`vf2_hybrid_coli_502a4_execute` recover the full balx-to-bx subtree
natively for both sites (direct unit: exact 140/170-step deltas,
exit regs, stores, bx-out `0x22960`/`0x22e20`, fail-closed
classification control). The wrapper admits scan-1 + bit-13-clear
+ bit-3-clear + board-clear and runs the helper at the cascade
`bbs-9`-nt edge, fail-closing past bx-out with stores applied
(wrapper unit: `UNSUPPORTED` + counter + copy bytes). Site B keeps
its gate (prefix crosses the continuation). Next: the `0x22960+`
continuation (`call 0x7fc0`, `balx 0x9444`, …). See
`decomp/i960/notes/fa_coli_502a4_v0344B.md`.

Status (v0345-A, leaf): `coli_7fc0_body` +
`vf2_hybrid_coli_7fc0_execute` recover the byte-expand leaf called
from all three `0x22960+` continuation sites (direct unit: exact
16/152/72-step deltas, return IPs, stores, guard control).
Unwired; `shlo` operand order settled (`operands[1]<<operands[0]`)
with a clean class audit. Next: `0x9444`/`0x9450` inline spans +
site-B prefix wiring. See
`decomp/i960/notes/fa_coli_7fc0_v0345A.md`.

Status (v0345-B, fa_coli site-A leg): the site-A leg runs natively
end-to-end (OK, delta 883, calls/rets 7/8, all stores proven).
`coli_225cc_sitea_cont` covers `0x22960` → `0x22e24` and joins the
existing tail unchanged; `long_body` reports calls/rets.
See `decomp/i960/notes/fa_coli_full_leg_v0345B.md`.

Status (v0346, coli exit landing): live `call 0x225cc` at `0x22290`
returns to the `ret` at `0x22294`, which pops to scheduler `0x10dcc`.
`vf2_hybrid_coli_225cc_execute` double-pops that ret when entered with
return `0x22294` and a parent frame remains. Site-A live-landing unit
lands `0x10dcc` at exact **884/7/9**. Procedure-only stand-in returns
(`0x22240`) keep the single pop. Remaining coli items: unmeasured
input variants, site-B-only entry, and hybrid whole-task shape pins
for non-warm paths. See
`decomp/i960/notes/fa_coli_exit_landing_v0346.md`.

Status (v0347, tracks B–D): native `native-nth-dispatch` MATCH
through dispatch **40** (CTest pin added at 12); no hard boundary
in range. fa_player `0x4505` completes on `punch10` (1745 steps)
but warm `0x505` still faults — bit-14 sibling recovery deferred.
Coli site-B-only `0x22dd4` board-clear gate is wired with the
proven `0x502a4`#siteB + `0x7fc0`#4 helpers (probe span 237 steps);
a live whole-task drive for that composition remains open. See
`decomp/i960/notes/tracks_bcd_v0347.md`.

Status (v0348, items 1–4): fa_player `0x4505` is native-admitted on
the measured punch10 shape (1745/4/4, table mask `& 0x1fff`,
`+0x1a4` 0 or bit 5 only); warm `0x505`/`0x284` still fail closed.
Site-B-only whole-task is structurally unreachable without a board
write between cascade and `0x22dd4` (none in ROM). Coli dispatcher
now pins measured sibling **9528/18/19** alongside warm
**9214/18/19**. Native dispatch MATCH through **1000**. See
`decomp/i960/notes/items_1to4_v0348.md`.

Status (v0349, open-item closeout): `0x4505` reference replicated
on punch10-t6/pf5/type6 (1745/4/4); `player-14288-*` still faults
`0x2705c` — C gates F0 bits 31/1 fail-closed; unit pins 1745/4/4
plus negative. Coli live tail `g0=1` from `coli-22404-e1` reaches
`0x225cc` then `0x10dcc` (346/6/8); static whole-task mutations pin
**9393/17/18** without `0x225cc`. Native dispatch MATCH through
**5000**. See `decomp/i960/notes/close_open_items_v0349.md`.

Status (v0350, remaining-open closeout): coli **live midbody**
`g0=1` from `coli-midbody-22210` reaches `call 0x22290` / `0x225cc`
and completes `0x10dcc` in **380/9/10** (`g13=0x514940` recipe).
`0x4505` ROM-backed **1745/4/4** now also on `sixth-regen` and
`player-14288-fifth-rt` (not only punch10 files); sibling measured
counts boot **1743**, natres **1659** stay fail-closed in C. Native
dispatch MATCH through **8000**. See
`decomp/i960/notes/close_open_v0350.md`.

Status (v0344-A, executor): `dmovt` reg-reg is implemented
(exact `0x508d4` word + derived pair-copy unit, flag-neutral)
and `mulo` sticky-sets `OVERFLOW` on unsigned overflow, which
unblocks the `0x502a4` digit loop (exits iteration 9; both balx
sites traced to computed `bx`-out `0x22960`). Assumption grade:
architecture-inferred, pins-validated — re-scope if any pin
moves. Both coli gates stay fail-closed: the `0x22960+`
continuation (`0x7fc0`, `0x9444`) is unrecovered, and wiring
without it would strand the caller.
See `decomp/i960/notes/fa_coli_dmovt_v0344A.md`.

The `fa_rob` helper at `0x14640` now also admits the measured signed-less
compare-prefix neutral tail: `+0x198 == 0`, `+0x654 != 0`,
`s16(+0x1aa) < s16(+0x62a)`, neutral `+0x197`, bit 4 clear and
`+0x194 == 0`. This path is exact through `0x146d8` (14 instructions,
no calls/returns) and leaves the `+0x654` value unchanged. Other less-than
compositions and the remaining `0x14640` state/flag siblings remain explicit
boundaries. See
`decomp/i960/notes/fa_player_14640_compare_less_v0412.md`.

The same signed-less prefix also covers the measured state-13 sibling with
bit 4 set and nonzero `+0x194`: it reaches `0x146d8` in 17 instructions,
clears `+0x654` and leaves LESS condition state. The combined compare-less
fixture proves both shapes; other state/flag combinations remain explicit
boundaries. See
`decomp/i960/notes/fa_player_14640_compare_less_state13_v0413.md`.

Status (v0414): the signed-greater compare-prefix now admits the measured
tail variants previously left behind the bit-4 gate. Neutral bit 4 clear with
zero `+0x194` reaches `0x146d8` in 14 instructions and leaves `+0x654`
unchanged with EQUAL condition state; nonzero `+0x194` reaches the same return
in 16 instructions after clearing `+0x654` with LESS condition state. State 13
also reaches `0x146d8` with bit 4 clear (16 instructions) or set (17
instructions), clearing `+0x654` in both cases. The four-case
`vf2_player_14640_compare_tail_live` fixture proves full live-state equality;
other compare-prefix state/flag compositions remain explicit boundaries. See
`decomp/i960/notes/fa_player_14640_compare_tails_v0414.md`.

The measured state-13 neutral tail at the same helper is also native when
`+0x198 == 0`, `+0x654 == 0`, `+0x197 == 13` and bit 4 is set. It reaches
`0x146d8` in 14 instructions, clears `+0x654` and preserves the final LESS
condition state. The ROM-backed `vf2_player_14640_state13_live` fixture pins
the complete live state; other state-byte and flag siblings remain explicit
boundaries. See
`decomp/i960/notes/fa_player_14640_state13_v0411.md`.

## 3. Camera

The startup and recurring camera corridor plus the validated optional viewport
construction paths are recovered. Unobserved movement-dependent tracking,
knockdown/throw cameras, alternate presets, zoom and mode-table transitions
remain unsupported.

## 4. Texture, video and geometry bridge

The observed texture expiration, pending palette upload and first non-zero
five-level stream expansion are recovered. The record publisher at
`0x0004b9b8` now recovers its out-of-range diagnostic: values `> 0x56`
render the signed value plus `tex num error` into tile RAM (19 cells,
`0x01000064`/`0x01000072`, 160 instructions) instead of failing, and the
second publisher (`argument0+1`) is still evaluated with wraparound
(v0196). Counter2 (`0x005502e0` via `0x0004b44c`) now lets that publisher
handle the range: an out-of-range first value skips the `0x00550288`
publication, renders the diagnostic, then continues through the queue
helper at `0x0004ba70` for 198 instructions / 5 calls / 5 returns (v0197,
21/21 exact). Video-layer rejection preflights inputs before writes. Still uncovered:

- alternate texture records, page formats, palette arguments and cache states;
- other stream headers, dimensions, timer states and mip layouts;
- compressed-stream corruption and invalid symbol/pair indexes;
- geometry ring-register patterns outside the accepted sequence;
- polygon FIFO packet protocol, lighting/clipping fidelity and hardware
  renderer behavior beyond the bounded direct/object reference executor; and
- production rendering output.

The texture orchestrator limit cluster at `0x0004bfe0` is now fully recovered:
every `display_mode % 32` selector is decoded — `bbs` with source masks `0xc0`/`0xc000`/`0x0c`,
fall-through `cmpobe` for 12/13, top `bbs 16` for runtime bit16 at `0x00500068`,
plus the `0x00500064 == 6/8` and `0x00500031 < 8` matrix for `mode 9` — and all six
limit pairs are proven ROM-backed via synthetic snapshots at `0x4bfe0`
(`vf2probe --rom-dir D:/ia/vf2-decomp/roms/vf2 --until 0x4c11c --read-u32`)
sweeping `display_mode 0..255 × runtime bit16` (512 cases):
`0x3e80/0x4e20`, `0x4330/0`, `0/0x4e20`, `0x4330/0x4e20`, `0x12a8/0x4330`, `0x32c8/0x4e20`;
write-skip `2,3 mod32` cases remain explicit `VF2_ERROR_UNSUPPORTED` with unchanged RAM
(v0200, `vf2_orchestrator_limits_tests` locks 512 probes).

The observed phase-17 dispatcher path is accepted when phase state is non-zero.
Controlled ROM-backed differential evidence recovers both phase-navigation
directions in `0x00058fe0`: gameplay mask `0x08001008` advances the index with
`11 -> 0` wraparound, while bit 13 (`0x00002000`) decrements it with `0 -> 11`
wraparound. Both mark the old double-indirect phase target with `0x8020` and the
new target with `0x801c`, and the forward mask has ROM-accurate priority. The
`0x04000104` reset/display path sets phase-index bit 7, clears the 48x64 tile
plane through `0x00008ef0`, and centers the phase label via
`0x00060410 -> 0x00007fc0`.

The resulting observed bit-7 entry (`0x8b`) is also recovered: `0x00059154`
selects `0x0005ef60`, whose first visit performs meter+CRC, clears the tile plane,
draws `EXIT TEST MODE` and arms counter 320. Positive countdown visits and the
terminal `counter 1 -> 0` path at `0x0005f07c` are now recovered. The terminal
clears the observed layer/game state, writes the reset diagnostic through
`0x0006116c`, and hands off non-returningly to `0x000000b0`. Warm boot stages 1
and 2 are strict-equal through `0x0000052c`, and the post-reset continuation is
now recovered through `0x000098b0`: 60,078 instructions to `0x0006dd4c`, then
15 strict initializer blocks / 1,498,968 instructions covering descriptor-stream
copies, backup-SRAM restore, palette/table construction and hardware-core setup.
The continuation now crosses the call from `0x000098b0` into `0x0004b020`,
clears its six texture state/counter words, and derives the timer threshold in
`0x0004afb4`. It now composes the already-recovered `0x00000b6c` timer/wait
helper, returns to `0x0004afdc`, captures the initial frame byte and reaches the
status-poll loop at `0x0004afe4`. That loop now injects and resumes the shared
frame interrupt, then follows the observed frame-change exit through the status
store and call to `0x00000f7c`. The early helper's odd/high-byte wait, interrupt
resumption, `0x00002ec4` video-status latch and two caller returns are now
composed through `0x0004b07c`. The following observed equal-identity path now
checks the board/four graphics-data identities and initializes ten texture
records before entering `0x0004b820`; identity failures reject transactionally.
Its four-instruction wrapper is recovered through nested entry `0x0004b9b8`.
The observed nested setup activates record zero, clears the restart words and
unwinds to `0x000098b4`; alternate record IDs, priorities, bit-4 replacement and
mismatch diagnostic branches remain uncovered. The following `0x00011704` luma
expansion is recovered through `0x000098b8`. Its early-wait continuation now
composes the shared helper and video-status latch through `0x000098bc`. The
following `0x00011744` run-length expander's first 8,192-byte geometry pass,
frame commit and early wait are recovered through `0x0001179c`; the second
8,192-byte pass now continues the live decoder through the following frame
commit, the third reaches the next commit, and the fourth and final pass reaches
its own commit. The final commit/wait unwinds the expander, and the caller's next
early wait completes through `0x000098c4`. The following `0x000117f8` geometry
table, frame commit and early wait are recovered through its return at
`0x000098c8`. The following `0x0004ad40` reset is recovered through `0x000098cc`.
The following `0x00007f7c` and `0x00007ef0` constant-table copies are recovered
through `0x000098d4`. The existing `0x00010cbc` task-registry initializer is now
composed through its return at `0x000098d8`, and the `0x00050130` graphics-buffer
initializer returns through `0x000098dc`. The `0x0004e7b4` render-state reset and
nested 216-record clear return through `0x000098e0`. The `0x00044084` game-default
initializer and its two bounded table helpers return through `0x000098e4`. The
following `0x00053750` object-table copy and sentinel setup return through
`0x000098e8`. The `0x0000a0c4` ROM-backed effect-table copy and clear return
through `0x000098ec`. The `0x000012bc` input-ring initializer and the observed
mode-zero `0x00000fa0` diagnostic I/O initializer return through `0x000098f4`.
The inline 192 KiB game-data copy beginning there reaches `0x00009920`. The
observed `0x0000245c` display-offset initializer is recovered through its return
at `0x00009924`; alternate game-state classifications and split-screen flag
paths remain unsupported. The observed `0x0001128c` accumulator and `0x000113f4`
profile defaults are recovered through `0x0000992c`, followed by the inline
gameplay-global initialization through `0x000099fc`. Alternate accumulator
modes and signed profile overrides remain unsupported. The `0x0001fcc0`
input-profile selector is now strict-differentially recovered for the baseline
path and controlled modes 6, 10, 11 and 12. Fighter-mode pairs `2/1` and `1/2`
select mode 12, flag bits 21+20 or a live mode byte exercise mode 10, control
byte 2 redirects mode 10 to mode 11, and `0x0001ff0c` reproduces the mode-10
and mode-6 float override tables after the shared 26-float fill. The subsequent
ROM profile loader also covers `profile == 4`, including its `0x10cc` timeout
write. Seven controlled states match the reference at all three native block
boundaries (21/21 comparisons) through `0x0001fe60`; the palette wrapper then
reaches nested entry `0x00002c38`. The observed palette body is recovered for its 28-row by
32-entry RGB ramp and page latch, including the return stub at `0x00020050`.
The resumed `0x0001fe64` prefix through the `0x4b410` helper and state clears
is recovered, as is the 90-instruction `0x0002eab8` initializer and nested
`0x00031004` setup. Its `0x0001fedc` call into the 66-row `0x00011704` luma
copy and trailing return are now recovered with live pointer poststate. The
frame-dispatch bridge now covers selector 2's `0x0000ab0c` reset and advances
to selector 3. Selector 3's phase-zero `0x0000ae78` mode-table worker is now
recovered for both the live fallback profile and the zero-derived alternate
profile, including its two descriptor expanders and both ROM text sources.
Selector 17's `phase_state == 0` wrapper now follows its separate `0x00055008`
control-menu dispatcher across all 14 idle entries (0-13), every neighboring
forward/reverse transition and both 0/13 wraps. The formerly opaque screens now
reuse recovered MAIN_DATA-backed decimal/hex/text renderers plus motion,
camera/material/polygon and texture state helpers; input bit 5 covers release,
held and latched behavior on every screen, including index 13's special
43-instruction held-button early exit. Ninety-eight controlled cases are strict
ROM-backed complete-live-state matches, so there are no longer missing
phase-zero menu indices or entry transitions. Selector 3's phase table is now
complete: all eighteen entries (phases 0-17) are native, including phase 16's
countdown stay/advance pair at `0x0000c414` and phase 17's phase-reset wrap at
`0x0000c448`, each strict-matched against the reference at the `0x0000a010`
boundary. Remaining input modes, other bit-7 indirect table entries, and
unmeasured branch-level control combinations inside the now-native phase-zero
screens remain unsupported. The subsequent
`0x00002de4` palette-page upload is covered for both its inactive
condition-preserving return and its active 28-page RGB upload path.

## 5. Audio and platform

The 68000 drain/dispatch layer is recovered with a full trap
inventory (v0794-v0796): class-switch head+2 entries with d2 =
command, boot init mirror (SCSP regs/volumes, descriptor images +
precompute, voice slot words, stream records, sample uploader with
$6FFFF guard), 90/80 prefix-and-refuse, e0 stale-word/post-neg
index/0x1356 tail with the benign >=9 verdict, B0 command-keyed
entry with the 0x3a upload only, c0 command source with the 0x1de0
absolute-write body, A0 refuse-at-entry (residue-d2 split), and the
sequence-engine dead verdict (no static driver entry; slots abort
on zero +0x0c; per-frame stream maintenance is a documented
no-op). Seventeen dead B0 handlers, the 90 allocator, the 80/90
voice helpers, the B0 update helper and entry-10 table, and the
stream worker fiction were removed. Voice expiry is the level-1
interrupt tick (0x5fe -> 0x602, entry $041a/$0422 pokes) with key
forms SCSP[slot+0x0b] = 0x1f / SCSP[slot+0x00] = 0x10 /
ram[0x2000+slot] = 0 shared by the primer, C0 and B0-sub scans; the
level-2 stream tick (0x1f16) and level-3 MIDI ring-fill (0x526) are
documented interrupt boundaries, and the stream countdown half
stays dead (+0x0c never arms) while the worker-forward into the
drain is the live path. Voice-start programs staged-sample
addresses (slot+8 from the $5000 table) and KEYON (slot+0 =
0x103000XX) on the post-refusal 90/80 path; the C stages via the
modeled uploader but programs no slots. Main-loop activation
tails are live-unrecovered. DRAM-sample playback (no live
sample-start programming exists), SCSP FM/DSP synthesis, native
windowing, gamepad mappings, frame pacing and production platform
integration remain unimplemented.

(v0852 correction: per-frame stream maintenance is **no longer a
no-op**. The 0x1f16 L2 tick is recovered as measured C -- the two
unconditional SCSP head pokes ($0418 = 0x00ce, $0422 = 0x0040), the
ram[0x2506] ring-count gate, and the prescaler/worker countdown
decrements -- and `vf2_session_pump_audio` runs one L2 plus one L1
tick per pumped frame (counts + statuses in the pump report).
Records whose countdown reaches zero (prescaler `[0xd] == 1` -> beat
emit / stream-end, or an armed worker `word[+2] == 1` -> the 0x1f92
applier) refuse cleanly and name the record; boot still never arms
0x3000, so every reachable state is pokes-only. See
`audio_l2_stream_tick_v0852.md`.)

(v0853 correction: the 8c/8f "no live writer event" negative is
**void on both counts**. The ROM's only UART writer is the vector-15
sound-drain ISR (handler 0xe10 -> `call 0x437d0`), which the oracle
never runs -- the frame loop injects vector 12 only -- and the 8d
hunt watched 0x009c0000 while the drainer stages the ROM-immediate
0x01c80000 (0x43860). `vf2_session_service_sound_drain` now runs the
real ISR one byte per service on the live queue: 9 bytes
`ae 10 1f 9e 0a 7f ae 10 1f`, 10 ticks / 3 entries popped / 289
instructions / 38 enable stores (20x 0x21 + 18x 0x421) / 10 acks on
out/park-sixth-a6c0, ending disarmed at 0x21 through the ROM's own
empty pass; the pump's shadow-CPU drain emits identical bytes and
queue cells, differing only in that final enable (0x421 -- one tick
early). ctest `vf2_session_sound_isr` (4 legs incl. a drain-point
convergence proof and a native-session refusal). The source side --
a gameplay event that files -- is unchanged and remains the 9/10
item; measured pointer: the flusher 0x43abc gates on
`byte[0x500f00] == 1`, which is 0 at every parked state (0x508000 is
0x8a00, bit 15 set). See `audio_isr_v15_live_v0853.md`.)

(v0854 correction: `byte[0x500f00]` is the board-mode byte
(model 0 = Model 2A), not a sound gate. One writer -- the boot
self-test at `0x1e4`, which stores 0 when its `0x01c00024`
write-1/read-1 probe succeeds -- and eight readers; the flusher
`0x43abc` gates only its mode-1 legacy event block on it, so on 2A
the message machinery `0x43c9c`..`0x43db0` always runs and nothing
is "closed". Measured cold: the flusher's message queue is empty
(`0x43d34`/`0x43d68` zero arrivals in 20 frames; `0x43c9c` hit at
frame 17, step 5692878) and the gameplay dispatchers
`0x18a88`/`0x1b060` also take zero arrivals from cold (20 frames)
and park-sixth (8 frames) -- "no sound" is a state, not a gate.
The live Model 2A command path is mapped end to end: pointer table
`0x0201e44c` (main_data) -> 18 records x 11 dwords (98 distinct
`0x00AD23xx`/`0x00AD24xx` commands) -> readers `0x18a54` /
`0x10230` / `0x1b05c`, mode-0 `0x00BD7B00` prefix, into the
proven dedup `0x439ac` -> filer `0x43888` -> ring -> drain chain.
The 9/10 source item is the byte at `entity + 0x1b1` (sound id, 0
in every parked state). See `audio_flusher_mode_corrected_v0854.md`.)

A standing methodological note for this section: 68k audio
recoveries were static-match, not differential-proven, until
v0825: the m68k stepper (`src/m68k/stepper.c`, `vf2_m68k_run`)
is now the sound-CPU oracle, and every 8g/T2/8h leg is a
C-vs-stepper differential (full-RAM + regs + SCSP + step pins).
What stays C-vs-C is only the never-stepped remainder (the dead
copy loop past the E1b slot program, the unmeasured 0xd92 arm,
the a0 body effects). On the i960 side the
queue filer (0x43888, v0746) and drainer (0x43800, 8f) are
recovered; the live boot chain runs scheduler task dispatch
`callx` -> flag-flusher 0x43abc (frame 17) -> `0x58eac`
immediate filer filing 0x00ae101f (frame 18, count 2 -> 3),
proven by the T4 oracle-frame hunt with return-address
capture. The 80 direct `call 0x43888` sites group in 16
clusters (T1 byte census; repo xrefs/callgraph show 2 and are
lower bounds). `vf2_session_pump_audio` (T3, shadow-CPU drain,
silicon-consume dispatch, host-driven) flows the live queue
into the board in-session: 9 bytes / 3 filed / 0 dispatched /
3 refused on the init-state board (correct -- no staging),
determinism holds. The 8/10 session bar is claimed on this
chain (`audio_t5_closeout_v0825.md`); open: gameplay writers
(all hunt contexts negative), engine keying, a0 body.
Every accepted 68k behavior is additionally verified at the
byte level against the ROM disassembly (v0797-v0799 corrected
three mode-6 print merges and two missing handlers this way).

### v0804 Loop-B dead verdict, walk map, DSP write-set, instrument fixes

> Status pointer (v0816/v0821): this section is +4-era. The
> PC-relative base fix (`audio_pcrel_base_reaudit.md`,
> `audio_integration_pcrel_v0816.md`) retracts the Loop-B "dead"
> verdict (alive: 32-iteration scan) and the mid-instruction
> landings below; v0821 (`audio_v1_voice_isr_v0821.md`)
> re-recovered the voice scan (true 32-voice loop, triangle
> unpinned from `WILL_FAIL`). Loop-B re-pinning is still open.
> The walk/drain/epilogue legs were re-pinned under +2 in
> v0817/v0818. Read the archaeology below as history, not fact.

Loop-B (0x902) and the whole downstream voice-start body chain
(0xa8e-0xc6a, SA/KEYON) are dead code, proven four ways: the
stepper traps at the first dbf (`UNSUPPORTED` at `0x934` in 6/15
steps, ctest #96 `vf2_m68k_loopb_probe`); silicon would run the
ROM's own vector-4 crash stub (`0x6004d4` -> `0x4fe` halt) on the
`0x00FF` word; a full-image branch xref finds no caller (the
90-HIGH feeder needs `desc[2] >= 0xf0`, unmatchable via the drain
and unproduced by any modeled writer); the beq arm sleds into a
stack-misaligning `ori.b (a7)+`. P1b evaporates:
refuse-before-Loop-B is complete, and staged-silence is the
terminal correct state for drain-driven flow (not a stepping
stone to KEYON). The walk head/interior is live and mapped to the
`0x265e` epilogue in 21 steps on an active stream (timer check
bypassed by the ori.b sled, `adda.w #$20` slot-stride loop);
iteration 2+ always drains (bmi on epilogue residue); the twin
tails need a `desc[1]!=0` fixture (open, P2 slice). The SCSP
`0x400-0x43F` write set is closed at 7 addresses (6 modeled,
`0x408` dead); no DSP-window traffic exists, so DSP stays a
boundary for lack of evidence rather than an open question.
Instrument fixes: jsr/jmp-(d16,PC) base `pc+2` -> `pc+4` (drain
entry print label `$7a6` -> `$7a8`, fixtures repinned),
ori/eori mode-1 and ROR-register admitted (ROXR and
andi/subi/addi/cmpi mode-1 stay refused). A0 refuse-at-entry
stands on two legs (residue-d2 split plus sled-riddled/crashing
table targets, rows 64+ read code-as-pointers). Evidence:
`p1b_loopb_dead_verdict_v0804.md`, `audio_dsp_write_set_v0804.md`.

### v0805-v0812 sound-crash triptych: silicon audit, oracle save/resume, FM-absence, three crash verdicts

- **v0805 silicon audit** (`audio_silicon_audit_scsp_confirmed_v0805.md`,
  docs-only): ROM disasm (boot `0x28e`, key-off `0x636/0x684`,
  voice-start `0xa8e-0xc44`) proves a memory-mapped SCSP-family chip
  (`0x20` stride, slot+`0x08` sample-address long, `0x0400` master,
  `0x0700` wave) — the MultiPCM/port-based hypothesis from general
  Model 2 pages is rejected for this program. MAME issue #14315
  agrees (Model 2 VF2 on SCSP).
- **v0806 oracle save/resume** (`m68k_snapshot_oracle_v0806.md`):
  `vf2_m68k_snapshot_{init,capture,restore,equal,destroy}` plus
  ROM-backed ctest `vf2_m68k_snapshot_differential` (#97: L1
  s1-clean, 200 steps pinned, restore+replay bit-identical, tamper
  detected). Both comparator polarities asserted live.
- **v0807 FM-absence** (`audio_fm_boundary_measured_v0807.md`,
  docs-only): exhaustive SCSP-write sweep finds no FM writer in real
  code (only `move.w #0` to slot+`0x0e`; SSCTL never set; high-region
  hits are phantom sleds). Retracts v0805's "FM for music" (MAME-comment
  hearsay); upholds v0802 PCM-only with measurement. An attempted
  nonzero-`0x0E` refusal was reverted: the unit fixture's synthetic
  slot words (`0x0003/0x0004`) alias the model's FM-word partition
  under the driver's raw slot-word stride (real ROM words are
  `index*0x20`); no live path touches `0x0E` anyway.
- **v0808 desc[1] arm** (`audio_twin_tail_crash_v0808.md` + movem
  decoder fix): `desc[1]` outside {0, `0x80`} runs 45 true steps
  (dense HIT chain) into illegal-ea movem `48 d2 00 ff` at `0x23fa`
  (reg->mem with `(a2)` dest, vector-4 class). Decoder misprinted it
  as `movem.l $00ff,-(a2)`; now enforces ea legality mirroring
  `step_movem` (ROM-byte vector, gate proven able to fail). Twin
  tails at `0x24d2/0x260c` unreached.
- **v0809 bulk arm** (`audio_bulk_arm_crash_v0809.md`): countdown
  above the `0x22c6` gate runs 34 true steps into the byte-identical
  illegal movem at `0x22e8` (direct ROM read at both sites). Both
  walk arms die on the same store form.
- **v0810 third arm** (`audio_third_arm_crash_v0810.md` + `0x1508`
  decode-refusal vector): `0x25ee` safe arm self-mutates (`desc[1]`
  += `0x10`, RAM-pinned) then dies on illegal `move.b-An` at `0x7bc`
  via the flag-coupled `0x7a8` drain entry; bit7 arm bodges into
  illegal `0x00ff` at `0x2612`. Twin `0x260c` has no entry (dead by
  construction). Boot images carry nonzero `desc[1]` (ROM bytes);
  walk self-mutation proved but crash-confined.
- **v0811 drain head** (`audio_drain_head_contract_v0811.md`):
  production fixture (`a4` = count) crashes `@0x7bc` at 4 steps
  (count=1) and 12 steps (count=0, via epilogue+record-2). No
  in-image caller targets `0x7a6`; only walk exits target mid-head
  `0x7a8`. The C drain half (`dispatch_next`) has no oracle
  differential and models machinery sealed behind the illegal site —
  flagged oracle-unverified; the TRUE dispatch path is unidentified.
- **v0812 L2 tick** (`audio_l2_tick_crash_v0812.md`): vectored entry
  `0x1f16` with boot state refuses `@0x7bc` after 25 true steps
  (7-stop map pinned). Prescaler entry is an always-forward bodge
  (`0x21ba` gates are phantom); TRUE-head entry is safe (fresh Z)
  but every mid-head re-entry carries fatal Z=0 residue; the
  epilogue reset arm is dead (beq needs impossible Z). Production
  paradox bounded to four joints: L2 firing, record authorship,
  `$0409`-bit7 (MIDI-status hypothesis for the next slice), true
  dispatch entry.

Crash sites, all vector-4 class on silicon (fault stub `0x4d4`,
code 8, mask-and-spin at `0x4fe`, verified): `0x22e8`/`0x23fa`
(illegal-ea movem), `0x2612` (`0x00ff`), `0x7bc` (`move.b-An`).
No "game crashes" claim is made: shapes proven, production
reachability explicitly open per slice.

## 6. Transactional rejection coverage

The player interrupt composite now preserves CPU state when a nested player
branch is rejected, and video input validation occurs before writes. Other
large composite blocks have not yet been proven globally transactional for every
unsupported subpath; additional candidate-state or rollback boundaries should
be introduced as new rejection cases are observed.

### v0161 positive state-8 bit-14 high pair

The high-26+high-29 pair `0x24004140` is independently ROM-measured across all 12 fighter-distribution/countdown/mode-bit-6 cases and is now admitted with its mask-local second-call accounting correction. Other unmeasured bit-14 multi-high extensions remain fail-closed.

### v0205–v0210 positive state-8 bit-6+14 high family over 26,29,30,31

The 15 non-empty high subsets over bits 26,29,30,31 on base `0x00004140`
(bit-6+14) have been expanded from single-mask admissions to full
low-bit cubes over bits 1,2,4 (8 masks per high subset, `15×8=120` masks).
Each mask is `36/36 exact` via `validate_game_info_full_dispatch.py`
(3 distributions ×2 countdown ×2 mode6 ×3 thresholds `0..2`) with
`+4 bilateral / +2 unilateral` and the same stale-frame. The high
family was refactored in v0212 into a single compact predicate
`(combined & ~0xE4004156)==0 && (combined & 0x4140)==0x4140 && high!=0`.

### v0211 base low cubes

The no-high base `0x00004140` and the high-16 variant `0x00014140`
were expanded from 1–2 masks to 8 masks each (low 1,2,4), `16` masks
`36/36 exact`, completing `136` masks for the `0x4140` family.

### v0213–v0215 other positive bases low cubes

* `0x00008140` (bits 6+14+15) `1→8` low cube with `-5/-3` (v0213, compacted v0217 to `& ~0x16`)
* `0x00010140` (bits 6+14+16) `1→8` with `+8/+4` plus bit11 write (v0214, compacted v0217 — fixes `0x10144` narrow-check outlier)
* `0x0000C140`/`0x0001C140` (bits 6+14+15 and 6+14+15+16) `2→16` low cubes
  with `+5/+2` (v0215, compacted v0218 to `& ~0x10016`)
* `0x00018140` `1→8` low cube with `+9/+4` plus bit11 (v0216, compacted v0217 — fixes `0x18144` outlier)
* `0x00004140`/`0x00014140` (bits 6+14 with/without 16) `2→16` low cubes
  with `+4/+2` (v0211, compacted v0219 to `& ~0x10016`)

Each `36/36 exact`. The specific `0x8140`, `0x10140` and `0xc140` bases are
now also revalidated through threshold `9` (v0617); other unlisted positive
high-bit compositions remain explicit boundaries until their low cubes are
measured. Compact forms now use `& ~0x16` or `& ~0x10016` and share
`hybrid_set_stale_low()` (v0220).

Status (v0483/v0612): the positive state-8 bit-1+bit-6 families `0x0142`, `0x4142`
(bit 14), `0x8142` (bit 15) and `0x10142` (bit 16), together with their
measured bit-2 variants `0x0146`, `0x4146`, `0x8146` and `0x10146`, are admitted
for all three fighter distributions, countdown and mode-bit-6 settings, and
thresholds `0..2`. Each family is `36/36` exact through the full dispatcher
(`288/288` total). The previously documented bit-4 neighbor `0x414e` is now
also measured through threshold `9`, with `120/120` exact full-dispatch cases
and no source change. The measured rules and counter corrections
are recorded in
`decomp/i960/notes/game_info_18644_positive_bit1_bit6_medium_v0481.md`.
See also `decomp/i960/notes/game_info_18644_positive_mask414e_threshold9_v0612.md`.
The analogous `0x814e` composition is likewise `120/120` exact through
threshold `9`; see
`decomp/i960/notes/game_info_18644_positive_mask814e_threshold9_v0613.md`.
The corresponding `0x1014e` composition is also `120/120` exact through
threshold `9`; see
`decomp/i960/notes/game_info_18644_positive_mask1014e_threshold9_v0614.md`.
The `0x000c14e` composition is also `120/120` exact through threshold `9`;
see `decomp/i960/notes/game_info_18644_positive_maskc14e_threshold9_v0615.md`.
The composed high-base `0x1814e` is likewise `120/120` exact through
threshold `9`; see
`decomp/i960/notes/game_info_18644_positive_mask1814e_threshold9_v0616.md`.
The adjacent positive masks `0x8140`, `0x10140` and `0xc140` were likewise
revalidated through threshold `9`, each with `120/120` exact full-dispatch
cases and no runtime source change. See
`decomp/i960/notes/game_info_18644_positive_masks_8140_10140_c140_threshold9_v0617.md`.
The triple masks `0x18140` and `0x1c140` were also revalidated through
threshold `9`, each with `120/120` exact full-dispatch cases and no runtime
source change. See
`decomp/i960/notes/game_info_18644_positive_masks_18140_1c140_threshold9_v0618.md`.
The low positive pair `0x06` (bits 1+2) is now native through threshold `9`;
its complete matrix is `120/120` exact using the existing uniform `+2`
dispatcher correction. See
`decomp/i960/notes/game_info_18644_positive_mask06_threshold9_v0619.md`.
The neighboring low positive pair `0x12` (bits 1+4) is also native through
threshold `9`; its complete matrix is `120/120` exact using the measured
`-3/+2` dispatcher correction. See
`decomp/i960/notes/game_info_18644_positive_mask12_threshold9_v0620.md`.
The low positive pair `0x102` (bits 1+8) is now native through threshold `9`;
its complete matrix is `120/120` exact with the existing
distribution-specific unilateral/bilateral accounting. See
`decomp/i960/notes/game_info_18644_positive_mask102_threshold9_v0621.md`.
The neighboring low positive pair `0x104` (bits 2+8) is also native through
threshold `9`; its complete matrix is `120/120` exact with the measured
unilateral/bilateral accounting. See
`decomp/i960/notes/game_info_18644_positive_mask104_threshold9_v0622.md`.
The low positive pair `0x110` (bits 4+8) is now native through threshold `9`;
its complete matrix is `120/120` exact with the existing bit-8
distribution-specific accounting. See
`decomp/i960/notes/game_info_18644_positive_mask110_threshold9_v0623.md`.
The remaining low bit-8 compositions `0x106`, `0x112`, `0x114` and `0x116`
are now native through threshold `9` as well. Each is `120/120` exact with
the shared distribution-independent unilateral/bilateral accounting. See
`decomp/i960/notes/game_info_18644_positive_masks_106_112_114_116_threshold9_v0624_v0625.md`.
The isolated positive mask `0x08` (bit 3) is now native through threshold `9`
with `120/120` exact cases and the existing uniform `+2` correction. See
`decomp/i960/notes/game_info_18644_positive_mask08_threshold9_v0626.md`.
The isolated positive masks `0x20` (bit 5) and `0x80` (bit 7) are now native
through threshold `9` as well, each with `120/120` exact cases and the same
uniform `+2` correction. See
`decomp/i960/notes/game_info_18644_positive_masks_20_80_threshold9_v0627.md`.
The isolated positive mask `0x10` (bit 4) is now native through threshold `9`
with `120/120` exact cases and the measured `-3/+2` split. See
`decomp/i960/notes/game_info_18644_positive_mask10_threshold9_v0628.md`.
The isolated positive masks `0x02` (bit 1) and `0x04` (bit 2) are now native
through threshold `9`, each with `120/120` exact cases and the uniform `+2`
correction. See
`decomp/i960/notes/game_info_18644_positive_masks_02_04_threshold9_v0629.md`.
The isolated positive mask `0x100` (bit 8) is now native through threshold `9`
with `120/120` exact cases and the existing distribution-specific accounting.
See `decomp/i960/notes/game_info_18644_positive_mask100_threshold9_v0630.md`.
The seven bit-8 plus bit-3/5/7 masks (`0x108`, `0x120`, `0x128`, `0x180`,
`0x188`, `0x1a0`, `0x1a8`) are now native through threshold `9` on their
measured unilateral, mode-bit-6-clear slices: `40/40 exact` each with the
`-9/+2` correction. Bilateral and mode-bit-6-set slices remain fail-closed.
See `decomp/i960/notes/game_info_18644_positive_bit8_bit357_unilateral_threshold9_v0631.md`.
The four no-bit-8 compositions `0x28`, `0x88`, `0xa0` and `0xa8` are now
native through threshold `9`, each with `120/120 exact` cases and the uniform
`+2` correction. See
`decomp/i960/notes/game_info_18644_positive_masks_28_88_a0_a8_threshold9_v0632.md`.

The no-bit-8 positive compositions `0x00000036` (bits 1+2+4+5),
`0x0000003a` (bits 1+3+4+5) and `0x0000003e` (bits 1+2+3+4+5) are now
native for their measured threshold-3 slices. Each has three record
distributions, both countdown values and both mode-bit-6 values at `12/12`
exact, using the measured mixed-low `+3`/`-2` dispatcher correction.
Threshold 4 and above remain fail-closed. See
`decomp/i960/notes/game_info_18644_positive_mask36_threshold3_v0633.md`.

The no-bit-8 positive compositions `0x00000022` (bits 1+5), `0x00000024`
(bits 2+5), `0x00000026` (bits 1+2+5), `0x0000002a` (bits 1+3+5),
`0x0000002c` (bits 2+3+5) and `0x0000002e` (bits 1+2+3+5) are now native for their measured
threshold-3 slices. Each has
three record distributions, both countdown values and both mode-bit-6 values
at `12/12 exact` with the
uniform two-instruction dispatcher correction. Threshold 4 and above remain
fail-closed. See
`decomp/i960/notes/game_info_18644_positive_mask22_threshold3_v0634.md`.

The no-bit-8 positive compositions `0x00000036` (bits 1+2+4+5),
`0x0000003a` (bits 1+3+4+5) and `0x0000003e` (bits 1+2+3+4+5) are now native for their measured
threshold-3 slices. Each has three record distributions, both countdown
values and both mode-bit-6 values at `12/12 exact`; the
existing mixed-low dispatcher correction supplies the measured `+3` join at
zero countdown and `-2` join at nonzero countdown. Threshold 4 and above
remain explicit fail-closed controls. See
`decomp/i960/notes/game_info_18644_positive_mask36_threshold3_v0633.md`.

Status (v0484): the ordered mixed pair `(0x0146, 0x0142)` and its reverse
are now admitted at `0x18644`. Both call orders, countdown clear/set and mode
bit 6 clear/set are `8/8` exact against the ROM, including architectural,
memory and instruction/call/return counters. The admission is intentionally
limited to these two measured ordered combinations; neighboring mixed masks
remain explicit `VF2_ERROR_UNSUPPORTED` boundaries. See
`decomp/i960/notes/game_info_18644_mixed_bit2_pair_v0484.md`.

Status (v0504): the positive state-8 bit-3 mask `0x00000008` is native for
the complete measured matrix of three fighter distributions, both countdown
values, both mode-bit-6 values and thresholds `0..2` (`36/36` exact). The
child memory path was already exact; the recovery adds the measured two
dispatcher instructions, countdown-derived EQUAL/LESS condition, and stale
frame values. The adjacent `0x00000018` control and threshold `3` remain
explicit fail-closed boundaries. See
`decomp/i960/notes/game_info_18644_positive_bit3_v0504.md`.

Status (v0505): the positive state-8 bit-5 and bit-7 masks `0x00000020` and
`0x00000080` are native for their complete measured matrices of three fighter
distributions, both countdown values, both mode-bit-6 values and thresholds
`0..2` (`72/72` exact together). Each has the same measured two-instruction
dispatcher correction and countdown-derived EQUAL/LESS condition; no other
state differences were observed. Threshold `3` and other positive masks
remain explicit fail-closed boundaries. See
`decomp/i960/notes/game_info_18644_positive_bit20_bit80_v0505.md`.

Status (v0506): the positive state-8 bit-4 mask `0x00000010` is native for
the complete measured matrix of three fighter distributions, both countdown
values, both mode-bit-6 values and thresholds `0..2` (`36/36` exact). The
measured accounting split is −3 instructions when mode bit 6 is set with a
zero countdown, and +2 otherwise; the stale frame and countdown-derived
condition also match. Threshold `3` and other positive compositions remain
explicit fail-closed boundaries. See
`decomp/i960/notes/game_info_18644_positive_bit4_v0506.md`.

Status (v0507): the positive state-8 bit-1 and bit-2 masks `0x00000002` and
`0x00000004` are native for their complete measured matrices of three fighter
distributions, both countdown values, both mode-bit-6 values and thresholds
`0..2` (`72/72` exact together). Both use the measured two-instruction
dispatcher correction, stale frame values and countdown-derived condition.
Threshold `3` and other positive compositions remain explicit fail-closed
boundaries. See
`decomp/i960/notes/game_info_18644_positive_bit1_bit2_v0507.md`.

Status (v0508): the isolated positive state-8 bit-8 mask `0x00000100` is
native for the complete measured matrix of three fighter distributions, both
countdown values, both mode-bit-6 values and thresholds `0..2` (`36/36`
exact). Its measured dispatcher correction depends on distribution: bilateral
joins are +3 except for mode bit 6 plus zero countdown, where they are +2;
fighter-0-only is −3 only for mode bit 6 plus zero countdown; fighter-1-only
is +1 in that case; all other accepted joins are +2. The stale frame and
countdown-derived condition also match. Other positive compositions remain
explicit fail-closed boundaries.
See `decomp/i960/notes/game_info_18644_positive_bit8_v0508.md`.

Status (v0509): the positive state-8 pair masks `0x00000006` (bits 1+2) and
`0x00000012` (bits 1+4) are native for their complete measured matrices of
three fighter distributions, both countdown values, both mode-bit-6 values
and thresholds `0..2` (`72/72` exact together). Mask `0x6` uses a uniform +2
instruction correction; mask `0x12` uses −3 at zero countdown and +2 at
nonzero countdown. Both share the measured stale frame and condition
correction. Other positive compositions remain explicit fail-closed
boundaries. See
`decomp/i960/notes/game_info_18644_positive_bit1_bit2_pairs_v0509.md`.

Status (v0510): the positive state-8 bit-1+bit-8 mask `0x00000102` is native
for the complete measured matrix of three fighter distributions, both
countdown values, both mode-bit-6 values and thresholds `0..2` (`36/36`
exact). Unilateral distributions reuse the measured bit-8 corrections;
bilateral joins use −2 at zero countdown and +3 at nonzero countdown. The
stale frame and countdown-derived condition also match. Other positive
compositions remain explicit fail-closed boundaries. See
`decomp/i960/notes/game_info_18644_positive_bit1_bit8_v0510.md`.

Status (v0511): the positive state-8 bit-2+bit-8 mask `0x00000104` and
bit-4+bit-8 mask `0x00000110` are native for their complete measured matrices
of three fighter distributions, both countdown values, both mode-bit-6 values
and thresholds `0..2` (`72/72` exact together). Mask `0x104` uses a
distribution-independent unilateral countdown split and bilateral correction;
mask `0x110` reuses the measured isolated bit-8 distribution-specific rule.
Both share the stale frame and countdown-derived condition. Other positive
compositions remain explicit fail-closed boundaries. See
`decomp/i960/notes/game_info_18644_positive_bit2_bit4_bit8_v0511.md`.

Status (v0512): the positive state-8 bit-2+bit-4+bit-8 mask `0x00000114` is
native for its complete measured matrix of three fighter distributions, both
countdown values, both mode-bit-6 values and thresholds `0..2` (`36/36` exact).
Its measured dispatcher correction is distribution-independent: unilateral
records use −3 at zero countdown and +2 otherwise, while bilateral records use
−2 at zero countdown and +3 otherwise. The stale frame and countdown-derived
condition also match. The threshold-3 control remains `0/12 exact`, and other
positive compositions remain explicit fail-closed boundaries. See
`decomp/i960/notes/game_info_18644_positive_bit2_bit4_bit8_v0512.md`.

Status (v0513): the positive state-8 masks `0x00000106` (bits 1+2+8),
`0x00000112` (bits 1+4+8) and `0x00000116` (bits 1+2+4+8) are native for
their complete measured matrices of three fighter distributions, both
countdown values, both mode-bit-6 values and thresholds `0..2` (`108/108`
exact together). All three use the measured distribution-independent join:
unilateral records use −3 at zero countdown and +2 otherwise, while bilateral
records use −2 at zero countdown and +3 otherwise. The stale frame and
countdown-derived condition also match. Threshold-3 controls are `0/12 exact`
for each mask; other positive compositions remain explicit fail-closed
boundaries. See
`decomp/i960/notes/game_info_18644_positive_bit8_low_family_v0513.md`.

Status (v0514): the adjacent positive state-8 mask `0x00000108` (bits 3+8)
has a narrower native slice: exactly one fighter carrying the mask, mode bit 6
clear, countdown `0` or `1`, and threshold `0..2` (`24/24` exact across both
unilateral distributions). The dispatcher correction is −9 at zero countdown
and +2 otherwise, with the same measured stale frame and countdown-derived
condition used by the neighboring positive corridors. Bilateral, mode-bit-6
and threshold-3 cases remain explicit unsupported controls (`0/12` for the
threshold-3 matrix). See
`decomp/i960/notes/game_info_18644_positive_bit3_bit8_unilateral_v0514.md`.

Status (v0515): the measured unilateral, mode-bit-6-clear slice now covers
the seven masks `0x00000108`, `0x00000120`, `0x00000128`, `0x00000180`,
`0x00000188`, `0x000001a0` and `0x000001a8` (bit 8 plus any nonempty subset of
bits 3, 5 and 7). Each mask is `12/12` exact for countdown `0/1` and
thresholds `0..2`, for `84/84` exact cases together. The shared correction is
−9 at zero countdown and +2 otherwise. Bilateral and mode-bit-6 cases remain
explicit unsupported boundaries; all six newly tested threshold-3 controls
are `0/12`. See
`decomp/i960/notes/game_info_18644_positive_bit8_bit357_unilateral_v0515.md`.

Status (v0516): the no-bit-8 positive masks `0x00000028`, `0x00000088`,
`0x000000a0` and `0x000000a8` (nonempty measured subsets of bits 3, 5 and 7)
are native for the complete matrices of three fighter distributions, both
countdown values, both mode-bit-6 values and thresholds `0..2`. Each mask is
`36/36` exact, for `144/144` exact cases together. All four use the measured
`+2` dispatcher correction, stale frame values and countdown-derived condition.
Threshold-3 controls remain fail-closed at `0/12` for each mask; other positive
compositions remain explicit unsupported boundaries. See
`decomp/i960/notes/game_info_18644_positive_bit357_v0516.md`.

Status (v0517): the measured positive masks `0x00000014` (bits 2+4),
`0x0000001a` (bits 1+3+4), `0x0000001c` (bits 2+3+4), `0x00000034`
(bits 2+4+5) and `0x00000094` (bits 2+4+7) are native for the complete
matrices of three fighter distributions, both countdown values, both mode-bit-6
values and thresholds `0..2`. Each mask is `36/36` exact, for `180/180` exact
cases together. All five use the distribution-independent dispatcher
correction −3 at zero countdown and +2 at nonzero countdown, with the measured
stale frame and countdown-derived condition. Threshold-3 controls remain
fail-closed at `0/12` for each mask; other positive compositions remain
explicit unsupported boundaries. See
`decomp/i960/notes/game_info_18644_positive_bit2_bit4_mixed_v0517.md`.

Status (v0518): the exact positive state-8 mask `0x00000014` is now native
through threshold `3`. Its complete three-distribution/countdown/mode matrix
is `48/48` exact, including the newly recovered 12 threshold-3 cases. The
same dispatcher correction remains exact: −3 instructions at countdown zero
and +2 at nonzero countdown, with the measured stale frame and condition
state. Threshold `4+`, mask `0x00000018`, the other v0517 masks at threshold
`3`, and non-distribution flag splits remain explicit fail-closed controls.
See `decomp/i960/notes/game_info_18644_positive_bit2_bit4_v0518.md`.

Status (v0519): the positive state-8 mask `0x0000001a` (bits 1+3+4) is now
native through threshold `3`. Its three-distribution/countdown/mode matrix is
`12/12` exact, reusing the v0517 dispatcher correction (−3 at countdown zero,
+2 at nonzero countdown). The adjacent `0x18`, thresholds `4+`, other flag
distributions and unmeasured positive compositions remain explicit
`VF2_ERROR_UNSUPPORTED` boundaries. See
`decomp/i960/notes/game_info_18644_positive_bit1_bit3_bit4_v0519.md`.

Status (v0520): the remaining three v0517 mixed masks `0x0000001c`,
`0x00000034` and `0x00000094` are now native through threshold `3`. Each
complete three-distribution/countdown/mode matrix is `12/12` exact (`36/36`
together), reusing the same −3/+2 dispatcher correction. Threshold `4+`, the
adjacent `0x18`, other flag distributions and unmeasured positive compositions
remain explicit `VF2_ERROR_UNSUPPORTED` boundaries. See
`decomp/i960/notes/game_info_18644_positive_bit2_bit4_threshold3_v0520.md`.

Status (v0521): all five measured mixed masks are now native through threshold
`4`. The combined three-distribution/countdown/mode matrix is `60/60` exact,
reusing the same −3/+2 dispatcher correction. Threshold `5+`, the adjacent
`0x18`, other flag distributions and unmeasured positive compositions remain
explicit `VF2_ERROR_UNSUPPORTED` boundaries. See
`decomp/i960/notes/game_info_18644_positive_bit2_bit4_threshold4_v0521.md`.

Status (v0522): all five measured mixed masks are now native through threshold
`8`. The combined three-distribution/countdown/mode matrix is `240/240` exact,
reusing the same −3/+2 dispatcher correction. Threshold `9+`, the adjacent
`0x18`, other flag distributions and unmeasured positive compositions remain
explicit `VF2_ERROR_UNSUPPORTED` boundaries. See
`decomp/i960/notes/game_info_18644_positive_bit2_bit4_threshold8_v0522.md`.

Status (v0523): the measured adjacent positive mask `0x00000018` (bits 3+4)
is now native through threshold `8`. Its complete three-distribution,
countdown, mode and threshold matrix is `108/108` exact, using the same −3/+2
dispatcher correction. Threshold `9+`, other flag distributions and
unmeasured positive compositions remain explicit `VF2_ERROR_UNSUPPORTED`
boundaries. See
`decomp/i960/notes/game_info_18644_positive_mask18_v0523.md`.

Status (v0524): the measured positive composition `0x0000001e` (bits 1+2+3+4)
is now native through threshold `8`. Its complete three-distribution,
countdown, mode and threshold matrix is `108/108` exact, using the same −3/+2
dispatcher correction. Threshold `9+`, other flag distributions and
unmeasured positive compositions remain explicit `VF2_ERROR_UNSUPPORTED`
boundaries. See
`decomp/i960/notes/game_info_18644_positive_mask1e_v0524.md`.

Status (v0525): the measured positive composition `0x00000016` (bits 1+2+4)
is now native through threshold `8`. Its complete three-distribution,
countdown, mode and threshold matrix is `108/108` exact, using the same −3/+2
dispatcher correction. Threshold `9+`, other flag distributions and
unmeasured positive compositions remain explicit `VF2_ERROR_UNSUPPORTED`
boundaries. See
`decomp/i960/notes/game_info_18644_positive_mask16_v0525.md`.

Status (v0526): the measured positive composition `0x0000000a` (bits 1+3)
is now native through threshold `8`. Its complete three-distribution,
countdown, mode and threshold matrix is `108/108` exact, using the measured
two-instruction dispatcher correction. Threshold `9+`, other flag
distributions and unmeasured positive compositions remain explicit
`VF2_ERROR_UNSUPPORTED` boundaries. The neighboring compositions `0x0c` and
`0x0e` remain fail-closed pending their separate measured paths. See
`decomp/i960/notes/game_info_18644_positive_mask0a_v0526.md`.

Status (v0527): the measured positive composition `0x0000000c` (bits 2+3)
is now native through threshold `8`. Its complete three-distribution,
countdown, mode and threshold matrix is `108/108` exact, using the measured
two-instruction zero-countdown correction. Threshold `9+`, other flag
distributions and unmeasured positive compositions remain explicit
`VF2_ERROR_UNSUPPORTED` boundaries. The neighboring composition `0x0e`
remains fail-closed pending its separate measured path. See
`decomp/i960/notes/game_info_18644_positive_mask0c_v0527.md`.

### v0221 high-26 8140 low cube

* `0x04008140` (high-26 + bits 6+14+15) `1→8` low cube with `-5/-3` (v0221)

### v0222 high-29 8140 low cube

* `0x20008140` (high-29 + bits 6+14+15) `1→8` low cube with `-5/-3` (v0222)

### v0223 high-30/31 8140 low cubes

* `0x40008140`/`0x80008140` (high-30/31 + bits 6+14+15) `2×8` low cube with `-5/-3` (v0223)

### v0224 high-26 10140 low cube

* `0x04010140` (high-26 + bits 6+14+16) `1→8` low cube with `+8/+4` plus bit11 (v0224)

### v0225 high-30/31 10140 low cubes

* `0x40010140`/`0x80010140` (high-30/31 + bits 6+14+16) `2×8` low cube with `+8/+4` plus bit11 (v0225) — high-29 `0x20010140` stays `0/36`

### v0226 high pairs 8140

* `0x24008140`, `0x44008140`, `0x84008140`, `0x60008140`, `0xA0008140`, `0xC0008140` (6 pair bases) each `1` mask `36/36 exact` with `0` excess (v0226) — low variants `|low` remain `0/36`

### v0227 high triples/quad 8140

* `0x64008140`, `0xA4008140`, `0xC4008140`, `0xE0008140`, `0xE4008140` (5) each `1` mask `36/36 exact` with `0` excess (v0227)

### v0228 high pairs/triples/quad 10140

* 11 masks for `0x10140` over 26,29,30,31 pairs/triples/quad `0` excess +bit11 (v0228)

### v0229 high pairs/triples/quad C140

* 11 masks for `0xC140` over 26,29,30,31 pairs/triples/quad `0` excess (v0229)

### v0230 high bulk 18140/1C140/14140

* 11 for `0x18140` +11 for `0x1C140` +10 for `0x14140` (quad fail-closed) `0` excess (v0230)

### v0231 high 8140 low variants

* 11 high bases ×7 low variants (77 masks) `-5/-3` (v0231) — base low 0 already `0` excess

### v0232 high C140 low variants

* 11 high bases ×7 low variants (77 masks) `+5/+2` (v0232)

### v0233 high singles low variants 14140/18140/1C140

* 4 highs ×7 low (84 masks) `+4/+9/+5` (v0233) — base low 0 via `4140` high compact for `14140`

### v0234 high singles base 18140/1C140

* 8 base low-0 (`0` excess +bit11) (v0234)

### v0235 high-29 10140 low cube

* `0x20010140` (high-29 + bits 6+14+16) `1→8` low cube with `+6/+3` plus bit11 and `fighter+0x6da=0x1e` for bit29 (v0235)

### v0236 high pairs 10140 low variants

* 11 high bases ×7 low variants (77 masks) — 7 with bit29 `+6/+3` +`0x1e`, 4 without `+8/+4` (v0236)

### v0237 high pairs 18140 low variants

* 11 high bases ×7 low variants (77 masks) — 7 with bit29 `+7/+3` +`0x1e`, 4 without `+9/+4` (v0237)

### v0238 high pairs 1C140/14140 low variants

* 11 high bases ×7 low for `0x1C140` (77 masks) `+5/+2` and 10 bases ×7 low for `0x14140` (70 masks) `+4/+2` (v0238)

### v0239 high singles C140 low variants

* 4 highs ×7 low for `0xC140` (28 masks) `+5/+2` (v0239)

### v0240 14140 quad low variants

* `0xE4014140` quad low `1→8` (7 masks) now `+4/+2` via `& ~0x16` (v0240) — `70→77` for `0x14140`

### v0241 high quad E400 with base 0x140

* `0xE4000140` `1→8` (8 masks) `+0` base / `-3/-6` low (v0241)

### v0242–v0244 high-family base 0x140 low variants

* 5 singles ×7 low (35 masks) `-3/-6` (v0242)
* 10 pairs ×7 low (70 masks) `-3/-6` (v0243)
* 14 triples/quads ×7 low (98 masks) `-3/-6` (v0244) — excludes `0xE4000140` (v0241) and quint `0xE4200140` (18/36)

### v0245–v0246 base 0x140 full closure

* 30 bases without low `30` masks `cd0/mode6` split (`f0 +8/+3, f1 +4/+3, bi +7/+6`) (v0245)
* quint low `7` masks `cd` split (`cd0 +8/+11, cd1 +3/+6`) (v0246) — high-family base 0x140 now `248/248` exact

### v0248–v0253 bit-21 low variants for remaining bases
* `0xC140` bit-21 low `16×7=112` masks `+2/+5` no bit11 (v0248)
* `0x4140` bit-21 low `16×7=112` masks `+2/+4` no bit11 (v0249)
* `0x14140` bit-21 low `16×7=112` masks `+2/+4` no bit11 (v0250)
* `0x10140` bit-21 low `16×7=112` masks `+4/+8` plus bit11 (v0251)
* `0x18140` bit-21 low `16×7=112` masks `+4/+9` plus bit11 (v0252)
* `0x1C140` bit-21 low `16×7=112` masks `+2/+5` no bit11 (v0253) — plus `0x8140` bit-21 low `112` masks `−3/−5` (v0247) already closed. Total `672` masks.

### v0254 middle-high low variants (generalizes v0247–v0253)
* same 7 bases with `low !=0` and `outer 16` but `MIDDLE=0x1B7E3EA9` (20 bits: `0x200`+`0x400`+… excluding `outer`/`base`/`low`/`bit6`/`0x00800000`). Single-bit middle highs `9` bits and multi-bit combos (`0xC0000`, `0x1B7C0000`, `0x1B7E3EA9`) all share per-base `−3/−5`/`+2/+5`/`+4/+8`/`+4/+9` (v0254). Representative `40` combos `36/36 exact`; `outer`-only stays exact, `0x00800000` stays `NATIVE-FAIL` (excluded).

### v0255 middle-high bare+low (extends v0254)
* removes `low !=0` guard — any middle `0x1B7E3EA9` with `outer 16` and `low 8` (incl. bare) admitted, same per-base accounting and bit11 (v0255). Bare `0x00048140` etc `36/36 exact`.

### v0256 bit-23 bridge (extends v0255)
* recovers `0x17b68` helper `bbs 23,r15,0x17fe8` path: `fighter+0x30=0, fighter+0x1c=0, if 0x624!=0 then fighter+0x620=1`, `28/30` instructions vs `31` for `0x624==0/!=0`, converges to common `0x1853c` tail. `MIDDLE` widens to `0x1BFE3EA9` (`0x1B7E3EA9|0x00800000`, 21 bits) and mask `~0xFFFE3EBF`. Same 7 bases now admit any middle including bit23: `0x00808142` etc `36/36 exact` (representative `12` masks, `7` bases x `16x8` outer/low). Bare `0x00808140` etc exact. Counters adjust via same per-base `−3/−5` etc.

### v0257 bare pure-bit21 fix (extends v0256)
* bare `0x00208140` etc (`7` bases, outer `16`, middle `0x00200000` alone, low `0`) were `0/36` DIFF `-3` (middle-high over-corrected); they need `0` excess, not `−3/−5`. Guard bare with `((low & 0x16)!=0 || (middle & 0x1BDE3EA9)!=0)` so pure-bit21 bare falls through to native `0` and now `36/36 exact` (`112` masks `16×7`). Low `0x00208142` etc already `36/36`; bare `0x00808140` etc stay `36/36`.

### v0258 base 0x140 single-middle (extends v0257)

* `0x140` + exactly one `MIDDLE 0x1BFE3EA9` bit (`20` bits:
  `0x1,0x8,0x20,0x80,0x200,0x400,0x800,0x1000,0x2000,0x20000,0x40000,0x80000,0x100000,0x200000,0x400000,0x800000,0x1000000,0x2000000,0x8000000,0x10000000`)
  with any outer `16` and any low `8` (incl. bare) — `20*16*8=2560` but
  `0x00200000` alone was already `36/36`? Actually `0x00200140` was
  `0/36 +3` before, now `36/36` — single-middle uniformly `+3/+6`
  (`0x340/0x940/0x1140/0x2140/0x20140/0x141/0x00200140` etc all `0/36 +3/+6`
  → `36/36`, `16*8*19=2432` masks after excluding pure `bit21`? Wait
  pure `bit21` now included: `19` vs `20` — `0x00200140` also `+3` so
  `20*128=2560` but `0x140` bare without middle stays `0`. Net `2432`
  with `0x1BDE3EA9` guard? Actually `0x1BDE3EA9` guard for `8140` etc
  not needed for `0x140`. Representative `12` masks `36/36`, multi-middle
  `0x1840` (`+3/+7`) and `0x200342` etc stay fail-closed. See
  `decomp/i960/notes/game_info_18644_positive_base0140_single_middle_v0258.md`.

### v0259 base 0x140 any-middle (generalizes v0258)

* `0x140` + any `Mp = 0x1BDE3EA9 !=0` (19 bits: `0x1,0x8,0x20,0x80,0x200,0x400,0x800,0x1000,0x2000,0x20000,0x40000,0x80000,0x100000,0x400000,0x800000,0x1000000,0x2000000,0x8000000,0x10000000`)
  with or without `bit21 0x00200000`, any outer `16` and any low `8` — single 0x340, double 0xB40/0x1940/0x1340, quad 0x3D40, high 0x60140/0x8000340,
  bit21+Mp 0x00200340/0x00200940/0x00260140/0x08200340 etc all measured `+3` uni / `+6` bi → `36/36` (spot ~15 masks). Bare `0x140` and pure `0x00200140` remain `0/0` 36/36.
  Counts: `2^19-1=524287` *128=67,108,736 without bit21 plus same with bit21 = `134,217,472` masks (replaces v0258 `2432`). See
  `decomp/i960/notes/game_info_18644_positive_base0140_any_middle_v0259.md`.

### v0260 base 0x40 any-composition (extends v0259)

* `0x40` (bit6 alone) + any `MIDDLE 0x1BFE3EA9` (20 bits incl. bit23) subset, incl. bare, incl. bit21, any low `8`, any outer `16` — uniformly `+3` uni / `+7` bi:
  bare `0x40`, single `0x240/0x840`, double `0x1840`, bit21 `0x00200040`, bit21+single `0x00200240`, bit21+double `0x00201840`, low `0x42`, many `0x1BDE3EE9/0x1BFE3EE9` all `0/36 DIFF +3/+7` → `36/36` (spot ~12 masks). Counts: `2^20=1,048,576` *128=134,217,728. See
  `decomp/i960/notes/game_info_18644_positive_base0040_any_v0260.md`.

### v0261 base 0x4040 any-composition (extends v0260)

* `0x4040` (0x4000+0x40) + any `MIDDLE 0x1BFE3EA9` (20 bits) subset, incl. bare, incl. bit21, any low `8`, any outer `16` — uniformly `-2` uni / `-3` bi (native undercounts):
  bare `0x4040`, single `0x4240`, high `0x44040`, bit21 `0x00204040`, many `0x1BDE6E49` all `0/36 DIFF -2/-3` → `36/36` (spot ~8 masks). Counts: `2^20=1,048,576` *128=134,217,728. See
  `decomp/i960/notes/game_info_18644_positive_base4040_any_v0261.md`.

### v0262 base 0x8040 any-composition (extends v0261)

* `0x8040` (0x8000+0x40) + any `MIDDLE 0x1BFE3EA9` (20 bits) subset, incl. bare, incl. bit21, any low `8`, any outer `16` — uniformly `+3` uni / `+6` bi (native overcounts):
  bare `0x8040`, singles `0x8240/0x8440`, high `0xA040`, bit21 `0x00208040`, many `0x1BDE8E49` all `0/36 DIFF +3/+6` → `36/36` (spot ~8 masks). Counts: `2^20=1,048,576` *128=134,217,728. See
  `decomp/i960/notes/game_info_18644_positive_base8040_any_v0262.md`.
* `0xC040` (0x4000+0x8000+0x40) + any `MIDDLE 0x1BFE3EA9` (20 bits) subset, incl. bare, incl. bit21, any low `8`, any outer `16` — uniformly `-2` uni / `-4` bi (native undercounts):
  bare `0xC040`, single `0xC240`, bit21 `0x0020C040`, many `0x1BDECE49` all `0/36 DIFF -2/-4` → `36/36` (spot ~6 masks). Counts: `2^20=1,048,576` *128=134,217,728. See
  `decomp/i960/notes/game_info_18644_positive_baseC040_any_v0263.md`.

### v0264 base 0x10040 any-composition (extends v0263)

* `0x10040` (0x10000+0x40) + any `MIDDLE 0x1BFE3EA9` (20 bits) subset, incl. bare, incl. bit21, any low `8`, any outer `16` — uniformly `-4` uni / `-7` bi (native undercounts) plus work-RAM `0x510b24`/`0x512b24` `|=0x800`:
  bare `0x10040`, singles `0x10240/0x11240`, bit21 `0x00210040`, many `0x30040/0x50040` all `0/36 DIFF -4/-7` + work-ram `0x08` at `0x10b25`/`0x12b25` → `36/36` (spot ~8 masks). Counts: `2^20=1,048,576` *128=134,217,728. See
  `decomp/i960/notes/game_info_18644_positive_base10040_any_v0264.md`.
* `0x14040` (0x10000+0x4000+0x40) + any `MIDDLE 0x1BFE3EA9` (20 bits) subset — uniformly `-2` uni / `-3` bi: bare `0x14040`, single `0x14240`, bit21 `0x00214040` all `0/36 DIFF -2/-3` → `36/36` (spot ~6 masks). Counts: `2^20*128=134,217,728`. See `decomp/i960/notes/game_info_18644_positive_low_family_closure_v0265_v0267.md`.
* `0x18040` (0x10000+0x8000+0x40) + any `MIDDLE` — uniformly `-4` uni / `-8` bi plus work-RAM `0x510b24/0x512b24|=0x800`: bare `0x18040`, single `0x18240`, bit21 `0x00218040` all `0/36 DIFF -4/-8` → `36/36`. Counts: `134,217,728`.
* `0x1C040` (0x10000+0x4000+0x8000+0x40) + any `MIDDLE` — uniformly `-2` uni / `-4` bi: bare `0x1C040`, single `0x1C240`, bit21 `0x0021C040` all `0/36 DIFF -2/-4` → `36/36`. Counts: `134,217,728`.
  Low `0x40` family (all 16 combos of `0x100/0x4000/0x8000/0x10000` with bit6) now fully closed; frontier remains helper `runtime bit5` and any remaining non-low positive compositions.

### Current positive threshold scope

`1,207,961,303` masks are now `36/36 exact` for the positive `0x1645c` corridor (`2007` + `134,217,472` base `0x140` any-middle v0259 + `134,217,728` base `0x40` any v0260 + `134,217,728` base `0x4040` any v0261 + `134,217,728` base `0x8040` any v0262 + `134,217,728` base `0xC040` any v0263 + `134,217,728` base `0x10040` any v0264 + `402,653,184` bases `0x14040/0x18040/0x1C040` any v0265-v0267)
(`120` high family + `991` base/low/high families + `784` bit-21 low variants (`112×7` bases: `8140`/`C140`/`4140`/`14140`/`10140`/`18140`/`1C140`)). All use the measured
stale-frame and compare result. Remaining positive compositions still
fail closed.

### v0268 fa_object handlers

The `fa_object0/1/2` dispatcher at `0x6ca64` was already native; its five
continuations are now recovered: init stubs `0x6cae0`/`0x6caf4` rewrite
`registry+0x0c` to the measured ret continuations `0x6caf0`/`0x6cb04`,
and `0x6caf0`/`0x6cb04`/`0x6cb08` are bare rets. Each of the six cases
(dispatcher + five continuations) is `exact` for full CPU state,
condition state, frame depth, all counters and full work-RAM `memcmp`
plus report kind/exit/counts (`tests/recovered/test_object_handlers.c`,
`vf2_object_handlers_differential`). The per-frame re-arm in
`execute_selector2_body` keeps these dormant in the accepted corridor;
they were proven from synthetic state. Still open: the `0x6ca84`
indirect `callx` service loop (count `3` at `0x6cad0`, control blocks
`[0x500878, 0x50087c, 0x500880]`, called from `0x1dd70`) and the
`fa_coli` recurring body at `0x221e8` with callees `0x22298` (31
blocks), `0x22404` (24 blocks), `0x225cc` (174 blocks) and `0x23524`
(6 blocks). Reachability scouting from regenerated fifth (`out-fifth.vf2snap`,
MATCH, 836 blocks) and sixth snapshots is negative: forcing the coli
slot runnable at either `0x221cc` or `0x221e8` over ~15.3M guest
instructions never dispatches index 10 (identical call/return counters,
`10255/10254` from fifth) — the accepted corridor dispatches only a
fixed few tasks per frame, so flag/entry mutation inside these windows
is exhausted. That parked-window attempt was executed in v0269 (boot
prefix chain + observe-parked boundary) with the same negative outcome;
see below.

### v0269 fa_coli recurring hunt (negative with mechanism)

The scheduler at `0x10d54` full-scans 29 tasks only when `0x500068`
bit 16 is clear at sweep entry; otherwise the single-slot fast path at
`0x10e68` (`0x10ea0`, rewritten to `0x500834` each frame) dispatches one
rotating task. Sweeps are single-pass (`0xa010` front-end, no loop), so
a sweep never revisits an index. The selector2 re-arm writes coli
`flags=1 + entry=0x221cc` coupled and unconditionally, but only in boot
frames. Measured over 61M+ guest instructions across five snapshot
windows (boot prefix chain, post-second observe-parked boundary, fifth,
sixth) with flag/entry forcing and a fast-path slot hijack: index 10
never executes outside the validated second sweep, flags stay 0, and a
forced `entry=0x221e8 + flags=1` state survives 8.87M insns untouched.
The recurring body needs that conjunction at a scanning sweep, which
the attract trajectory never produces — reachable, if at all, only in
frames via driven inputs. Tooling added (all
passive/default-off): `vf2probe --raise-irq/--enter-interrupt`,
`resume-trace` trailing injection args, `VF2_PARK_SNAPSHOT` boundary
parking in `observe-third-sweep`. See
`decomp/i960/notes/coli_recurring_hunt_v0269.md`.

### v0273 fa_coli recurring entry (extends v0269/v0270)

The v0269 conjunction is now reproduced without forcing: holding PUNCH
(`vf2cycles --input 16`) from the sixth-dispatch snapshot runs the
phase-11 countdown to its terminal, clears the phase flag (`0x8b` to
`0x0b`) and arms slot 10 with `entry=0x221e8 + flags=0x80000000`, all
under strict per-block differential. The recurring sweep's scan prefix
through the `callx` dispatch is native and exact (`27 + 16*index`
instructions: 235 for index-13 game_info, 187 measured for index-10
coli; 4 calls / 2 returns; caller-carried r0 preserved). The strict step
ends with both sides at `0x000221e8`; the `fa_coli` body itself
(`bbs 5 -> 0x22294` gate, `0x23524`/`0x22298` callees) remains the
explicit open boundary. See
`decomp/i960/notes/fa_coli_entry_v0273.md`.

### v0274 fa_coli body via measured interpretation

The PUNCH-driven warm body at `0x221e8` is now admitted as an explicit
original-i960 bridge: runtime bit 5 clear, `9,214` instructions,
`18` calls / `19` returns through `0x10dcc`, fighters from
`0x500804`/`0x500808`. Literal `movt 0, r8` (`0x236b8`) is handled in
the executor step used by `vf2probe`/`vf2_i960_run`. The PUNCH corridor
now completes `320/320` cycles (`14,962,620` instructions) MATCH back
to `0x1645c`. See `decomp/i960/notes/fa_coli_body_v0274.md`.

### v0275 fa_coli bit-5-set gate and `0x23524` boundary

Runtime bit 5 set is now a measured native early return: `ld`/`bbs`/
`ret`, **3 instructions**, `0` calls / `1` return, no stores, through
`0x10dcc`. Bit 5 clear remains the v0274 warm-body bridge.

The warm-call boundary of `0x23524` is recorded (not yet native):
**9,158 instructions**, **14** nested calls, `bbc 0, g6` not taken,
468 stores including the `g13+0x40` clear and both-fighter
`+0xe80..+0xf04` clusters. `0x23524` accounts for ~99% of the warm
body; native callees `0x23524`/`0x22298`/`0x22404`/`0x225cc` remain
open. See `decomp/i960/notes/fa_coli_gate_23524_v0275.md`.

### v0276 fa_coli mid-body child `0x22298` + hybrid segmentation

The first mid-body callee is now native. Both PUNCH-driven invocations
of `0x22298` take the measured early exit (bit 8 of `g8+0x1a4` clear):
`stos 0` into `g7+0x6dc`, **7 instructions**, `0` calls / `1` return.
Bit 8 set remains an explicit `VF2_ERROR_UNSUPPORTED` boundary.

`hybrid_execute_coli_body` segments the warm path (interpret `0x23524`
subtree → native `0x22298` ×2 → interpret tail). The whole-task pin is
unchanged (`9214 / 18 / 19`). ROM-backed PUNCH corridor remains
`320/320` MATCH. `0x23524` (still interpreted), `0x22404` and
`0x225cc` remain open. See
`decomp/i960/notes/fa_coli_bitmask_22298_v0276.md`.

### v0277 fa_coli contact query `0x22404` + warm-path skip of `0x225cc`

The second mid-body callee is now native. Both PUNCH-driven invocations
of `0x22404` take the measured early exit (bit 8 of `g7+0x1a4` clear):
snapshot `g7+0x1a8` into `g13+0x8c[slot]`, clear the slot bit in
`g13+0x90`, `g0 = 0`, **14 instructions**, `0` counted calls /
`1` return. Bit 8 set and slot `> 1` fail closed.

The warm tail does **not** reach `0x225cc`: both contact-query results
are zero, so `cmpobe` at `0x2223c`/`0x22284` skip `0x22290`. `0x225cc`
needs a drive where a contact query returns non-zero. `0x23524` remains
the dominant interpreted cost (~9,151 of 9,214 warm instructions).
See `decomp/i960/notes/fa_coli_contact_22404_v0277.md`.

### v0278 fa_coli `0x23524` callee cost attribution

Measurement-only. The 9,158-instruction warm `0x23524` path is
attributed by call-stack walk: `0x2396c` **5236** (×2, 402 stores),
`0x238f8` **2855** (×1, 0 writes; source mask `0x91f880` all-zero),
`0x23878` **810** (×6, pure bit-remap via ROM `0x2007b76`),
shell 179, `0x233d0` 44, `0x2364c` 17, `0x238a4` **10** (×2, bit-8
clear → `g3=0`). First native leaf chosen: `0x238a4`.
See `decomp/i960/notes/fa_coli_23524_attribution_v0278.md`.

### v0279 fa_coli `0x238a4` g3-scan leaf + `0x23524` hybrid parent

The first `0x23524` callee is now native. Both PUNCH-driven invocations
of `0x238a4` take the measured early exit (`g7+0x1a4` bit 8 clear):
`g3 = 0`, **5 instructions**, `0` counted calls / `1` return. Bit 8
set fails closed and leaves `g3` untouched.

`hybrid_execute_coli_body` now stops at `0x23524` and `0x238a4`,
native-recovers the pair, then continues into the v0276/v0277 children.
The whole-task pin is unchanged (`9214 / 18 / 19`). ROM-backed PUNCH
corridor remains `320/320` MATCH. Remaining `0x23524` callees stay
interpreted: `0x2396c`, `0x238f8`, `0x23878`, `0x233d0`, `0x2364c`.
See `decomp/i960/notes/fa_coli_23524_attribution_v0278.md`.

### v0280 fa_coli `0x23878` bit-remap leaf

The second `0x23524` callee is now native. All six PUNCH-driven
invocations remap bits `0..29` of `g3` through the main-data table at
`0x02007b76` (30 words). Empty source is **95 instructions**; full
source is **155**; single-bit is **97**. No memory writes. Table
entries `>= 32` fail closed.

`hybrid_execute_coli_body` now walks the six `0x23878` call sites
inside both `0x2396c` invocations before the `0x238a4` pair. The
whole-task pin is unchanged (`9214 / 18 / 19`). ROM-backed PUNCH
corridor remains `320/320` MATCH. Unit test `test_coli_23878_bit_remap`.
Remaining interpreted: `0x2396c`, `0x238f8`, `0x233d0`, `0x2364c`.

### v0281 fa_coli `0x238f8` nested bit-scan leaf

The third `0x23524` callee is now native. The 30×30 nested scan reads
source masks from buffer RAM `0x91f880` and remaps through ROM bytes at
`0x23284` into `g13+0x40`. Warm PUNCH source is all-zero: **2855
instructions**, **0** stores. Non-zero source executes the measured
`setbit`/`st` path.

`hybrid_execute_coli_body` now stops at `0x238f8` after the `0x238a4`
pair and resumes at `0x23644` (before `bal 0x23694`). The whole-task
pin is unchanged (`9214 / 18 / 19`). ROM-backed PUNCH corridor remains
`320/320` MATCH. Unit test `test_coli_238f8_warm_noop`.
Remaining interpreted inside `0x23524`: `0x2396c` (5236), `0x233d0`
(44), `0x2364c` (17), and the 179-insn shell.

### v0283 remaining-leaf measure (`0x2396c` / `0x233d0` / `0x2364c`)

Measurement-only. Reconfirms PUNCH `320/320` MATCH / `12946` blocks /
`14,962,620` instructions and the warm `0x221e8 → 0x22210` path at
**9158** instructions. Attributes every remaining interpreted block.

- `0x2396c`: **GO** (large). 30 blocks, warm path is fixed; six blocks
  never taken (`0x23a70`, `0x23a88`, `0x23af0`, `0x23b14`, `0x23b24`,
  `0x23b88`). Own cost **2618** per invocation (×2) plus three nested
  `0x23878` bodies. Stores: fighter `stq` cluster `g7+0xd00[0..29]`,
  `stos` `+0x624/+0x614/+0x618`, final `+0x644/+0x64c`, and the `g13`
  `+0xfc..+0x12c` accumulator words. Prefer split prototype then wire-up;
  inline the bit-remap (calling `vf2_hybrid_coli_23878_execute` from
  inside a native parent would pop the wrong frame).
- `0x233d0`: **GO**. Late entry at `0x233d0` jumps back into the shared
  body at `0x23398`. 44 instructions, single warm path, copies the ROM
  row at `0x232c4` into `g13+0xb4/+0xb8/+0xc0/+0xc4/+0xbc/+0x88`,
  leaves `g6 = 0`. Magic `+0x1a8` compares (`0x242`, `0x241`,
  `shlo 2,27 = 108`) and every other sibling fail closed.
- `0x2364c`: **GO**. 17 instructions. Diffs both fighters' `+0x1f4`,
  writes command `0x18003030` plus three delta words to FIFO `0x884000`,
  reads three words back, stores them at `g13+0xc8/+0xcc/+0xd0`.

See `decomp/i960/notes/fa_coli_2396c_measure_v0283.md`.
Next recovery slice is `0x233d0` + `0x2364c` (v0284).

### v0284 recover `0x233d0` + `0x2364c` warm leaves

Both small callees are now native C.

- `vf2_hybrid_coli_233d0_execute` — 44 insns / 0 calls / 1 return.
  Copies the ROM row at `0x232c4` into `g13+0xb4/+0xb8/+0xc0/+0xc4/
  +0xbc/+0x88`, leaves `g6 = 0`. Magic `+0x1a8` states and every
  unmeasured `bbc`/`bbs` fail closed.
- `vf2_hybrid_coli_2364c_execute` — 17 insns / 0 calls / 1 return.
  Both fighters' `+0x1f4` triples zero → writes command `0x18003030`
  plus three zero deltas to FIFO `0x884000`, stores the three hardware
  replies at `g13+0xc8/+0xcc/+0xd0`. Non-zero positions fail closed.

`hybrid_execute_coli_body` stops at `0x233d0` (after the six `0x23878`
walk) and at `0x2364c` (after `0x238f8`). PUNCH remains `320/320`
MATCH / `14,962,620` instructions. Unit tests
`test_coli_233d0_flag_builder` and `test_coli_2364c_fifo_delta`.
See `decomp/i960/notes/fa_coli_small_leaves_v0284.md`.

Remaining interpreted inside `0x23524`: `0x2396c` (5236, ×2) and the
179-insn shell.

### v0285 recover `0x2396c` warm poly-cluster builder

`vf2_hybrid_coli_2396c_execute` is now native C. Two PUNCH-driven
invocations replace the six-step `0x23878` bitremap walk. The leaf
inlines three bit-remaps (calling `vf2_hybrid_coli_23878_execute` from
inside a native parent would pop the wrong frame), copies the 30-trip
`stq` cluster, runs the threshold/inner/max scans, and stores the
measured `stos`/`st` results. Own cost **2618**/invocation plus three
remap bodies (warm sum 405). Unmeasured threshold/min/max/positive
siblings fail closed.

PUNCH remains `320/320` MATCH / `14,962,620` instructions.
Unit test `test_coli_2396c_poly_cluster`.
See `decomp/i960/notes/fa_coli_2396c_v0285.md`.

Remaining interpreted inside `0x23524`: the **179-insn shell** only.

### v0286 measure `0x23524` shell warm path

Measurement-only. The 179-insn shell plus the `bal 0x23694` body are
attributed glue-by-glue from the warm trace. Prologue pushes FIFO
command `0x1f003e3e` and clears 16 words at `g13+0x40`; call glue runs
`0x2396c`×2 / `0x233d0` / `0x238a4`×2 / `0x238f8`; `bal 0x23694`
reloads fighters, takes `bbc 3,g6` and `cmpobl 0,g13+0x148` on the warm
side, calls `0x2364c`, stores the six-word cluster at `g13+0xd4..0xe8`,
pushes FIFO `0x1e803d3d`, updates fighter `+0x18/+0x20`, and clamps
`+0x650` with constant `0x3cf5c28f`. All warm payload/store values are
zero except the four FIFO command words. Verdict **GO** for the native
shell. See `decomp/i960/notes/fa_coli_23524_shell_measure_v0286.md`.

Remaining interpreted inside `0x23524`: the **179-insn shell** only
(native recovery planned as v0287).

### v0287 recover `0x23524` shell as one native procedure

`vf2_hybrid_coli_23524_execute` is now native C. The 179-insn shell
plus the `bal 0x23694` body run as a single procedure, with every
recovered callee (`0x2396c`×2, `0x233d0`, `0x238a4`×2, `0x238f8`,
`0x2364c`) inlined for accounting only — calling the standalone
exports would pop the wrong frame. `coli_2396c_body` was extracted
from the v0285 export (wrapper unchanged). `hybrid_execute_coli_body`
now stops at `0x23524` once and resumes at `0x22210`.

Accounting: **9151** instructions / **13** calls / **14** returns for
the procedure; caller prefix adds 7+1 → path **9158 / 14 / 14**.
Unmeasured shell siblings (`bbc 0,g6` taken, `bbc 3,g6` taken,
`cmpobl 0,g13+0x148` taken) fail closed.

PUNCH remains `320/320` MATCH / `14,962,620` instructions.
Unit test `test_coli_23524_shell`.
See `decomp/i960/notes/fa_coli_23524_shell_v0287.md`.

Remaining interpreted in the coli warm task: mid-body/tail only
(`0x22210`→`0x22298`→`0x22404`→`0x10dcc`).

### v0289 recover coli mid-body/tail warm path

`vf2_hybrid_coli_midbody_tail_execute` is now native C. The 56-instruction
corridor from `0x22210` through the both-zero `cmpobe` pair and final
ret to `0x10dcc` runs as one procedure, inlining body-only
`coli_22298_body` ×2 and `coli_22404_body` ×2 (extracted from the
v0276/v0277 exports). Fighter pointers reload from `0x500804`/`0x500808`.
Final `g7`/`g8` are left swapped (`0x22230`/`0x22234`). Accounting
**56 / 4 / 5**. Bit-8-set siblings and the non-zero contact-result path
to `0x225cc` fail closed.

`hybrid_execute_coli_body` now walks interpret-entry (7 insns) →
native `0x23524` (9151) → native mid-body/tail (56) → `0x10dcc`.
The warm `fa_coli` task has **zero interpreted instructions** after
the entry prefix.

PUNCH remains `320/320` MATCH / `14,962,620` instructions.
Unit test `test_coli_midbody_tail_warm`.
See `decomp/i960/notes/fa_coli_midbody_v0289.md`.

### v0290 coli bit-8-set compact siblings

Two measured compact siblings are now native:

- `0x22298` bits 8 and 1 set — 8 instructions, same `stos 0` into
  `g7+0x6dc` as the warm path.
- `0x22404` bit 8 set with equal snapshots, pending bit clear,
  threshold `a >= b`, helper `r3 = 0` and empty scan mask — 30
  instructions, store 0 into `g8+0x6d4`, `g0 = 0`, `g14 = 0x2244c`.

Body-only statics return dynamic instruction counts so the mid-body
parent accounts correctly. Other bit-8 sub-branches (the 16-trip
float loops in `0x22298`, the non-empty scan / `g0 = 1` path in
`0x22404`) remain explicit boundaries. PUNCH remains `320/320` MATCH.
See `decomp/i960/notes/fa_coli_bit8_siblings_v0290.md`.

Status (v0485): two measured `0x22298` 16-trip float-loop witnesses are
native. The first uses `g7 + 0x1a4` bit 14, `g7 + 0x61c == 1` and
`g8 + 0x821 == 0`; the second uses zero `g7` flags, `g7 + 0x61c == 0`,
`g8 + 0x821 == 2` and the measured `g7 + 0x1f8 < g7 + 0x6e4` ordering.
Their sixteen signed comparisons produce the measured `g7 + 0x6dc` masks and
body counts, pinned by `vf2_native_runtime`; all other bit-14 loop shapes
remain fail-closed. See
`decomp/i960/notes/fa_coli_bit14_loop_v0485.md`.

Status (v0494): the measured bit-14 scan-5 sibling now takes the common
zero-mask tail natively: `g7+0x61c == 1`, `g8+0x821 == 5`, 15 instructions
including the return, and zero stored at `g7+0x6dc`. The adjacent scan-4
shape and other alternate bit-14 branches remain explicit fail-closed
boundaries. See
`decomp/i960/notes/fa_coli_bit14_scan5_v0494.md`.

Status (v0495): the measured scan-2 ordering-fail sibling now selects the
`0x223a8` `0xffff` tail natively: zero `g7+0x1a4`, bit-8 `g8+0x1a4`,
`g7+0x61c == 0`, `g8+0x821 == 2`, and equal `g7+0x1f8`/`g7+0x6e4` values.
It stores `0xffff` at `g7+0x6dc` and returns in 22 instructions. Other
scan-2 and alternate bit-14 compositions remain explicitly fail-closed. See
`decomp/i960/notes/fa_coli_bit14_ordering_fail_v0495.md`.

Status (v0496): the measured scan-6 sibling now reaches the existing
`0x2233c` 16-trip body under the same zero/one ordering gates as scan 2.
The native/reference shape returns in 142 instructions for the measured
mask; other scan values and gate compositions remain fail-closed. See
`decomp/i960/notes/fa_coli_bit14_scan6_v0496.md`.

Status (v0497/v0498): two measured scan-0 zero-mask tails are native: the
`g7` bit-14 / `g8` bit-8 shape returns in 14 instructions, and the zero-`g7`
`g8 == 0x4100` shape returns in 15. Both require `g7+0x61c == 0` and store
zero at `g7+0x6dc`; neighboring flag compositions remain fail-closed. See
`decomp/i960/notes/fa_coli_bit14_zero_tails_v0497.md`.

Status (v0486): the measured `0x225cc` scan-4 selector
`g8 + 0x1a4 = 0x0001f004` is now native for `g7 + 0x1a4 = 0x00400100`.
The reference and native runs both return in 217 instructions with complete
CPU, condition, procedure, call/return and mutable-memory equality. Only this
exact bit-2 sibling is admitted; other unmeasured selector compositions
remain fail-closed. See
`decomp/i960/notes/fa_coli_bit16_bit13_high_v0486.md`.

Status (v0487): eight additional exact scan-4 selectors in the `0x0001fxxx`
family are native for `g7 + 0x1a4 = 0x00400100`: `0x0001f001`,
`0x0001f005`, `0x0001f011`, `0x0001f014`, `0x0001f015` and `0x0001f020`
match 217 instructions with the measured `g0 = 0xee` result; `0x0001f009`
and `0x0001f00c` match 125 instructions with the measured three-instruction
direct-tail correction. Each case compares equal in complete live state.
Only these exact words are admitted; other selector compositions remain
fail-closed. See
`decomp/i960/notes/fa_coli_bit16_bit13_high_v0487.md`.

Status (v0488): sixteen further exact `0x0001fxxx` scan-4 selectors are
native for `g7 + 0x1a4 = 0x00400100`: eight words match 217 instructions with
the measured `g0 = 0xee` result, eight bit-3 words match 125 instructions,
and `0x0001f018`, `0x0001f019`, `0x0001f01a` and `0x0001f01b` retain an
additional measured two-instruction direct-tail correction. All cases compare
equal in complete live state. Other selector compositions remain fail-closed.
See `decomp/i960/notes/fa_coli_bit16_bit13_high_v0488.md`.

### v0291 measure `0x225cc` `g8+0x19f==22` shortcut (defer)

Forcing `g8+0x19f = 22` takes the `call 0x18bd4` shortcut. That helper
itself calls `0x1ab34` (ROM table walk) and `0x18b58` — still a
multi-block subtree, not a compact leaf. **Defer.** Does not affect the
warm PUNCH pin.
See `decomp/i960/notes/fa_coli_225cc_shortcut_v0291.md`.

### v0288 measure `0x225cc` reachability path (defer)

Re-runs the v0282 mutated drive to `0x225cc`. The `0x18bd4` shortcut
is not taken (`g8+0x19f != 22`); the measured path is a 248-instruction
multi-branch body with four nested calls (`0x230d4`, `0x23238` ×2,
`0x1ab34`) through `0x230b8`. Not a compact prefix — **defer**. Does
not affect the warm PUNCH pin.
See `decomp/i960/notes/fa_coli_225cc_prefix_v0288.md`.

### v0282 scanbit/bno NoBit fix + `0x225cc` reachability drive

`bno` after a successful `scanbit` was incorrectly taken (`EQUAL !=
OVERFLOW`). A hit now records OVERFLOW (bno not taken); a miss records
NONE (`dest = 31`) so bno fires. Warm PUNCH is unchanged (no scanbit
on that path).

A three-field mutation of `out/coli-22404-e1` (`g7+0x1a4` bit 8,
`g7+0x820 = 1`, dest slot `0x5149cc = 0xffff`) makes the first contact
query return `g0 = 1` in **73 instructions**. The caller then reaches
`0x225cc` after **96 instructions** (second query still warm-zero).
`0x225cc` remains unmeasured beyond its prefix (`g7+0x1234` counter++,
optional `call 0x18bd4` when `g8+0x19f == 22`).
See `decomp/i960/notes/fa_coli_225cc_drive_v0282.md`.

### v0351 Combate Vivo (arming + live midbody + 0x22298 sibling)

PUNCH arming from a fresh sixth-dispatch park is reproduced under
strict per-block differential: 330 `vf2cycles --input 16` frames leave
slot 10 at `entry=0x000221e8` / `flags=0x80000000` with countdown
`0x00500024` terminal. The live midbody `g0=1` recipe (`g13=0x00514940`,
fighter0 `+0x1a4=0x100`, `+0x820=1`, slot `0x5149cc=0xffff`) completes
from `0x00022210` to `0x00010dcc` in **380** steps with a long
`0x000225cc` (249 steps to `0x00022294`) and call-instruction graph
`0x22298`×2, `0x22404`×2, `0x225bc`×2, `0x223bc`, `0x225cc`,
`0x230d4`, `0x23238`×2, `0x1ab34`. The second `0x00022298` sibling
(bit 8 set, bit 1 clear, measured gates) is now native C (body 13,
`stos 0` at `g7+0x6dc`); bit-14-set, `+0x61c!=0` and scan `{2,5,6}`
remain fail-closed. Whole-task C pin of prefix+380 is **not** claimed:
probe does not re-enter the coli body from the armed park, and the
hybrid still fail-closes unmeasured `0x22404` hit-78 / long-body live
accounting beyond the existing unit shapes. Player sibling shapes
boot 1743 and natres 1659 remain fail-closed in C. Endurance MATCH is
observed through dispatch 9626+ on this MSVC Debug build.
`frontier.py` gained `--fighter-base` offset clustering; see
`decomp/i960/notes/combat_live_v0351.md`.

### v0352 closeout — player shapes, coli entry drive, player frontier

The standard `0x4505` probe drive (`g0=0x4505`, `g7=0x00510980`,
`--set-ip 0x00014288`) reproduces punch10/sixth-regen/fifth-rt at
**1745/4/4**, boot at **1743/4/4** (F0 clear or bit26 clear) and
natres at **1659/4/4** (F0 `0x84000002`, bit31 retained). Native
`hybrid_execute_player_19ef8` now accounts **1745** when player F0
bit 26 is set and **1743** otherwise among admitted F0 shapes;
natres bit-31 remains `VF2_ERROR_UNSUPPORTED`. From the armed coli
park, `native-resume` reaches `0x000221e8`; executing the whole coli
task with the midbody `g0=1` recipe measures **9398/17/18** without
reaching `0x000225cc` (the `0x23524` shell does not preserve the
midbody live contact state). The live first `0x22404` span is **78** steps to `ret 0x225b0` (body
**77** + ret) and is not C-pinned; gates remain those in
`close_open_v0352.md` (`+0x1a4=0x00010000`, `+0x820=1`, slot 0,
mask `0x2007ace`, FIFO `0x884000`, stores `f1+0x6d4/+0x65c..+0x664`).
Player corridor frontier after `0x4505` is measured at unsupported
**`0x00027cc8`** via `0x270e8→0x27b5c`; wrapper `0x270d4` remains
unsupported pending COBR-CC recalibration (v0358). Endurance MATCH is
observed through dispatch **10675** on this MSVC Debug build. See
`decomp/i960/notes/close_open_v0352.md` and
`decomp/i960/notes/player_270d4_slot_pin_v0358.md`.

## v0729i-p factory ctest test gate (i/j/k/l/m/n/o/p)

This block lands the unit-test suite for every AGENTS.md workflow tool
the v0729 factory chain calls:

| slice | tool | coverage |
| --- | --- | --- |
| v0729i | `tools/python/test_sweep_state.py` | 9/9 |
| v0729j | `tools/python/test_explore_state.py` | 9/9 |
| v0729k | `tools/python/test_minimize_case.py` | 7/7 |
| v0729l | `tools/python/test_trace_case.py` | 4/4 |
| v0729m | `tools/python/test_z3_branch.py` | 5/5 (skips if z3 missing) |
| v0729n | `tools/python/test_factory_chain.py` | 3/3 (Step 1 -> 2 -> 2a) |
| v0729o | `tools/python/test_factory_chain.py` | +1 (infer_rules chain) |
| v0729p | `tools/python/factory_chain_demo.py` | runnable exemplar |

Combined with v0729a-h, every step in `factory_runbook_v0729.md`
has a unit-test gate; every chain composition has an integration
test. The factory ctest gate covers 87 Python test cases in 12 ctest
entries (`#105`-`#116`) and runs in ~6.7 s on this MSVC Debug build.
