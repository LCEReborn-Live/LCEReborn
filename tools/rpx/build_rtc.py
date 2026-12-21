"""Build pinned libdatachannel and bundled ICE/SCTP for the Cafe ABI.

Requires a target Mbed TLS installation and an exception/thread-capable Cafe
runtime. This does not enable RTC in the game or establish runtime compatibility.
Use --configure-only to inspect CMake dependency/platform failures first.
"""
import argparse
import json
import shlex
from pathlib import Path
import subprocess
import sys

import build_redhills as cafe

REVISION = '9e6a13abbb6846c003d817d0387b6706466e2b03'


def cmake_string(value):
    return '"' + str(value).replace('\\', '/').replace('"', '\\"').replace(';', '\\;') + '"'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('source', 'redhills', 'wut', 'runtime16', 'third-party', 'mbedtls', 'out'):
        parser.add_argument('--' + name, required=True, type=Path)
    parser.add_argument('--configure-only', action='store_true')
    parser.add_argument('-j', '--jobs', type=int, default=2)
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error('--jobs must be positive')
    revision = subprocess.check_output(
        ['git', '-c', 'safe.directory=' + str(args.source.resolve()),
         '-C', str(args.source), 'rev-parse', 'HEAD'], text=True).strip()
    if revision != REVISION:
        parser.error('libdatachannel revision must be ' + REVISION)
    for relative in ('deps/libjuice/CMakeLists.txt', 'deps/usrsctp/CMakeLists.txt',
                     'deps/plog/CMakeLists.txt'):
        if not (args.source / relative).is_file():
            parser.error('missing initialized submodule: ' + relative)
    if not (args.mbedtls / 'include/mbedtls/ssl.h').is_file():
        parser.error('--mbedtls must contain target headers and static libraries')
    libraries = {}
    for name in ('mbedtls', 'mbedx509', 'mbedcrypto'):
        matches = [args.mbedtls / directory / ('lib' + name + '.a') for directory in ('lib', 'lib64')]
        libraries[name] = next((path.resolve() for path in matches if path.is_file()), None)
        if libraries[name] is None:
            parser.error('missing target archive: lib' + name + '.a')
    build = cafe.Build(args.redhills.resolve(), args.wut.resolve(), args.runtime16.resolve(),
                       cafe.ThirdParty.from_directory(args.third_party.resolve()))
    args.out.mkdir(parents=True, exist_ok=True)
    toolchain = args.out.resolve() / 'cafe-rtc.cmake'
    cxx_flags = [flag for flag in build.game_flags
                 if flag not in ('-std=gnu++14', '-fno-exceptions', '-fno-threadsafe-statics')]
    mbed_flags = ['-I' + str(args.mbedtls.resolve() / 'include'),
                  '-DMBEDTLS_USER_CONFIG_FILE="mbedtls_user_config.h"']
    if not (args.mbedtls / 'include/mbedtls_user_config.h').is_file():
        parser.error('missing Cafe Mbed TLS user configuration; use build_mbedtls.py')
    cxx_flags += ['-std=gnu++17', '-fexceptions', '-fthreadsafe-statics'] + mbed_flags
    # Quote each compiler argument; preserve paths containing spaces in CMake's flag string.
    values = {
        'CMAKE_SYSTEM_NAME': 'Generic', 'CMAKE_SYSTEM_PROCESSOR': 'powerpc',
        'CMAKE_C_COMPILER': build.clang, 'CMAKE_CXX_COMPILER': build.clang,
        'CMAKE_AR': build.ar, 'CMAKE_NM': build.nm,
        'CMAKE_TRY_COMPILE_TARGET_TYPE': 'STATIC_LIBRARY',
        'CMAKE_RANLIB': cafe.toolchain.llvm_tool('llvm-ranlib', build.clang),
        'CMAKE_C_FLAGS_INIT': shlex.join(build.game_c_flags + mbed_flags),
        'CMAKE_CXX_FLAGS_INIT': shlex.join(cxx_flags),
        'CMAKE_FIND_ROOT_PATH': args.mbedtls.resolve(),
        'CMAKE_FIND_ROOT_PATH_MODE_PROGRAM': 'NEVER',
        'CMAKE_FIND_ROOT_PATH_MODE_LIBRARY': 'ONLY',
        'CMAKE_FIND_ROOT_PATH_MODE_INCLUDE': 'ONLY',
        'CMAKE_FIND_ROOT_PATH_MODE_PACKAGE': 'ONLY',
    }
    toolchain.write_text('\n'.join('set(%s %s)' % (key, cmake_string(value))
                                   for key, value in values.items()) + '\n', encoding='utf-8')
    command = ['cmake', '-S', str(args.source.resolve()), '-B', str(args.out.resolve() / 'build'),
               '-DCMAKE_TOOLCHAIN_FILE=' + str(toolchain), '-DCMAKE_BUILD_TYPE=Release',
               '-DBUILD_SHARED_LIBS=OFF', '-DBUILD_SHARED_DEPS_LIBS=OFF',
               '-DUSE_MBEDTLS=ON', '-DUSE_NICE=OFF', '-DNO_MEDIA=ON',
               '-DNO_WEBSOCKET=ON', '-DNO_EXAMPLES=ON', '-DNO_TESTS=ON',
               '-DMbedTLS_INCLUDE_DIR=' + str(args.mbedtls.resolve() / 'include')]
    components = {'mbedtls': 'MbedTLS', 'mbedx509': 'MbedX509', 'mbedcrypto': 'MbedCrypto'}
    command += ['-D%s_LIBRARY=%s' % (components[name], path) for name, path in libraries.items()]
    (args.out / 'configure-command.json').write_text(json.dumps(command, indent=2), encoding='utf-8')
    with (args.out / 'configure.log').open('w', encoding='utf-8') as log:
        result = subprocess.run(command, stdout=log, stderr=subprocess.STDOUT)
    if result.returncode or args.configure_only:
        return result.returncode
    with (args.out / 'build.log').open('w', encoding='utf-8') as log:
        return subprocess.run(['cmake', '--build', str(args.out.resolve() / 'build'),
                               '--parallel', str(args.jobs)], stdout=log,
                              stderr=subprocess.STDOUT).returncode


if __name__ == '__main__':
    sys.exit(main())
