# Record-miss bounds continuation at 0x22f28 (2026-12-11)

Original ROM disassembly of 0x22f28..0x22fb8 establishes a read-only
block that ends at 0x22fbc with the caller frame still live:

- `ld 0x0050016c` / `ldob 0x3351(r15)`: option byte in the RAM shadow.
  With bit 6 set, `g8+0x6d8 > 1` skips the adjustment; otherwise
  `g7+0x1b1 == 4` selects it directly. Every other path tests
  `g7+0x1b0 == 4`.
- Adjustment (0x22f54..0x22f68): `r6 += ldis 0x50a0b0` (addi) and
  `r9 *= ld 0x50a0a8` (mulr, binary32), `r13` keeps the factor.
- Lower bound (0x22f6c..0x22fa8): when `g8+0x6d9 > ldob 0x50a16e`
  (unsigned), `r6 -= (g8+0x6d9 - 0x50a16e) * ldos 0x50a14e`; the floor
  `ldos 0x50a170` is replaced by 0 when it exceeds the old `r6`
  (unsigned), then `r6 = max(r6, floor)` (signed).
- Upper bound (0x22fac..0x22fb8): `r6 = min(r6, ldis 0x50a0b4)` (signed).
  The signed `cmpible` there is the last condition-code writer on every
  path, so AC/compare state follow it.

Instruction count is path-dependent (10 to 29 retired instructions) and
is accumulated per executed instruction in the C.

Admission (fail closed): the RAM shadow pointer must be the measured
`0x599000`; `g7`/`g8` must be the measured fighter pair
`0x510980`/`0x512980` in either order; ordinary frame alignment. A
signed `addi` overflow (unmodelled integer-overflow fault) and nonfinite
binary32 operands on the adjustment path are refused before any state
changes.

`vf2_collision_bound` is routed through the native dispatcher as a state
block at entry 0x22f28, so the record-miss continuation from 0x22edc now
reaches 0x22fbc natively.

Validation (Linux, GCC 13.3, strict `-Werror` Release build, private
original ROM set verified 36/36 by SHA-1): `vf2_collision_bound_tests`
passes 36,344 differential cases with full live-state, frame and retired
instruction comparison against the reference executor and no
interpreted/lifted instructions: 36,288 direct cases over both fighter
orders, option bit, the three branch bytes, nine `r6` values, seven
bound configurations and four offsets (4,444 adjusted, 20,736 lowered,
18,824 capped), plus 56 cases chained through `vf2_native_runtime_step`
from the 0x22edc miss block. Three rejections leave state unchanged.
Negative control: making the 0x22fb4 compare unsigned fails at case 12.
The existing `vf2_collision_scale` test is unchanged (896 cases).

Full-suite comparison on this Linux tree: the same set of tests fails
before and after the change, all for reasons outside this slice (missing
local `out/*.vf2snap` fixtures, which are never committed, and
`vf2_m68k_*` probes). No live-match reachability or static coverage
claim.

Next boundary: 0x22fbc writes `(g11)[g12]` and reads results back from
the TGP FIFO (`ld (g11)[g12]`), so it depends on TGP command replies,
which the bounded Model 2A model does not execute. No ROM contents
committed.
