# Argument-four collision prefix (0x22e38 to 0x22e90)

The original program disassembly and the hybrid precedent establish a
prefix that calls 0x230d4 with argument four, optionally overrides the
command to 0x2ce on bit 4 of the second fighter's flags, calls 0x23238,
writes the packed command to +0x198 and the scaled halfword to +0x5de,
sets bit 1 at +0x700, and loads g1 with 17. Stop before the call at
0x22e90 to 0x1ab34. The external frame remains live. The final bit-20
test sets AC to equality or none; the first differential exposed this
and the candidate was corrected without changing the oracle.

The outer prefix retires 19 instructions plus one per optional bit-4
and bit-20 instruction and the two children (including any nested
adjustment). Stage the read-only children before committing fighter
writes; unsupported child paths must leave live state unchanged.
A distinct state-block report kind distinguishes this continuation
from ordinary RET leaves.

Local strict CMake build (GCC 14.2, VF2_WARNINGS_AS_ERRORS=ON), private
original ROM: all five targeted tests passed in 12.99 seconds.
720 new dispatcher differential cases cover both roles, three table
paths, two bit-4 values, three float values, two mode bits, five
amounts including UINT32_MAX, and two selector/flag variants. Two
rejection cases cover an invalid table selector and a NaN in the
second child. The fixture compares full live state, instruction and
procedure counts, maximum frame depth, the live outer frame and
zero interpreted/lifted instructions. Damage differential 21654,
collision table differentials 29176, aggregate 50830. Non-ROM
damage unit also passed.

The local archive was advanced incrementally. Seven changed blobs
must match the locally compiled/tested files before publication.
The 0x22e24 alternative routing, 0x1ab34 and the subsequent
continuation are still unadmitted at this independent boundary.
No complete project regression, live-match proof, ROM data or
static recovery credit is claimed.
