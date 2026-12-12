# TGP recovery

Virtua Fighter 2 Version 2.1 runs on Model 2A and uploads program words to the
TGP. This subtree will track:

- uploaded microcode;
- FIFO command formats;
- data-memory banks;
- matrix, lighting, clipping and geometry operations;
- C replacements validated against traces.

No TGP microcode is shipped in this repository.

## Recovered hardware boundary

`vf2_tgp` models the evidence-backed host boundary without embedding the
uploaded TGP microcode interpreter. The current boundary includes:

- the eight-word host-to-TGP and TGP-to-host FIFOs;
- the 0x1000-word uploaded-program window;
- the 0x400000 bank into Model 2 buffer RAM and the 0x800000 bank into
  copro data;
- the masked polygon-ROM word window used by object-data commands;
- the table-backed sin/cos, atan, inverse and inverse-square-root services;

- the function-port packet tag formed from the host word offset;
- the TGP FIFO command table (`commands.csv`, `docs/TGP_COMMANDS.md`): the
  `Fn_*` name, argument count and reply count of each opcode, measured on the
  game's own uploaded program and matched to Sega's PS2 port; and
- a bounded geometry-stream framing scanner for documented command classes,
  including object/direct/polygon data counts and end markers.
- a stateful software geometry executor for direct data, polygon-ROM/RAM object
  data, matrix/translation/focus state, link reuse and depth-tested triangle
  submission.

The lookup-table implementation uses the local 0x40000-byte TGP table region
and little-endian 32-bit entries. The scalar transformations are independently
implemented from the documented Model 2 I/O behavior; no MAME source is copied.

The polygon FIFO packet decoder, lighting/clipping fidelity and TGP microcode
execution remain unrecovered. A deterministic software reference path now
covers column-major matrix projection, viewport mapping, clipped triangle
submission and front-to-back depth testing through `vf2_platform`; it is
deliberately separate from the unknown hardware packet decoder. The bounded
scanner and executor cover the known geometry-stream command framing and
reject unsupported DSP/debug commands. The adjacent Model 2 geometry-ring
compatibility API is available as
`vf2_geometry`; it covers only the observed packed command and four-entry
frame-commit boundary. Unsupported DSP/debug commands are rejected rather than
assigned guessed lengths.

`vf2_game_attach_graphics` and the paired frame APIs provide the game-facing
software lifecycle. They intentionally stop at geometry submission; the
unrecovered match and fighter state machines are not synthesized here.

### Native fighter collision subcommands

`vf2_tgp_collision_pose` covers `0x38` (select a 30-point fighter table),
`0x39` (transform an affine pose point and retain its previous position),
`0x3e` (express both world-space histories in the fighters' horizontal
collision frame) and `0x3a` (generate candidate masks for pairs of swept
spheres). It also covers `0x3b` (actual sphere contacts, using static or
swept distance as selected by the input masks, and the separation replies).
Point transforms use the current 3×4 matrix supplied by the caller.
Relative transforms use the game's lookup table and the observed binary32
operation ordering. Candidate masks represent inclusive overlap on all three
axes after quantization to 64 bins, not confirmed hits.

The portable affine core recovers the matrix stack, unit banks, local point
transforms, root and two-bone limb poses, global matrix transfers, motion
ring, and the scalar operations feeding this pose path. The ROM-backed
stage-two test compares affine state, transformed pose histories, relative
coordinates, candidate and contact masks, and FIFO replies against the
separate reference device. All 1,680 validated collision points use the
native current matrix. Float comparisons preserve bits for finite numbers
and treat different IEEE NaN payloads as equivalent in diagnostic state.

A separate lane drives the portable `vf2_tgp_fighter_device` FIFO for all
28 fight frames from the same mid-match checkpoint; after that initial
state import it never uses the TGP microcode reference. The original
opponent loses 45 health in both lanes. This does not make Stage 2 a
standalone playable mode yet: the frame test drives the diagnostic i960
executors, not the normal portable game loop, and the command coverage is
bounded by the measured fight paths. The native FIFO fails closed on an
unsupported command.

Set `VF2_STAGE_TWO_FULL_ROUND=1` when running
`vf2_native_select_lockstep_differential` to include the longer fixture.
It starts from the original active-round positions, keeps the CPU
opponent enabled, and compares the hardware lanes through the round
result (1,152 frames in the measured run). Both lanes still use the
diagnostic i960 interpreter for their main-CPU side.
