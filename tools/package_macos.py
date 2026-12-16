#!/usr/bin/env python3
"""Deploy the native macOS client; run on the target architecture after building."""
import argparse
import hashlib
import json
import platform
import shutil
import subprocess
import tarfile
import tempfile
from pathlib import Path

from bundled_assets import verify
from package_pc import component_text, game_components

ROOT = Path(__file__).resolve().parents[1]
MACH_MAGICS = (b"\xcf\xfa\xed\xfe", b"\xfe\xed\xfa\xcf", b"\xca\xfe\xba\xbe", b"\xbe\xba\xfe\xca",
               b"\xca\xfe\xba\xbf", b"\xbf\xba\xfe\xca")


def run(*args):
    return subprocess.check_output([str(arg) for arg in args], text=True).strip()


def binaries(app):
    for path in app.rglob("*"):
        if path.is_file() and not path.is_symlink():
            with path.open("rb") as handle:
                if handle.read(4) in MACH_MAGICS:
                    yield path


def relocate(app, arch):
    frameworks = app / "Contents/Frameworks"
    for binary in sorted(binaries(app)):
        architectures = run("lipo", "-archs", binary).split()
        if arch not in architectures:
            raise RuntimeError("Wrong architecture: " + str(binary))
        if len(architectures) > 1:
            # Qt and Sparkle ship universal binaries. Normalize one slice at a time:
            # the deployed bundle targets only this architecture.
            with tempfile.TemporaryDirectory(dir=binary.parent) as temporary:
                thin = Path(temporary) / binary.name
                run("lipo", binary, "-thin", arch, "-output", thin)
                shutil.copymode(binary, thin)
                thin.replace(binary)
        commands = run("otool", "-arch", arch, "-l", binary).splitlines()
        for index, line in enumerate(commands):
            command = line.strip().removeprefix("cmd ")
            if command == "LC_RPATH":
                value = commands[index + 2].strip().split(" (", 1)[0].removeprefix("path ")
                if not value.startswith(("@loader_path", "@executable_path")):
                    run("install_name_tool", "-delete_rpath", value, binary)
            elif command == "LC_ID_DYLIB" or command in (
                "LC_LOAD_DYLIB", "LC_LOAD_WEAK_DYLIB", "LC_REEXPORT_DYLIB", "LC_LOAD_UPWARD_DYLIB"
            ):
                name = commands[index + 2].strip().split(" (", 1)[0].removeprefix("name ")
                path = Path(name)
                if path.is_absolute() and path.is_file() and path.resolve().is_relative_to(frameworks.resolve()):
                    relative = "@rpath/" + path.resolve().relative_to(frameworks.resolve()).as_posix()
                    args = ("-id", relative) if command == "LC_ID_DYLIB" else ("-change", name, relative)
                    print(f"Relocate {binary.relative_to(app)}: {name} to {relative}", flush=True)
                    run("install_name_tool", *args, binary)


