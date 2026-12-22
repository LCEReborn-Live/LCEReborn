import sys
from pathlib import Path
import unittest
from unittest.mock import patch

TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))
import package_pc


class PackageNoticesTest(unittest.TestCase):
    def test_readme_does_not_depend_on_repository_readme_layout(self):
        source = {'commit': '1' * 40, 'dirty': False,
                  'repository': 'https://github.com/LCEReborn-Live/LCEReborn'}
        read = package_pc.read

        def without_readme(path):
            self.assertNotEqual(Path(path).name, 'README.md')
            return read(path)

        for linux in (False, True):
            with self.subTest(linux=linux), patch.object(package_pc, 'LINUX', linux), \
                    patch.object(package_pc, 'read', side_effect=without_readme):
                text = package_pc.readme_text(source, '2.35')
                self.assertIn('Not affiliated with or endorsed by Mojang Studios', text)
                self.assertIn(source['repository'] + '/tree/' + source['commit'], text)


if __name__ == '__main__':
    unittest.main()
