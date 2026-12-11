# TGP round trip at 0x22fbc (2026-12-11)

Original ROM disassembly of 0x22fbc..0x2306c establishes a straight-line
block (37 retired instructions, no condition-code writer) that ends at
0x23070, the existing collision damage tail leaf, with the caller frame
still live:

- `ld 0x5d8(g8), r4`, then binary32 `r4 = ((r4 - 60) * 0.6 + 60)`,
  `r4 = r9 / r4` (`divr r4, r9, r4` is src2 / src1) and `r4 *= 2`. The
  immediates are `lda 0x42700000`, `0x3f19999a`, `0x40000000`; `r3` keeps
  60.0 and `r13` keeps 2.0.
- Five packets through the coprocessor FIFO `(g11)[g12]`, each a header
  word, its arguments and one `ld` reply (`r15` holds the header):
  `Fn_sqr(r4) -> r4`; `Fn_sinx(r6, r4) -> r5`, stored at `g8+0x5e4`;
  `Fn_cosx(r6, r4) -> r4`; `r12 = -r10` (`subi r10, 0, r12`);
  `Fn_sinx(r12, r4) -> r5`; `Fn_cosx(r12, r4) -> r6`. Headers
  `0x0d001a1a`, `0x12002424`, `0x12802525` match docs/TGP_COMMANDS.md
  (ops 0x1a, 0x24, 0x25 with one, two and two arguments).
- `st r5, 0x5e0(g8)` and `st r6, 0x5e8(g8)`.

## How the coprocessor is handled

The TGP stays an external device. `vf2_collision_tgp` writes every
packet word with `vf2_model2a_write_u32` and reads every reply with
`vf2_model2a_read_u32` at the FIFO address, exactly as the original's
`st`/`ld` do, so whatever answers the copro port (the
`vf2_model2a_set_copro_callbacks` callbacks, or the plain port buffer
when none are set) answers the recovered code and the reference
executor in the same way. No TGP maths is assumed: Fn_sqr, Fn_sinx and
Fn_cosx results are not computed on the CPU side, because their
bit-level behaviour on the MB86234 program is not measured.

Admission (fail closed): `g11 + g12` must be the measured FIFO word
`0x884000`; `g7`/`g8` must be the fighter pair `0x510980`/`0x512980` in
either order; ordinary frame alignment. A non-finite intermediate, a
non-finite `r9` or a zero divisor is refused before any FIFO write,
since the i960 floating-point fault behaviour is unmodelled.

`vf2_collision_tgp` is routed through the native dispatcher as a state
block at entry 0x22fbc, so the record-miss path now runs natively from
0x22f28 through 0x22fbc and the 0x23070 tail to the return.

## Validation

Linux, GCC 13.3, strict `-Werror` Release build, private original ROM
set verified 36/36 by SHA-1. `vf2_collision_tgp_tests` installs the
same scripted coprocessor on the reference and native machines: it
checks packet framing (header arity), logs every pushed word and
answers each complete packet with a reply derived from the packet words
(one mode gives finite floats, the other raw bit patterns including NaN
and infinity). Replies are test data, not a model of the TGP.

- 3,040 direct cases over both fighter orders, both reply modes, twelve
  distances (around the 60.0 pivot, signed zero, subnormal, large),
  eight `r9` factors and eight `r6`/`r10` angle words: identical live
  state, frames, 37 retired instructions and the same 14 FIFO words in
  the same order. 32 grid inputs whose quotient overflows are refused
  with state unchanged.
- 48 cases chained through `vf2_native_runtime_step`: 0x22f28 ->
  0x22fbc -> 0x23070 -> return, compared against the reference stepping
  to the return.
- 7 further rejections (NaN/infinite distance, overflowing quotient,
  wrong FIFO index, non-fighter roles) leave state unchanged and push
  nothing to the FIFO.
- Negative controls: swapping the second Fn_sinx arguments, storing r6
  at 0x5e0, adding instead of multiplying by 2.0, and leaving the wrong
  header in r15 each fail.

Full-suite comparison against master d4bdf10 on this Linux tree: the
same set of tests fails before and after, all for reasons outside this
slice (missing local `out/*.vf2snap` fixtures, which are never
committed, and `vf2_m68k_*` probes). No live-match reachability or
static coverage claim.
