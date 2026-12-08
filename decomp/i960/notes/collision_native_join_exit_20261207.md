# Native collision join and counter exit

At 0x22e24, bit 22 of g7+0x1a4 set, bit 4 of g8+0x1a4
clear and bit 11 set select the back edge to 0x22d8c.
Five instructions precede the existing argument-five tail.
Stage local registers before invoking that guarded tail. Other
edges still reject before mutation. At 0x230a0 the early exit
decrements g7+0x1234 modulo 2^32 and returns, four instructions
including RET. Both paths already have precedent in hybrid.c;
this change makes the independent native dispatcher boundaries
available with exact architectural frame and instruction accounting.

The private ROM disassembler also shows 0x22d70 is the extension
word of the load at 0x22d6c, not a missing opcode. The branch at
0x22d88 leads to the floating-point and coprocessor tail 0x22fbc.
The argument-four path from 0x22e24 and that tail remain open
for independent native entry recovery.

Strict local CMake build, VF2_WARNINGS_AS_ERRORS=ON, original ROM:
ctest --test-dir build -R '^vf2_(damage_leaf|collision_table)' --output-on-failure
passed 5/5 in 13.10 seconds. Damage differential reports 20934
cases, including 720 new join cases and 128 counter-exit cases.
Five additional rejection checks compare live state and counters.
The three table targets retain 29176 cases. Total 50110 differential
cases across four ROM-backed targets; non-ROM damage unit also
passed. The four changed blobs are verified against tested files.
The local archive is incrementally updated, not a fresh checkout.
No full regression, live-match proof, new static coverage credit
or ROM data is included.
