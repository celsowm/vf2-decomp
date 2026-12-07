# Collision table helper 0x230d4: bit 26 set

Partial semantic C17 recovery. For the two known fighter bases, when
the second fighter's +0x1a4 bit 26 is set, the helper computes the sum
of signed halfwords first+0x82a and first+0x26 minus second+0x5b4 plus
0x4000. Bit 15 of the sum and of second+0x142 choose the original ROM
table entry. The returned word is placed in g0; the final condition
codes and 16/17/18 retired instructions are preserved.

The ROM-backed CTest target compares full live state against the original
executor for both roles, two modes and 8^3 boundary-value combinations
(2048 cases). Local strict GCC build and this target passed in 0.56 s.
The local tree was based on f5fbd27; the isolated addition is ported
onto f14c7b8 without modifying its existing recovery. Remote CI and the
combined regression remain pending.

The bit-26-clear path is deliberately rejected. No dispatcher admission,
caller integration, live gameplay proof or static coverage credit is
claimed. No original ROM data is committed.
