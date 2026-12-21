"""License expressions from Qt SBOMs include SPDX exceptions."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import package_pc


class LicenseExceptionTest(unittest.TestCase):
    def test_linux_syscall_exception_is_packaged_with_base_license(self):
        qt = {'attributions': [{'licenseConcluded': 'GPL-2.0-only WITH Linux-syscall-note'}],
              'extracted': {}}
        files = dict(package_pc.license_files([], qt, []))
        self.assertIn('third_party/licenses/GPL-2.0-only.txt', files)
        self.assertIn('normal system calls', files['third_party/licenses/Linux-syscall-note.txt'])


if __name__ == '__main__':
    unittest.main()
