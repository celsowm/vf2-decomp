# External address hints: VF2 Recomp

This is an analysis-only input to the non-matching C17 decompilation. It does
not import SLJIT, generated game code, MAME code, cheats, ROM bytes, or runtime
dependencies. The original ROM and strict differential executor remain the
acceptance authority. No external hint grants recovery credit or proves a
function boundary, semantic name, reachability, or completeness.

## Provenance

- Source: [mr-finster/vf2-recomp, pinned map](https://github.com/mr-finster/vf2-recomp/blob/6b13467c73d30cae704ee2ce9c153d75bd971f99/src/rec/vf2_map.cpp)
- Commit: `6b13467c73d30cae704ee2ce9c153d75bd971f99`
- Source Git blob: `0038aa359956169624171783be7e78256a20aad8`
- The local snapshot retains only entry, edge and thunk address records.
- Copyright (c) 2026 mr-finster. MIT notice in
  `decomp/i960/external/LICENSE.vf2-recomp.txt`. External origin is explicitly
  disclosed; do not claim these hints were independently discovered.

## Run

```sh
python3 tools/python/import_external_map.py
python3 tools/python/import_external_map.py --output build/external-map.json
python3 tools/python/test_external_map.py
```

The importer validates syntax and alignment within the 512 KiB i960 program
payload, deduplicates records, cross-references exact addresses in
`functions.csv`, `original_symbols.csv`, `symbols.csv`, and
`known_entries.csv`, and emits deterministic JSON with the input SHA-256.
It never rewrites these catalogs or dispatches any guest code. The default
report is a summary; detailed output is local only.

## Baseline (master 0e8c3d00)

881 entry hints, 547 distinct indirect edges (68 source PCs), 21 thunks.
74 entry addresses overlap functions.csv; 238 overlap original_symbols.csv;
38 overlap symbols.csv; 3 overlap known_entries.csv. 599 are outside all four
catalogs by exact address. These counts are overlapping sets, not additive;
absence is not proof that another analysis tool has never seen the address.

## Next admission gate

1. Validate the supplied ROM against the manifest, and disassemble the hinted
   entry and its predecessors using vf2i960. Validate indirect targets against
   independent reference traces and preserve thunk return semantics.
2. Construct a CFG with noncontiguous blocks and distinguish call targets,
   jump targets, data and shared tails. Never infer an extent merely from the
   next entry address.
3. Record evidence, compare symbols, and identify candidate argument and
   memory effects. Recover portable semantic C independently; no generated
   recompilation or third-party patches in src/recovered.
4. Require the existing strict differential contract before promotion; only
   explicit proven extents may count in decomp.dev.

No claims of ROM-backed function recovery are made by this import.
