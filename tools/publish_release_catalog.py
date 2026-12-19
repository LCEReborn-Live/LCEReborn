"""Publish public release discovery data without requiring client API calls."""
import json
import os
from pathlib import Path
import subprocess
import tempfile


def main():
    repo = os.environ['GITHUB_REPOSITORY']
    pages = json.loads(subprocess.check_output([
        'gh', 'api', '--paginate', '--slurp', f'repos/{repo}/releases?per_page=100'], text=True))
    result = []
    for release in (r for page in pages for r in page):
        if release['draft']:
            continue
        assets = [{k: asset.get(k) for k in ('name', 'browser_download_url', 'size', 'digest')}
                  for asset in release['assets'] if asset['name'] != 'release-catalog.json']
        result.append(dict(tag_name=release['tag_name'], draft=False,
                           prerelease=release['prerelease'], assets=assets))
    if not any(r['tag_name'] == 'update-manifests' for r in result):
        raise ValueError('Permanent manifest release is missing')
    data = json.dumps(result, separators=(',', ':')).encode()
    if len(data) > 16 * 1024 * 1024:
        raise ValueError('Catalog exceeds installer limit')
    with tempfile.TemporaryDirectory() as folder:
        path = Path(folder) / 'release-catalog.json'
        path.write_bytes(data)
        subprocess.run(['gh', 'release', 'upload', 'update-manifests', str(path),
                        '--repo', repo, '--clobber'], check=True)


if __name__ == '__main__':
    main()
