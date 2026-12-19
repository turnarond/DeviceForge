# -*- coding: utf-8 -*-
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

import devtools.release_asset as ra  # noqa: E402

HEX = "a" * 64

class ReleaseAssetTest(unittest.TestCase):
    def test_format_and_parse_roundtrip(self):
        text = ra.format_sha256sums("File.zip", HEX)
        self.assertEqual(ra.parse_sha256sums(text, "File.zip"), HEX)

    def test_parse_missing_entry_raises(self):
        with self.assertRaises(ValueError):
            ra.parse_sha256sums("", "File.zip")

    def test_parse_duplicate_conflict_raises(self):
        text = f"{HEX}  File.zip\n{'b'*64}  File.zip\n"
        with self.assertRaises(ValueError):
            ra.parse_sha256sums(text, "File.zip")

    def test_parse_uppercase_normalized(self):
        self.assertEqual(ra.parse_sha256sums(f"{'A'*64}  File.zip\n", "File.zip"), HEX)

    def test_check_release_assets_ok(self):
        text = ra.format_sha256sums("File.zip", HEX)
        self.assertEqual(ra.check_release_assets(["File.zip", "SHA256SUMS"], text, "File.zip", HEX), [])

    def test_check_release_assets_missing_zip(self):
        errors = ra.check_release_assets(["SHA256SUMS"], "", "File.zip")
        self.assertTrue(any("File.zip" in e for e in errors))

    def test_check_release_assets_missing_sums(self):
        errors = ra.check_release_assets(["File.zip"], "", "File.zip")
        self.assertTrue(any("SHA256SUMS" in e for e in errors))

    def test_check_release_assets_digest_mismatch(self):
        text = ra.format_sha256sums("File.zip", HEX)
        errors = ra.check_release_assets(["File.zip", "SHA256SUMS"], text, "File.zip", "b"*64)
        self.assertTrue(any("不匹配" in e for e in errors))

    def test_asset_names_from_json_object(self):
        text = '{"assets":[{"name":"a.zip"},{"name":"SHA256SUMS"}]}'
        self.assertEqual(ra.asset_names_from_json(text), ["a.zip", "SHA256SUMS"])

    def test_asset_names_from_json_empty(self):
        self.assertEqual(ra.asset_names_from_json('{"assets":[]}'), [])

    def test_asset_names_from_json_bare_list(self):
        self.assertEqual(ra.asset_names_from_json('[{"name":"x"}]'), ["x"])

    def test_asset_names_from_json_skips_invalid_entries(self):
        text = '{"assets":[{"name":"a.zip"},{"other":1},{"name":2},"junk"]}'
        self.assertEqual(ra.asset_names_from_json(text), ["a.zip"])
