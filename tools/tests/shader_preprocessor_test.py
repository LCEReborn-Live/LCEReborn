#!/usr/bin/env python3
"""Run the shader preprocessor regression checks without game assets or OpenGL."""

import os
from pathlib import Path
import shlex
import subprocess
import tempfile


def main():
    root = Path(__file__).resolve().parents[2]
    compiler = shlex.split(os.environ.get("CXX", "c++"))
    with tempfile.TemporaryDirectory(prefix="lce-shader-preprocessor-") as temporary:
        executable = Path(temporary) / ("shader_preprocessor_test.exe" if os.name == "nt" else "shader_preprocessor_test")
        subprocess.run(
            compiler
            + [
                "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror", "-pedantic",
                "-I", str(root / "source"),
                str(root / "source/platform/pc/shaderpack/ShaderPreprocessor.cpp"),
                str(root / "tools/tests/shader_preprocessor_test.cpp"),
                "-o", str(executable),
            ],
            check=True,
        )
        subprocess.run([str(executable)], check=True)


if __name__ == "__main__":
    main()
