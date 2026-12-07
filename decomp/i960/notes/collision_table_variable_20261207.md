# Collision table: variable-table continuation for arguments 0..4

Original disassembly of 0x230d4 through 0x23234 establishes that when
bits 25 and 26 are clear, the existing index computation selects a
main-data table entry, followed by the call to 0x23238. For persistent
option bit 6 clear, the outer path retires four more instructions than
the fixed-table equivalent, plus the nested command helper. Reuse the
architectural frame functions, validate the selected ROM address and
reject unordered special-command floats before entering the child.

Admission is restricted to both known fighter bases, arguments 0..4,
selectors 0..29, the known persistent shadow and option bit 6 clear.
The configuration-specific table override and special 0x59 return are
not admitted yet.

The exact 8fc8cc6 source archive and original private ROM were used
for a Release GCC build with VF2_WARNINGS_AS_ERRORS=ON. The three
collision-table CTest targets passed (4.41 seconds), including 9600
new variable-table fixtures (2 roles x 5 arguments x 16 masks x
30 selectors x 2 selector sign bits), 2560 previous fixed-table cases,
1080 argument-five nested cases and 4416 table/adjustment cases.
The expanded fixed/variable suite executes through the native
dispatcher, compares full live state, instruction and procedure counts,
maximum frame depth, and checks no interpreted/lifted instructions.
Five rejection fixtures include the newly excluded option bit and
selector 30. The source, header and test blobs are matched to the
locally tested files before publication. Full project regression,
live-match reachability, and static coverage credit remain pending.
