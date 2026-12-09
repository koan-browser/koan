#!/usr/bin/env python3
# Copyright 2026 The Koan Authors
# Use of this source code is governed by the MIT license that can be
# found in the LICENSE file.
"""Koan's Flatpak may read exactly the folders the import dialog looks in on
Linux, and two files of ~/.ssh for SSH remote profiles, read-only.

Settings' "Import bookmarks and settings" is Chromium's, which on Linux reads
only Firefox (chrome/common/importer/firefox_importer_utils_linux.cc), plus
Koan's Chromium-based browsers (src/browser/importer/koan_chromium_reader.cc,
the Linux kBrowsers table). A folder the manifest grants beyond those is
access Koan doesn't use; one it misses is a browser the Flatpak can't import.

SSH remote profiles (src/browser/remote/, #445) read ~/.ssh/config and
~/.ssh/known_hosts and use the SSH agent socket; nothing else of ~/.ssh, so
private key files stay unreadable to the browser (owner, 2026-12-08). Granting
all of ~/.ssh is the owner's open question; this test then changes with it.
"""

import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
MANIFEST = ROOT / 'flatpak/dev.koan.Koan.yml'
KOAN_READER = ROOT / 'src/browser/importer/koan_chromium_reader.cc'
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


# SSH remote profiles: the user's ssh config and known hosts, read-only.
SSH_FILES = ['.ssh/config', '.ssh/known_hosts']


def chromium_dirs():
  """The Linux kBrowsers table's folders in koan_chromium_reader.cc."""
  source = KOAN_READER.read_text()
  linux = source.split('#else', 1)[1].split('#endif', 1)[0]
  return re.findall(r'\{u"[^"]+",\s*"([^"]+)"\}', linux)


def manifest_home_args(manifest):
  """The manifest's --filesystem entries under the home folder."""
  return re.findall(r'^\s*-\s*(--filesystem=~/\S+)\s*$', manifest,
                    re.MULTILINE)


class FlatpakImportPathsTest(unittest.TestCase):

  def test_manifest_reads_exactly_the_importers_folders(self):
    self.assertIn('.config/google-chrome', chromium_dirs())
    expected = [
        f'--filesystem=~/{d}:ro'
        for d in FIREFOX_DIRS + chromium_dirs() + SSH_FILES
    ]
    self.assertEqual(sorted(expected),
                     sorted(manifest_home_args(MANIFEST.read_text())))

  def test_ssh_gets_the_agent_and_no_key_files(self):
    manifest = MANIFEST.read_text()
    self.assertRegex(manifest, r'(?m)^\s*-\s*--socket=ssh-auth\s*$')
    ssh = [arg for arg in manifest_home_args(manifest) if '/.ssh' in arg]
    self.assertEqual(sorted(ssh),
                     sorted(f'--filesystem=~/{f}:ro' for f in SSH_FILES))
    # Not the folder itself, nor anything that could reach it.
    for arg in ('--filesystem=home', '--filesystem=host',
                '--filesystem=~/.ssh', '--talk-name=org.freedesktop.Flatpak'):
      self.assertNotRegex(manifest, rf'(?m)^\s*-\s*{re.escape(arg)}(:\w+)?\s*$')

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
