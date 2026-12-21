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
    flags = [flag for flag in build.game_flags if flag != '-std=gnu++14']
    flags += ['-std=gnu++17', '-I' + str(args.datachannel / 'include'),
              '-DRTC_ENABLE_MEDIA=0', '-DRTC_ENABLE_WEBSOCKET=0']
    cases = {
        'rtc_headers': '#include <rtc/rtc.hpp>\nvoid probe() { rtc::Configuration config; }\n',
        'threads': '#include <thread>\n#include <mutex>\n#include <condition_variable>\n'
                   'void probe() { std::mutex m; std::condition_variable cv; '
                   'std::thread t([] {}); t.join(); }\n',
        'exceptions': '#include <stdexcept>\nvoid probe() { try { throw std::runtime_error("probe"); } '
                      'catch (const std::exception&) {} }\n',
    }
    results = {}
    for name, text in cases.items():
        source = args.output / (name + '.cpp')
        source.write_text(text)
        command = [str(build.clang), *flags, '-c', str(source), '-o', str(args.output / (name + '.o'))]
        result = subprocess.run(command, capture_output=True, text=True, errors='replace')
        (args.output / (name + '.log')).write_text(result.stdout + result.stderr)
        results[name] = {'compiled': result.returncode == 0, 'command': command}
    (args.output / 'results.json').write_text(json.dumps(results, indent=2))
    print(json.dumps(results, indent=2))
    return 0 if all(item['compiled'] for item in results.values()) else 1


if __name__ == '__main__':
    sys.exit(main())
