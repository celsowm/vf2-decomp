#!/usr/bin/env python3
"""Cross-reference external i960 address hints without admitting recovery."""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[2]
META = ROOT / "decomp/i960"
DEFAULT_MAP = META / "external/vf2-recomp.map"
# Four 128 KiB maincpu EPR banks in the VF2 2.1 manifest.
PROGRAM_BYTES = 0x80000
CATALOGS = ("functions", "original_symbols", "symbols", "known_entries")


def parse_map(text):
    entries, edges, thunks = set(), set(), set()
    for number, raw in enumerate(text.splitlines(), 1):
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        match = re.fullmatch(r"(entry|edge|thunk) ([0-9a-fA-F]{1,8})(?: ([0-9a-fA-F]{1,8}))?", line)
        if not match:
            raise ValueError(f"line {number}: invalid map record")
        kind, a, b = match.groups()
        if (kind == "edge") != (b is not None):
            raise ValueError(f"line {number}: wrong address count")
        addresses = tuple(int(x, 16) for x in (a, b) if x is not None)
        if any(x >= PROGRAM_BYTES or x % 4 for x in addresses):
            raise ValueError(f"line {number}: outside aligned program payload")
        if kind == "entry":
            entries.add(addresses[0])
        elif kind == "thunk":
            thunks.add(addresses[0])
        else:
            edges.add(addresses)
    if not entries:
        raise ValueError("map contains no entry hints")
    return entries, edges, thunks


def load_catalog(path):
    result = {}
    with path.open(newline="", encoding="utf-8") as stream:
        reader = csv.DictReader(stream)
        if not reader.fieldnames or not {"address", "name"} <= set(reader.fieldnames):
            raise ValueError(f"{path}: missing address/name headers")
        for row in reader:
            addr = int(row["address"], 0)
            result.setdefault(addr, []).append({
                "name": row["name"], "status": row.get("status", ""),
            })
    return result


def address(value):
    return f"0x{value:08x}"


def build_report(text, catalog_dir):
    entries, edges, thunks = parse_map(text)
    catalogs = {name: load_catalog(catalog_dir / (name + ".csv"))
                for name in CATALOGS}
    rows = []
    for entry in sorted(entries):
        matches = {name: catalog[entry] for name, catalog in catalogs.items()
                   if entry in catalog}
        rows.append({"address": address(entry), "classification": "external-hint",
                     "catalog_matches": matches, "known_to_catalogs": bool(matches)})
    summary = {
        "external_entries": len(entries),
        "indirect_edges": len(edges),
        "indirect_sources": len({src for src, _ in edges}),
        "thunks": len(thunks),
        "catalog_overlaps": {name: len(entries & set(cat)) for name, cat in catalogs.items()},
        "outside_all_catalogs": sum(not row["known_to_catalogs"] for row in rows),
        "recovery_credit": 0,
    }
    return {"schema_version": 1, "summary": summary, "entries": rows,
            "edges": [{"source": address(a), "target": address(b)} for a, b in sorted(edges)],
            "thunks": [address(a) for a in sorted(thunks)]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--map", type=Path, default=DEFAULT_MAP)
    parser.add_argument("--catalog-dir", type=Path, default=META)
    parser.add_argument("--output", type=Path, help="optional local detailed JSON report")
    args = parser.parse_args()
    try:
        raw = args.map.read_bytes()
        report = build_report(raw.decode("utf-8"), args.catalog_dir)
        report["map_sha256"] = hashlib.sha256(raw).hexdigest()
        if args.output:
            args.output.parent.mkdir(parents=True, exist_ok=True)
            args.output.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n",
                                   encoding="utf-8")
        print(json.dumps(report["summary"], indent=2, sort_keys=True))
    except (OSError, ValueError, csv.Error) as exc:
        parser.exit(2, f"external map: {exc}\n")


if __name__ == "__main__":
    main()
