import unittest
from pathlib import Path


class InstallerArtTest(unittest.TestCase):
    def test_inno_wizard_images_are_png(self):
        launcher = Path(__file__).resolve().parents[2] / "resources" / "launcher"
        for name in ("setup-side.png", "icon.png"):
            with self.subTest(image=name), (launcher / name).open("rb") as image:
                self.assertEqual(image.read(8), b"\x89PNG\r\n\x1a\n")
