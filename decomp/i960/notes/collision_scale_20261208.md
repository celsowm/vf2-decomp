# Record hit/miss scaling continuations (2026-12-08)

The original ROM disassembly establishes that 0x22e98 reads a
little-endian unsigned halfword and a binary32 factor from the
type-17 record, multiplies r9 by the factor, and branches to
0x22fbc after 17 instructions. At 0x22edc, bit 4 of g8+0x1a4
and equality of r8 to 3 select one of four signed halfwords and
binary32 factors in the 32-byte table record at r7. The miss
continuation reaches 0x22f28 after six or seven instructions.
Both paths retain the active frame. The miss compare preserves
the unsigned condition code. The hit retains incoming AC.
Nonfinite operands, invalid records and unmeasured RAM bases
are rejected before changing CPU state. Binary32 host arithmetic
matches the existing executor for the tested values.

Local strict GCC 14.2 C17 build of the uploaded 8fc8cc6 archive
with the original private ROM, and separate strict compilation
of the new helper and test linked to that core, passed:
896 differential cases (96 hits, 800 misses) and three unchanged
rejections in 0.357 seconds. The test discovers actual type-17
records using the original executor and covers both fighter bases,
four miss slots, boundary halfwords, signed zero, subnormals and
finite float extremes. Full live-state comparison and instruction
counts, with zero interpreted/lifted candidate instructions.

New source, header and test hashes are checked against the local
files. The dispatcher and CMake changes target 34c4933, whose CI
and decomp.dev were successful. Those integration edits and full
current-head regression have not been tested locally. The downstream
0x22f28 and 0x22fbc blocks remain open. No ROM contents, static
coverage credit or live-match reachability claim.
