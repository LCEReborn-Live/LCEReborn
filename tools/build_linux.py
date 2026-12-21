#!/usr/bin/env python3
"""Build and package the Linux PC version in Docker, from any host.

    python tools/build_linux.py

Builds the game and the launcher natively for x86-64 in an Ubuntu 22.04 container,
or for ARM64 in Ubuntu 24.04 (required by the pinned ARM64 Qt binaries)
(tools/build/Dockerfile.linux), so the result also runs on older
distributions, then packages them with tools/package_pc.py as
build/LCEReborn-linux-<commit>.tar.gz. Run tools/build/deps.py and
tools/build/layout.py once first, as for the other builds.

The first run creates the image and installs Qt for Linux; both, and the build
folder, are kept in Docker (the volumes lcereborn-linux-qt and
lcereborn-linux-build), so later runs rebuild only what changed. On a Linux
machine you can also build natively (docs/pc-platform.md).

Options:
  --clean         discard the cached build first (Qt and the image are kept)
  --allow-dirty   package a tree with uncommitted changes, for testing
  --no-package    build only
  --compiler-cache persist compiler outputs in build/linux-ccache
  --test-updates  run the native Linux launcher update tests
"""
import argparse
import hashlib
import os
import shutil
import subprocess
import sys
from linux_arch import linux_arch, node_platform

TOOLS = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(TOOLS)
DOCKERFILE = os.path.join(TOOLS, "build", "Dockerfile.linux")
IMAGE_NAME = "lcereborn-linux"
QT_VOLUME = "lcereborn-linux-qt"
BUILD_VOLUME = "lcereborn-linux-build"


class BuildError(Exception):
    """The Linux build could not be made."""


def image_tag():
    with open(DOCKERFILE, "rb") as handle:
        return "%s:%s-%s" % (IMAGE_NAME, linux_arch(), hashlib.sha256(handle.read().replace(b"\r\n", b"\n")).hexdigest()[:16])


def ensure_image():
    tag = image_tag()
    present = subprocess.run(["docker", "image", "inspect", tag], stdout=subprocess.DEVNULL,
                             stderr=subprocess.DEVNULL).returncode == 0
    if not present:
        print("building the image %s" % tag, flush=True)
        with open(DOCKERFILE, "rb") as handle:
            ubuntu = "24.04" if linux_arch() == "aarch64" else "22.04"
            if subprocess.run(["docker", "build", "--build-arg", "UBUNTU_VERSION=" + ubuntu,
                               "-t", tag, "-"], stdin=handle).returncode != 0:
                raise BuildError("building the image failed")
    return tag


def prepare_node_runtime():
    node = shutil.which("node") or shutil.which("nodejs")
    if node is None:
        raise BuildError("Node.js 22 is required to prepare the Live runtime; install Node.js 22 and retry")
    version = subprocess.run([node, "--version"], capture_output=True, text=True)
    if version.returncode != 0 or not version.stdout.strip().startswith("v22."):
        raise BuildError("Node.js 22 is required to prepare the Live runtime (found %s)"
                         % version.stdout.strip())
    destination = os.path.join(ROOT, "build", "live-runtime")
    command = [sys.executable, os.path.join(TOOLS, "build", "node_runtime.py"), "--version",
               version.stdout.strip(), "--platform", node_platform(), "--output", destination]
    if subprocess.run(command).returncode != 0:
        raise BuildError("preparing the checksum-verified Node.js runtime failed")
    p2p_command = [sys.executable, os.path.join(TOOLS, "build", "prepare_p2p.py"), "--platform", node_platform(),
                   "--output", os.path.join(ROOT, "build", "live-p2p"), "--node", os.path.join(destination, "node")]
    if subprocess.run(p2p_command).returncode != 0:
        raise BuildError("preparing the platform-specific Live P2P runtime failed")


def main():
    parser = argparse.ArgumentParser(description="Build and package the Linux PC version in Docker.")
    parser.add_argument("--clean", action="store_true", help="discard the cached build first")
    parser.add_argument("--allow-dirty", action="store_true", help="package a tree with uncommitted changes")
    parser.add_argument("--no-package", action="store_true", help="build only")
    parser.add_argument("--compiler-cache", action="store_true", help="persist compiler outputs in build/linux-ccache")
    parser.add_argument("--test-updates", action="store_true", help="run the native Linux launcher update tests")
    parser.add_argument("--legacy-p2p-tests", action="store_true", help="prepare the previous client's Node test runtime")
    args = parser.parse_args()
    architecture = linux_arch()
    build_volume = BUILD_VOLUME + "-" + architecture
    qt_volume = QT_VOLUME + "-" + architecture

    try:
        if shutil.which("docker") is None:
            raise BuildError("docker is not installed or not on PATH")
        if subprocess.run(["docker", "info"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode != 0:
            raise BuildError("the Docker daemon is not running")
        if not os.path.isdir(os.path.join(ROOT, "build", "third_party", "boost", "boost")):
            raise BuildError("Third-party sources are missing. Run:\n"
                             "  python tools/build/deps.py build/deps\n"
                             "  python tools/build/layout.py build/deps build/third_party")
        if args.legacy_p2p_tests:
            prepare_node_runtime()
        image = ensure_image()
        if args.clean:
            subprocess.run(["docker", "volume", "rm", "-f", build_volume], stdout=subprocess.DEVNULL)

        configure = "cmake -S /src -B /build -G Ninja -DCMAKE_BUILD_TYPE=Release -DLCE_BUILD_NATIVE_LIVE=ON"
        configure += " -DLCE_BUILD_PARTIAL_UPDATE_TESTS=" + ("ON" if args.test_updates else "OFF")
        cache_mount = []
        if args.compiler_cache:
            cache_dir = os.path.join(ROOT, "build", "linux-ccache")
            os.makedirs(cache_dir, exist_ok=True)
            cache_mount = ["-v", cache_dir + ":/ccache", "-e", "CCACHE_DIR=/ccache", "-e", "CCACHE_MAXSIZE=2G"]
            configure += " -DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache"
        else:
            configure += " -DCMAKE_C_COMPILER_LAUNCHER= -DCMAKE_CXX_COMPILER_LAUNCHER="

        steps = ["git config --global --add safe.directory /src",
                 "python3 /src/tools/build/qt.py", configure,
                 "cmake --build /build"]
        if args.test_updates:
            steps.append("python3 /src/tools/tests/linux_partial_update.py /build/LCERebornUpdateTransferTest")
        if args.compiler_cache:
            steps.append("ccache --show-stats")
        if not args.no_package:
            # Native client packages contain their C++ transport and Qt libraries.
            steps.append("python3 /src/tools/package_pc.py --build /build" + (" --allow-dirty" if args.allow_dirty
                                                                              else ""))
            steps.append("python3 /src/tools/package_server.py --build /build" + (" --allow-dirty" if args.allow_dirty
                                                                                  else ""))
        command = ["docker", "run", "--rm", "-v", ROOT + ":/src", "-v", qt_volume + ":/src/build/qt",
                   "-v", build_volume + ":/build", "-e", "LCE_RELEASE_TAG", *cache_mount,
                   image, "sh", "-c", " && ".join(steps)]
        print("+ docker run %s %s" % (image, " && ".join(steps)), flush=True)
        if subprocess.run(command).returncode != 0:
            raise BuildError("the Linux build failed")
    except BuildError as error:
        print("error: %s" % error, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
