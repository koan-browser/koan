#!/usr/bin/env python3
# Copyright 2026 The Koan Authors
# Use of this source code is governed by the MIT license that can be
# found in the LICENSE file.
"""Pins the names of Koan's Safe Storage key (#832).

The key that encrypts cookies, saved passwords and card numbers lives in the
macOS login keychain and in the Linux Secret Service or KWallet under a name.
Koan's is "Koan Safe Storage" (the old build's, so its profiles keep their
data), never Chromium's. Changing a name once profiles exist makes them lose
that data, so these tests fail if a patch drifts from these exact values or
stops replacing exactly upstream's non-branded lines.
"""

import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
PATCHES = ROOT / 'patches'
LINUX = PATCHES / ('components/os_crypt/async/browser/'
                   'freedesktop_secret_key_provider.h.patch')
MAC = PATCHES / 'components/os_crypt/common/keychain_password_mac.mm.patch'


def changed(patch):
  """(removed, added) lines of a patch, comments and blanks dropped."""
  removed, added = [], []
  for line in patch.read_text().splitlines():
    if line.startswith(('---', '+++')):
      continue
    body = line[1:].strip()
    if not body or body.startswith('//'):
      continue
    if line.startswith('-'):
      removed.append(body)
    elif line.startswith('+'):
      added.append(body)
  return removed, added


class SafeStoragePatchesTest(unittest.TestCase):

  def test_linux_keyring_names(self):
    removed, added = changed(LINUX)
    self.assertEqual(removed, [
        'static constexpr char kKWalletFolder[] = "Chromium Keys";',
        'static constexpr char kKeyName[] = "Chromium Safe Storage";',
        'static constexpr char kAppName[] = "chromium";',
    ])
    self.assertEqual(added, [
        'static constexpr char kKWalletFolder[] = "Koan Keys";',
        'static constexpr char kKeyName[] = "Koan Safe Storage";',
        'static constexpr char kAppName[] = "koan";',
    ])

  def test_mac_keychain_names(self):
    removed, added = changed(MAC)
    self.assertEqual(removed, [
        'const char kDefaultServiceName[] = "Chromium Safe Storage";',
        'const char kDefaultAccountName[] = "Chromium";',
    ])
    self.assertEqual(added, [
        'const char kDefaultServiceName[] = "Koan Safe Storage";',
        'const char kDefaultAccountName[] = "Koan";',
    ])

  def test_only_the_non_branded_branch_changes(self):
    # The swapped lines sit between upstream's `#else` and `#endif` of the
    # GOOGLE_CHROME_BRANDING block: the Chrome-branded names are context.
    for patch in (LINUX, MAC):
      text = patch.read_text()
      self.assertEqual(len(re.findall(r'^@@', text, re.M)), 1, patch)
      hunk = text.split('@@', 2)[2]
      self.assertLess(hunk.index('\n #else\n'), hunk.index('\n-'), patch)
      self.assertLess(hunk.rindex('\n+'), hunk.index('\n #endif\n'), patch)
      self.assertIn('Chrome Safe Storage', hunk)
      self.assertNotRegex(hunk, r'\n[-+].*Chrome Safe Storage')

  def test_no_other_patch_names_a_safe_storage_key(self):
    for patch in PATCHES.rglob('*.patch'):
      if patch in (LINUX, MAC):
        continue
      self.assertNotIn('Safe Storage', patch.read_text(), patch)

  def test_rebase_rows(self):
    rows = [line for line in (ROOT / 'docs/REBASE.md').read_text().splitlines()
            if line.startswith('|')]
    for name in ('components/os_crypt/common/keychain_password_mac.mm',
                 'components/os_crypt/async/browser/'
                 'freedesktop_secret_key_provider.h'):
      self.assertTrue(any('`%s`' % name in row for row in rows), name)
    self.assertFalse(any('koan_branding.h' in row and 'Safe Storage' in row
                         for row in rows))


if __name__ == '__main__':
  unittest.main()
