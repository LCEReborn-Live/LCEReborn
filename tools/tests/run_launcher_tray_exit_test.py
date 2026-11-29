"""Link the real launcher with an isolated test entry point (native Windows build)."""
import argparse
import os
from pathlib import Path
import re
import subprocess
import sys

root = Path(__file__).resolve().parents[2]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--build-dir", required=True, type=Path)
parser.add_argument("--output-dir", required=True, type=Path)
args = parser.parse_args()
build, out = args.build_dir.resolve(), args.output_dir.resolve()
out.mkdir(parents=True, exist_ok=True)
ninja = (build / "build.ninja").read_text()
cache = (build / "CMakeCache.txt").read_text()
compiler = Path(re.search(r"^CMAKE_CXX_COMPILER:[^=]+=(.+)$", cache, re.M).group(1))

def run(command, log, **kwargs):
    result = subprocess.run(command, capture_output=True, text=True, **kwargs)
    (out / log).write_text(result.stdout + result.stderr, encoding="utf-8")
    if result.returncode:
        print((result.stdout + result.stderr)[-4000:])
        raise SystemExit(f"Failed ({result.returncode}): {out / log}")
    return result

key = r"launcher\CMakeFiles\LCERebornLauncher.dir\main.cpp.obj"
block = re.search(r"build " + re.escape(key) + r": [^\n]+\n(?:  [^\n]*\n)*", ninja).group(0)
flags = dict(re.findall(r"^  (\w+) = (.*)$", block, re.M))
obj, rsp = out / "test.obj", out / "compile.rsp"
rsp.write_text("/nologo -TP " + " ".join(flags[k] for k in ("DEFINES", "INCLUDES", "FLAGS"))
    + f' /I"{root / "launcher"}" /Fo"{obj}" -c -- "{root / "tools/tests/launcher_tray_exit_test.cpp"}"')
run([str(compiler), "@" + str(rsp)], "compile.log", cwd=build)
block = re.search(r"build LCERebornLauncher.exe: [^\n]+\n(?:  [^\n]*\n)*", ninja).group(0)
objects = block.splitlines()[0].split("Release ", 1)[1].split(" |", 1)[0]
libraries = re.search(r"^  LINK_LIBRARIES = (.+)$", block, re.M).group(1)
flags = re.search(r"^  LINK_FLAGS = (.+)$", block, re.M).group(1)
tools = next(p for p in compiler.parents if p.name == "Tools")
msvc = sorted((tools / "MSVC").iterdir())[-1] / "lib/x64"
sdk = sorted((Path(os.environ["ProgramFiles(x86)"]) / "Windows Kits/10/Lib").iterdir())[-1]
exe, rsp = out / "LauncherTrayExitTest.exe", out / "link.rsp"
rsp.write_text(objects.replace(key, f'"{obj}"') + " " + libraries + " " + flags
    + " " + " ".join(f'/libpath:"{p}"' for p in (msvc, sdk / "ucrt/x64", sdk / "um/x64"))
    + f' /SUBSYSTEM:CONSOLE /out:"{exe}" /pdb:"{exe.with_suffix(".pdb")}"')
run([str(compiler.parent / "lld-link.exe"), "@" + str(rsp)], "link.log", cwd=build)
env = dict(os.environ, PATH=str(build) + os.pathsep + os.environ["PATH"],
           QT_QPA_PLATFORM_PLUGIN_PATH=str(build / "platforms"))
for mode in ("hidden", "visible", "veto"):
    result = run([str(exe), mode], mode + ".log", cwd=out, env=env, timeout=15)
    if "PASS: tray exit" not in result.stdout:
        raise SystemExit("Missing completion marker: " + mode)
    print(result.stdout.strip())
