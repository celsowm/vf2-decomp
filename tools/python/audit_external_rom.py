#!/usr/bin/env python3
"""Audit external control-transfer hints against the user's verified VF2 ROM.

This is a narrow independent check of the MEMB register-only encoding, not
a full i960 decoder. No ROM bytes are emitted and no target is proven.
"""
import argparse
from collections import Counter
import csv
import hashlib
import json
from pathlib import Path
import struct
import zipfile

from import_external_map import DEFAULT_MAP, PROGRAM_BYTES, parse_map, address

ROOT = Path(__file__).resolve().parents[2]
MANIFEST = ROOT / "config/vf2_v22_roms.csv"


def load_program(archive, manifest=MANIFEST):
    image = bytearray(PROGRAM_BYTES)
    written = bytearray(PROGRAM_BYTES)
    with manifest.open(newline="", encoding="utf-8") as f:
        banks = [r for r in csv.DictReader(f) if r["region"] == "maincpu"]
    if len(banks) != 4:
        raise ValueError("expected exactly four program banks")
    with zipfile.ZipFile(archive) as z:
        for row in banks:
            name = row["filename"]
            if len([i for i in z.infolist() if i.filename == name]) != 1:
                raise ValueError(f"missing or duplicate ROM member: {name}")
            data = z.read(name)
            offset, size = int(row["offset"], 0), int(row["size"], 0)
            if (row["load_type"] != "load32_word" or size != 0x20000
                    or len(data) != size or offset not in (0, 2, 0x40000, 0x40002)
                    or hashlib.sha1(data).hexdigest() != row["sha1"].lower()
                    or hashlib.sha256(data).hexdigest() != row["sha256"].lower()):
                raise ValueError(f"ROM manifest mismatch: {name}")
            for lane in (0, 1):
                sl = slice(offset + lane, offset + lane + 2 * size, 4)
                if any(written[sl]):
                    raise ValueError("overlapping program banks")
                image[sl] = data[lane::2]
                written[sl] = b"\x01" * (size // 2)
    if not all(written):
        raise ValueError("incomplete program payload")
    return image


def classify_source(image, pc):
    if pc < 0 or pc % 4 or pc + 4 > len(image):
        raise ValueError("unaligned or out-of-range source")
    word, = struct.unpack_from("<I", image, pc)
    op, mode, base = word >> 24, (word >> 10) & 15, (word >> 14) & 31
    # MEMB mode 4 uses a base register and zero displacement.
    if mode != 4 or word & 0x60 or ((word >> 7) & 7) > 4:
        return "unclassified"
    if op == 0x84:
        return "register-return" if base == 30 else "register-branch"
    if op in (0x85, 0x86):
        return "register-call"
    return "unclassified"


def audit(image, edges):
    classifications = {pc: classify_source(image, pc) for pc, _ in edges}
    return {
        "program_sha256": hashlib.sha256(image).hexdigest(),
        "source_counts": dict(Counter(classifications.values())),
        "edge_counts": dict(Counter(classifications[pc] for pc, _ in edges)),
        "sources": {address(pc): kind for pc, kind in sorted(classifications.items())},
        "recovery_credit": 0,
    }


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("rom_zip", type=Path)
    p.add_argument("--map", type=Path, default=DEFAULT_MAP)
    args = p.parse_args()
    try:
        _, edges, _ = parse_map(args.map.read_text(encoding="utf-8"))
        report = audit(load_program(args.rom_zip), edges)
        print(json.dumps(report, indent=2, sort_keys=True))
        if report["source_counts"].get("unclassified", 0):
            p.exit(2, "Unclassified sources require manual review.\n")
    except (OSError, ValueError, KeyError, zipfile.BadZipFile) as exc:
        p.exit(2, f"ROM hint audit: {exc}\n")


if __name__ == "__main__":
    main()
