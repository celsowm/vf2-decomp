# Collision table: persistent configuration and early return

The private program ROM disassembly at 0x23168..0x2318c establishes
the override to the program-ROM table at 0x23e48 when persistent
option bit 6 is set, the global at 0x500828 equals g13, selector
byte equals 4, and g8+0x6da is nonzero. At 0x23210..0x23234,
the same option bit, marker byte g7+0x85f equal to 1, argument 2,
and relative index below 2 cause an early 0x59 return instead of
the nested adjustment. Preserve the final unsigned comparison
and exact instruction/frame counts. Otherwise use the selected
table and the existing adjustment helper.

Validated locally with the private ROM and the integrated source
tree (the two input blob hashes match eb63f5c). CMake strict build
and all three collision-table CTest targets passed in 7.05 seconds.
The expanded fixture reports 23,680 cases, including 11,520 new
option-bit-set cases and 192 early returns. It covers both roles,
five arguments, sixteen masks, three option-bit-set configurations,
three markers and eight selector halfwords for the new cases.
The aggregate across the three targets is 29,176 successful cases.
The rejection cases retain full live-state comparison; invalid
selectors 30 and 255 remain outside admission. NaNs, unknown
fighter bases/shadow, and unvalidated argument ranges remain
excluded. No static coverage increase or live-match claim.
Full-project regression and remote CI remain separate gates.
