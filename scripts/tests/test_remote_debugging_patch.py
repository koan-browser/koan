#!/usr/bin/env python3
# Copyright 2026 The Koan Authors
# Use of this source code is governed by the MIT license that can be
# found in the LICENSE file.
"""The remote-debugging patch turns on Chromium's default-user-data-dir check.

Chrome refuses --remote-debugging-port/-pipe on the default profile, but only
in Google-branded builds. Koan's patch makes the non-branded check default to
on (#833). This test pins what the patch is allowed to do (flip that one
default and nothing else) and that the docs say so. The behaviour is tested
against a build by scripts/e2e/remote_debugging_default_profile.sh (Linux) and
scripts/mac/remote_debugging.sh (Mac).
"""

import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
PATCH = (ROOT / 'patches/chrome/browser/devtools/'
         'remote_debugging_server.cc.patch')
KNOB = 'g_enable_default_user_data_dir_check_for_chromium_branding_for_testing'
LINUX_SCRIPT = ROOT / 'scripts/e2e/remote_debugging_default_profile.sh'
MAC_SCRIPT = ROOT / 'scripts/mac/remote_debugging.sh'


class RemoteDebuggingPatchTest(unittest.TestCase):

  def setUp(self):
    self.lines = PATCH.read_text().splitlines()
    body = [l for l in self.lines if not l.startswith(('---', '+++'))]
    self.removed = [l[1:] for l in body if l.startswith('-')]
    self.added = [l[1:] for l in body if l.startswith('+')]

  def test_patch_is_for_the_one_file(self):
    self.assertEqual(
        self.lines[0],
        'diff --git a/chrome/browser/devtools/remote_debugging_server.cc '
        'b/chrome/browser/devtools/remote_debugging_server.cc')
    self.assertEqual(
        [l for l in self.lines if l.startswith('diff --git')], [self.lines[0]])

  def test_flips_the_default_from_false_to_true(self):
    self.assertEqual(self.removed, ['    false;'])
    self.assertIn('    true;', self.added)

  def test_adds_only_the_flip_and_comments(self):
    extra = [l for l in self.added if l != '    true;']
    self.assertTrue(extra)
    self.assertTrue(extra[0].startswith('// Koan'), extra[0])
    for l in extra:
      self.assertTrue(l.startswith('//'), l)

  def test_the_knob_is_the_declaration_the_value_belongs_to(self):
    text = '\n'.join(self.lines)
    self.assertRegex(text, re.escape(KNOB) + r' =\n[-+ ]*    (false|true);')

  def test_docs_mention_it(self):
    rebase = (ROOT / 'docs/REBASE.md').read_text()
    self.assertIn('remote_debugging_server.cc', rebase)
    self.assertIn(KNOB, rebase)
    self.assertIn('scripts/mac/remote_debugging.sh', rebase)
    self.assertIn('scripts/e2e/remote_debugging_default_profile.sh', rebase)
    self.assertIn('scripts/tests/test_remote_debugging_patch.py', rebase)
    security = (ROOT / 'SECURITY.md').read_text()
    self.assertIn('non-default data directory', security)
    self.assertIn('already running', security)
    self.assertIn('case-insensitive', security)
    self.assertIn('~/.var/app/dev.koan.Koan/config/koan', security)

  def test_scripts_keep_the_pipe_fds_open_and_the_real_profile_out(self):
    for script in (LINUX_SCRIPT, MAC_SCRIPT):
      text = script.read_text()
      self.assertIn('3</dev/null 4>/dev/null', text, script)
      self.assertNotIn('3<&-', text, script)
    mac = MAC_SCRIPT.read_text()
    self.assertIn('HOME="$fake_home"', mac)
    self.assertIn('used_fake_home', mac)
    linux = LINUX_SCRIPT.read_text()
    self.assertIn('XDG_CONFIG_HOME="$work/$leg/config"', linux)
    self.assertIn('-u CHROME_CONFIG_HOME', linux)
    self.assertIn('-u CHROME_USER_DATA_DIR', linux)


if __name__ == '__main__':
  unittest.main()
