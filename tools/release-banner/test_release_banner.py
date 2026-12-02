from copy import deepcopy
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from urllib.parse import parse_qs, quote, urlsplit

from PIL import Image, ImageChops

from banner import DEFAULT_TEMPLATE, TEMPLATE_PATH, display_version, render_banner, version_layer
from publish import ASSET_LABEL, END, START, is_managed, publish, with_banner, without_banner


LONG_TAG = "v1.3.7-dev.20261202.community.windows64+rev.f05109e1"
PREVIEW_CLI = DEFAULT_TEMPLATE.parents[2] / "scripts/generate-release-banner.py"


class RenderTests(unittest.TestCase):
    def test_display_version_preserves_suffixes(self):
        self.assertEqual(display_version("v1.4.0"), "1.4.0")
        self.assertEqual(display_version("v1.3.7-beta.1"), "1.3.7 BETA 1")
        self.assertEqual(display_version("v1.3.7-rc.2+Rev.A"), "1.3.7 RC 2+Rev.A")
        self.assertEqual(display_version("v1.2.3-custom.edition+arm64"), "1.2.3-custom.edition+arm64")
        self.assertEqual(display_version("desktop/experimental"), "desktop/experimental")

    def test_native_resolution_and_only_version_pixels_change(self):
        with Image.open(DEFAULT_TEMPLATE) as template:
            original = template.convert("RGB")
        # Include the original edition line in the pixels that must stay clear of the version.
        edition = tuple(round(value * length) for value, length in zip(
            (0.245, 0.644, 0.789, 0.773), original.size * 2
        ))
        for tag in ("v1.4.0", "v1.3.7-beta.1", "v1.3.7-rc.2", LONG_TAG):
            with self.subTest(tag=tag):
                output = render_banner(DEFAULT_TEMPLATE, tag)
                self.assertEqual(output.size, original.size)
                layer, (x, y) = version_layer(display_version(tag), original.size)
                self.assertGreater(x, 0)
                self.assertGreater(y, 0)
                self.assertLess(x + layer.width, output.width)
                self.assertLess(y + layer.height, output.height)
                self.assertEqual(layer.getchannel("A").getbbox(), (0, 0, layer.width, layer.height))
                palette = set(layer.get_flattened_data())
                self.assertIn((255, 255, 0, 255), palette)
                self.assertIn((63, 63, 0, 255), palette)
                changed = ImageChops.difference(original, output)
                self.assertIsNotNone(changed.getbbox())
                self.assertIsNone(changed.crop(edition).getbbox())
                changed.paste((0, 0, 0), (x, y), layer.getchannel("A"))
                self.assertIsNone(changed.getbbox())

    def test_preview_works_without_a_repo_or_credentials(self):
        env = {key: value for key, value in os.environ.items() if key not in ("GH_TOKEN", "GITHUB_TOKEN")}
        with tempfile.TemporaryDirectory() as directory:
            result = Path(directory) / "preview.png"
            subprocess.run([sys.executable, str(PREVIEW_CLI), "--version=v2099.8.7-preview.no-banner-test-tag",
                            "--output", str(result)], cwd=directory, env=env, check=True, capture_output=True)
            with Image.open(DEFAULT_TEMPLATE) as original, Image.open(result) as preview:
                self.assertEqual(preview.size, original.size)


class MockGitHub:
    repository = "example/project"
    tag = "v1.3.7-beta.1"
    release_id = 41

    def __init__(self):
        self.release = {
            "id": self.release_id, "tag_name": self.tag, "name": "Beta 1", "prerelease": True,
            "draft": False, "body": "## Notes\r\n\r\n- Keep GitHub [links](https://github.com/)\n\n",
        }
        self.assets = [{"id": 7, "name": "game.zip", "label": "PC client"},
                       {"id": 8, "name": "release-banner-" + "b" * 24 + ".png", "label": "User-added image"}]
        self.calls = []
        self.upload_error = False
        self.patch_error = False
        self.edit_during_upload = ""

    def request(self, path, *, method="GET", body=None, raw=False, upload=False):
        self.calls.append((method, path))
        release_path = f"/releases/{self.release_id}"
        route = urlsplit(path).path
        if method == "GET":
            if route in (release_path, "/releases/tags/" + quote(self.tag, safe="")):
                return deepcopy(self.release)
            if route == "/git/ref/tags/" + self.tag:
                return {"ref": "refs/tags/" + self.tag, "object": {"type": "tag", "sha": "a" * 40}}
            if route == "/git/tags/" + "a" * 40:
                return {"object": {"type": "commit", "sha": "c" * 40}}
            if route == "/contents/" + TEMPLATE_PATH:
                assert raw and parse_qs(urlsplit(path).query) == {"ref": ["c" * 40]}
                return DEFAULT_TEMPLATE.read_bytes()
            if route == release_path + "/assets":
                return deepcopy(self.assets)
        if method == "POST" and route == release_path + "/assets":
            if self.upload_error:
                raise RuntimeError("simulated upload failed")
            assert upload
            query = parse_qs(urlsplit(path).query)
            name, label = query["name"][0], query["label"][0]
            result = {"id": 123, "name": name, "label": label, "state": "uploaded", "size": len(body),
                      "browser_download_url": f"https://github.com/{self.repository}/releases/download/{self.tag}/{name}"}
            self.assets.append(result)
            self.release["body"] += self.edit_during_upload
            return deepcopy(result)
        if method == "PATCH" and route == release_path:
            if self.patch_error:
                raise RuntimeError("simulated edit failed")
            assert set(body) == {"body"}
            self.release.update(body)
            return deepcopy(self.release)
        if method == "DELETE" and route.startswith("/releases/assets/"):
            asset_id = int(route.rsplit("/", 1)[1])
            self.assets = [asset for asset in self.assets if asset["id"] != asset_id]
            return None
        raise AssertionError(f"Unexpected API request: {method} {path}")


