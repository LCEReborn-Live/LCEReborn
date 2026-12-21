"""Cross-build static Mbed TLS for Cafe. No runtime or RPX is linked here."""
import argparse
import json
from pathlib import Path
import shlex
import subprocess
import sys

import build_redhills as cafe
from build_rtc import cmake_string

REVISION = 'e185d7fd85499c8ce5ca2a54f5cf8fe7dbe3f8df'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('source', 'redhills', 'wut', 'runtime16', 'third-party', 'out'):
        parser.add_argument('--' + name, required=True, type=Path)
    parser.add_argument('-j', '--jobs', type=int, default=2)
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error('--jobs must be positive')
    revision = subprocess.check_output(['git', '-c', 'safe.directory=' + str(args.source.resolve()),
                                        '-C', str(args.source), 'rev-parse', 'HEAD'], text=True).strip()
    if revision != REVISION:
        parser.error('Mbed TLS revision must be ' + REVISION)
    build = cafe.Build(args.redhills.resolve(), args.wut.resolve(), args.runtime16.resolve(),
                       cafe.ThirdParty.from_directory(args.third_party.resolve()))
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    config = Path(__file__).resolve().parent / 'rtc/mbedtls_user_config.h'
    flags = build.game_c_flags + ['-I' + str(config.parent),
                                '-DMBEDTLS_USER_CONFIG_FILE="mbedtls_user_config.h"']
    values = {
        'CMAKE_SYSTEM_NAME': 'Generic', 'CMAKE_SYSTEM_PROCESSOR': 'powerpc',
        'CMAKE_C_COMPILER': build.clang, 'CMAKE_AR': build.ar,
        'CMAKE_RANLIB': cafe.toolchain.llvm_tool('llvm-ranlib', build.clang),
        'CMAKE_TRY_COMPILE_TARGET_TYPE': 'STATIC_LIBRARY',
        'CMAKE_C_FLAGS_INIT': shlex.join(flags),
    }
    toolchain = out / 'cafe-mbedtls.cmake'
    toolchain.write_text('\n'.join('set(%s %s)' % (key, cmake_string(value))
                                   for key, value in values.items()) + '\n', encoding='utf-8')
    commands = [
        ['cmake', '-S', str(args.source.resolve()), '-B', str(out / 'build'),
         '-DCMAKE_TOOLCHAIN_FILE=' + str(toolchain), '-DCMAKE_BUILD_TYPE=Release',
         '-DCMAKE_INSTALL_PREFIX=' + str(out / 'install'), '-DENABLE_PROGRAMS=OFF',
         '-DENABLE_TESTING=OFF', '-DUSE_SHARED_MBEDTLS_LIBRARY=OFF', '-DUSE_STATIC_MBEDTLS_LIBRARY=ON'],
        ['cmake', '--build', str(out / 'build'), '--parallel', str(args.jobs)],
        ['cmake', '--install', str(out / 'build')],
    ]
    (out / 'commands.json').write_text(json.dumps(commands, indent=2), encoding='utf-8')
    for name, command in zip(('configure', 'build', 'install'), commands):
        with (out / (name + '.log')).open('w', encoding='utf-8') as log:
            result = subprocess.run(command, stdout=log, stderr=subprocess.STDOUT)
        if result.returncode:
            print('%s failed; see %s' % (name, out / (name + '.log')), file=sys.stderr)
            return result.returncode
    # Consumers must use the same configuration, including context layouts.
    (out / 'install/include/mbedtls_user_config.h').write_bytes(config.read_bytes())
    (out / 'revision.txt').write_text(REVISION + '\n', encoding='utf-8')
    return 0


if __name__ == '__main__':
    sys.exit(main())
