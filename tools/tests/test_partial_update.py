"""Exercise the production Windows helper with disposable portable and Inno installs."""

import argparse
import base64
import contextlib
import ctypes
from ctypes import wintypes
from http.server import BaseHTTPRequestHandler, HTTPServer
import json
import os
from pathlib import Path
import shutil
import socket
import struct
import subprocess
import sys
import threading
import uuid
import winreg
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import partial_update as update


JOURNAL = ".lce-update.json"
UNINSTALL = r"Software\Microsoft\Windows\CurrentVersion\Uninstall"


def put(root, relative, data):
    path = root / relative
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)


def snapshot(root):
    return {path.relative_to(root).as_posix(): update.fingerprint(path)
            for path in root.rglob("*") if path.is_file()}


def save_manifest(root, version):
    data = update.from_folder(root, version, "fixture-" + version)
    put(root, update.LOCAL_MANIFEST, data)
    return data


def apply(helper, root, package, catalog, entry, succeeds=True):
    run = subprocess.run([str(helper), "--apply-local", str(root), "0", entry["sha256"], entry["from"],
                          catalog["target"], str(package)], capture_output=True, timeout=90)
    assert (run.returncode == 0) == succeeds, (run.returncode, run.stderr.decode(errors="replace"))
    return run.stderr


@contextlib.contextmanager
def deny_replace(path):
    windows = ctypes.WinDLL("kernel32", use_last_error=True)
    windows.CreateFileW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, wintypes.LPVOID,
                                    wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE]
    windows.CreateFileW.restype = wintypes.HANDLE
    windows.CloseHandle.argtypes = [wintypes.HANDLE]
    # Share reads and writes but deny renaming/deleting this file.
    handle = windows.CreateFileW(str(path), 0x80000000, 3, None, 3, 0, None)
    if handle == wintypes.HANDLE(-1).value:
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        yield
    finally:
        windows.CloseHandle(handle)


def transfers(exe, work):
    body = b"verified update package" * 4096
    digest = update.sha(body)

    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            self.send_response(200)
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            if self.path == "/cut":
                self.wfile.write(body[:1000])
                self.connection.shutdown(socket.SHUT_WR)
            else:
                self.wfile.write(body)

        def log_message(self, *args):
            pass

    with HTTPServer(("127.0.0.1", 0), Handler) as server:
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            for suffix, check, expected in (("cut", digest, False), ("bad-sha", "0" * 64, False),
                                            ("good", digest, True)):
                file = work / (suffix + ".download")
                run = subprocess.run([str(exe), f"http://127.0.0.1:{server.server_port}/{suffix}",
                                      str(file), str(len(body)), check], capture_output=True, timeout=20)
                assert (run.returncode == 0) == expected, run.stderr
                assert file.exists() == expected
                if expected:
                    assert file.read_bytes() == body
        finally:
            server.shutdown()
            thread.join()
    print("PASS: Windows network transfer rejects interrupted and bad-hash downloads, accepts a verified transfer")


def preview(exe, source, target, artifact, catalog, entry):
    before = snapshot(source), snapshot(target)
    plan = subprocess.check_output([sys.executable, str(Path(update.__file__)), "plan", str(source), str(target)])
    assert json.loads(plan)["packages"] == [entry]
    assert (snapshot(source), snapshot(target)) == before

    tag = catalog["version"]
    url = f"https://github.com/LCEReborn-Live/LCEReborn/releases/download/{tag}/"
    assets = []
    for name in (update.RELEASE_MANIFEST, update.CATALOG, entry["name"]):
        fingerprint = update.fingerprint(artifact / name)
        assets.append({"name": name, "browser_download_url": url + name,
                       "size": fingerprint["bytes"], "digest": "sha256:" + fingerprint["sha256"]})
    release = {"tag_name": tag, "draft": False, "prerelease": False, "assets": assets}
    manifests = []
    for asset in assets[:2]:
        name = tag + '--' + asset['name']
        (artifact / name).write_bytes((artifact / asset['name']).read_bytes())
        manifests.append({**asset, 'name': name, 'browser_download_url':
            'https://github.com/LCEReborn-Live/LCEReborn/releases/download/update-manifests/' + name})
    (artifact / 'manifests-release.json').write_bytes(update.encode({
        'tag_name': 'update-manifests', 'draft': False, 'prerelease': False, 'assets': manifests}))
    release_file = artifact / "release.json"
    args = [str(exe), "--plan", str(source), str(artifact), tag]
    try:
        release_file.write_bytes(update.encode(release))
        assert int(subprocess.check_output(args, timeout=30)) == entry["bytes"]
        for key, bad_value in (("digest", "sha256:" + "0" * 64),
                               ("browser_download_url", "http://example.test/patch")):
            official = assets[-1][key]
            assets[-1][key] = bad_value
            release_file.write_bytes(update.encode(release))
            assert subprocess.run(args, capture_output=True, timeout=30).returncode == 1
            assets[-1][key] = official
        release["prerelease"] = True
        release_file.write_bytes(update.encode(release))
        assert subprocess.run(args, capture_output=True, timeout=30).returncode == 1
    finally:
        release_file.unlink()
    assert (snapshot(source), snapshot(target)) == before
    print("PASS: read-only preview selects the verified package and rejects changed metadata and prereleases")


