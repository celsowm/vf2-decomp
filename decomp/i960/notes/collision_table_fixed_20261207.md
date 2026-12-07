# Collision table: fixed table for arguments zero through four (2026-12-07)

Original disassembly at 0x230d4..0x231fc establishes a guarded path with
bit 26 clear and bit 25 set in g8+0x1a4. Arguments 0..4 each select
eight words in the program-ROM table at 0x23d98. The low index bit
combines bit 15 of g7+0x828, bit 6 of the XOR of the fighter flags,
and bit 21 of g8+0x1a4. Bit 3 adds four; a clear bit 15 of the
wrapping relative-position sum adds two. The original configuration
branch contributes variable instruction counts even though the
temporary main-data pointer is not used by the fixed-table return.
The semantic helper preserves that count and final AC equality.

Local strict C17 GCC build linked against the f5fbd27 core:
2560 differential cases passed in 0.647 seconds
(2 roles x 5 arguments x 16 flag combinations x 4 configuration
states x 4 selector halfwords). All 40 fixed-table indices are
exercised by the fixture. Three rejection checks compare complete
live state for unsupported argument, flags, and shadow base.
The test invokes the new helper directly, executes the original
ROM with the existing executor, compares complete live state and
retired instruction count, and checks zero interpreted/lifted
instructions in the candidate.

The published semantic source and test are checked against the local
Git blob hashes. Parent routing and CMake registration are added on
b7e70eb but are not part of the isolated local build. The combined
dispatcher differential and full regression remain pending. The
bit-25-clear paths for arguments 0..4 and the 0x22d8c caller are
not recovered here. No ROM contents or static progress credit added.
