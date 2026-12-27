import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'rpx'))
from elf2rpx import build_exports


class RpxExportTest(unittest.TestCase):
    def test_preinit_export_matches_wut(self):
        entry = 0x020012C0
        symbols = [[0, 0, 0, 0, 0, 0], [1, entry, 4, 0x12, 0, 1]]
        data, relocs = build_exports(symbols, b'\0__preinit_user\0', ['__preinit_user'])
        self.assertEqual(data, struct.pack('>IIII', 1, 0xA7FEF0C2, entry, 16) + b'__preinit_user\0\0')
        self.assertEqual(relocs, [(8, 1, entry)])


if __name__ == '__main__':
    unittest.main()
