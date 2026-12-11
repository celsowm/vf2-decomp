# TGP device: reset to fight on the reference interpreter (2026-12-11)

## What changed

`tools/vf2i960/tgp_lle.c` is a tool-only reference device for the Model 2A
coprocessor, a Fujitsu MB86234 (TGP). It runs the program that the i960
uploads at boot (`0x0e60..0x0e9c`, 3,802 words from ROM `0x3e90..0x79f8`)
behind the copro FIFO (`0x00884000` window) and the function port
(`0x00880000` window).

- Instruction set, data RAM (`0x000-0x0ff`, `0x200-0x3ff`), register file
  (1 = input FIFO, 2 = output FIFO, 3 = bank), the sincos/atan/inv/isqrt
  table ports and the buffer-RAM bank follow MAME's `mb86233` core and
  `model2` driver (BSD-3-Clause; reference copies in `third_party/`).
- The program and the `copro_tgp_tables` region come from the user's ROM
  set at run time. Nothing derived from them is committed.
- It is linked only into `vf2i960`, like the i960 interpreter. It is not
  part of the portable runtime and is not recovered code.
- Opt-in: `VF2_TGP_LLE=1` for `boot-trace` and `coverage`.
  `VF2_TGP_TRACE=1` logs every FIFO word. The device state travels beside a
  snapshot as `<snapshot>.tgp`; `coverage` refuses a snapshot without one.

## Why not a function-level model

A first attempt modelled the TGP functions by name (add, div, sqrt, the
matrix stack). It failed early: from reset the game calls about 50
functions, many game-specific (`osage`, `kage_leave_*`, `coli_*`,
`calc_unit_*`), and one more `pop_matrix` than `push_matrix` after
`st_glb_mat`. Guessing those would put invented geometry into the oracle.
Running the game's own TGP program avoids that.

## Measured session (pure interpreter, IO fix on, TGP device on)

```text
VF2_TGP_LLE=1 vf2i960 boot-trace roms/vf2 1100 0 1 boot.vf2snap
VF2_TGP_LLE=1 vf2i960 coverage roms/vf2 boot.vf2snap 300 a.json "5:256,25:0" s-coin.vf2snap
VF2_TGP_LLE=1 vf2i960 coverage roms/vf2 s-coin.vf2snap 60 b.json "5:256,25:0" s-coin2.vf2snap
VF2_TGP_LLE=1 vf2i960 coverage roms/vf2 s-coin2.vf2snap 900 c.json "5:128,25:0" s-sel.vf2snap
VF2_TGP_LLE=1 vf2i960 coverage roms/vf2 s-sel.vf2snap 600 d.json "5:16,15:0" s-pick.vf2snap
VF2_TGP_LLE=1 vf2i960 coverage roms/vf2 s-pick.vf2snap 1800 e.json "<punch/kick/move script>" s-fight.vf2snap
```

| Step | Result |
| --- | --- |
| boot 1100 frames | `0x50002a=0x03`, `0x5000a6=0`, 1 TGP boot, 0 unimplemented TGP instructions |
| two coins, START | `0x50002a=0x07` (select) |
| PUNCH on select | `0x50002a=0x09` (fight); 15,851 distinct code words |
| 1,800 fight frames with inputs | still `0x09`; 12,245 distinct words; 0 unimplemented TGP instructions |
| union of the coin-to-fight sessions | 19,456 distinct i960 code words |

The earlier stop (no TGP reply for `Fn_get_3d_len` at `0x1f5a4` after the
pick) is gone: the device answers every function the game calls.

## Open

- The output FIFO ends a long run with more words written than the i960
  read (e.g. 93,527 written, 91,962 reads after 1,100 boot frames). The
  model's FIFO-status register (`0x00980004`) still always reports empty;
  check whether the game polls it and drops replies.
- FIFO depth (8 words on hardware) and TGP timing are not modelled; the
  device runs until it waits for input.
- Interrupts on the TGP (rf0 update, vector `0x004`) are not modelled, as in
  MAME.
- The default Model 2A model and the native boot bridges are unchanged; the
  IO fix and the TGP device stay opt-in.

## Test

`vf2_tgp_device_boot` (ROM-backed): 700 boot frames with `VF2_TGP_LLE=1`
reach `0x50002a=0x03` with 3,802 program words, one TGP boot and 0
unimplemented TGP instructions.
