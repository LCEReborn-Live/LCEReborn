#!/usr/bin/env python3
"""Prepare and verify the pinned native Live P2P runtime for one release target."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
NOTICE_SOURCE = ROOT / "tools" / "package" / "p2p"
TARGETS = {
    "darwin-x64": {"os": "darwin", "cpu": "x64", "package": "@node-datachannel/darwin-x64"},
    "darwin-arm64": {"os": "darwin", "cpu": "arm64", "package": "@node-datachannel/darwin-arm64"},
    "win-x64": {"os": "win32", "cpu": "x64", "package": "@node-datachannel/win32-x64-msvc"},
    "linux-x64": {"os": "linux", "cpu": "x64", "libc": "glibc", "package": "@node-datachannel/linux-x64-gnu"},
    "linux-arm64": {"os": "linux", "cpu": "arm64", "libc": "glibc", "package": "@node-datachannel/linux-arm64-gnu"},
}
PIN = "0.33.7"
MANIFEST = "p2p-runtime.json"
LICENSE_NAME = re.compile(r"^(license|licence|copying|notice|third[-_]?party)", re.I)


class P2PRuntimeError(RuntimeError):
    pass


def sha256(path):
    digest = hashlib.sha256()
    with Path(path).open("rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def native_target():
    machine = platform.machine().lower()
    if sys.platform == "darwin":
        if machine in ("amd64", "x86_64"):
            return "darwin-x64"
        if machine in ("arm64", "aarch64"):
            return "darwin-arm64"
    if sys.platform == "win32" and machine in ("amd64", "x86_64"):
        return "win-x64"
    if sys.platform.startswith("linux"):
        if machine in ("amd64", "x86_64"):
            return "linux-x64"
        if machine in ("arm64", "aarch64"):
            return "linux-arm64"
    return None


def check_binary(path, target):
    """Check the actual binary, not only the npm package's declared platform."""
    with Path(path).open("rb") as handle:
        head = handle.read(64)
        if target.startswith("linux-"):
            expected = 183 if target == "linux-arm64" else 62
            if len(head) < 20 or head[:6] != b"\x7fELF\x02\x01" or struct.unpack_from("<H", head, 18)[0] != expected:
                raise P2PRuntimeError("Native addon does not match " + target)
        elif target.startswith("darwin-"):
            expected = 0x0100000C if target == "darwin-arm64" else 0x01000007
            if len(head) < 32 or head[:4] != b"\xcf\xfa\xed\xfe" or struct.unpack_from("<I", head, 4)[0] != expected:
                raise P2PRuntimeError("Native addon does not match " + target)
        else:
            if len(head) < 64 or head[:2] != b"MZ":
                raise P2PRuntimeError("Native addon is not a Windows PE image")
            offset = struct.unpack_from("<I", head, 60)[0]
            if offset > 1024 * 1024:
                raise P2PRuntimeError("Invalid PE header offset")
            handle.seek(offset)
            if handle.read(6) != b"PE\x00\x00\x64\x86":
                raise P2PRuntimeError("Native addon does not match win-x64")


def package_paths(prepared, target):
    modules = Path(prepared) / "node_modules"
    return [modules / name for name in ("node-datachannel", "detect-libc", TARGETS[target]["package"])]


