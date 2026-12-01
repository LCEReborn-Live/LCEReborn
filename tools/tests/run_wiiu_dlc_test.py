#!/usr/bin/env python3
"""Run Wii U DLC directory discovery and mounting against the release asset manifest."""

import argparse
import json
import os
from pathlib import Path
import subprocess


ROOT = Path(__file__).resolve().parents[2]


def between(contents, start, end):
    first = contents.index(start)
    return contents[first:contents.index(end, first)].rstrip()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cxx', default=os.environ.get('CXX', 'g++'))
    parser.add_argument('--baseline', help='read discovery code from this ref for the regression comparison')
    args = parser.parse_args()
    source_file = 'source/platform/wiiu/CStorage.cpp'
    if args.baseline:
        source = subprocess.check_output(['git', 'show', f'{args.baseline}:{source_file}'], cwd=ROOT).decode()
    else:
        source = (ROOT / source_file).read_text(encoding='utf-8')
    out = ROOT / 'build/wiiu-dlc-host-tests'
    out.mkdir(parents=True, exist_ok=True)
    methods = between(source, 'void CStorage::AddInstalled(', 'int CStorage::GetDLC(')
    if not args.baseline:
        methods += '\n' + between(source, 'int CStorage::GetDLC(', 'int CStorage::GetMountedDLCIndex(')
        methods += '\n' + between(source, 'void CStorage::DLCOnCreate(', 'void CStorage::InitialiseGenericData(')
        atlas = (ROOT / 'source/game/client/render/TextureAtlas.cpp').read_text(encoding='utf-8')
        (out / 'dlc_atlas.inc').write_text(
            between(atlas, 'static unsigned int AtlasCellSize(', 'void TextureAtlas::stitch(') + '\n', encoding='utf-8')
    (out / 'dlc_methods.inc').write_text(methods + '\n', encoding='utf-8')

    manifest = json.loads((ROOT / 'assets/.bundle-manifest.json').read_text(encoding='utf-8'))['files']
    roots = ('WiiU/DLC/', 'WiiU/CU/DLC/')
    packs = sorted({(index, name[len(root):].split('/')[0]) for name in manifest
                    for index, root in enumerate(roots) if name.startswith(root)})
    if len(packs) < 18:
        raise ValueError('The regression needs a release manifest with additional DLC')
    entries = ',\n'.join(f'{{{index}, {json.dumps(name)}}}' for index, name in packs)
    kraken = 'WiiU/DLC/Glide Beasts Track Pack/Data/Kraken_MG03.mcs' in manifest
    (out / 'dlc_manifest.inc').write_text(
        'static const struct { unsigned root; const char* name; } kDlcDirectories[] = {\n'
        + entries + '\n};\n'
        + 'static bool HasKrakenMap() { return ' + ('true' if kraken else 'false') + '; }\n', encoding='utf-8')

    test = ROOT / 'tools/tests/wiiu_stability/dlc.cpp'
    executable = out / ('dlc.exe' if os.name == 'nt' else 'dlc')
    if Path(args.cxx).stem.lower() == 'cl':
        command = [args.cxx, '/nologo', '/EHsc', '/std:c++14', '/I' + str(ROOT / 'source'), '/I' + str(out)]
        command += ['/DLCE_DLC_BASELINE'] if args.baseline else []
        command += [str(test), '/Fe:' + str(executable)]
    else:
        command = [args.cxx, '-std=c++14', '-I' + str(ROOT / 'source'), '-I' + str(out)]
        command += ['-DLCE_DLC_BASELINE'] if args.baseline else []
        command += [str(test), '-o', str(executable)]
    subprocess.run(command, cwd=out, check=True)
    subprocess.run([str(executable)], cwd=out, check=True, timeout=30)


if __name__ == '__main__':
    main()
