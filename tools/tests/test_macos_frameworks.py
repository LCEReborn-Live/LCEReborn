from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import package_macos


class FrameworkTests(unittest.TestCase):
    def test_flat_framework_and_relocated_dependency(self):
        with tempfile.TemporaryDirectory() as directory:
            app = Path(directory)
            framework = app / 'QtCore.framework'
            (framework / 'Resources').mkdir(parents=True)
            (framework / 'Resources' / 'Info.plist').write_text('plist')
            (framework / 'Versions' / 'A').mkdir(parents=True)
            binary = framework / 'QtCore'
            binary.write_bytes(b'\xcf\xfa\xed\xfe')
            old = '@rpath/QtCore.framework/Versions/A/QtCore'
            new = '@rpath/QtCore.framework/QtCore'

            def run(*args):
                if args[:2] == ('otool', '-L'):
                    return 'binary:\n\t%s (compatibility version 6.0.0)\n' % old
                if args[:2] == ('otool', '-D'):
                    return 'binary:\n%s\n' % old
                return ''

            with patch.object(package_macos, 'run', side_effect=run) as command:
                package_macos.flatten_frameworks(app)
            self.assertFalse((framework / 'Versions').exists())
            self.assertTrue(binary.is_file())
            self.assertTrue((framework / 'Resources' / 'Info.plist').is_file())
            command.assert_any_call('install_name_tool', '-change', old, new, binary)
            command.assert_any_call('install_name_tool', '-id', new, binary)
