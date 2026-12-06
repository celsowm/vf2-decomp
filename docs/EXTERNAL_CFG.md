# External CFG scouting

Use the existing i960 decoder to export local control-flow metadata, then
build candidate instruction graphs from the pinned map. No instruction words
or generated source are exported by decode-flow. Keep both outputs local:

    build/vf2i960 decode-flow /path/to/vf2 build/flow.csv
    python3 tools/python/external_cfg.py --flow build/flow.csv --output build/external-cfg.json

On MSVC use build/Debug/vf2i960.exe. First run vf2rom verify against the
supported ROM manifest. The decoder examines each aligned address, including
possible data; a successful decode is not proof that it is executed.

The graph follows direct branches and fallthrough, records calls without
walking into callees, and stops at other known entry hints. Indirect branch
targets from the map are explicitly unproven. Calls to thunks and indirect
calls stop rather than guessing return addresses. Shared instruction ownership,
overlapping long instructions, undecodable destinations and exhausted node
budgets are reported, not silently resolved. Node lists are noncontiguous
instruction addresses, not definitive function extents or basic-block
partitions. This is a scouting stage before strict CFG validation, not a
replacement for the in-repo analyzer or differential executor.

No catalog or recovery metric is modified. Validate candidates against
independent traces before admitting semantic C17. Synthetic tests run under
CTest; a real-ROM census is a separate acceptance step.
