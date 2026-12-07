# Collision table helper: argument 5, bit 25 set, bit 26 clear

The original instructions at 0x2312c..0x231fc select index 40 or 42
depending on bit 11 of g8+0x1a4, after the indexed main-data read.
With g0=5 and bit 25 set, the return value comes from the original
program ROM table at 0x23d98. The final bit test leaves equality in
AC; the two paths retire 12 or 14 instructions. No nested call.
The implementation reads the ROM, not a hardcoded return value.

Local strict GCC build and CTest vf2_collision_table_differential passed:
3072 cases, including 1024 new cases (both roles, both bit-11 values,
all 256 selector bytes), and the previous 2048 cases. Full live-state
comparison and dispatcher accounting, zero interpreted/lifted instructions
in the new cases. CTest time 0.83 s.

The local source tree is not a full synchronized checkout of this
remote head. The two modified C files' base blobs and resulting blobs
were checked against the remote tree. Full combined regression and CI
remain pending. Other bit-26-clear paths, including the nested call
at 0x23230, are still rejected. No live-match or static coverage claim.
