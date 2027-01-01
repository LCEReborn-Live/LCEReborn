import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


REPO = Path(__file__).resolve().parents[2]


@unittest.skipUnless(shutil.which('cmake') and shutil.which('ninja'), 'requires CMake and Ninja')
class SwitchRomfsTest(unittest.TestCase):
    def test_standalone_and_full_romfs(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            files = {
                'resources/pc/ui/client.txt': 'client',
                'resources/switch/skinSwitch.fui': 'switch',
                'tools/build/third_party/bearssl-LICENSE.txt': 'license',
                'prepared/Common/Media/MediaWiiU.arc': 'media',
                'prepared/music/track.dat': 'audio',
                'prepared/WiiU/DLC/Old_Textures/TexturePack.pck': 'classic textures',
                'prepared/WiiU/DLC/Battle Map Pack 0/Data/CavernHuge_MG01.mcs': 'largeplus map',
            }
            for name, contents in files.items():
                path = root / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(contents, encoding='utf-8')

            romfs_module = (REPO / 'tools/build/switch-romfs.cmake').as_posix()
            (root / 'CMakeLists.txt').write_text(
                'cmake_minimum_required(VERSION 3.24)\n'
                'project(SwitchRomfsTest NONE)\n'
                f'include("{romfs_module}")\n'
                'lce_switch_romfs(standalone)\n'
                'lce_switch_romfs(full prepared)\n',
                encoding='utf-8',
            )
            subprocess.run(['cmake', '-S', '.', '-B', 'build', '-G', 'Ninja'], cwd=root, check=True)
            subprocess.run(['cmake', '--build', 'build', '--target', 'standalone', 'full'], cwd=root, check=True)

            for name in ('standalone', 'full'):
                romfs = root / 'build' / name
                self.assertEqual((romfs / 'resources/ui/skinSwitch.fui').read_text(), 'switch')
                self.assertFalse((romfs / 'packs/Old_Textures').exists())
            self.assertFalse((root / 'build/standalone/assets').exists())
            full = root / 'build/full/assets'
            self.assertEqual((full / 'Common/Media/MediaWiiU.arc').read_text(), 'media')
            self.assertEqual((full / 'WiiU/DLC/Old_Textures/TexturePack.pck').read_text(), 'classic textures')
            self.assertEqual((full / 'WiiU/DLC/Battle Map Pack 0/Data/CavernHuge_MG01.mcs').read_text(), 'largeplus map')
