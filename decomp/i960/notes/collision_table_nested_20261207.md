# Collision table: argument five, nested adjustment

Disassembly of the private VF2 ROM confirms the bit-26-clear,
bit-25-clear, g0=5 path at 0x230d4. Bit 11 chooses index 40 or 42;
the selector byte at g7+0x828 selects a main-data table pointer.
The persistent options byte at shadow+0x3351 bit 6 can add two
or three instructions, but the g0=5 argument rules out the special
0x59 return. The original call at 0x23230 invokes 0x23238 with the
selected command. The C implementation reuses the recovered command
adjustment and architectural frame helpers. The outer routine retires
16, 18, 19, 20 or 21 instructions plus the child (depending on the
options and bit 11). Admission restricts selectors to 0..29, both
fighter bases, and the known shadow base. Foreign indices, pointers
and NaNs on the special command path reject before mutation.

Local GCC 14.2 strict build of the new source and test linked against
the f5fbd27 core, with the existing 837ee76 adjustment helper copied
verbatim, executed 1080 ROM-backed cases (2 roles x 30 selectors x
2 bit-11 settings x 3 option bytes x 3 marker bytes), plus two
fail-closed tests. All passed, elapsed 0.302 s. The test calls the
new helper directly, compares live CPU/machine state, instruction
counts, procedure call/return counts and maximum frame depth, and
checks zero interpreted/lifted instructions. The selected original
ROM cells do not produce 0x2ce, so the special command continuation
is not newly validated by this fixture.

The new source and test blobs are verified against the local files.
The parent routing and CMake registration are published on 837ee76
but have not been built together locally. Remote CI, the dispatcher
integration differential, other arguments, live-match reachability,
and full regression remain pending. No ROM data or static recovery
credit is included.
