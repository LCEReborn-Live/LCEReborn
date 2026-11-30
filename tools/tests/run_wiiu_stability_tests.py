#!/usr/bin/env python3
"""Compile production video settings and Cafe thread wrappers with host platform shims."""
import argparse
import os
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cxx', default=os.environ.get('CXX', 'g++'))
    args = parser.parse_args()
    tests = ROOT / 'tools/tests/wiiu_stability'
    source = ROOT / 'source'
    out = ROOT / 'build/wiiu-stability-host-tests'
    out.mkdir(parents=True, exist_ok=True)
    common = [args.cxx, '-std=c++14', '-I' + str(tests / 'include'), '-I' + str(source)]
    if os.name != 'nt':
        common.append('-pthread')

    def check(name, platform, files):
        executable = out / (name + ('.exe' if os.name == 'nt' else ''))
        subprocess.run(common + ['-D' + platform + '=1'] + [str(p) for p in files] + ['-o', str(executable)],
                       cwd=out, check=True)
        subprocess.run([str(executable)], cwd=out, check=True, timeout=30)

    for platform in ('WIIU', 'PC'):
        check('video-' + platform.lower(), 'LCE_PLATFORM_' + platform,
              [tests / 'video.cpp', source / 'game/core/VideoSettings.cpp'])
    check('cafe-threads', 'LCE_PLATFORM_WIIU',
          [tests / 'thread.cpp', tests / 'net.cpp', source / 'platform/wiiu/C4JThreadImpl.cpp',
           source / 'platform/wiiu/C4JEventImpl.cpp', source / 'net/NetLink.cpp'])


if __name__ == '__main__':
    main()
