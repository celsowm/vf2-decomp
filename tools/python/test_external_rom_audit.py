import struct
import unittest

from audit_external_rom import audit, classify_source


class RomHintAuditTests(unittest.TestCase):
    def test_register_transfer_modes(self):
        # Explicitly construct register-only instructions.
        image = struct.pack("<IIII", 0x84001000 | (30 << 14),
                            0x84001000 | (29 << 14),
                            0x86001000 | (16 << 14), 0x08000000)
        self.assertEqual(classify_source(image, 0), "register-return")
        self.assertEqual(classify_source(image, 4), "register-branch")
        self.assertEqual(classify_source(image, 8), "register-call")
        self.assertEqual(classify_source(image, 12), "unclassified")
        report = audit(image, {(0, 4), (0, 8), (4, 0), (8, 0)})
        self.assertEqual(report["edge_counts"]["register-return"], 2)
        self.assertEqual(report["recovery_credit"], 0)

    def test_unaligned(self):
        with self.assertRaises(ValueError):
            classify_source(bytes(8), 2)


if __name__ == "__main__":
    unittest.main()