def selected_files(prepared, target):
    prepared = Path(prepared)
    files = []
    lock = json.loads((prepared / "package-lock.json").read_text(encoding="utf-8"))
    expected_names = {"node-datachannel", "detect-libc", TARGETS[target]["package"]}
    installed_names = set()
    modules = prepared / "node_modules"
    for entry in modules.iterdir():
        if entry.name.startswith("."):
            continue
        children = list(entry.iterdir()) if entry.name.startswith("@") else [entry]
        for child in children:
            metadata = child / "package.json"
            if not metadata.is_file():
                raise P2PRuntimeError("Unexpected item in prepared node_modules")
            installed_names.add(json.loads(metadata.read_text(encoding="utf-8"))["name"])
    if installed_names != expected_names:
        raise P2PRuntimeError("Prepared npm packages do not match the target dependency set")
    for package in package_paths(prepared, target):
        metadata = json.loads((package / "package.json").read_text(encoding="utf-8"))
        relative = package.relative_to(prepared).as_posix()
        pinned = lock.get("packages", {}).get(relative, {})
        if metadata.get("version") != pinned.get("version"):
            raise P2PRuntimeError("Installed package does not match lockfile: " + metadata.get("name", relative))
        if metadata["name"] != "detect-libc" and metadata.get("version") != PIN:
            raise P2PRuntimeError("Unexpected node-datachannel version")
        for path in sorted(package.rglob("*")):
            if path.is_symlink():
                raise P2PRuntimeError("Symlinks are not allowed in the prepared runtime")
            if not path.is_file():
                continue
            if path.suffix.lower() in (".js", ".cjs", ".mjs", ".json", ".node", ".dll", ".so", ".dylib") or LICENSE_NAME.match(path.name):
                files.append(path)
        if metadata["name"] != TARGETS[target]["package"] and not any(LICENSE_NAME.match(path.name) for path in package.iterdir() if path.is_file()):
            raise P2PRuntimeError("Package license is missing: " + metadata["name"])
    binaries = [path for path in files if path.suffix == ".node"]
    if len(binaries) != 1 or TARGETS[target]["package"] not in binaries[0].as_posix():
        raise P2PRuntimeError("Expected exactly one native addon for " + target)
    check_binary(binaries[0], target)
    return files


def smoke_test(prepared, node, require_node22=False):
    prepared = Path(prepared)
    node = str(Path(shutil.which(str(node)) or str(node)).resolve())
    version = subprocess.run([str(node), "--version"], capture_output=True, text=True, check=True).stdout.strip()
    if require_node22 and not version.startswith("v22."):
        raise P2PRuntimeError("The packaged Live bridge must use its bundled Node.js 22 runtime")
    script = ("const mod = await import('node-datachannel'); const rtc = mod.default || mod; "
              "if (typeof rtc.PeerConnection !== 'function') throw Error('PeerConnection unavailable'); "
              "rtc.cleanup();")
    target = json.loads((prepared / MANIFEST).read_text(encoding="utf-8"))["target"]
    # Load the exact distribution subset in isolation. Testing the full npm tree
    # could hide a runtime file accidentally omitted by the package allowlist.
    with tempfile.TemporaryDirectory(prefix="live-p2p-smoke-") as temporary:
        smoke = Path(temporary)
        for source in selected_files(prepared, target):
            destination = smoke / source.relative_to(prepared)
            destination.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source, destination)
        subprocess.run([str(node), "--input-type=module", "-e", script], cwd=smoke, check=True)
    return version


def verify(prepared, target, source=None, node=None, require_node22=False):
    prepared = Path(prepared)
    source = Path(source or ROOT / "live")
    try:
        manifest = json.loads((prepared / MANIFEST).read_text(encoding="utf-8"))
        if manifest.get("format") != 1 or manifest.get("target") != target:
            raise P2PRuntimeError("Prepared P2P runtime belongs to a different target")
        for name in ("package.json", "package-lock.json"):
            if manifest.get("inputs", {}).get(name) != sha256(source / name) or sha256(prepared / name) != sha256(source / name):
                raise P2PRuntimeError("Prepared P2P dependencies are stale; prepare them again")
        files = selected_files(prepared, target)
        notices = {path.name: sha256(path) for path in sorted(NOTICE_SOURCE.iterdir()) if path.is_file()}
        if notices != manifest.get("notices"):
            raise P2PRuntimeError("Prepared P2P notices are stale; prepare them again")
        notice_files = sorted((prepared / "licenses").iterdir())
        if {path.name: sha256(path) for path in notice_files if path.is_file()} != notices:
            raise P2PRuntimeError("Prepared P2P notices failed integrity validation")
        actual = {path.relative_to(prepared).as_posix(): sha256(path) for path in files}
        if actual != manifest.get("files"):
            raise P2PRuntimeError("Prepared P2P runtime files failed integrity validation")
        if node:
            smoke_test(prepared, node, require_node22=require_node22)
        return ([(str(path), "live/" + path.relative_to(prepared).as_posix()) for path in files]
                + [(str(path), "third_party/p2p/" + path.name) for path in notice_files])
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        raise P2PRuntimeError("Could not verify the prepared P2P runtime: " + str(error)) from error