def audit(app, arch):
    """Reject foreign architectures, legacy runtime and non-relocatable dependencies."""
    for path in app.rglob("*"):
        if path.name in ("node", "node.exe", "npm", "node_modules", "game-session.js"):
            raise RuntimeError("Legacy runtime in native package: " + str(path))
        if path.is_symlink() and not path.resolve().is_relative_to(app.resolve()):
            raise RuntimeError("Bundle symlink escapes package: " + str(path))
    found = list(binaries(app))
    if not found:
        raise RuntimeError("No Mach-O binaries in package")
    for binary in found:
        if run("lipo", "-archs", binary).split() != [arch]:
            raise RuntimeError("Wrong architecture: " + str(binary))
        for line in run("otool", "-L", binary).splitlines()[1:]:
            dependency = line.strip().split(" (", 1)[0]
            if not dependency.startswith(("@rpath/", "@loader_path/", "@executable_path/",
                                          "/System/Library/", "/usr/lib/")):
                raise RuntimeError("External dependency in %s: %s" % (binary, dependency))
            if dependency.startswith("@rpath/"):
                relative = dependency.removeprefix("@rpath/")
                if not (app / "Contents/Frameworks" / relative).exists():
                    raise RuntimeError("Missing bundled dependency: " + dependency)
        lines = run("otool", "-l", binary).splitlines()
        for index, line in enumerate(lines):
            if line.strip() == "cmd LC_RPATH":
                value = lines[index + 2].strip().split(" (", 1)[0].removeprefix("path ")
                if not value.startswith(("@loader_path", "@executable_path")):
                    raise RuntimeError("Non-relocatable rpath in %s: %s" % (binary, value))
    return found


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, default=ROOT / "build/macos")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--arch", choices=("x86_64", "arm64"), required=True)
    args = parser.parse_args()
    if platform.system() != "Darwin" or platform.machine() != args.arch:
        parser.error("Package on a native macOS host of the requested architecture")
    build = args.build.resolve()
    cache = (build / "CMakeCache.txt").read_text()
    if "LCE_BUILD_NATIVE_LIVE:BOOL=ON" not in cache:
        raise RuntimeError("Native Live must be enabled")
    args.output.mkdir(parents=True, exist_ok=True)
    app = args.output.resolve() / "LCEReborn Live.app"
    if app.exists():
        raise RuntimeError("Output app already exists; choose a fresh output directory")
    shutil.copytree(build / "LCERebornLauncher.app", app, symlinks=True)
    executable_dir = app / "Contents/MacOS"
    resources = app / "Contents/Resources"
    shutil.copy2(build / "LCEReborn", executable_dir / "LCEReborn")
    for source, relative in verify(ROOT / "assets"):
        destination = resources / relative
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source, destination)
    if (ROOT / "packs").is_dir():
        shutil.copytree(ROOT / "packs", resources / "packs")
    resources.mkdir(exist_ok=True)
    shutil.copy2(ROOT / "LICENSE", resources / "LICENSE.txt")
    notices = resources / "licenses"
    shutil.copytree(ROOT / "tools/package/p2p", notices / "network")
    shutil.copytree(ROOT / "tools/package/licenses", notices / "common")
    (notices / "game-notices.txt").write_text(
        "\n".join(component_text(component) for component in game_components(str(build))), encoding="utf-8")
    for dependency, license_name in (("sdl3", "LICENSE.txt"), ("opus", "COPYING"), ("rnnoise", "COPYING")):
        shutil.copy2(build / "_deps" / (dependency + "-src") / license_name, notices / (dependency + ".txt"))
    pins = json.loads((ROOT / "tools/build/qt.json").read_text())
    qt = ROOT / "build/qt" / pins["version"] / pins["hosts"]["darwin"]["folder"]
    qt_notices = notices / "Qt"
    qt_notices.mkdir()
    version = pins["version"]
    source_url = f"https://codeload.github.com/qt/qtbase/tar.gz/refs/tags/v{version}"
    # The macOS Qt binary archive does not ship the upstream license directory.
    with tempfile.TemporaryDirectory() as temporary:
        source_archive = Path(temporary) / "qtbase.tar.gz"
        run("curl", "--fail", "--location", "--retry", "2", "--max-time", "90",
            "--output", source_archive, source_url)
        with source_archive.open("rb") as handle:
            if hashlib.file_digest(handle, "sha256").hexdigest() != pins["qtbase_source_sha256"]:
                raise RuntimeError("Qt source archive SHA-256 mismatch")
        with tarfile.open(source_archive, "r:gz") as archive:
            prefix = f"qtbase-{version}/LICENSES/"
            for member in archive:
                name = member.name.removeprefix(prefix)
                if member.isfile() and member.name.startswith(prefix) and "/" not in name and name.endswith(".txt"):
                    with archive.extractfile(member) as license_file:
                        (qt_notices / name).write_bytes(license_file.read())
    for name in ("LGPL-3.0-only.txt", "GPL-3.0-only.txt"):
        if not (qt_notices / name).is_file():
            raise RuntimeError("Missing Qt license: " + name)
    (qt_notices / "SOURCE.txt").write_text(f"Qt Base {version} (LGPL-3.0)\n{source_url}\n", encoding="utf-8")
    for sbom in (qt / "sbom").glob("qtbase-*.spdx.json"):
        shutil.copy2(sbom, qt_notices / sbom.name)
    shutil.copy2(build / "_deps/live_sparkle-src/LICENSE", notices / "Sparkle-LICENSE.txt")
    run(qt / "bin/macdeployqt", app, "-always-overwrite", "-verbose=2", "-no-codesign",
        "-executable=" + str(executable_dir / "LCEReborn"))
    relocate(app, args.arch)
    launcher = executable_dir / "LCERebornLauncher"
    # Signing the launcher also seals its application bundle. Sign dependencies
    # and helpers first; sign the launcher only through the outer bundle.
    for binary in audit(app, args.arch):
        if binary != launcher:
            run("codesign", "--force", "--sign", "-", binary)
    run("codesign", "--force", "--deep", "--sign", "-", app)
    run("codesign", "--verify", "--deep", "--strict", app)
    # Exercise the deployed dependency graph, not the binaries in the build tree.
    run(executable_dir / "LCEReborn", "--help")
    provenance = {
        "commit": run("git", "-C", ROOT, "rev-parse", "HEAD"),
        "architecture": args.arch,
        "signing": "ad-hoc",
        "notarized": False,
        "native_live": True,
    }
    (args.output / "build-info.json").write_text(json.dumps(provenance, indent=2) + "\n", encoding="utf-8")
    suffix = "ARM64" if args.arch == "arm64" else "x86_64"
    archive = args.output.resolve() / ("LCEReborn-Live-macOS-" + suffix + ".zip")
    run("ditto", "-c", "-k", "--sequesterRsrc", "--keepParent", app, archive)
    with archive.open("rb") as handle:
        digest = hashlib.file_digest(handle, "sha256").hexdigest()
    archive.with_suffix(".zip.sha256").write_text(digest + "  " + archive.name + "\n")
    print(archive)


if __name__ == "__main__":
    main()
