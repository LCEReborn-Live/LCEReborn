import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import publish_manifests


class PublicationTests(unittest.TestCase):
    def test_refuse_catalog_before_matching_payload(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / 'LCE-Windows-x64-Updates.json').write_text(json.dumps({
                'version': 'v1.2.3', 'packages': [{'name': 'delta.lcepatch', 'bytes': 10, 'sha256': 'a' * 64}]}))
            with patch.object(publish_manifests, 'gh', side_effect=[
                    json.dumps({'isDraft': False, 'assets': []}), json.dumps({'assets': []})]) as gh:
                with self.assertRaisesRegex(ValueError, 'Published package'):
                    publish_manifests.publish(root, 'v1.2.3', 'owner/repo')
                self.assertEqual(gh.call_count, 2)

    def test_metadata_uses_permanent_release_and_versioned_name(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / 'LCE-Linux-arm64-Install.json').write_text(json.dumps({'version': 'v1.2.3'}))
            calls = []
            def gh(repo, *args):
                calls.append(args)
                if args[:3] == ('release', 'view', 'v1.2.3'):
                    return json.dumps({'isDraft': False, 'assets': []})
                if args[:2] == ('release', 'view'):
                    return json.dumps({'assets': []})
                self.assertEqual(args[:3], ('release', 'upload', 'update-manifests'))
                self.assertEqual(Path(args[3]).name, 'v1.2.3--LCE-Linux-arm64-Install.json')
                return ''
            with patch.object(publish_manifests, 'gh', side_effect=gh):
                publish_manifests.publish(root, 'v1.2.3', 'owner/repo')
            self.assertEqual(len(calls), 3)


if __name__ == '__main__':
    unittest.main()
