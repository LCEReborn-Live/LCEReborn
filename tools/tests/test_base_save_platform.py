"""Compile the real format detector; exercise compressed Wii U and PS4 containers."""
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import unittest
import zlib


ROOT = Path(__file__).resolve().parents[2]


@unittest.skipUnless(shutil.which('cmake') and shutil.which('ninja'), 'requires CMake, Ninja, C++ and zlib')
class BaseSavePlatformTest(unittest.TestCase):
    def test_native_detector(self):
        source = (ROOT / 'source/game/data/ConsoleSaveFileCommon.cpp').read_text()
        start = source.index('ESavePlatform ConsoleSaveFileCommon::BaseSavePlatform(')
        end = source.index('void ConsoleSaveFileCommon::_initSaveFromData(', start)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / 'check.cpp').write_text('''
#include <cstdint>
#include <cstddef>
#include <zlib.h>
#include <cassert>
#include <fstream>
#include <iterator>
#include <vector>
enum ESavePlatform { eSavePlatform_WIIU, eSavePlatform_PS4 };
struct ConsoleSaveFileCommon {
    static ESavePlatform BaseSavePlatform(const void*, unsigned int);
};
''' + source[start:end] + '''
int main(int argc, char** argv) {
    assert(ConsoleSaveFileCommon::BaseSavePlatform(nullptr, 8) == eSavePlatform_WIIU);
    for (int i = 1; i < argc; i += 2) {
        std::ifstream input(argv[i], std::ios::binary);
        assert(input.good());
        std::vector<char> data((std::istreambuf_iterator<char>(input)), {});
        assert(ConsoleSaveFileCommon::BaseSavePlatform(data.data(),
            static_cast<unsigned int>(data.size())) ==
            (argv[i+1][0] == '1' ? eSavePlatform_PS4 : eSavePlatform_WIIU));
    }
}
''')
            (root / 'CMakeLists.txt').write_text('''
cmake_minimum_required(VERSION 3.16)
project(base_save_check LANGUAGES CXX)
find_package(ZLIB REQUIRED)
add_executable(check check.cpp)
target_compile_features(check PRIVATE cxx_std_11)
target_link_libraries(check PRIVATE ZLIB::ZLIB)
''')
            arguments = []
            for name, endian in (('wiiu', '>'), ('ps4', '<')):
                # Size bytes deliberately ambiguous; decoded header must decide byte order.
                payload = struct.pack(endian + 'IIHH', 12, 0, 7, 7) + bytes(65536 - 12)
                path = root / name
                path.write_bytes(bytes(4) + struct.pack(endian + 'I', len(payload)) + zlib.compress(payload))
                arguments.extend([str(path), '1' if endian == '<' else '0'])
            for name, data in (('short', b'\0' * 7), ('broken', b'\0' * 8 + b'bad zlib')):
                path = root / name
                path.write_bytes(data)
                arguments.extend([str(path), '0'])
            maps = os.environ.get('LCE_TEST_MAPS')
            if maps:
                paths = sorted(Path(maps).rglob('*Huge_MG01.mcs'))
                self.assertEqual(len(paths), 21)
                for path in paths:
                    data = path.read_bytes()
                    payload = zlib.decompress(data[8:])
                    self.assertEqual(len(payload), int.from_bytes(data[4:8], 'little'), str(path))
                    index, count, _, version = struct.unpack('<IIHH', payload[:12])
                    self.assertTrue(1 <= version <= 12, str(path))
                    self.assertLessEqual(index + count * 144, len(payload), str(path))
                    for offset in range(index, index + count * 144, 144):
                        length, start = struct.unpack_from('<II', payload, offset + 128)
                        self.assertGreaterEqual(start, 12, str(path))
                        self.assertLessEqual(start + length, index, str(path))
                    arguments.extend([str(path), '1'])
            configure = ['cmake', '-S', str(root), '-B', str(root / 'build'), '-G', 'Ninja']
            for key in ('ZLIB_LIBRARY', 'ZLIB_INCLUDE_DIR'):
                if os.environ.get(key):
                    configure.append('-D' + key + '=' + os.environ[key])
            subprocess.run(configure, check=True)
            subprocess.run(['cmake', '--build', str(root / 'build')], check=True)
            executable = root / 'build' / ('check.exe' if os.name == 'nt' else 'check')
            subprocess.run([str(executable), *arguments], check=True)


if __name__ == '__main__':
    unittest.main()