def inno_install(inno, source, root, output, identifier, version, installed_name="LCEReborn Live"):
    output.mkdir(parents=True, exist_ok=True)
    script = output / "fixture.iss"
    script.write_text(fr"""[Setup]
AppId={identifier}
AppName={installed_name}
AppVersion={version}
DefaultDirName={root}
PrivilegesRequired=lowest
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
DisableDirPage=yes
DisableProgramGroupPage=yes
CloseApplications=no
Compression=none
OutputDir={output}
OutputBaseFilename=FixtureSetup
[Files]
Source: "{source}\*"; DestDir: "{{app}}"; Flags: ignoreversion recursesubdirs createallsubdirs
""", encoding="utf-8-sig")
    result = subprocess.run([str(inno), "/Qp", str(script)], capture_output=True, timeout=180)
    assert result.returncode == 0, (result.stdout, result.stderr)
    return output / "FixtureSetup.exe"


def test_install(inno, helper, work, source, artifact, catalog, entry):
    root = work / "Установленная копия"
    identifier = "LCEReborn-Update-Test-" + uuid.uuid4().hex
    key = UNINSTALL + "\\" + identifier + "_is1"
    setup = inno_install(inno, source, root, work / "setup", identifier, "1.4.0")
    try:
        subprocess.run([str(setup), "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART"], check=True, timeout=90)
        put(root, "saves/world.bin", b"installed world")
        apply(helper, root, artifact / entry["name"], catalog, entry)
        assert (root / "saves/world.bin").read_bytes() == b"installed world"
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, key, 0, winreg.KEY_READ | winreg.KEY_WOW64_64KEY) as registry:
            assert winreg.QueryValueEx(registry, "DisplayVersion")[0] == catalog["version"].removeprefix("v")
            assert Path(winreg.QueryValueEx(registry, "InstallLocation")[0]).resolve() == root.resolve()
    finally:
        with contextlib.suppress(FileNotFoundError):
            winreg.DeleteKeyEx(winreg.HKEY_CURRENT_USER, key, winreg.KEY_WOW64_64KEY)
    print("PASS: real Inno installation in a Cyrillic directory, per-copy DisplayVersion updated")


def portable_tests(helper, work, source, target, artifact, catalog, entry):
    root = work / "Portable копия"
    shutil.copytree(source, root)
    personal = {"saves/world.bin": b"world", "launcher.ini": b"settings", "launcher_profiles.json": b"profiles",
                "live/live-private.json": b"token", "resources/unknown.txt": b"custom", "packs/Custom/readme": b"pack"}
    for name, contents in personal.items():
        put(root, name, contents)
    initial = snapshot(root)
    package = artifact / entry["name"]

    damaged = work / "bad.lcepatch"
    for data in (package.read_bytes()[:-5], b"bad" + package.read_bytes()):
        damaged.write_bytes(data)
        apply(helper, root, damaged, catalog, entry, succeeds=False)
        assert snapshot(root) == initial
    data = package.read_bytes()
    header_size = struct.unpack_from(">I", data, len(update.MAGIC))[0]
    start = len(update.MAGIC) + 4
    header = json.loads(data[start:start + header_size])
    header["write"].append("../unexpected.txt")
    invalid = update.encode(header)
    traversal = update.MAGIC + struct.pack(">I", len(invalid)) + invalid + data[start + header_size:]
    for payload in (data[:-5], traversal):
        damaged.write_bytes(payload)
        apply(helper, root, damaged, catalog, {**entry, "sha256": update.sha(payload)}, succeeds=False)
        assert snapshot(root) == initial
        assert not (work / "unexpected.txt").exists()
    for data in (None, b"modified"):
        path = root / "assets/terrain.txt"
        if data is None:
            path.unlink()
        else:
            path.write_bytes(data)
        damaged_root = snapshot(root)
        apply(helper, root, package, catalog, entry, succeeds=False)
        assert snapshot(root) == damaged_root
        shutil.copyfile(source / "assets/terrain.txt", path)

    collision = root / "resources/added.txt"
    collision.write_bytes(b"user file with the same name")
    with_collision = snapshot(root)
    apply(helper, root, package, catalog, entry, succeeds=False)
    assert snapshot(root) == with_collision
    collision.unlink()

    with deny_replace(root / "live/agent.js"):
        error = apply(helper, root, package, catalog, entry, succeeds=False)
        assert b"Could not replace" in error, error
        assert snapshot(root) == initial
    print("PASS: invalid archive hash, truncated payload, path traversal, missing file, conflicts and locked-file rollback")

    # Model a process interrupted after its atomic replacements and deletion,
    # but before it could commit the new manifest. Run the production recovery.
    staged = root / ".lce-txn-AbC123"
    for name in entry["replace"] + entry["remove"]:
        put(staged, "old/" + name, (root / name).read_bytes())
    for name in entry["add"] + entry["replace"]:
        put(root, name, (target / name).read_bytes())
    for name in entry["remove"]:
        (root / name).unlink()
    put(root, JOURNAL, update.encode({"directory": staged.name,
        "base": base64.b64encode((source / update.LOCAL_MANIFEST).read_bytes()).decode(),
        "target": base64.b64encode((target / update.LOCAL_MANIFEST).read_bytes()).decode()}))
    subprocess.run([str(helper), "--recover-local", str(root), "0"], check=True, timeout=45)
    assert snapshot(root) == initial
    print("PASS: interrupted replacement recovers on next launch without a mixed install")

    apply(helper, root, package, catalog, entry)
    expected = snapshot(target)
    expected.update({name: {"bytes": len(data), "sha256": update.sha(data)} for name, data in personal.items()})
    assert snapshot(root) == expected
    apply(helper, root, package, catalog, entry)
    assert snapshot(root) == expected
    print("PASS: portable skips a version, repeats safely, and keeps all personal files")

