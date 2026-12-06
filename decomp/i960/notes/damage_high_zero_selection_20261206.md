# High damage, zero voice selection (2026-12-06)

The private original main-data ROM was reconstructed by the existing
audio_command_matrix.py tooling. The damage path at 0x18a88 selects
row 14 of the pointer table at 0x0201e44c. All eleven in-bounds
fighter-type columns in that row are zero on the supported ROM.
Therefore 0x18a9c branches directly to RET; the sound-call path is
not reached for these columns. This is not evidence that all other
damage or combat audio producers are silent.

The dispatcher now admits amounts through UINT16_MAX for this
zero-selection path, checks the real attached main-data table before
mutation, and preserves the final equality condition and five
additional instructions. Missing data, invalid column, nonzero
selection or out-of-range amount does not enter the new path.
Nonzero voice selection remains unrecovered in this context;
existing audio queue implementations are unchanged.

Strict GCC local build, 8/8 targeted tests passed in 2.13 s.
1452 new ROM-backed cases (2 fighter roles x 11 types x 6 high
amounts x 11 signed health values). Combined with 10246 previous
cases: 11698 differential cases across the four targeted suites.
Full live CPU and mutable machine state compared. Rejection fixtures
include missing main data, invalid type, a synthetic nonzero cell in
the temporary in-memory ROM image (restored after the test), and
amount 65536. No ROM images or data extracted from them committed.

    ctest --test-dir build -R '^vf2_(damage_leaf|fighter_state_leaf|state_leaf|event_ring)' --output-on-failure

No live-match reachability, full suite, audio delivery or additional
static recovery credit is claimed.
