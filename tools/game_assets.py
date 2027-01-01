"""Publish and restore verified, reproducible game asset archives."""
import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import shutil
import subprocess
import tempfile
from urllib.request import urlopen
import zipfile

from bundled_assets import verify

REPO = "LCEReborn-Live/LCEReborn"
BASE = f"https://github.com/{REPO}/releases/download/game-assets/"


def digest(path):
    with Path(path).open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def gh(*args):
    return subprocess.check_output(['gh', *args, '--repo', REPO], text=True)


def publish(root, output):
    files = verify(root)
    inventory = {name: digest(path) for path, name in files}
    content = hashlib.sha256(json.dumps(inventory, sort_keys=True).encode()).hexdigest()
    output.mkdir(parents=True, exist_ok=True)
    try:
        release = json.loads(gh('release', 'view', 'game-assets', '--json', 'assets'))
    except subprocess.CalledProcessError:
        gh('release', 'create', 'game-assets', '--target', os.environ['GITHUB_SHA'],
           '--title', 'Game assets', '--notes', 'Redistribution-authorized game content. Managed by CI.',
           '--latest=false')
        release = {'assets': []}
    descriptor = output / 'game-assets.json'
    # A content-addressed descriptor avoids recompressing or uploading unchanged content.
    remote = f'{content}.json'
    if any(a['name'] == remote for a in release['assets']):
        gh('release', 'download', 'game-assets', '--pattern', remote, '--dir', str(output), '--clobber')
        shutil.copyfile(output / remote, descriptor)
        print('Asset inventory unchanged; compression and upload skipped.')
        return
    archive = output / 'assets.zip'
    with zipfile.ZipFile(archive, 'w', compression=zipfile.ZIP_DEFLATED, compresslevel=9) as target:
        for path, name in sorted(files, key=lambda item: item[1]):
            info = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o100644 << 16
            with open(path, 'rb') as source, target.open(info, 'w', force_zip64=True) as destination:
                shutil.copyfileobj(source, destination)
    sha = digest(archive)
    immutable = output / f'assets-{sha}.zip'
    shutil.copyfile(archive, immutable)
    data = {'schema': 1, 'sha256': sha, 'bytes': archive.stat().st_size,
            'content': content, 'url': BASE + immutable.name, 'permanent_url': BASE + 'assets.zip'}
    descriptor.write_text(json.dumps(data, indent=2) + '\n', encoding='utf-8')
    (output / remote).write_bytes(descriptor.read_bytes())
    checksum = output / 'assets.zip.sha256'
    checksum.write_text(f'{sha}  assets.zip\n', encoding='ascii')
    gh('release', 'upload', 'game-assets', str(immutable), str(output / remote))
    gh('release', 'upload', 'game-assets', str(archive), str(checksum), str(descriptor), '--clobber')


def restore(lock, cache, destination, base_only=False):
    data = json.loads(lock.read_text(encoding='utf-8'))
    layers = [(data, 'assets')]
    if not base_only:
        layers.extend((overlay, 'battle-largeplus') for overlay in data.get('overlays', []))
    cache.mkdir(parents=True, exist_ok=True)
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=destination.parent) as staging:
        staging = Path(staging)
        for layer, prefix in layers:
            sha = layer['sha256']
            if layer['schema'] != 1 or len(sha) != 64 or any(c not in '0123456789abcdef' for c in sha):
                raise ValueError('Invalid game asset lock')
            if layer['url'] != BASE + f'{prefix}-{sha}.zip':
                raise ValueError('Unexpected game asset URL')
            archive = cache / f'{sha}.zip'
            if not archive.exists():
                partial = archive.with_suffix('.part')
                with urlopen(layer['url'], timeout=120) as source, partial.open('wb') as target:
                    shutil.copyfileobj(source, target)
                partial.replace(archive)
            if archive.stat().st_size != layer['bytes'] or digest(archive) != sha:
                archive.unlink()
                raise ValueError('Game asset archive SHA-256/size mismatch')
            with zipfile.ZipFile(archive) as source:
                names = set()
                for entry in source.infolist():
                    path = PurePosixPath(entry.filename)
                    if (path.is_absolute() or '..' in path.parts or not path.parts
                            or path.parts[0] != 'assets' or '\\' in entry.filename
                            or ':' in entry.filename or entry.filename.casefold() in names
                            or (entry.external_attr >> 16) & 0o170000 == 0o120000):
                        raise ValueError('Unsafe or duplicate game asset path: ' + entry.filename)
                    if prefix == 'battle-largeplus' and not (
                            entry.filename == 'assets/.bundle-manifest.json'
                            or (len(path.parts) == 6 and path.parts[:3] == ('assets', 'WiiU', 'DLC')
                                and path.parts[-2] == 'Data' and path.name.endswith('Huge_MG01.mcs'))):
                        raise ValueError('Unexpected map overlay entry: ' + entry.filename)
                    names.add(entry.filename.casefold())
                source.extractall(staging)
            verify(staging / 'assets')
        if destination.exists():
            shutil.rmtree(destination)
        shutil.move(str(staging / 'assets'), destination)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('command', choices=('publish', 'restore'))
    parser.add_argument('--assets', type=Path, default=Path('assets'))
    parser.add_argument('--lock', type=Path, default=Path('resources/game-assets.json'))
    parser.add_argument('--cache', type=Path, default=Path('build/asset-cache'))
    parser.add_argument('--output', type=Path, default=Path('build/game-assets'))
    parser.add_argument('--base-only', action='store_true', help='Restore without map overlays for base publication')
    args = parser.parse_args()
    if args.command == 'publish':
        publish(args.assets, args.output)
    else:
        restore(args.lock, args.cache, args.assets, args.base_only)


if __name__ == '__main__':
    main()
