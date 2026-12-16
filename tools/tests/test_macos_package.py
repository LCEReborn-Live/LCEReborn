"""Check package rejection rules without requiring Apple's command-line tools."""
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import package_macos


class MacPackageTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.app = Path(self.temporary.name) / "Client with spaces.app"
        self.binary = self.app / "Contents/MacOS/LCEReborn"
        self.binary.parent.mkdir(parents=True)
        self.binary.write_bytes(b"\xcf\xfa\xed\xfe" + b"\0" * 60)
        framework = self.app / "Contents/Frameworks/QtCore.framework/Versions/A/QtCore"
        framework.parent.mkdir(parents=True)
        framework.write_bytes(b"test-library")

    def audit(self, archs="arm64", dependency="@rpath/QtCore.framework/Versions/A/QtCore", rpath="@executable_path/../Frameworks"):
        def run(command, *args):
            if command == "lipo":
                return archs
            if args[0] == "-L":
                return f"{self.binary}:\n\t{dependency} (compatibility version 1.0.0)"
            return f"Load command 0\n          cmd LC_RPATH\n      cmdsize 48\n         path {rpath} (offset 12)"
        with patch.object(package_macos, "run", side_effect=run):
            return package_macos.audit(self.app, "arm64")

    def test_relocatable_bundle(self):
        self.assertEqual(self.audit(), [self.binary])

    def test_wrong_architecture(self):
        with self.assertRaisesRegex(RuntimeError, "Wrong architecture"):
            self.audit(archs="x86_64")
        with self.assertRaisesRegex(RuntimeError, "Wrong architecture"):
            self.audit(archs="x86_64 arm64")

    def test_homebrew_dependency(self):
        with self.assertRaisesRegex(RuntimeError, "External dependency"):
            self.audit(dependency="/opt/homebrew/lib/libdatachannel.dylib")

    def test_build_rpath(self):
        with self.assertRaisesRegex(RuntimeError, "Non-relocatable rpath"):
            self.audit(rpath="/Users/builder/project/build/qt/lib")

    def test_legacy_runtime(self):
        (self.binary.parent / "node").write_bytes(b"runtime")
        with self.assertRaisesRegex(RuntimeError, "Legacy runtime"):
            self.audit()

    def test_missing_dependency(self):
        with self.assertRaisesRegex(RuntimeError, "Missing bundled dependency"):
            self.audit(dependency="@rpath/libmissing.dylib")

    def test_relocate_absolute_framework_install_name(self):
        framework = self.app / "Contents/Frameworks/QtCore.framework/Versions/A/QtCore"
        relative = "@rpath/QtCore.framework/Versions/A/QtCore"

        def run(command, *args):
            if command == "lipo":
                return "arm64"
            if command != "otool":
                return ""
            self.assertEqual(args[:3], ("-arch", "arm64", "-l"))
            kind = "LC_ID_DYLIB" if args[3] == framework else "LC_LOAD_DYLIB"
            return f"Load command 0\n          cmd {kind}\n      cmdsize 96\n         name {framework} (offset 24)"

        with patch.object(package_macos, "binaries", return_value=[framework, self.binary]), \
             patch.object(package_macos, "run", side_effect=run) as calls:
            package_macos.relocate(self.app, "arm64")

        calls.assert_any_call("install_name_tool", "-id", relative, framework)
        calls.assert_any_call("install_name_tool", "-change", str(framework), relative, self.binary)


if __name__ == "__main__":
    unittest.main()
