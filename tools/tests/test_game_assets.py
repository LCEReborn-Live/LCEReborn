import hashlib
import json
from pathlib import Path
import sys
import tempfile
import unittest
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import bundled_assets
import game_assets
import partial_update


class AssetRestoreTests(unittest.TestCase):
    def fixture(self, root, extra=None):
        source = root / 'source'
        for name in ('Common/Media/MediaWiiU.arc', 'WiiU/a', 'music/a'):
            path = source / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b'content')
        bundled_assets.write_manifest(source)
        cache = root / 'cache'
        cache.mkdir()
        archive = cache / 'archive.zip'
        with zipfile.ZipFile(archive, 'w') as target:
            for path in source.rglob('*'):
                if path.is_file():
                    target.write(path, 'assets/' + path.relative_to(source).as_posix())
            if extra:
                target.writestr(extra, b'bad')
        sha = game_assets.digest(archive)
        pinned = cache / (sha + '.zip')
        archive.rename(pinned)
        lock = root / 'lock.json'
        lock.write_text(json.dumps({'schema': 1, 'sha256': sha, 'bytes': pinned.stat().st_size,
                                    'url': game_assets.BASE + 'assets-' + sha + '.zip'}))
        return lock, cache, pinned

    def test_restore_retains_paths_and_replaces_stale_content(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            lock, cache, _ = self.fixture(root)
            destination = root / 'assets'
            destination.mkdir()
            (destination / 'stale').write_bytes(b'old')
            game_assets.restore(lock, cache, destination)
            bundled_assets.verify(destination)
            self.assertFalse((destination / 'stale').exists())
            self.assertEqual((destination / 'music/a').read_bytes(), b'content')

    def test_tampered_cache_leaves_existing_assets_untouched(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            lock, cache, archive = self.fixture(root)
            archive.write_bytes(b'corrupt')
            destination = root / 'assets'
            destination.mkdir()
            (destination / 'keep').write_bytes(b'old')
            with self.assertRaises(ValueError):
                game_assets.restore(lock, cache, destination)
            self.assertTrue((destination / 'keep').exists())

    def test_archive_traversal_rejected(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            lock, cache, _ = self.fixture(root, 'assets/../../escape')
            with self.assertRaises(ValueError):
                game_assets.restore(lock, cache, root / 'assets')
            self.assertFalse((root / 'escape').exists())

    def overlay(self, root, lock, cache, extra=None):
        source = root / 'source'
        name = 'WiiU/DLC/Battle Map Pack 0/Data/CavernHuge_MG01.mcs'
        path = source / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(b'largeplus map')
        bundled_assets.write_manifest(source)
        archive = cache / 'overlay.zip'
        with zipfile.ZipFile(archive, 'w') as target:
            target.write(path, 'assets/' + name)
            target.write(source / bundled_assets.MANIFEST, 'assets/' + bundled_assets.MANIFEST)
            if extra:
                target.writestr(extra, b'unexpected')
        sha = game_assets.digest(archive)
        pinned = cache / (sha + '.zip')
        archive.rename(pinned)
        data = json.loads(lock.read_text())
        data['overlays'] = [{'schema': 1, 'sha256': sha, 'bytes': pinned.stat().st_size,
                             'url': game_assets.BASE + 'battle-largeplus-' + sha + '.zip'}]
        lock.write_text(json.dumps(data))
        return name, pinned

    def test_overlay_adds_maps_and_updates_manifest_without_network(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            lock, cache, _ = self.fixture(root)
            name, _ = self.overlay(root, lock, cache)
            destination = root / 'assets'
            game_assets.restore(lock, cache, destination)
            bundled_assets.verify(destination)
            self.assertEqual((destination / name).read_bytes(), b'largeplus map')
            self.assertEqual((destination / 'music/a').read_bytes(), b'content')

    def test_base_publication_excludes_overlay(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            lock, cache, _ = self.fixture(root)
            name, _ = self.overlay(root, lock, cache)
            destination = root / 'assets'
            game_assets.restore(lock, cache, destination, base_only=True)
            bundled_assets.verify(destination)
            self.assertFalse((destination / name).exists())

    def test_linux_partial_updates_exclude_unchanged_base_assets(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            lock, cache, _ = self.fixture(root)

            def entries():
                return [(name, b'binary') for name in sorted(partial_update.LINUX_REQUIRED)] + [
                    ('assets/' + path.relative_to(root / 'source').as_posix(), path.read_bytes())
                    for path in (root / 'source').rglob('*') if path.is_file()]

            old = entries()
            name, _ = self.overlay(root, lock, cache)
            for architecture in ('x64', 'arm64'):
                with self.subTest(architecture=architecture):
                    def manifest(files, version):
                        return partial_update.parse(partial_update.from_entries(
                            files, version, version, 'linux', architecture,
                            executables=partial_update.LINUX_REQUIRED))
                    plan = partial_update.delta(manifest(old, 'old'), manifest(entries(), 'new'))
                    self.assertEqual(plan['add'], ['assets/' + name])
                    self.assertEqual(plan['replace'], ['assets/' + bundled_assets.MANIFEST])
                    self.assertEqual(plan['remove'], [])
                    self.assertTrue(partial_update.compatible(plan, 'linux'))

    def test_bad_overlay_leaves_existing_assets_untouched(self):
        for extra in ('assets/../../escape', 'assets/LCEReborn.exe', None):
            with self.subTest(extra=extra), tempfile.TemporaryDirectory() as folder:
                root = Path(folder)
                lock, cache, _ = self.fixture(root)
                _, archive = self.overlay(root, lock, cache, extra)
                if extra is None:
                    archive.write_bytes(b'corrupt')
                destination = root / 'assets'
                destination.mkdir()
                (destination / 'keep').write_bytes(b'old')
                with self.assertRaises(ValueError):
                    game_assets.restore(lock, cache, destination)
                self.assertEqual((destination / 'keep').read_bytes(), b'old')
                self.assertFalse((root / 'escape').exists())


if __name__ == '__main__':
    unittest.main()
