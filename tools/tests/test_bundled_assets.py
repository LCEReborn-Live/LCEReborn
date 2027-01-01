import datetime
import sys
import tarfile
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import bundled_assets
import package_pc
import package_server
import partial_update


class BundledAssetsTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.assets = self.root / 'assets'
        for name in ('Common/Media/MediaWiiU.arc', 'Common/Media/MediaOrbis.arc', 'music/song.binka',
                     'WiiU/DLC/Old_Textures/TexturePack.pck', 'WiiU/DLC/Old_Textures/Data/x16Data.pck',
                     'WiiU/DLC/Battle Map Pack 0/Data/CavernHuge_MG01.mcs',
                     'WiiU/DLC/Chinese Mythology/Data/ValleyHuge_MG01.mcs',
                     'WiiU/Sound/Minecraft.msscmp', 'custom-villages/outpost/watchtower.nbt'):
            path = self.assets / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b'asset\x00\r\n\xff')
        bundled_assets.write_manifest(self.assets)

    def test_final_client_archives_preserve_verified_asset_bytes(self):
        (self.root / 'LICENSE').write_text('license fixture')
        files = bundled_assets.verify(self.assets)
        for name in ('ps3-signin.fui', 'switch-signin.fui'):
            path = self.root / name
            path.write_bytes(b'\x01IUF\x00\xff')
            files.append((str(path), 'resources/ui/' + name))
        source = {'commit': '1' * 40, 'dirty': False, 'repository': 'https://example.test/repo',
                  'date': datetime.datetime(2026, 11, 28, tzinfo=datetime.timezone.utc)}
        for linux, architecture in ((False, 'x86_64'), (True, 'x86_64'), (True, 'aarch64')):
            programs = (("LCEReborn", "LCERebornLauncher", "LCERebornServer") if linux else
                        ("LCEReborn.exe", "LCERebornLauncher.exe", "LCERebornServer.exe", "LCERebornUpdateHelper.exe"))
            distribution = list(files)
            for name in programs + (() if linux else ("Qt6Core.dll",)):
                path = self.root / name
                path.write_bytes(b'package fixture')
                distribution.append((str(path), name))
            with self.subTest(linux=linux, architecture=architecture), \
                 patch.dict('os.environ', {'LCE_RELEASE_TAG': 'v1.4.2'}), \
                 patch.object(package_pc, 'ROOT', str(self.root)), \
                 patch.object(package_pc, 'OUTPUT_DIR', str(self.root)), \
                 patch.object(package_pc, 'LINUX', linux), \
                 patch.object(package_pc, 'linux_arch', return_value=architecture), \
                 patch.object(package_pc, 'PROGRAMS', programs), \
                 patch.object(package_pc, 'SYSTEM', 'linux' if linux else 'pc'), \
                 patch.object(package_pc, 'ALLOWED_NAME',
                              package_pc.LINUX_PACKAGE_NAME if linux else package_pc.WINDOWS_PACKAGE_NAME), \
                 patch.object(package_pc, 'source_info', return_value=source), \
                 patch.object(package_pc, 'program_files', return_value=(distribution, [])), \
                 patch.object(package_pc, 'qt_notices', return_value={}), \
                 patch.object(package_pc, 'game_components', return_value=[]), \
                 patch.object(package_pc, 'launcher_components', return_value=[]), \
                 patch.object(package_pc, 'glibc_requirement', return_value='2.35'), \
                 patch.object(package_pc, 'readme_text', return_value='readme\nfixture\n'), \
                 patch.object(package_pc, 'notices_text', return_value='notices\r\nfixture\n'), \
                 patch.object(package_pc, 'license_files', return_value=[]):
                outputs, _ = package_pc.package(str(self.root / 'build'), False, appimage=False)
                if linux:
                    with tarfile.open(outputs[0]) as archive:
                        prefix = package_pc.TOP + '/'
                        manifest = partial_update.parse(archive.extractfile(prefix + partial_update.LOCAL_MANIFEST).read())
                        self.assertEqual(manifest['version'], 'v1.4.2')
                        self.assertEqual(manifest['platform'], 'linux')
                        self.assertEqual(manifest['architecture'], 'arm64' if architecture == 'aarch64' else 'x64')
                        self.assertTrue(manifest['files']['LCERebornLauncher']['executable'])
                        for name, fingerprint in manifest['files'].items():
                            data = archive.extractfile(prefix + name).read()
                            self.assertEqual(fingerprint, {'bytes': len(data), 'sha256': partial_update.sha(data),
                                                           'executable': name in programs})
                            self.assertEqual(archive.getmember(prefix + name).mode, 0o755 if name in programs else 0o644)
                        for path, name in files:
                            self.assertEqual(archive.extractfile(package_pc.TOP + '/' + name).read(), Path(path).read_bytes())
                else:
                    with zipfile.ZipFile(outputs[0]) as archive:
                        self.assertEqual(archive.read('README.txt'), b'readme\r\nfixture\r\n')
                        self.assertEqual(archive.read('third_party/NOTICES.txt'), b'notices\r\nfixture\r\n')
                        for path, name in files:
                            self.assertEqual(archive.read(name), Path(path).read_bytes())
                        manifest = partial_update.parse(archive.read(partial_update.LOCAL_MANIFEST))
                        self.assertEqual(manifest['version'], 'v1.4.2')
                        self.assertEqual(manifest['build'], source['commit'])
                        self.assertEqual(set(manifest['files']), set(archive.namelist()) - {partial_update.LOCAL_MANIFEST})
                        for name, fingerprint in manifest['files'].items():
                            data = archive.read(name)
                            self.assertEqual(fingerprint, {'bytes': len(data), 'sha256': partial_update.sha(data)})

    def test_unverified_game_archive_is_still_rejected(self):
        for name in ('assets/unlisted.arc', 'outside/MediaOrbis.arc'):
            with self.subTest(name=name), self.assertRaises(package_pc.PackageError):
                package_pc.check_names([(name, b'archive')], {'assets/Common/Media/MediaOrbis.arc'})

    def test_unlisted_fui_is_still_rejected(self):
        for name in ('resources/ui/unlisted.fui', 'elsewhere/ps3-signin.fui'):
            with self.subTest(name=name), self.assertRaises(package_pc.PackageError):
                package_pc.check_names([(name, b'\x01IUF')])

    def test_all_assets_are_in_client_and_server_packages(self):
        build = self.root / 'build'
        build.mkdir()
        for name in set(package_pc.PROGRAMS) | {'LCERebornServer.exe', 'LCERebornServer'}:
            (build / name).write_bytes(b'binary')
        runtime = build / 'live-runtime' / ('node' if package_pc.LINUX else 'node.exe')
        runtime.parent.mkdir()
        runtime.write_bytes(b'node')
        stale_pack = build / 'packs/1.14 Texture Pack/TexturePack.pck'
        stale_pack.parent.mkdir(parents=True)
        stale_pack.write_bytes(b'obsolete')
        with patch.object(package_pc, 'ROOT', str(self.root)), \
             patch.object(package_pc, 'windows_qt_files', return_value=[]), \
             patch.object(package_pc, 'linux_qt_files', return_value=[]), \
             patch.object(package_pc, 'prepared_p2p_files', return_value=[]), \
             patch.object(package_server, 'setup_files', return_value=[]):
            client, _ = package_pc.program_files(str(build))
            server = package_server.server_files(str(build), 'windows')
        for files in (client, server):
            names = {name for _, name in files}
            self.assertIn('assets/custom-villages/outpost/watchtower.nbt', names)
            self.assertIn('assets/Common/Media/MediaWiiU.arc', names)
            self.assertIn('assets/.bundle-manifest.json', names)
            self.assertIn('assets/WiiU/DLC/Battle Map Pack 0/Data/CavernHuge_MG01.mcs', names)
            self.assertIn('assets/WiiU/DLC/Chinese Mythology/Data/ValleyHuge_MG01.mcs', names)
            self.assertFalse(any('1.14 Texture Pack' in name for name in names))
        self.assertEqual({name for _, name in client if name.startswith('assets/')},
                         {name for _, name in server if name.startswith('assets/')})

    def test_corrupt_or_missing_asset_rejects_package(self):
        path = self.assets / 'music/song.binka'
        path.write_bytes(b'corrupted')
        with self.assertRaisesRegex(ValueError, 'checksum'):
            bundled_assets.verify(self.assets)
        path.unlink()
        with self.assertRaisesRegex(ValueError, 'checksum'):
            bundled_assets.verify(self.assets)

    def test_unlisted_file_rejects_package(self):
        (self.assets / 'private.json').write_text('not part of the bundle')
        with self.assertRaisesRegex(ValueError, 'private.json'):
            bundled_assets.verify(self.assets)

    def test_missing_bundle_rejects_package(self):
        with patch.object(package_pc, 'ROOT', str(self.root / 'missing')):
            with self.assertRaisesRegex(package_pc.PackageError, 'missing or damaged'):
                package_pc.bundled_game_files()


if __name__ == '__main__':
    unittest.main()
