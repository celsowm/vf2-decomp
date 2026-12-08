# Independent native record lookup at 0x1ab34 (2026-12-08)

The existing hybrid walker provides a semantic precedent. Original ROM
disassembly confirms the index mask 0x1fff, table at 0x0200d34c,
eight-byte header skip, type comparison against the full g1 register,
terminators 0 and 8, and byte-sized strides from 0x1b7f6.
The matching type is checked before the terminators. The final
comparison leaves equality in AC on every admitted return.
A bounded read-only walk rejects invalid primary main-data pointers,
zero strides and chains exceeding 32 records before committing CPU state.
Ordinary procedure return and instruction accounting are retained.

GCC 14.2 Release strict C17 build and ROM-backed
vf2_collision_record_walk_differential passed in 2.52 seconds.
The fixture examines all 8192 masked command indices for type 17
and samples eight other type arguments on stride 31, including
full-width arguments 0x103 and 0xffffffff. It observed 1836 admitted
cases (68 hits and 1768 misses), each compared against original
vf2_i960_step, plus 8476 rejected inputs with unchanged live state.
Rejections are not counted as semantic differential successes.
The local dispatcher and CMake integration were tested on the
8fc8cc6 archive. The new source, header and test are verified by
Git blob hashes; the equivalent small integration edits are applied
to current master df810e0. Full current-head build, regression,
the call boundary at 0x22e90 and live match reachability remain open.
No ROM data or static coverage credit is added.
