# Record-call continuation at 0x22e90 (2026-12-08)

Original ROM disassembly establishes CALL 0x1ab34 at 0x22e90,
followed by cmpobe 0,g0 at 0x22e94. A zero result branches to
0x22edc with equality in AC; a nonzero pointer reaches 0x22e98
with unsigned-less in AC. The two caller instructions are counted
in addition to the already recovered child. The outer frame remains
live. Restrict g1 to the type-17 argument established by the preceding
prefix. Stage the read-only child on a CPU copy, so rejected record
chains leave state unchanged. Neither hit nor miss continuation
beyond these boundaries is admitted by this change.

Local source archive 8fc8cc6 was built with GCC 14.2 and
VF2_WARNINGS_AS_ERRORS=ON. Direct C17 compilation of the new helper
and permanent test with the same strict compiler flags, linked against
that core and the record walker from 8aa4b4d, passed against the private
ROM. Exhaustive masked command indices with two high-bit variants:
16384 inputs, 2904 successful differential cases (24 hits, 2880 misses)
and 13480 unchanged unsupported rejections. Full live-state, frame
depth, procedure count and instruction count comparison; no interpreter
or lifted execution in the candidate. The direct test ran twice, the
first timed run took 4.132 seconds.

The helper and test blobs must match the locally compiled files before
publication. CMake registration and native dispatcher routing are
applied to current master but not yet tested in the local older tree.
Direct git access failed DNS resolution. Full current-head build,
dispatcher differential, live-match reachability and static recovery
credit remain separate gates. No ROM data committed.
