import hashlib
import importlib.util
import io
import json
from pathlib import Path
import sys
import tarfile
import tempfile
import unittest
from unittest.mock import patch

TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))
from linux_arch import linux_arch, node_platform
import build_linux
import package_pc


def module(name, relative):
    spec = importlib.util.spec_from_file_location(name, TOOLS / relative)
    result = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(result)
    return result


qt = module('qt_arch_test', 'build/qt.py')
node = module('node_arch_test', 'build/node_runtime.py')


class LinuxArchitectureTest(unittest.TestCase):
    def test_aliases_and_unsupported_arch(self):
        for machine in ('arm64', 'aarch64', 'ARM64'):
            self.assertEqual(linux_arch(machine), 'aarch64')
            self.assertEqual(node_platform(machine), 'linux-arm64')
        for machine in ('AMD64', 'x86_64'):
            self.assertEqual(linux_arch(machine), 'x86_64')
            self.assertEqual(node_platform(machine), 'linux-x64')
        with self.assertRaises(ValueError):
            linux_arch('armv7l')

    def test_qt_architecture(self):
        pins = json.loads((TOOLS / 'build/qt.json').read_text())
        with patch.object(qt.platform, 'system', return_value='Linux'):
            for machine, expected in [('aarch64', 'gcc_arm64'), ('x86_64', 'gcc_64')]:
                with patch.object(qt.platform, 'machine', return_value=machine):
                    self.assertEqual(qt.host_pins(pins)['folder'], expected)

    def test_docker_images_do_not_mix_architectures(self):
        with patch.object(build_linux, 'linux_arch', return_value='aarch64'):
            arm = build_linux.image_tag()
        with patch.object(build_linux, 'linux_arch', return_value='x86_64'):
            x86 = build_linux.image_tag()
        self.assertNotEqual(arm, x86)

    def test_linux_requirements_identify_arm(self):
        with patch.object(package_pc, 'LINUX', True), patch.object(package_pc, 'linux_arch', return_value='aarch64'):
            self.assertIn('aarch64', package_pc.requirements_text('2.39'))

    def test_node_arm_archive_checksum_and_contents(self):
        archive = io.BytesIO()
        with tarfile.open(fileobj=archive, mode='w:xz') as tar:
            for name, data in [('bin/node', b'arm-node-fixture'), ('LICENSE', b'node-license')]:
                info = tarfile.TarInfo('node-v22.16.0-linux-arm64/' + name)
                info.size = len(data)
                tar.addfile(info, io.BytesIO(data))
        content = archive.getvalue()
        name = 'node-v22.16.0-linux-arm64.tar.xz'
        def download(url, path):
            if url.endswith('SHASUMS256.txt'):
                Path(path).write_text(hashlib.sha256(content).hexdigest() + '  ' + name + '\n')
            else:
                self.assertTrue(url.endswith(name))
                Path(path).write_bytes(content)
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary) / 'runtime'
            argv = ['node_runtime.py', '--version', 'v22.16.0', '--platform', 'linux-arm64', '--output', str(output)]
            with patch.object(sys, 'argv', argv), patch.object(node, 'download', side_effect=download):
                self.assertEqual(node.main(), 0)
            self.assertEqual((output / 'node').read_bytes(), b'arm-node-fixture')
            self.assertEqual((output / 'Node-LICENSE.txt').read_bytes(), b'node-license')


if __name__ == '__main__':
    unittest.main()