class PublicationTests(unittest.TestCase):
    def test_follows_release_id_and_tag_and_is_idempotent(self):
        api = MockGitHub()
        notes = api.release["body"]
        url = publish(api, api.tag, api.release_id)
        self.assertEqual(without_banner(api.release["body"]), notes)
        self.assertTrue(api.release["body"].startswith(START + "\n<p align=\"center\">"))
        self.assertIn(f'<img src="{url}" width="800" alt="LCEReborn Live — 1.3.7 BETA 1">', api.release["body"])
        self.assertIn(END + "\n\n## Notes", api.release["body"])
        self.assertEqual(api.release["name"], "Beta 1")
        self.assertTrue(api.release["prerelease"])
        api.calls.clear()
        self.assertEqual(publish(api, api.tag), url)
        self.assertTrue(all(method == "GET" for method, _ in api.calls))
        self.assertEqual(sum(is_managed(asset) for asset in api.assets), 1)

    def test_switches_description_before_retiring_previous_owned_asset(self):
        api = MockGitHub()
        notes = api.release["body"]
        old_name = "release-banner-" + "a" * 24 + ".png"
        old_url = f"https://github.com/{api.repository}/releases/download/{api.tag}/{old_name}"
        api.release["body"] = with_banner(notes, old_url, api.tag)
        api.assets.append({"id": 10, "name": old_name, "label": ASSET_LABEL})
        api.edit_during_upload = "\nNotes changed while the asset was uploading."
        publish(api, api.tag, api.release_id)
        self.assertEqual(without_banner(api.release["body"]), notes + api.edit_during_upload)
        self.assertEqual(api.release["body"].count(START), 1)
        self.assertEqual(api.release["body"].count(END), 1)
        self.assertEqual([asset["id"] for asset in api.assets], [7, 8, 123])
        self.assertEqual([method for method, _ in api.calls if method != "GET"], ["POST", "PATCH", "DELETE"])

    def test_failed_upload_leaves_existing_description_and_assets(self):
        api = MockGitHub()
        api.upload_error = True
        notes = api.release["body"]
        assets = deepcopy(api.assets)
        with self.assertRaisesRegex(RuntimeError, "simulated upload failed"):
            publish(api, api.tag, api.release_id)
        self.assertEqual(api.release["body"], notes)
        self.assertEqual(api.assets, assets)

    def test_retry_after_failed_edit_reuses_uploaded_image(self):
        api = MockGitHub()
        api.patch_error = True
        notes = api.release["body"]
        with self.assertRaisesRegex(RuntimeError, "simulated edit failed"):
            publish(api, api.tag, api.release_id)
        self.assertEqual(api.release["body"], notes)
        self.assertEqual(sum(is_managed(asset) for asset in api.assets), 1)
        api.patch_error = False
        api.calls.clear()
        publish(api, api.tag, api.release_id)
        self.assertEqual([method for method, _ in api.calls if method != "GET"], ["PATCH"])
        self.assertEqual(without_banner(api.release["body"]), notes)

    def test_invalid_markers_and_wrong_tag_are_read_only(self):
        api = MockGitHub()
        with self.assertRaisesRegex(ValueError, "same published release"):
            publish(api, "v9.7.5", api.release_id)
        api.release["body"] += START
        with self.assertRaisesRegex(ValueError, "malformed"):
            publish(api, api.tag, api.release_id)
        self.assertTrue(all(method == "GET" for method, _ in api.calls))


if __name__ == "__main__":
    unittest.main()
