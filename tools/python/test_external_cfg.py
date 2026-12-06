import unittest
from external_cfg import analyze


class CandidateCfgTests(unittest.TestCase):
    def test_noncontiguous_branch_and_other_entry(self):
        decoded = {0: (4, "branch", False, False, 16),
                   16: (4, "branch", True, False, 32),
                   20: (4, "return", False, False, None),
                   32: (4, "return", False, False, None)}
        report = analyze({0, 32}, set(), set(), decoded)
        f = report["functions"][0]
        self.assertEqual(f["nodes"], ["0x00000000", "0x00000010", "0x00000014"])
        self.assertIn(["0x00000020", "other-entry"], f["boundaries"])
        self.assertEqual(report["recovery_credit"], 0)

    def test_indirect_branch_hints_remain_unproven(self):
        decoded = {0: (4, "branch", False, True, None),
                   8: (4, "return", False, False, None)}
        report = analyze({0}, {(0, 8)}, set(), decoded)
        f = report["functions"][0]
        self.assertIn(["0x00000000", "indirect-unproven"], f["boundaries"])
        self.assertIn(["0x00000000", "0x00000008", "hint-branch"], f["edges"])

    def test_thunk_does_not_decode_inline_data(self):
        decoded = {0: (4, "call", True, False, 32),
                   4: (4, "return", False, False, None)}
        f = analyze({0}, set(), {32}, decoded)["functions"][0]
        self.assertEqual(f["instruction_count"], 1)
        self.assertIn(["0x00000000", "thunk-return-unproven"], f["boundaries"])

    def test_return_hints_do_not_expand_function(self):
        decoded = {0: (4, "return", False, False, None),
                   8: (4, "return", False, False, None)}
        report = analyze({0}, {(0, 8)}, set(), decoded)
        f = report["functions"][0]
        self.assertEqual(f["nodes"], ["0x00000000"])
        self.assertIn(["0x00000000", "0x00000008", "hint-return"], f["edges"])
        self.assertEqual(report["summary"]["return_hint_edges"], 1)
        self.assertEqual(report["leaf_candidates"], [{"entry": "0x00000000",
                                                       "instruction_count": 1}])

    def test_budget_and_overlap(self):
        decoded = {0: (8, "branch", True, False, 4),
                   4: (4, "return", False, False, None),
                   8: (4, "return", False, False, None)}
        f = analyze({0}, set(), set(), decoded)["functions"][0]
        self.assertIn(["0x00000004", "overlapping-instruction"], f["boundaries"])
        f = analyze({0}, set(), set(), decoded, 1)["functions"][0]
        self.assertEqual(f["instruction_count"], 1)
        self.assertTrue(any(x[1] == "node-budget" for x in f["boundaries"]))


if __name__ == "__main__":
    unittest.main()
