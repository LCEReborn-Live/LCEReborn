"""Copy historical update manifests to the permanent release, verifying every byte."""
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
from urllib.request import urlopen

from publish_manifests import PATTERN, gh, publish


def main():
    repo = 'LCEReborn-Live/LCEReborn'
    pages = json.loads(subprocess.check_output([
        'gh', 'api', '--paginate', '--slurp', f'repos/{repo}/releases?per_page=100'], text=True))
    for release in [item for page in pages for item in page]:
        if release['draft'] or not release['tag_name'].startswith('v'):
            continue
        assets = [a for a in release['assets'] if PATTERN.fullmatch(a['name'])]
        if not assets:
            continue
        with tempfile.TemporaryDirectory() as folder:
            for asset in assets:
                with urlopen(asset['browser_download_url'], timeout=120) as response:
                    data = response.read(32 * 1024 * 1024 + 1)
                if (len(data) != asset['size'] or asset.get('digest') !=
                        'sha256:' + hashlib.sha256(data).hexdigest()):
                    raise ValueError('Historical manifest integrity mismatch')
                (Path(folder) / asset['name']).write_bytes(data)
            publish(Path(folder), release['tag_name'], repo)
            for asset in assets:
                gh(repo, 'release', 'delete-asset', release['tag_name'], asset['name'], '--yes')


if __name__ == '__main__':
    main()
