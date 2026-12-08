# Collision caller at 0x22d8c: guarded bit-22 path

The original program disassembly confirms a seven-instruction prefix:
read g7+0x1a4, test bit 22, pass argument five to 0x230d4, add
0x0c010000 to its return value and store at g8+0x198. With bit 22
set, the path continues at 0x22dac into the already recovered
scaled halfword and damage tail. The bit-clear branch at 0x22e24
remains unadmitted.

The implementation admits both known fighter roles and preflights
the damage continuation before staging the read-only table helper
on a CPU copy. Ordinary procedure frames and instruction accounting
are preserved. An unsupported child must not commit staged registers
or frames. The prefix is now dispatched as a semantic state leaf.

Local strict Release CMake build with the private original ROM and
VF2_WARNINGS_AS_ERRORS=ON succeeded. CTest filter
'^vf2_(damage_leaf|collision_table)' passed 5/5 in 12.47 seconds.
The new fixture adds 720 cases (two roles, three child table paths,
two variants, two mode values, three gates, five damage values,
two health values) through the native dispatcher. It compares full
live state, retired instructions, procedure calls/returns, maximum
frame depth and absence of interpreter/lifted execution. Three
rejections verify unchanged state. Damage differential total 20,086;
collision table differential total 29,176. The non-ROM damage unit
test also passed. All four changed source/test blobs are verified
against the local tested files before publication.

The local archive was advanced incrementally from 8fc8cc6; no claim
of a full fresh checkout, complete project regression, live-match
reachability or static coverage credit. The other collision branch
and upstream caller remain open. No ROM or extracted artifacts added.