def npm_command(npm):
    executable = shutil.which(npm)
    if not executable:
        raise P2PRuntimeError("npm is required to prepare the Live P2P runtime")
    if os.name == "nt" and Path(executable).suffix.lower() == ".cmd":
        cli = Path(executable).parent / "node_modules" / "npm" / "bin" / "npm-cli.js"
        node = shutil.which("node")
        if not node or not cli.is_file():
            raise P2PRuntimeError("Could not locate the npm CLI beside Node.js")
        return [node, str(cli)]
    return [executable]


def prepare(source, output, target, npm="npm", node=None):
    source, output = Path(source).resolve(), Path(output).absolute()
    if target not in TARGETS:
        raise P2PRuntimeError("Unsupported P2P runtime target")
    if output.is_symlink() or (output.exists() and not (output / MANIFEST).is_file()):
        raise P2PRuntimeError("Refusing to replace a directory that is not a prepared P2P runtime")
    output.parent.mkdir(parents=True, exist_ok=True)
    settings = TARGETS[target]
    with tempfile.TemporaryDirectory(prefix="live-p2p-", dir=output.parent) as temporary:
        stage = Path(temporary) / "runtime"
        stage.mkdir()
        for name in ("package.json", "package-lock.json"):
            shutil.copyfile(source / name, stage / name)
        command = npm_command(npm) + ["ci", "--ignore-scripts", "--omit=dev", "--include=optional", "--no-audit", "--no-fund",
                                     "--os=" + settings["os"], "--cpu=" + settings["cpu"]]
        if settings.get("libc"):
            command.append("--libc=" + settings["libc"])
        subprocess.run(command, cwd=stage, check=True)
        files = selected_files(stage, target)
        shutil.copytree(NOTICE_SOURCE, stage / "licenses")
        manifest = {"format": 1, "target": target, "node_datachannel": PIN,
                    "inputs": {name: sha256(stage / name) for name in ("package.json", "package-lock.json")},
                    "notices": {path.name: sha256(path) for path in sorted((stage / "licenses").iterdir()) if path.is_file()},
                    "files": {path.relative_to(stage).as_posix(): sha256(path) for path in files}}
        (stage / MANIFEST).write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n", encoding="utf-8")
        if node:
            if native_target() != target:
                raise P2PRuntimeError("A native smoke test must run on the requested target platform")
            smoke_test(stage, node)
        backup = Path(temporary) / "previous"
        if output.exists():
            output.rename(backup)
        try:
            stage.rename(output)
        except OSError:
            if backup.exists():
                backup.rename(output)
            raise
    return verify(output, target, source)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--platform", choices=tuple(TARGETS), required=True)
    parser.add_argument("--output", required=True)
    parser.add_argument("--source", default=str(ROOT / "live"))
    parser.add_argument("--npm", default="npm")
    parser.add_argument("--node", help="Load-test with this Node executable on the native target")
    args = parser.parse_args()
    try:
        files = prepare(args.source, args.output, args.platform, args.npm, args.node)
        print("Prepared %s P2P runtime (%d files)" % (args.platform, len(files)))
    except (OSError, ValueError, P2PRuntimeError, subprocess.CalledProcessError) as error:
        print("error: %s" % error, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
