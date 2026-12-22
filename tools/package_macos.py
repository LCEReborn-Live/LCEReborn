#!/usr/bin/env python3
"""Build a self-contained, symlink-free macOS ZIP accepted by Setup."""
import argparse
import json
from pathlib import Path
import platform
import plistlib
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile

import package_pc as pc

def native_live_files(build):
    if not pc.native_live_build(str(build)):
        raise RuntimeError("macOS packages require LCE_BUILD_NATIVE_LIVE=ON")
    libraries = sorted(build.glob("libdatachannel*.dylib"))
    if not libraries:
        raise RuntimeError("Native Live libdatachannel dylib is missing")
    return libraries


def run(*args):
    result = subprocess.run([str(arg) for arg in args], capture_output=True, text=True)
    if result.returncode:
        print(result.stdout, file=sys.stderr, end="")
        print(result.stderr, file=sys.stderr, end="")
        result.check_returncode()
    return result.stdout


def flatten_frameworks(app):
    # copytree has materialized root framework aliases. Keep that shallow
    # layout only: a real Resources directory alongside Versions is ambiguous.
    for framework in app.rglob("*.framework"):
        versions = framework / "Versions"
        if versions.is_dir():
            if not (framework / framework.stem).is_file() or not (framework / "Resources" / "Info.plist").is_file():
                raise RuntimeError("Incomplete framework root: %s" % framework)
            shutil.rmtree(versions)
    for path in app.rglob("*"):
        if not path.is_file():
            continue
        with path.open("rb") as handle:
            magic = handle.read(4)
        if magic not in (b"\xcf\xfa\xed\xfe", b"\xca\xfe\xba\xbe", b"\xbe\xba\xfe\xca"):
            continue
        def shallow(name):
            return re.sub(r"(\.framework)/Versions/[^/]+/", r"\1/", name)
        for line in run("otool", "-L", path).splitlines()[1:]:
            name = line.strip().split(" (compatibility version", 1)[0]
            if shallow(name) != name:
                run("install_name_tool", "-change", name, shallow(name), path)
        for name in run("otool", "-D", path).splitlines()[1:]:
            name = name.strip()
            if shallow(name) != name:
                run("install_name_tool", "-id", shallow(name), path)


def package(build, output, allow_dirty=False):
    if sys.platform != "darwin":
        raise RuntimeError("macOS packaging requires a native macOS host")
    source = pc.source_info(allow_dirty)
    if platform.machine().lower() not in ("x86_64", "arm64", "aarch64"):
        raise RuntimeError("Unsupported macOS architecture")
    build = build.resolve()
    qt = Path(pc.qt_prefix(str(build)))
    libraries = native_live_files(build)
    files = pc.bundled_game_files()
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
        for library in libraries:
            shutil.copy2(library, binaries / library.name)
        third_party = binaries / "third_party"
        (third_party / "p2p").mkdir(parents=True, exist_ok=True)
        for name in ("libdatachannel", "libjuice", "plog", "usrsctp", "MbedTLS", "miniupnpc"):
            filename = name + "-LICENSE.txt"
            shutil.copy2(Path(pc.TOOLS) / "package" / "p2p" / filename, third_party / "p2p" / filename)
        for path, name in files:
            destination = binaries / name
            destination.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(path, destination)
        info = contents / "Info.plist"
        metadata = plistlib.loads(info.read_bytes())
        metadata.update(CFBundleName="LCEReborn", CFBundleDisplayName="LCEReborn",
                        CFBundleIdentifier="xyz.lcereborn.live", CFBundleExecutable="LCERebornLauncher")
        info.write_bytes(plistlib.dumps(metadata))
        run(qt / "bin" / "macdeployqt", app, "-always-overwrite", "-verbose=2",
            "-executable=" + str(binaries / "LCEReborn"),
            "-executable=" + str(binaries / "LCERebornServer"),
            *("-executable=" + str(binaries / library.name) for library in libraries))
        # Setup deliberately rejects links. Resolve framework aliases before signing.
        flat = Path(temporary) / "flat.app"
        shutil.copytree(app, flat, symlinks=False)
        shutil.rmtree(app)
        flat.rename(app)
        flatten_frameworks(app)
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
        text = pc.notices_text(source, game, notices, [], native=True)
        text = text.replace("the Qt6*.dll libraries and the plugin folders beside it.",
                            "the frameworks in Contents/Frameworks and plugins in Contents/PlugIns.")
        (binaries / "third_party" / "NOTICES.txt").write_text(text, encoding="utf-8")
        for name, text in pc.license_files(game, notices, []):
            destination = binaries / name
            destination.parent.mkdir(parents=True, exist_ok=True)
            destination.write_text(text, encoding="utf-8")
        shutil.copy2(Path(pc.ROOT) / "LICENSE", root / "LICENSE.txt")
        # Only executable code belongs in MacOS; seal game data as resources.
        resources = contents / "Resources"
        resources.mkdir(exist_ok=True)
        for path in list(binaries.iterdir()):
            if path.is_dir():
                shutil.move(str(path), str(resources / path.name))
        (root / "SOURCE.json").write_text(json.dumps({"commit": source["commit"], "repository": source["repository"],
                                                     "architecture": platform.machine()}, indent=2), encoding="utf-8")
        # Sign nested Mach-O code first, then framework directories and outer bundle.
        for path in sorted(app.rglob("*")):
            # Signing the main executable signs its bundle; do that last.
            if path == binaries / "LCERebornLauncher":
                continue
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
