# Scaled collision preparation at 0x22dac (2026-12-06)

The original VF2 ROM was inspected with vf2i960 disasm after rebuilding
the exact f5fbd27 archive. The block computes a wrapping unsigned value
2 * ((r11 >> 1) - 7), doubles it if bit 20 of 0x500068 is set, and stores
the low halfword at g8+0x5de. It then branches to 0x23070. Field meaning
is not established. The prefix retires eight or nine instructions.
The existing signed global gate and damage continuation are reused,
with shared preflight before the halfword write. The two known fighter
bases are admitted; missing data, foreign fighter type, nonzero voice
command, and unsupported damage must not mutate CPU or machine state.

The strict GCC Release build with the private original ROM passed all
eight targeted CTest tests (6.15 seconds). 10,916 additional successful
differential fixtures: 6,560 prefix cases (both roles, 41 amounts,
eight health values, five gate values, two mode bits), and 4,356
high-damage cases through the existing tail and the new prefix
(both roles, eleven fighter types, six high amounts, eleven signed
health values, one tail and two prefix variants).
The combined four suites now exercise 25,894 successful differential
cases, including the previous 14,978. Rejection checks compare full
live state and ensure counters are not advanced. The neighboring
halfword is also checked. No oracle changes.

    ctest --test-dir build -R '^vf2_(damage_leaf|fighter_state_leaf|state_leaf|event_ring)' --output-on-failure

The earlier 0x22d70 decoder failure remains unresolved. The preceding
call at 0x22d98 and other incoming paths remain outside this recovery.
These controlled fixtures do not establish live-match reachability.
No ROM data, static progress credit or full-suite claim is included.
