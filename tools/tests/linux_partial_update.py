"""Exercise the native Linux updater with local release metadata and HTTP ranges."""

import base64
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path
import random
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import threading

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import partial_update as update
from linux_arch import linux_arch


ARCH = "arm64" if linux_arch() == "aarch64" else "x64"


def run(*args, succeeds=True):
    result = subprocess.run(args, capture_output=True, text=True, timeout=30)
    assert (result.returncode == 0) == succeeds, result.stderr
    return result.stdout


def distribution(root, files, version):
    executables = {"LCEReborn", "LCERebornLauncher", "live/node"}
    for name, data in files.items():
        path = root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        path.chmod(0o755 if name in executables else 0o644)
    manifest = update.from_entries(list(files.items()), version, version, "linux", ARCH, executables)
    (root / update.LOCAL_MANIFEST).write_bytes(manifest)
    return manifest


def portable(exe, work):
    base = work / "base"
    desired = work / "desired"
    assets = work / "release"
    old_files = {"LCEReborn": b"old game", "LCERebornLauncher": b"launcher",
                 "live/node": b"node", "assets/stay": b"unchanged", "assets/remove": b"old"}
    new_files = {**old_files, "LCEReborn": b"new game", "live/node": b"node 2", "assets/added": b"new"}
    del new_files["assets/remove"]
    before = distribution(base, old_files, "v1.0")
    after = distribution(desired, new_files, "v1.1")
    catalog = update.make_catalog(desired, assets, [before])
    entry, = catalog["packages"]
    assert set(entry["replace"]) == {"LCEReborn", "live/node"}
    assert entry["add"] == ["assets/added"] and entry["remove"] == ["assets/remove"]
    names = [f"LCE-Linux-{ARCH}-Install.json", f"LCE-Linux-{ARCH}-Updates.json", entry["name"]]
    metadata = []
    for name in names:
        fp = update.fingerprint(assets / name)
        metadata.append({"name": name, "size": fp["bytes"], "digest": "sha256:" + fp["sha256"],
                         "browser_download_url": f"https://github.com/LCEReborn-Live/LCEReborn/releases/download/v1.1/{name}"})
    (assets / "release.json").write_bytes(update.encode({"tag_name": "v1.1", "draft": False,
                                                         "prerelease": False, "assets": metadata}))
    manifests = []
    for asset in metadata[:2]:
        name = 'v1.1--' + asset['name']
        (assets / name).write_bytes((assets / asset['name']).read_bytes())
        manifests.append({**asset, 'name': name, 'browser_download_url':
            'https://github.com/LCEReborn-Live/LCEReborn/releases/download/update-manifests/' + name})
    (assets / 'manifests-release.json').write_bytes(update.encode({
        'tag_name': 'update-manifests', 'draft': False, 'prerelease': False, 'assets': manifests}))
    assert int(run(exe, "--plan", base, assets, "v1.1")) == entry["bytes"]
    plan = (exe, "--apply", base, assets / entry["name"], entry["sha256"], entry["from"], catalog["target"])

    (base / "settings-local").write_bytes(b"keep me")
    (base / "assets/added").symlink_to(desired / "assets/added")
    run(*plan, succeeds=False)
    (base / "assets/added").unlink()
    run(*plan[:-3], "0" * 64, entry["from"], catalog["target"], succeeds=False)
    assert (base / "LCEReborn").read_bytes() == old_files["LCEReborn"]
    assert (base / update.LOCAL_MANIFEST).read_bytes() == before

    stage = base / ".lce-txn-test01"
    (stage / "old").mkdir(parents=True)
    shutil.copy2(base / "LCEReborn", stage / "old/LCEReborn")
    (base / "LCEReborn").write_bytes(new_files["LCEReborn"])
    (base / "assets/added").write_bytes(new_files["assets/added"])
    journal = base / ".lce-update.json"
    journal.write_bytes(update.encode({"directory": stage.name, "base": base64.b64encode(before).decode(),
                                       "target": base64.b64encode(after).decode()}))
    run(exe, "--recover", base)
    assert not journal.exists() and not (base / "assets/added").exists()
    assert (base / "LCEReborn").read_bytes() == old_files["LCEReborn"]

    unchanged = (base / "assets/stay").stat().st_ino
    run(*plan)
    run(*plan)
    assert (base / update.LOCAL_MANIFEST).read_bytes() == after
    assert (base / "assets/stay").stat().st_ino == unchanged
    assert (base / "settings-local").read_bytes() == b"keep me"
    assert not (base / "assets/remove").exists() and not journal.exists()
    for name, data in new_files.items():
        assert (base / name).read_bytes() == data
        actual_mode = (base / name).stat().st_mode & 0o777
        assert actual_mode == (desired / name).stat().st_mode & 0o777, (name, oct(actual_mode))
    print("PASS: Linux portable plans and applies a verified delta, keeps modes and rolls back an interrupted update")

    archive = work / "portable.tar.gz"
    with tarfile.open(archive, "w:gz") as package:
        package.add(desired, arcname="LCEReborn")
    (base / "LCEReborn").write_bytes(b"locally modified binary")
    (base / "LCERebornLauncher").unlink()
    command = (exe, "--portable", base, archive)
    run(*command, "0" * 64, "v1.1", succeeds=False)
    assert (base / "LCEReborn").read_bytes() == b"locally modified binary"
    digest = update.fingerprint(archive)["sha256"]
    run(*command, digest, "v1.1")
    for name, data in new_files.items():
        assert (base / name).read_bytes() == data
    assert (base / "LCERebornLauncher").stat().st_mode & 0o111
    assert (base / "settings-local").read_bytes() == b"keep me" and not journal.exists()
    print("PASS: full Linux portable archive restores modified and missing files with a same-version manifest")


