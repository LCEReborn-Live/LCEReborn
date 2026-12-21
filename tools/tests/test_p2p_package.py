import hashlib
import importlib.util
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch

TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))
import package_pc

spec = importlib.util.spec_from_file_location('prepare_p2p_test', TOOLS / 'build/prepare_p2p.py')
p2p = importlib.util.module_from_spec(spec)
spec.loader.exec_module(p2p)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


class P2PPackageTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.source = self.root / 'live'
        self.prepared = self.root / 'prepared'
        self.notices = self.root / 'notices'
        for path in (self.source, self.prepared, self.notices):
            path.mkdir()
        (self.notices / 'NOTICES.txt').write_text('fixture license notice')
        (self.prepared / 'licenses').mkdir()
        (self.prepared / 'licenses/NOTICES.txt').write_text('fixture license notice')
        self.target = 'linux-x64'
        packages = {'node-datachannel': p2p.PIN, 'detect-libc': '2.0.4',
                    '@node-datachannel/linux-x64-gnu': p2p.PIN}
        lock = {'lockfileVersion': 3, 'packages': {}}
        for name, version in packages.items():
            directory = self.prepared / 'node_modules' / name
            directory.mkdir(parents=True)
            metadata = {'name': name, 'version': version}
            (directory / 'package.json').write_text(json.dumps(metadata))
            lock['packages']['node_modules/' + name] = metadata
            if not name.startswith('@'):
                (directory / 'LICENSE').write_text('fixture license')
                (directory / 'index.cjs').write_text('module.exports = {};')
        self.binary = self.prepared / 'node_modules/@node-datachannel/linux-x64-gnu/node_datachannel.node'
        self.write_elf(62)
        for root in (self.source, self.prepared):
            (root / 'package.json').write_text(json.dumps({'dependencies': {'node-datachannel': p2p.PIN}}))
            (root / 'package-lock.json').write_text(json.dumps(lock))
        self.manifest = {'format': 1, 'target': self.target,
                         'inputs': {name: digest(self.source / name) for name in ('package.json', 'package-lock.json')},
                         'notices': {'NOTICES.txt': digest(self.notices / 'NOTICES.txt')},
                         'files': {path.relative_to(self.prepared).as_posix(): digest(path)
                                   for path in (self.prepared / 'node_modules').rglob('*') if path.is_file()}}
        self.write_manifest()
        patcher = patch.object(p2p, 'NOTICE_SOURCE', self.notices)
        patcher.start()
        self.addCleanup(patcher.stop)

    def write_elf(self, machine):
        header = bytearray(64)
        header[:6] = b'\x7fELF\x02\x01'
        struct.pack_into('<H', header, 18, machine)
        self.binary.write_bytes(header)

    def write_manifest(self):
        (self.prepared / p2p.MANIFEST).write_text(json.dumps(self.manifest))

    def test_macos_addon_architecture(self):
        for target, cpu, other in (("darwin-x64", 0x01000007, "darwin-arm64"),
                                   ("darwin-arm64", 0x0100000C, "darwin-x64")):
            header = bytearray(32)
            header[:4] = b'\xcf\xfa\xed\xfe'
            struct.pack_into('<I', header, 4, cpu)
            self.binary.write_bytes(header)
            p2p.check_binary(self.binary, target)
            with self.assertRaises(p2p.P2PRuntimeError):
                p2p.check_binary(self.binary, other)
        self.binary.write_bytes(b'\xcf\xfa\xed\xfe')
        with self.assertRaises(p2p.P2PRuntimeError):
            p2p.check_binary(self.binary, "darwin-arm64")

    def verify(self):
        return p2p.verify(self.prepared, self.target, self.source)

    def test_verified_runtime_includes_native_addon_and_licenses(self):
        names = {name for _, name in self.verify()}
        self.assertIn('live/node_modules/@node-datachannel/linux-x64-gnu/node_datachannel.node', names)
        self.assertIn('live/node_modules/node-datachannel/LICENSE', names)
        self.assertIn('third_party/p2p/NOTICES.txt', names)

    def test_actual_binary_architecture_is_checked(self):
        self.write_elf(183)
        self.manifest['files'][self.binary.relative_to(self.prepared).as_posix()] = digest(self.binary)
        self.write_manifest()
        with self.assertRaisesRegex(p2p.P2PRuntimeError, 'does not match linux-x64'):
            self.verify()

    def test_tampered_javascript_is_rejected(self):
        (self.prepared / 'node_modules/node-datachannel/index.cjs').write_text('changed')
        with self.assertRaisesRegex(p2p.P2PRuntimeError, 'integrity'):
            self.verify()

    def test_extra_platform_package_is_rejected(self):
        foreign = self.prepared / 'node_modules/@node-datachannel/win32-x64-msvc'
        foreign.mkdir()
        (foreign / 'package.json').write_text(json.dumps({'name': '@node-datachannel/win32-x64-msvc', 'version': p2p.PIN}))
        with self.assertRaisesRegex(p2p.P2PRuntimeError, 'dependency set'):
            self.verify()

    def test_changed_lock_requires_repreparation(self):
        with (self.source / 'package-lock.json').open('a') as handle:
            handle.write('\n')
        with self.assertRaisesRegex(p2p.P2PRuntimeError, 'stale'):
            self.verify()

    def test_missing_or_changed_notices_fail(self):
        (self.prepared / 'licenses/NOTICES.txt').write_text('changed license')
        with self.assertRaisesRegex(p2p.P2PRuntimeError, 'notices failed'):
            self.verify()

    def test_wrong_target_manifest_is_rejected(self):
        self.manifest['target'] = 'win-x64'
        self.write_manifest()
        with self.assertRaisesRegex(p2p.P2PRuntimeError, 'different target'):
            self.verify()

    def test_packager_accepts_only_verified_native_paths(self):
        name = 'live/node_modules/@node-datachannel/linux-x64-gnu/node_datachannel.node'
        with self.assertRaises(package_pc.PackageError):
            package_pc.check_names([(name, b'fake')])
        package_pc.check_names([(name, b'verified')], verified_runtime={name})

    def test_prepare_preserves_unrelated_output_directory(self):
        output = self.root / 'unrelated'
        output.mkdir()
        (output / 'keep.txt').write_text('keep me')
        with self.assertRaisesRegex(p2p.P2PRuntimeError, 'Refusing to replace'):
            p2p.prepare(self.source, output, self.target)
        self.assertEqual((output / 'keep.txt').read_text(), 'keep me')


if __name__ == '__main__':
    unittest.main()
