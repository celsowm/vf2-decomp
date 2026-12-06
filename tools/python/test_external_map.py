import tempfile
import unittest
from pathlib import Path

from import_external_map import DEFAULT_MAP, META, CATALOGS, build_report, parse_map


class ExternalMapTests(unittest.TestCase):
    def test_deduplicate_and_sort(self):
        entries, edges, thunks = parse_map(
            "# source\nentry 10\nentry 10\nentry 04\nedge 10 04\nthunk 10\n")
        self.assertEqual(entries, {4, 16})
        self.assertEqual(edges, {(16, 4)})
        self.assertEqual(thunks, {16})

    def test_reject_invalid_records(self):
        for bad in ("entry 3", "entry 80000", "edge 4", "thunk 4 8",
                    "edge 4 80000", "unknown 4", "entry -4", "# empty"):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                parse_map(bad)

    def test_no_recovery_credit_and_multiple_catalog_matches(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for name in CATALOGS:
                content = "address,name,status\n"
                if name in ("functions", "original_symbols"):
                    content += "0x4,known,recovered\n"
                (root / (name + ".csv")).write_text(content, encoding="utf-8")
            report = build_report("entry 8\nentry 4\nedge 4 8\nthunk 4\n", root)
            self.assertEqual(report["summary"]["outside_all_catalogs"], 1)
            self.assertEqual(report["summary"]["recovery_credit"], 0)
            self.assertEqual(report["entries"][0]["address"], "0x00000004")
            self.assertEqual(len(report["entries"][0]["catalog_matches"]), 2)
            self.assertEqual(report["entries"][0]["classification"], "external-hint")

    def test_pinned_map(self):
        report = build_report(DEFAULT_MAP.read_text(encoding="utf-8"), META)
        summary = report["summary"]
        self.assertEqual(summary["external_entries"], 881)
        self.assertEqual(summary["indirect_edges"], 547)
        self.assertEqual(summary["indirect_sources"], 68)
        self.assertEqual(summary["thunks"], 21)
        self.assertEqual(summary["recovery_credit"], 0)
        self.assertLessEqual(summary["outside_all_catalogs"], 881)
        self.assertEqual(len(report["entries"]), 881)


if __name__ == "__main__":
    unittest.main()
