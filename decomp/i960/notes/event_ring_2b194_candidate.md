# Isolated event ring helper 0x2b194

The external entry hint was checked against the privately supplied VF2 2.1
program. Existing evidence in game_disp_event_flag10_20260907.md confirms the
semantic role in fa_game_disp. This is a BAL-linked leaf, not a procedure
return: store the low byte of r3 at g13 + 0x5c + r8, advance r8 modulo 16,
and transfer to g14 without changing the procedure counters. The helper does
not update the registry's persistent head byte itself.

The C candidate admits only the measured registry 0x515b00, valid head
0..15, and aligned link. No interpreter or recompiler is called in the
candidate. The isolated test exercises 16 heads x 256 event bytes, including
wrap and truncation of high bits. With ROMs configured it additionally runs
the original four instructions for each case, checks registers, condition
state and ring bytes, and compares full live state for 16 representative
cases. No runtime registration or decomp.dev credit is granted pending the
ROM-backed differential result.

Run: ctest --test-dir build -C Debug -R vf2_event_ring --output-on-failure

The original code is not distributed. Existing higher-level event recoveries
are unchanged.

## Native dispatcher admission

Local GCC build using the user-supplied master archive and supported ROM:
`ctest --test-dir build -R '^vf2_event_ring' --output-on-failure` passed both
unit and ROM differential tests. All 4096 cases now enter through
vf2_native_runtime_step, with four recovered instructions and one block
per success. Invalid head is rejected without aggregate counter changes.
The existing higher-level event recovery is unchanged. No additional static
coverage credit is claimed here because the helper may overlap existing
semantic recovery. Full-suite and live gameplay regressions remain pending.
