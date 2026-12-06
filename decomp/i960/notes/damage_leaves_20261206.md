# Damage tally and no-voice damage path (2026-12-06)

The original VF2 2.1 maincpu ROM was examined using vf2i960 disasm.
No external implementation was used.

- 0x18ac8: read the byte at the persistent shadow pointer + 0x3001,
  add the quotient of the unsigned damage / 10 to its high nibble,
  add the remainder to the low nibble (independent wrap), and write
  the resulting byte to SRAM and shadow. Admit the observed shadow
  base 0x599000 only. Fifteen instructions including RET.
- 0x18a54: call the tally helper, store damage as a halfword in the
  attacking fighter's +0x1e20, subtract damage from signed halfword
  defender+0x1ac, clamp nonpositive results to zero and set defender
  flags bit 5. Damage 0..40 bypasses the voice lookup and sound calls.
  Retire 24 or 28 instructions including the nested helper, one nested
  call and two returns. Higher damage rejects before state mutation.

Both routines are dispatched natively through the existing state-leaf
category. The damage helper now accounts for nested call counters too.
The category is a historical name, not a claim that the outer routine
is a call-free leaf.

Local strict GCC build with VF2_ROM_DIR set to the private ROM directory:
8/8 targeted CTest tests passed in 1.69 s. New differential fixtures:
2816 tally cases (256 old bytes x 11 amounts, including UINT32_MAX);
902 damage cases (both fighter roles x amounts 0..40 x 11 health values).
All compare full live state plus call/return and maximum frame depth.
The 6528 earlier cases passed again. The first ROM-independent rejection
test failed because the reference machine had a different memory history;
fresh machines fix this fixture issue. No changes to the oracle.
A damage-41 rejection test verifies unchanged machine/CPU state.

    ctest --test-dir build -R '^vf2_(damage_leaf|fighter_state_leaf|state_leaf|event_ring)' --output-on-failure

These are synthetic entry fixtures, not live-match witnesses. No extra
static recovery credit, full-suite pass, or audio-path recovery is claimed.
