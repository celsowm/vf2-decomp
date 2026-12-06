# VF2 2.1 external map: ROM-backed source audit

The four maincpu EPR members supplied privately were checked against the
manifest SHA-1 values. The archive contains 36 members and passed ZIP CRC
validation. The interleaved 512 KiB program SHA-256 is
fdcf7c4aa77a4cf5006a26b1b3a3a01cb5852d104fe8d900d68467aaa657162c.

A local independent inspection of all 68 source PCs in the pinned external
map found register-only MEMB mode 4 transfers:

| Source type | PCs |
| --- | ---: |
| bx via g14 (return) | 19 |
| bx via another register | 24 |
| callx via register | 25 |

Cross-referencing the pinned map gives 80 return-target hints and 467 other
transfer hints. Return-target hints are retained as observations, not walked
as intraprocedural edges. No destination has been independently proven by
this audit. The result is source-encoding evidence only.

Reproduce on a locally supplied ROM ZIP:

    python3 tools/python/audit_external_rom.py /path/to/vf2.zip

The audit tool validates SHA-1 and SHA-256 for all four banks and rejects
ambiguous or incomplete bank layouts. It supports the exact member names
listed in the manifest. Its classifier deliberately covers only the
register-only control transfer encoding needed by this census.

The candidate CFG report now lists small, unshared, boundary-free leaf
candidates (up to 64 decoded instructions) in increasing size order.
The shortlist is not a proof of termination, ABI correctness, or complete
recovery. Validate each candidate using the strict differential executor.

No ROM bytes, generated code, or recovery credit were committed.
