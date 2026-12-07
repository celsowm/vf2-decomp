# Collision command adjustment at 0x23238 (2026-12-07)

The original program ROM disassembly establishes a command adjustment
helper. Commands other than 0x2ce are returned unchanged with the unsigned
comparison of 0x2ce and the incoming command preserved in AC. For 0x2ce,
read the float bits at the second fighter +0x1f8. If the value exceeds the
binary32 threshold 0x3f666666, retain 0x2ce. Otherwise if it exceeds
0x3f19999a, return 0xa7; otherwise return 0x2cf. Exact equality follows
the non-greater path. The semantic C uses ordered binary32 encodings
rather than invoking interpreter instructions. NaNs reject before
mutation; their real hardware behavior is not established.

The native dispatcher admits the helper as a state leaf. The four paths
retire 3, 7, 11 or 12 instructions including RET. The fixture compares
full live state, instruction counts and return accounting for 1344 new
cases (two fighter bases, six commands, fourteen float encodings,
eight initial AC low-bit patterns). Includes signed zero, subnormals,
infinities, and neighboring encodings at both thresholds. The NaN
rejection fixture verifies unchanged CPU and machine state.

Local Release GCC build with VF2_WARNINGS_AS_ERRORS=ON and the original
private ROM: vf2_collision_table_differential passed 4416 cases in
1.14 s (3072 prior and 1344 new). The local baseline is partially
synchronized, not the full remote tree; the modified semantic source
and test blobs are matched to the tested files before publication.
The parent 0x230d4 call path is not yet admitted. No live-match proof,
full-suite regression, or new static coverage credit is claimed.
