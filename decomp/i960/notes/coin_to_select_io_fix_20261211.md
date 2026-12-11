# From attract to character select with the IO fix, and the TGP wall

Date: 2026-12-11. Evidence only, reproducible from the ROM with the opt-in
`io_control[0x1c] = 0xff` fix (`attract_phase_50002a_divergence.md`). The
default Model 2A model is unchanged, so the recovered boot corridor and its
pinned counts still validate as before.

## Tooling added

- `vf2i960 boot-trace <roms> <frames> [read-cap] [apply-io-fix] [out.vf2snap]`
  now writes the final interpreter state when a sixth argument is given.
- `vf2i960 coverage <roms> <in.vf2snap> <frames> <out.json> [frame:mask,...]
  [out.vf2snap]` writes the final state too, prints the final ip and the
  phase byte `0x50002a`, and names the frame and ip when it stops.

Together they chain scripted sessions without the native runtime, so a
session that the native corridor cannot reach yet can still be measured.

## Measured session (pure interpreter)

Input masks are `VF2_PLATFORM_BUTTON_*`: COIN `0x100`, START `0x80`,
PUNCH `0x10`. Credits live at `[0x0050016c] + 0x3380` (`0x0059c380` here),
mirrored to backup SRAM `0x01d03380` by the coin handler at `0x1b4c`.

```sh
vf2i960 boot-trace roms/vf2 1100 0 1 boot-fix-1100.vf2snap
vf2i960 coverage roms/vf2 boot-fix-1100.vf2snap 300 a.json "5:256,25:0" s-coin.vf2snap
vf2i960 coverage roms/vf2 s-coin.vf2snap 60 b.json "5:256,25:0" s-coin2.vf2snap
vf2i960 coverage roms/vf2 s-coin2.vf2snap 900 c.json "5:128,25:0" s-sel.vf2snap
vf2i960 coverage roms/vf2 s-sel.vf2snap 600 d.json "5:16,15:0" s-pick.vf2snap
```

| step | result |
| --- | --- |
| boot 1100 frames, fix on | `0x50002a = 0x03`, `0x5000a6 = 0` (MAME's attract state) |
| first coin | credit byte `0 -> 1`, new code `0x1b4c..0x1cb8`, `0x2c034`, `0x2c434` |
| second coin, START | credits `2 -> 0`, `0x50002a = 0x07`, 1,708 code words never run in attract |
| PUNCH on character select | stops at frame 184, ip `0x1f5a4` |

Without the fix the coin input changes only the two input-latch bytes:
the attract never polls the coin handler.

## The stop at 0x1f5a4 is the TGP

```
1f560  lda  0x17002e2e, r15        ; header for op 0x2e Fn_get_3d_len
1f568..1f580  st x, y, z -> (g11)[g12]   ; 0x884000
1f584  ld   (g11)[g12], r4         ; reply
1f588  addr g3, r4, r4             ; g3 = reply of the previous Fn_get_3d_len
1f59c  mulr r12, r13, r12          ; 0x44fa0000 = 2000.0
1f5a0  mulr r4, r12, r4
1f5a4  cvtri r4, r4                ; reply is not a number: fail closed
```

The reference model has the TGP command table (names, argument and reply
counts, `docs/TGP_COMMANDS.md`) but no function behind the replies, so the
reply word is whatever the FIFO holds and `cvtri` rejects it. Character
select is the first place the game needs a real TGP answer; the same kind of
stop (`cvtri` at `0x2704c`) blocks rebuilding the player fixtures from the
ROM. Every later state (the match, physics, AI) sits behind it.

Next: a TGP function model in the reference machine, opcode by opcode,
failing closed on any opcode without one.
