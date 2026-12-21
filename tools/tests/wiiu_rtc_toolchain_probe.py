"""Compile RTC runtime prerequisites with the actual Cafe ABI (not a host compiler).

This is a compile-only diagnostic, not proof of a working RTC transport.
Run inside the tools/build.py container after its runtime has been prepared.
"""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools' / 'rpx'))
import build_redhills as cafe


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--datachannel', required=True, type=Path)
    parser.add_argument('--output', required=True, type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    build = cafe.Build(Path(os.environ['REDHILLS']), Path('/work/deps/wut'),
                       Path('/work/runtime16'), cafe.ThirdParty.from_directory(Path('/work/third_party')))
    game_flags = build.game_flags + ['-I/work/out/generated',
                 '-I' + str(args.datachannel / 'include'),
                 '-DRTC_ENABLE_MEDIA=0', '-DRTC_ENABLE_WEBSOCKET=0']
    flags = [flag for flag in game_flags if flag != '-std=gnu++14'] + ['-std=gnu++17']
    cases = {
        'rtc_headers': '#include <rtc/rtc.hpp>\nvoid probe() { rtc::Configuration config; }\n',
        'threads': '#include <thread>\n#include <mutex>\n#include <condition_variable>\n'
                   'void probe() { std::mutex m; std::condition_variable cv; '
                   'std::thread t([] {}); t.join(); }\n',
        'exceptions': '#include <stdexcept>\nvoid probe() { try { throw std::runtime_error("probe"); } '
                      'catch (const std::exception&) {} }\n',
    }
    results = {}
    def compile_case(name, source, compile_flags, expected_failure=False):
        obj = args.output / (name + '.o')
        command = [str(build.clang), *compile_flags, '-c', str(source), '-o', str(obj)]
        result = subprocess.run(command, capture_output=True, text=True, errors='replace')
        (args.output / (name + '.log')).write_text(result.stdout + result.stderr)
        record = {'compiled': result.returncode == 0, 'command': command,
                  'expected_failure': expected_failure}
        if result.returncode == 0:
            symbols = subprocess.run([str(build.nm), '--undefined-only', str(obj)],
                                     capture_output=True, text=True)
            (args.output / (name + '-undefined.txt')).write_text(symbols.stdout)
            (args.output / (name + '-nm.log')).write_text(symbols.stderr)
            record['symbols_collected'] = symbols.returncode == 0
        results[name] = record
        (args.output / 'results.json').write_text(json.dumps(results, indent=2))

    for name, text in cases.items():
        source = args.output / (name + '.cpp')
        source.write_text(text)
        compile_case(name, source, flags, expected_failure=name == 'exceptions')
    # Distinguish a disabled compiler option from unavailable target exception ABI.
    compile_case('exceptions-enabled', args.output / 'exceptions.cpp',
                 [flag for flag in flags if flag != '-fno-exceptions'] + ['-fexceptions'])
    dependency_flags = [flag for flag in flags if flag != '-fno-exceptions'] + [
        '-fexceptions', '-DRTC_STATIC',
        '-I' + str(args.datachannel / 'src'),
        '-I' + str(args.datachannel / 'deps/plog/include')]
    for unit in ('src/capi.cpp', 'src/impl/threadpool.cpp', 'src/description.cpp'):
        compile_case('dependency-' + Path(unit).stem, args.datachannel / unit, dependency_flags)
    # Compile the real game-side bridge with the exact Cafe flags, not host shims.
    for unit in ('net/RtcTransport.cpp', 'net/RtcSignaling.cpp',
                 'platform/wiiu/WiiURtcHttp.cpp', 'platform/wiiu/WiiUP2pSession.cpp',
                 'platform/wiiu/WiiUP2pHost.cpp', 'platform/wiiu/WiiUP2pStream.cpp',
                 'platform/wiiu/WiiUP2pBridge.cpp', 'platform/wiiu/WiiUP2pJoin.cpp',
                 'platform/wiiu/WiiUP2pHosting.cpp'):
        compile_case(Path(unit).stem, ROOT / 'source' / unit, game_flags)
    # Runtime inventory separates headers that compile from implementations that link.
    for name, archive in (
        ('cafe-libstdcxx', Path('/work/out/libstdc++/libstdc++.a')),
        ('gcc-libstdcxx', Path('/work/runtime16/powerpc-eabi/lib/libstdc++.a')),
    ):
        if archive.is_file():
            symbols = subprocess.run([str(build.nm), '--defined-only', '--extern-only', str(archive)],
                                     capture_output=True, text=True, check=True)
            (args.output / (name + '-defined.txt')).write_text(symbols.stdout)
    # Record pinned dependency identity alongside compiler diagnostics.
    revision = subprocess.run(['git', '-c', 'safe.directory=' + str(args.datachannel.resolve()),
                              '-C', str(args.datachannel), 'rev-parse', 'HEAD'],
                              capture_output=True, text=True, check=True).stdout.strip()
    (args.output / 'datachannel-revision.txt').write_text(revision + '\n')
    (args.output / 'results.json').write_text(json.dumps(results, indent=2))
    print(json.dumps(results, indent=2))
    return 0 if all(item['compiled'] != item['expected_failure']
                    and item.get('symbols_collected', True) for item in results.values()) else 1


if __name__ == '__main__':
    sys.exit(main())
