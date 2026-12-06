# Fighter state leaves 0x18b14 and 0x14dac

Independently inspected with the project's decoder and the supported private
VF2 ROM. No external implementation was used.

0x18b14 copies the saved word at fighter+0x1f8 to +0x1c if flag bit 2
is clear. With mode byte +0x840 bit 0 clear it also copies the neighboring
saved words to +0x18 and +0x20. It sets flags 2 and 3 at offset 0 and
bit 4 at +0x1a4. The three paths retire 8, 13 or 17 instructions.
The position interpretation is provisional.

0x14dac compares unsigned halfwords at fighter+0x1aa and +0x800, and
clears +0x19c if the first is greater than or equal to the second.
The two paths retire 4 or 6 instructions. Field meanings are unassigned.

An initial ROM differential found 1024 CPU-state mismatches in 0x18b14:
BBS updates the architectural condition state even when the branch is
not taken. The recovered helper now preserves the last bit test as
EQUAL or NONE and the corresponding AC bits, matching executor_arch.
No oracle changes were needed.

Local GCC strict build and targeted CTest: 6/6 tests passed, 0.69 s.
The new tests exercise both known fighter bases, 256 low flag bytes,
both mode bits (1024 cases), and a cross product of 8 unsigned
boundary values for each comparison operand (128 cases). Each case
compares CPU and mutable machine state against the ROM executor, and
uses the native dispatcher with no interpreted or lifted instructions.
The earlier 5376 event/state cases also passed.

    ctest --test-dir build -R '^vf2_(fighter_state_leaf|state_leaf|event_ring)' --output-on-failure

These are controlled entry fixtures with ordinary procedure frames.
No live-match reachability, full-suite pass or extra static coverage
credit is claimed.
