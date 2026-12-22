#!/usr/bin/env python3
"""Check ZIP extraction, signing and relocated native launcher dependencies."""
import os
from pathlib import Path
import stat
import subprocess
import sys
import tempfile
import zipfile


def main():
    with tempfile.TemporaryDirectory(prefix="LCE relocated package ") as temporary:
        root = Path(temporary)
        with zipfile.ZipFile(sys.argv[1]) as archive:
            for entry in archive.infolist():
                mode = entry.external_attr >> 16
                assert not stat.S_ISLNK(mode), entry.filename
                path = Path(archive.extract(entry, root))
                path.chmod(0o755 if mode & 0o111 else 0o644)
        app = root / "LCEReborn.app"
        binaries = app / "Contents" / "MacOS"
        assert (app / "Contents" / "Resources" / "resources" / "ui").is_dir()
        assert not (binaries / "resources").exists()
        subprocess.run(["codesign", "--verify", "--deep", "--strict", str(app)], check=True)
        environment = {key: value for key, value in os.environ.items()
                       if not key.startswith(("QT_", "DYLD_"))}
        environment["HOME"] = str(root / "home")
        Path(environment["HOME"]).mkdir()
        assert not (binaries / "live").exists(), "Legacy Node Live runtime must not ship"
        libraries = list(app.rglob("libdatachannel*.dylib"))
        assert libraries, "Native Live transport is missing"
        # Load every native dependency after relocation, without build-host search paths.
        subprocess.run([sys.executable, "-c",
                        "import ctypes,sys; [ctypes.CDLL(p) for p in sys.argv[1:]]",
                        *map(str, libraries)], cwd=root, env=environment, check=True)
        dependencies = subprocess.check_output(["otool", "-L", str(binaries / "LCEReborn")], text=True)
        assert "libdatachannel" in dependencies, "Game must link native Live transport"
        with (root / "launcher.log").open("w+") as log:
            process = subprocess.Popen([str(binaries / "LCERebornLauncher")], cwd=root,
                                       env=environment, stdout=log, stderr=log)
            try:
                code = process.wait(timeout=15)
                log.seek(0)
                raise RuntimeError(f"Launcher exited early ({code}): {log.read()}")
            except subprocess.TimeoutExpired:
                print("Relocated launcher remained running for 15 seconds; native Live library loaded without Node.")
            finally:
                if process.poll() is None:
                    process.terminate()
                    try:
                        process.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        process.kill()
                        process.wait()


if __name__ == "__main__":
    main()