def appimage(exe, work):
    block = update.IMAGE_BLOCK_SIZE
    rng = random.Random(317)
    first, second, third = (rng.randbytes(block) for _ in range(3))
    tail = rng.randbytes(810)
    old = b"moved" + first + second + third + tail
    new = first + rng.randbytes(block) + third + tail
    original = work / "installed.AppImage"
    target = work / "release.AppImage"
    original.write_bytes(old)
    original.chmod(0o751)
    target.write_bytes(new)
    manifest = work / "appimage.json"
    manifest.write_bytes(update.image_manifest(target, "v1.1", ARCH))
    requests = []

    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            if self.path == "/redirect":
                self.send_response(302)
                self.send_header("Location", "/good")
                self.end_headers()
                return
            if self.path in ("/full", "/full-bad"):
                self.send_response(200)
                self.send_header("Content-Length", str(len(new)))
                self.end_headers()
                self.wfile.write(new if self.path == "/full" else bytes(len(new)))
                return
            match = re.fullmatch(r"bytes=(\d+)-(\d+)", self.headers.get("Range", ""))
            assert match, self.headers
            start, end = map(int, match.groups())
            requests.append((start, end))
            if self.path == "/ignore-range":
                self.send_response(200)
                self.send_header("Content-Length", str(len(new)))
                self.end_headers()
                self.wfile.write(new[:256])
                return
            if self.path == "/wrong-range":
                start -= 1
            self.send_response(206)
            self.send_header("Content-Range", f"bytes {start}-{end}/{len(new)}")
            self.send_header("Content-Length", str(end - start + 1))
            self.end_headers()
            data = new[start:end + 1]
            self.wfile.write(bytes(len(data)) if self.path == "/bad-hash" else data)

        def log_message(self, *args):
            pass

    with HTTPServer(("127.0.0.1", 0), Handler) as server:
        worker = threading.Thread(target=server.serve_forever, daemon=True)
        worker.start()
        try:
            url = f"http://127.0.0.1:{server.server_port}"
            for endpoint in ("ignore-range", "wrong-range", "bad-hash", "redirect"):
                succeeds = endpoint == "redirect"
                result = run(exe, "--appimage", original, manifest, "v1.1", f"{url}/{endpoint}",
                             str(len(new)), update.sha(new), succeeds=succeeds)
                assert original.read_bytes() == (new if succeeds else old)
                assert original.stat().st_mode & 0o777 == 0o751
            assert int(result) == block
            assert requests == [(block, 2 * block - 1)] * 4
            original.write_bytes(old)
            for endpoint in ("full-bad", "full"):
                succeeds = endpoint == "full"
                run(exe, "--full-appimage", original, "v1.1", f"{url}/{endpoint}", str(len(new)), update.sha(new),
                    succeeds=succeeds)
                assert original.read_bytes() == (new if succeeds else old)
                assert original.stat().st_mode & 0o777 == 0o751
            assert list(work.glob(".lce-image-*")) == []
        finally:
            server.shutdown()
            worker.join()
    print("PASS: AppImage reuses shifted blocks, downloads one changed range, rejects invalid replies and preserves mode")
    print("PASS: full AppImage download rejects an incorrect hash and atomically replaces a modified image")


if __name__ == "__main__":
    executable = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        portable(executable, work)
        appimage(executable, work)
