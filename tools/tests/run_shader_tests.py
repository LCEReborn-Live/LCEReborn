#!/usr/bin/env python3
"""Focused shader regressions; pass --egl for the optional real Linux OpenGL test."""

import argparse
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--egl", action="store_true", help="also run the surfaceless EGL smoke test")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[2]
    tests = root / "tools/tests"
    source = root / "source"
    compiler = shlex.split(os.environ.get("CXX", "c++"))
    with tempfile.TemporaryDirectory(prefix="lce-shaders-") as temporary:
        for name, unit in (("shader_albedo_cache_test", "ShaderAlbedoBaker"),
                           ("shader_depth_readback_test", "ShaderDepthReadback")):
            executable = Path(temporary) / (name + (".exe" if os.name == "nt" else ""))
            subprocess.run(compiler + [
                "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror", "-I", str(source),
                str(tests / (name + ".cpp")),
                str(source / "platform/pc/shaderpack" / (unit + ".cpp")),
                "-o", str(executable)], check=True)
            subprocess.run([str(executable)], check=True)
    for name in ("shader_preprocessor_test.py", "shader_raster_state_test.py"):
        subprocess.run([sys.executable, str(tests / name)], check=True)
    if args.egl:
        subprocess.run([sys.executable, str(tests / "shader_depth_readback_gl_test.py")], check=True)
    print("Shader regression suite passed")


if __name__ == "__main__":
    main()
