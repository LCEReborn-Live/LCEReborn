#!/usr/bin/env python3
"""Host tests with mock IOS and the real BearSSL engine, not Wii U hardware tests."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]

def run(command):
    result = subprocess.run([str(x) for x in command], capture_output=True, text=True)
    if result.returncode:
        raise RuntimeError(' '.join(str(x) for x in command) + '\n' + result.stdout + result.stderr)
    if result.stdout:
        print(result.stdout, end='')

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cxx', default=os.environ.get('CXX', 'g++'))
    parser.add_argument('--cc', default=os.environ.get('CC', 'gcc'))
    parser.add_argument('--bearssl', type=Path, default=ROOT / 'build/deps/bearssl')
    parser.add_argument('--out', type=Path, default=ROOT / 'build/wiiu-rng-tests')
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    tests = ROOT / 'tools/tests/wiiu_rng'
    source = ROOT / 'source'
    objects = []
    commands = []
    ssl_sources = sorted((args.bearssl / 'src').rglob('*.c'))
    if not ssl_sources:
        raise SystemExit('Missing BearSSL: run python tools/build/deps.py build/deps')
    for unit in ssl_sources:
        obj = args.out / (unit.stem + '.o')
        objects.append(obj)
        commands.append([args.cc, '-O1', '-DBR_MSC=0', '-DBR_USE_URANDOM=0', '-DBR_USE_WIN32_RAND=0',
                         '-DBR_USE_UNIX_TIME=0', '-I' + str(args.bearssl / 'inc'),
                         '-I' + str(args.bearssl / 'src'), '-c', unit, '-o', obj])
    with ThreadPoolExecutor(max_workers=min(8, os.cpu_count() or 1)) as pool:
        list(pool.map(run, commands))
    executable = args.out / ('rng-test.exe' if os.name == 'nt' else 'rng-test')
    flags = ['-std=c++14', '-Wall', '-Wextra', '-Werror', '-DLCE_PLATFORM_WIIU=1', '-DLCE_TEST_TLS=1']
    if os.name != 'nt':
        flags.append('-pthread')
    includes = [tests / 'tls_include', tests, source / 'platform/wiiu', source, args.bearssl / 'inc', args.out]
    sys.path.insert(0, str(ROOT / 'tools/rpx'))
    from build_redhills import live_root_certificate
    live_root_certificate(args.out)
    units = [source / 'platform/wiiu' / f for f in
             ('WiiUMochaRandom.cpp', 'WiiUSecureRandom.cpp', 'WiiURelayTls.cpp')]
    units += [tests / 'test.cpp', tests / 'tls_socket.cpp']
    response = args.out / 'link.rsp'
    response.write_text('\n'.join('"' + str(x).replace('\\', '/') + '"' for x in objects), encoding='utf-8')
    run([args.cxx] + flags + ['-I' + str(p) for p in includes] + units + ['@' + str(response), '-o', executable])
    run([executable])
    run([executable, '--unavailable'])

if __name__ == '__main__':
    main()
