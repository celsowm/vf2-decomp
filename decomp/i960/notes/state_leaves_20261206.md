# State leaf recoveries: 54c3c, 54c44, 43d4c

Evidence: the existing vf2i960 disassembler and original privately supplied
VF2 2.1 ROM, not recomp implementation code.

- 54c3c writes the low byte of r4 to the object at r7 + 0x1ac, then RET.
- 54c44 is the sibling path using r8 instead of r7.
- 43d4c clears the 32-bit field at 0x504074 and byte at 0x50406b, then RET.

The first two are treated as return-ending control blocks, not established
function boundaries. The gameplay meaning of the byte is not established
here. Native admission is limited to ordinary procedure frames and the
two known fighter bases for the store paths. No interpreter or lifted
instruction helper is used in the C implementation.

The local GCC build used VF2_WARNINGS_AS_ERRORS=ON and the user-supplied
ROM directory. The differential executes the original instructions and
compares full live CPU and mutable machine state for all 1280 cases:
1024 store cases (2 entries x 2 bases x 256 bytes) and 256 clear cases.
The 4096-case event ring differential was also rerun. All four CTest
targets passed in 0.43 seconds total:

    ctest --test-dir build -R '^vf2_(state_leaf|event_ring)' --output-on-failure

These are isolated synthetic entry fixtures, not yet live gameplay
witnesses. Native dispatcher admission and static recovery credit remain
pending call-site/entry context checks and live regression. No ROM data
or generated source is included.

## Dispatcher admission

The local ROM confirms these are indirect dispatch-table continuations:
0x54c38 branches through r3 after reading the two object pointers and
command byte; 0x43d44 branches through r8 after reading a command byte.
They are not independent call entry points. The ordinary-frame and object
base guards remain unchanged. The dispatcher reports a dedicated state-leaf
step, counts one block and one procedure return, and does not count a
scheduler task body. The existing 1280 differential fixtures now call the
native dispatcher, assert its counters and report, and test rejection of
invalid fighter pointers without advancing aggregate counters.

Local strict GCC rebuild and targeted CTest run: 4/4 tests passed (0.39 s),
including both state-leaf and 4096-case event-ring differential targets.
These remain controlled entry fixtures, not proof of reachability in a live
match. No additional static recovery credit is claimed; full-suite and
live-match regression remain pending.
