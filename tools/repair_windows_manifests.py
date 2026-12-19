"""Recover exact Windows inventories from release assets or successful CI artifacts."""
import json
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
                # Historical CI artifacts may contain patches not shipped in
                # that release. Recover metadata only; publish() still checks
                # every catalog reference against the actual release assets.
                for payload in root.rglob('*.lcepatch'):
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
