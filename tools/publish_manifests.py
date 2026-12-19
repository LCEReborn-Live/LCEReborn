"""Publish verified update metadata separately from versioned binary releases."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile

PATTERN = re.compile(r'^LCE-(?:Windows(?:-x64)?|Linux-(?:x64|arm64))-(?:Install|Updates|AppImage)\.json$')


def gh(repo, *args):
    return subprocess.check_output(['gh', *args, '--repo', repo], text=True)


def publish(root, tag, repo):
    if not re.fullmatch(r'v[0-9][A-Za-z0-9.+-]*', tag):
        raise ValueError('Expected a versioned release tag')
    release = json.loads(gh(repo, 'release', 'view', tag, '--json', 'isDraft,assets'))
    if release['isDraft']:
        raise ValueError('Publish binaries before update metadata')
    try:
        existing = json.loads(gh(repo, 'release', 'view', 'update-manifests', '--json', 'assets'))
    except subprocess.CalledProcessError:
        gh(repo, 'release', 'create', 'update-manifests', '--target', os.environ['GITHUB_SHA'],
           '--title', 'Update manifests', '--notes', 'Verified update metadata. Binary packages remain in versioned releases.',
           '--latest=false')
        existing = {'assets': []}
    hashes = {a['name']: a.get('digest') for a in existing['assets']}
    files = [p for p in root.rglob('*.json') if PATTERN.fullmatch(p.name)]
    if not files:
        raise ValueError('No update manifests found')
    with tempfile.TemporaryDirectory() as temporary:
        # Retain versioned-release copies for existing clients, while keeping
        # all update payloads in the permanent metadata release too.
        for path in root.rglob('*.lcepatch'):
            asset = next((a for a in release['assets'] if a['name'] == path.name), {})
            digest = 'sha256:' + hashlib.sha256(path.read_bytes()).hexdigest()
            if asset.get('size') != path.stat().st_size or asset.get('digest') != digest:
                raise ValueError('Published patch does not match local payload: ' + path.name)
            if hashes.get(path.name) != digest:
                gh(repo, 'release', 'upload', 'update-manifests', str(path), '--clobber')
        for path in files:
            raw = path.read_bytes()
            data = json.loads(raw)
            if data.get('version') != tag:
                raise ValueError('Manifest version mismatch: ' + str(path))
            binaries = {a['name']: a for a in release['assets']}
            referenced = data.get('packages', []) if path.name.endswith('-Updates.json') else []
            if path.name.endswith('-AppImage.json'):
                referenced = [{'name': data['asset'], 'bytes': data['bytes'], 'sha256': data['sha256']}]
            for package in referenced:
                asset = binaries.get(package['name'], {})
                if (asset.get('size') != package['bytes']
                        or asset.get('digest') != 'sha256:' + package['sha256']):
                    raise ValueError('Published package does not match manifest: ' + package['name'])
            name = tag + '--' + path.name
            digest = 'sha256:' + hashlib.sha256(raw).hexdigest()
            if hashes.get(name) == digest:
                continue
            staged = Path(temporary) / name
            staged.write_bytes(raw)
            gh(repo, 'release', 'upload', 'update-manifests', str(staged), '--clobber')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    parser.add_argument('--tag', required=True)
    parser.add_argument('--repo', required=True)
    args = parser.parse_args()
    publish(args.root, args.tag, args.repo)
    from publish_release_catalog import main as publish_catalog
    os.environ['GITHUB_REPOSITORY'] = args.repo
    publish_catalog()
