import sys
import tempfile
from pathlib import Path
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import package_macos


class NativeMacPackageTest(unittest.TestCase):
    def test_requires_native_build_and_transport(self):
        with tempfile.TemporaryDirectory() as temporary:
            build = Path(temporary)
            with self.assertRaisesRegex(RuntimeError, 'LCE_BUILD_NATIVE_LIVE'):
                package_macos.native_live_files(build)
            (build / 'CMakeCache.txt').write_text('LCE_BUILD_NATIVE_LIVE:BOOL=ON\n')
            with self.assertRaisesRegex(RuntimeError, 'dylib is missing'):
                package_macos.native_live_files(build)
            library = build / 'libdatachannel.0.23.dylib'
            library.write_bytes(b'fixture')
            self.assertEqual(package_macos.native_live_files(build), [library])


if __name__ == '__main__':
    unittest.main()
