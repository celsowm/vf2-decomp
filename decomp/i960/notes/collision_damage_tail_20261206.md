# Collision damage tail 0x23070 (2026-12-06)

The signed halfword at 0x500028 gates the call: CMPibge 0,r14
skips damage when the field is zero or negative. A positive field
swaps g7/g8, copies r11 to g0, calls 0x18a54 and restores the
original roles before RET. The disabled path retires four instructions;
the enabled path retires twelve plus the nested damage routine.
The shared damage preflight checks the swapped pointers, frame capacity,
persistent shadow and voice selection before any mutation.

The controlled fixture tests both roles, 41 amounts, eight nonnegative
health values and five signed gate values (3280 cases), checking CPU
and mutable machine state against the ROM executor. The complete
targeted run on the local source tree passed 8/8 tests in 3.50 s
(14978 differential cases including previous suites).

    ctest --test-dir build -R '^vf2_(damage_leaf|fighter_state_leaf|state_leaf|event_ring)' --output-on-failure

This is a return-ending control block, not proof of complete collision
or live match reachability. No additional static coverage credit is
claimed. High damage through this caller and rejection fixtures are
not yet independently covered. No ROM data committed.
