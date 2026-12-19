"""Recover exact Windows inventories from release assets or successful CI artifacts."""
import json
import hashlib
from pathlib import Path
import subprocess
import tempfile

from publish_manifests import PATTERN, gh, publish

REPO = 'LCEReborn-Live/LCEReborn'


def main():
    pages = json.loads(subprocess.check_output([
        'gh', 'api', '--paginate', '--slurp', f'repos/{REPO}/releases?per_page=100'], text=True))
    for release in (r for page in pages for r in page):
        tag = release['tag_name']
        if release['draft'] or not tag.startswith('v'):
            continue
        names = {a['name'] for a in release['assets']}
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            published_names = [name for name in names if PATTERN.fullmatch(name)]
            for name in published_names:
                gh(REPO, 'release', 'download', tag, '--pattern', name, '--dir', folder)
            if published_names:
                publish(root, tag, REPO)
                print(f'{tag}: attached metadata published', flush=True)
            if 'LCE-Windows-Install.json' not in names and any(n.startswith('LCEReborn-Live-Portable-') for n in names):
                runs = json.loads(gh(REPO, 'run', 'list', '--workflow', 'windows-release.yml',
                    '--branch', tag, '--status', 'success', '--limit', '1', '--json', 'databaseId'))
                if not runs:
                    print(f'{tag}: no successful tag run; skipped', flush=True)
                    continue
                gh(REPO, 'run', 'download', str(runs[0]['databaseId']),
                   '--name', 'LCEReborn-Live-Windows', '--dir', folder)
                # Restore missing referenced payloads only from exact CI bytes.
                for catalog in root.rglob('LCE-Windows-Updates.json'):
                    data = json.loads(catalog.read_bytes())
                    if data.get('version') != tag:
                        raise ValueError('Recovered catalog version mismatch: ' + tag)
                    for package in data.get('packages', []):
                        if package['name'] in names:
                            continue
                        matches = list(root.rglob('*.lcepatch'))
                        payload = next((p for p in matches if p.name == package['name']), None)
                        if payload is None or payload.stat().st_size != package['bytes'] or hashlib.sha256(payload.read_bytes()).hexdigest() != package['sha256']:
                            raise ValueError('Cannot recover referenced patch: ' + package['name'])
                        gh(REPO, 'release', 'upload', tag, str(payload))
                        names.add(package['name'])
                        print(f'{tag}: restored {payload.name}', flush=True)
                for payload in root.rglob('*.lcepatch'):
                    if payload.name not in names:
                        payload.unlink()
            elif not published_names:
                continue
            if not list(root.rglob('LCE-Windows-Install.json')):
                print(f'{tag}: no Windows inventory in source; skipped', flush=True)
                continue
            publish(root, tag, REPO)
            print(f'{tag}: Windows metadata published', flush=True)


if __name__ == '__main__':
    main()
