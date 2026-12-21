#!/usr/bin/env python3
"""Build a self-contained, symlink-free macOS ZIP accepted by Setup."""
import argparse
import importlib.util
import json
from pathlib import Path
import platform
import plistlib
import shutil
import subprocess
import sys
import tempfile
import zipfile

import package_pc as pc

spec = importlib.util.spec_from_file_location("macos_p2p", Path(pc.TOOLS) / "build" / "prepare_p2p.py")
prepare_p2p = importlib.util.module_from_spec(spec)
spec.loader.exec_module(prepare_p2p)


def run(*args):
    return subprocess.run([str(arg) for arg in args], check=True, capture_output=True, text=True).stdout


def package(build, output, allow_dirty=False):
    if sys.platform != "darwin":
        raise RuntimeError("macOS packaging requires a native macOS host")
    source = pc.source_info(allow_dirty)
    target = prepare_p2p.native_target()
    if target not in ("darwin-x64", "darwin-arm64"):
        raise RuntimeError("Unsupported macOS architecture")
    build = build.resolve()
    qt = Path(pc.qt_prefix(str(build)))
    runtime = build / "live-runtime" / "node"
    files = pc.bundled_game_files()
    files += prepare_p2p.verify(build / "live-p2p", target, node=runtime, require_node22=True)
    with tempfile.TemporaryDirectory(prefix="lce-macos-") as temporary:
        root = Path(temporary) / "LCEReborn"
        app = root / "LCEReborn.app"
        shutil.copytree(build / "LCERebornLauncher.app", app, symlinks=False)
        contents = app / "Contents"
        binaries = contents / "MacOS"
        for name in ("live", "resources"):
            shutil.rmtree(binaries / name, ignore_errors=True)
        for name in ("LCEReborn", "LCERebornServer"):
            shutil.copy2(build / name, binaries / name)
        shutil.copytree(Path(pc.ROOT) / "resources" / "pc", binaries / "resources")
        packs = Path(pc.ROOT) / "packs"
        if packs.is_dir():
            shutil.copytree(packs, binaries / "packs")
        for path in (Path(pc.ROOT) / "live").rglob("*"):
            relative = path.relative_to(Path(pc.ROOT) / "live")
            if path.is_file() and "node_modules" not in relative.parts and path.suffix in (".js", ".json", ".txt"):
                destination = binaries / "live" / relative
                destination.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(path, destination)
        for path, name in files:
            destination = binaries / name
            destination.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(path, destination)
        shutil.copy2(runtime, binaries / "live" / "node")
        shutil.copy2(runtime.parent / "Node-LICENSE.txt", binaries / "third_party" / "Node-LICENSE.txt")
        info = contents / "Info.plist"
        metadata = plistlib.loads(info.read_bytes())
        metadata.update(CFBundleName="LCEReborn", CFBundleDisplayName="LCEReborn",
                        CFBundleIdentifier="xyz.lcereborn.live", CFBundleExecutable="LCERebornLauncher")
        info.write_bytes(plistlib.dumps(metadata))
        run(qt / "bin" / "macdeployqt", app, "-always-overwrite", "-verbose=2",
            "-executable=" + str(binaries / "LCEReborn"),
            "-executable=" + str(binaries / "LCERebornServer"))
        # Setup deliberately rejects links. Resolve framework aliases before signing.
        flat = Path(temporary) / "flat.app"
        shutil.copytree(app, flat, symlinks=False)
        shutil.rmtree(app)
        flat.rename(app)
        sbom_paths = list((qt / "sbom").glob("qtbase-*.spdx.json"))
        if len(sbom_paths) != 1:
            raise RuntimeError("Expected one qtbase SBOM")
        sbom = json.loads(sbom_paths[0].read_text())
        # Include all Qt base module notices, including platform plugin dependencies.
        owned = {relation["relatedSpdxElement"] for relation in sbom["relationships"]
                 if relation["relationshipType"] == "CONTAINS"}
        qt_files = [(entry["fileName"], entry["fileName"]) for entry in sbom["files"] if entry["SPDXID"] in owned]
        notices = pc.qt_notices(str(build), qt_files)
        game = pc.game_components(str(build))
        pc.PROGRAMS = ("LCEReborn", "LCERebornLauncher", "LCERebornServer")
        text = pc.notices_text(source, game, notices, [])
        text = text.replace("the Qt6*.dll libraries and the plugin folders beside it.",
                            "the frameworks in Contents/Frameworks and plugins in Contents/PlugIns.")
        (binaries / "third_party" / "NOTICES.txt").write_text(text, encoding="utf-8")
        for name, text in pc.license_files(game, notices, []):
            destination = binaries / name
            destination.parent.mkdir(parents=True, exist_ok=True)
            destination.write_text(text, encoding="utf-8")
        shutil.copy2(Path(pc.ROOT) / "LICENSE", root / "LICENSE.txt")
        (root / "SOURCE.json").write_text(json.dumps({"commit": source["commit"], "repository": source["repository"],
                                                     "architecture": platform.machine()}, indent=2), encoding="utf-8")
        # Sign nested Mach-O code first, then framework directories and outer bundle.
        for path in sorted(app.rglob("*")):
            if not path.is_file():
                continue
            with path.open("rb") as handle:
                magic = handle.read(4)
            if magic in (b"\xcf\xfa\xed\xfe", b"\xca\xfe\xba\xbe", b"\xbe\xba\xfe\xca"):
                run("codesign", "--force", "--sign", "-", path)
        for framework in sorted(app.rglob("*.framework"), key=lambda p: len(p.parts), reverse=True):
            run("codesign", "--force", "--sign", "-", framework)
        run("codesign", "--force", "--sign", "-", app)
        run("codesign", "--verify", "--deep", "--strict", app)
        output.parent.mkdir(parents=True, exist_ok=True)
        with zipfile.ZipFile(output, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as archive:
            for path in sorted(root.rglob("*")):
                if path.is_file():
                    archive.write(path, path.relative_to(root).as_posix())
    print(output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, default=Path("build/macos"))
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--allow-dirty", action="store_true")
    args = parser.parse_args()
    package(args.build, args.output, args.allow_dirty)
