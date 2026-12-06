#!/usr/bin/env python3
# Copyright 2026 The Koan Authors
# Use of this source code is governed by the MIT license that can be
# found in the LICENSE file.
"""Koan's Flatpak may read exactly the folders Chromium's own import looks
in on Linux, read-only.

The new base has no import of its own: Settings' "Import bookmarks and
settings" is Chromium's, which on Linux reads only Firefox, from
chrome/common/importer/firefox_importer_utils_linux.cc. A folder the
manifest grants beyond those is access Koan doesn't use.
"""

import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
MANIFEST = ROOT / 'flatpak/dev.koan.Koan.yml'
UPSTREAM = (ROOT / 'chromium/src/chrome/common/importer/'
            'firefox_importer_utils_linux.cc')

# kFirefoxProfileStorageBasePaths joined with kFirefoxProfilesIniSubpath's
# folder. The XDG path (~/.config/mozilla/firefox) is looked up through
# XDG_CONFIG_HOME, which in the sandbox is the app's own folder.
FIREFOX_DIRS = [
    '.mozilla/firefox',
    'snap/firefox/common/.mozilla/firefox',
    '.var/app/org.mozilla.firefox/.mozilla/firefox',
]


def manifest_home_args(manifest):
  """The manifest's --filesystem entries under the home folder."""
  return re.findall(r'^\s*-\s*(--filesystem=~/\S+)\s*$', manifest,
                    re.MULTILINE)


class FlatpakImportPathsTest(unittest.TestCase):

  def test_manifest_reads_exactly_firefoxs_folders(self):
    expected = [f'--filesystem=~/{d}:ro' for d in FIREFOX_DIRS]
    self.assertEqual(sorted(expected),
                     sorted(manifest_home_args(MANIFEST.read_text())))

  def test_upstream_still_reads_them(self):
    # Only where a Chromium checkout sits next to the repo (not in ci.yml).
    if not UPSTREAM.exists():
      self.skipTest('no Chromium checkout')
    source = UPSTREAM.read_text()
    self.assertIn('FILE_PATH_LITERAL("snap/firefox/common")', source)
    self.assertIn('FILE_PATH_LITERAL(".var/app/org.mozilla.firefox")', source)
    self.assertIn('FILE_PATH_LITERAL(".mozilla/firefox/profiles.ini")', source)


if __name__ == '__main__':
  unittest.main()