def full_portable(exe, work, target, version):
    root = work / "Full portable"
    shutil.copytree(target, root)
    put(root, "saves/world.bin", b"keep this world")
    put(root, "LCEReborn.exe", b"locally modified binary")
    (root / "LCERebornUpdateHelper.exe").unlink()
    before = snapshot(root)

    archive = work / "portable.zip"
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as package:
        for path in target.rglob("*"):
            if path.is_file():
                package.write(path, path.relative_to(target).as_posix())
    digest = update.fingerprint(archive)["sha256"]
    command = [str(exe), "--portable", str(root), str(archive)]
    assert subprocess.run([*command, "0" * 64, version], timeout=30).returncode == 1
    assert snapshot(root) == before
    with deny_replace(root / "LCEReborn.exe"):
        assert subprocess.run([*command, digest, version], timeout=30).returncode == 1
        assert snapshot(root) == before
    (root / update.LOCAL_MANIFEST).unlink()
    subprocess.run([*command, digest, version], check=True, timeout=30)
    expected = snapshot(target)
    expected["saves/world.bin"] = update.fingerprint(root / "saves/world.bin")
    assert snapshot(root) == expected
    assert (root / "saves/world.bin").read_bytes() == b"keep this world"
    print("PASS: full Windows portable archive repairs missing and modified files, preserves saves and rolls back")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--inno", type=Path)
    args = parser.parse_args()
    build, work = args.build.resolve(), args.out.resolve()
    work.mkdir(parents=True, exist_ok=False)
    helper = build / "LCERebornUpdateHelper.exe"
    source, middle, target = [work / name for name in ("1.4.0", "1.4.1", "1.4.2")]
    source.mkdir()
    for name in ("LCERebornLauncher.exe", "LCERebornUpdateHelper.exe", "Qt6Core.dll"):
        shutil.copyfile(build / name, source / name)
    put(source, "LCEReborn.exe", b"game executable fixture")
    put(source, "live/agent.js", b"old agent\n")
    put(source, "assets/terrain.txt", b"old texture data")
    put(source, "assets/music/unchanged.bin", b"unchanged music" * 65536)
    put(source, "resources/removed.txt", b"obsolete")
    old = save_manifest(source, "v1.4.0")
    shutil.copytree(source, middle)
    put(middle, "live/agent.js", b"intermediate agent\n")
    intermediate = save_manifest(middle, "v1.4.1")
    shutil.copytree(middle, target)
    put(target, "assets/terrain.txt", b"updated texture data")
    put(target, "resources/added.txt", b"new resource")
    (target / "resources/removed.txt").unlink()
    save_manifest(target, "v1.4.2")

    artifact = work / "packages"
    catalog = update.make_catalog(target, artifact, [old, intermediate])
    skipped, direct = catalog["packages"]
    assert "assets/music/unchanged.bin" not in skipped["replace"]
    preview(build / "LCERebornUpdateTransferTest.exe", source, target, artifact, catalog, skipped)
    portable_tests(helper, work, source, target, artifact, catalog, skipped)
    full_portable(build / "LCERebornUpdateTransferTest.exe", work, target, catalog["version"])
    consecutive = work / "Next версия"
    shutil.copytree(middle, consecutive)
    apply(helper, consecutive, artifact / direct["name"], catalog, direct)
    assert snapshot(consecutive) == snapshot(target)
    wrong = work / "Wrong source"
    shutil.copytree(source, wrong)
    apply(helper, wrong, artifact / direct["name"], catalog, direct, succeeds=False)
    assert snapshot(wrong) == snapshot(source)
    print("PASS: next version and wrong base rejection")
    transfers(build / "LCERebornUpdateTransferTest.exe", work)
    if args.inno:
        test_install(args.inno.resolve(), helper, work, source, artifact, catalog, skipped)
    print(json.dumps(catalog, indent=2))


if __name__ == "__main__":
    main()
