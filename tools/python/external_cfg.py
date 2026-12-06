#!/usr/bin/env python3
"""Build conservative candidate CFGs from the local decoder and external hints."""
import argparse
from collections import defaultdict
import csv
import json
from pathlib import Path

from import_external_map import DEFAULT_MAP, PROGRAM_BYTES, parse_map, address


def load_flow(path):
    result = {}
    with path.open(newline="", encoding="utf-8") as f:
        for row in csv.DictReader(f):
            pc = int(row["pc"], 0)
            size = int(row["size"])
            flow = row["flow"].lower()
            if (pc % 4 or pc < 0 or pc + size > PROGRAM_BYTES or size not in (4, 8)
                    or flow not in ("none", "branch", "call", "return", "fault")
                    or row["fallthrough"] not in ("0", "1")
                    or row["indirect"] not in ("0", "1") or pc in result):
                raise ValueError(f"invalid decoder row at {pc:#x}")
            result[pc] = (size, flow, row["fallthrough"] == "1",
                          row["indirect"] == "1",
                          int(row["target"], 0) if row["target"] else None)
    if not result:
        raise ValueError("empty decoder output")
    return result


def analyze(entries, hints, thunks, decoded, max_nodes=4096):
    indirect = defaultdict(set)
    for src, dst in hints:
        indirect[src].add(dst)
    functions = []
    owners = defaultdict(set)
    for entry in sorted(entries):
        pending = [entry]
        visited = set()
        edges = set()
        boundaries = set()
        while pending:
            pc = pending.pop()
            if pc in visited:
                continue
            if len(visited) >= max_nodes:
                boundaries.add((pc, "node-budget"))
                break
            if pc != entry and pc in entries:
                boundaries.add((pc, "other-entry"))
                continue
            if pc not in decoded:
                boundaries.add((pc, "undecodable"))
                continue
            visited.add(pc)
            owners[pc].add(entry)
            size, flow, fall, is_indirect, target = decoded[pc]
            destinations = set()
            if target is not None:
                destinations.add((target, "direct-call" if flow == "call" else "direct"))
            if is_indirect and flow in ("call", "branch"):
                for dst in indirect.get(pc, ()):
                    destinations.add((dst, "hint-call" if flow == "call" else "hint-branch"))
                boundaries.add((pc, "indirect-unproven"))
            # A return target is an interprocedural observation, never an
            # intraprocedural successor, even when it is in the external map.
            if flow == "return":
                for dst in indirect.get(pc, ()):
                    edges.add((pc, dst, "hint-return"))
            # Thunks may return past inline data; do not guess their continuation.
            thunk_call = flow == "call" and any(dst in thunks for dst, _ in destinations)
            if flow == "call" and is_indirect:
                # Even known targets do not prove a normal return.
                boundaries.add((pc, "indirect-return-unproven"))
            elif thunk_call:
                boundaries.add((pc, "thunk-return-unproven"))
            elif fall and flow not in ("return", "fault"):
                destinations.add((pc + size, "fallthrough"))
            for dst, kind in sorted(destinations):
                edges.add((pc, dst, kind))
                if kind not in ("direct-call", "hint-call"):
                    pending.append(dst)
        # Detect entry into the second word of any visited long instruction.
        extensions = {pc + 4 for pc in visited if decoded[pc][0] == 8}
        for pc in sorted(extensions & visited):
            boundaries.add((pc, "overlapping-instruction"))
        functions.append({
            "entry": address(entry), "status": "candidate-only",
            "instruction_count": len(visited),
            "nodes": [address(pc) for pc in sorted(visited)],
            "edges": [[address(src), address(dst), kind] for src, dst, kind in sorted(edges)],
            "boundaries": [[address(pc), kind] for pc, kind in sorted(boundaries)],
        })
    # A leaf shortlist is a priority queue only, not evidence of equivalence.
    leaf_candidates = []
    for f in functions:
        pcs = [int(pc, 16) for pc in f["nodes"]]
        if (pcs and not f["boundaries"] and len(pcs) <= 64
                and all(len(owners[pc]) == 1 for pc in pcs)
                and all(decoded[pc][1] not in ("call", "fault")
                        and not decoded[pc][3] for pc in pcs)
                and any(decoded[pc][1] == "return" for pc in pcs)):
            leaf_candidates.append({"entry": f["entry"], "instruction_count": len(pcs)})
    leaf_candidates.sort(key=lambda f: (f["instruction_count"], f["entry"]))
    return {
        "schema_version": 2, "recovery_credit": 0,
        "leaf_candidates": leaf_candidates,
        "hint_source_classes": {
            address(src): (decoded[src][1] if src in decoded else "undecodable")
            for src in sorted(indirect)
        },
        "summary": {"entries": len(entries),
                    "nonempty": sum(bool(f["instruction_count"]) for f in functions),
                    "shared_instruction_addresses": sum(len(v) > 1 for v in owners.values()),
                    "indirect_hint_edges": len(hints),
                    "return_hint_edges": sum(src in decoded and decoded[src][1] == "return"
                                             for src, _ in hints),
                    "leaf_candidates": len(leaf_candidates),
                    "hint_sources_decoded_as_indirect": sum(
                        src in decoded and decoded[src][3] and
                        decoded[src][1] in ("call", "branch") for src in indirect)},
        "functions": functions,
    }


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--flow", required=True, type=Path)
    p.add_argument("--map", type=Path, default=DEFAULT_MAP)
    p.add_argument("--output", required=True, type=Path)
    p.add_argument("--max-nodes", type=int, default=4096)
    args = p.parse_args()
    if args.max_nodes < 1:
        p.error("--max-nodes must be positive")
    try:
        report = analyze(*parse_map(args.map.read_text(encoding="utf-8")),
                         load_flow(args.flow), args.max_nodes)
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        print(json.dumps(report["summary"], indent=2))
    except (OSError, ValueError, KeyError, csv.Error) as exc:
        p.exit(2, f"candidate CFG: {exc}\n")


if __name__ == "__main__":
    main()
