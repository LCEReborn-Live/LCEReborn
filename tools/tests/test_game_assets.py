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


if __name__ == '__main__':
    unittest.main()
