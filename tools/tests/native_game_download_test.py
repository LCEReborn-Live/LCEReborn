"""Run the launcher's actual downloader and importer against a local range-capable server."""
import functools
import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from zipfile import ZipFile, ZIP_DEFLATED


def make_dump(version, unsafe=False):
    entries = {'code/bin': b'code', 'content/Common/Media/MediaWiiU.arc': b'archive',
               'content/music/file': b'music', 'content/WiiU/file': str(version).encode(),
               'meta/meta.xml': f'<menu><title_id>00050000101D9D00</title_id><title_version>{version}</title_version></menu>'.encode()}
    if unsafe:
        entries['../unexpected'] = b'invalid path'
    data = io.BytesIO()
    with ZipFile(data, 'w', ZIP_DEFLATED) as archive:
        for name, value in entries.items():
            archive.writestr('title/' + name, value)
    return data.getvalue(), sum(map(len, entries.values()))


class Source(BaseHTTPRequestHandler):
    def do_GET(self):
        data = self.server.dumps[self.path.strip('/')][0]
        offset = int(self.headers.get('Range', 'bytes=0-')[6:-1])
        self.server.requests.append((self.path, offset))
        self.send_response(206 if offset else 200)
        if offset:
            self.send_header('Content-Range', f'bytes {offset}-{len(data)-1}/{len(data)}')
        self.send_header('Content-Length', str(len(data)-offset))
        self.end_headers()
        self.wfile.write(data[offset:])

    def log_message(self, *_):
        pass


def run(executable):
    with tempfile.TemporaryDirectory() as dirname, ThreadingHTTPServer(('127.0.0.1', 0), Source) as server:
        temp = Path(dirname)
        data = temp / 'build/game-download-check'
        data.mkdir(parents=True)
        binary = temp / executable.name
        shutil.copyfile(executable, binary)
        binary.chmod(0o755)
        resources = temp / 'resources'
        resources.mkdir()
        server.dumps = {'base': make_dump(1), 'update': make_dump(688)}
        server.requests = []
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        env = os.environ.copy()
        for var in ('PATH', 'LD_LIBRARY_PATH'):
            env[var] = os.pathsep.join((str(executable.parent), str(executable.parent/'lib'), env.get(var, '')))
        def manifest():
            sources = {'schema': 1}
            for key, (archive, length) in server.dumps.items():
                sources[key] = {'titleId': '00050000101D9D00', 'version': 1 if key == 'base' else 688,
                                'url': f'http://127.0.0.1:{server.server_port}/{key}', 'size': len(archive),
                                'unpackedBytes': length, 'sha256': hashlib.sha256(archive).hexdigest()}
            (resources/'game-downloads.json').write_text(json.dumps(sources))
            return sources
        call = functools.partial(subprocess.run, [str(binary), str(data)], env=env, timeout=25,
                                 capture_output=True, text=True)
        try:
            sources = manifest()
            cache = data / 'downloads/game-files' / sources['base']['sha256']
            cache.mkdir(parents=True)
            (cache/'archive.zip.part').write_bytes(server.dumps['base'][0][:37])
            for _ in range(2):
                result = call()
                assert result.returncode == 0, result.stderr
            assert server.requests == [('/base', 37), ('/update', 0)], server.requests
            server.dumps['base'] = make_dump(1, unsafe=True)
            manifest()
            result = call()
            assert result.returncode == 1 and 'unsafe' in result.stderr.lower(), result.stderr
            print('Native setup passed: HTTP resume, both SHA-256 checks, ZIP extraction, import, cached restart, unsafe path rejection.')
        finally:
            server.shutdown()
            thread.join()


if __name__ == '__main__':
    run(Path(sys.argv[1]).resolve())
