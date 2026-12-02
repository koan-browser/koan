#!/usr/bin/env python3
# Copyright 2026 The Koan Authors
# Use of this source code is governed by the MIT license that can be
# found in the LICENSE file.
"""Tests for scripts/ci/restore_test_sources.py (issue #558)."""

import os
import pathlib
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'scripts' / 'ci'))
import restore_test_sources  # noqa: E402

# The entry as Chromium 158's DEPS has it, between two others.
DEPS = """
  'src/third_party/swiftshader': {
      'url': Var('swiftshader_git') + '/SwiftShader.git' + '@' + 'abc',
  },

  'src/third_party/test_fonts/test_fonts': {
      'dep_type': 'gcs',
      'condition': 'non_git_source',
      'bucket': 'chromium-fonts',
      'objects': [
          {
              'object_name': '9c07d19d9c5ee1ff94f717e6fb17e0c8c354e6f9',
              'sha256sum': 'f0e9628f9e43e3f3476cde06a1849058de460e0e037b7449ce0d42b9a73c37d5',
              'size_bytes': 33413117,
              'generation': 1775663926405386
          },
      ],
  },

  'src/third_party/text-fragments-polyfill/src': {
      'object_name': 'not-this-one',
  },
"""


class GcsObjectTest(unittest.TestCase):

  def test_reads_the_fonts_object(self):
    self.assertEqual(
        restore_test_sources.gcs_object(DEPS),
        ('chromium-fonts', '9c07d19d9c5ee1ff94f717e6fb17e0c8c354e6f9',
         'f0e9628f9e43e3f3476cde06a1849058de460e0e037b7449ce0d42b9a73c37d5',
         33413117))

  def test_missing_entry_fails_loudly(self):
    with self.assertRaises(ValueError):
      restore_test_sources.gcs_object("'src/other': {'bucket': 'x'},")

  def test_the_pinned_deps_if_checked_out(self):
    deps = ROOT / 'chromium' / 'src' / 'DEPS'
    if not deps.is_file():
      self.skipTest('no Chromium checkout')
    bucket, name, sha, size = restore_test_sources.gcs_object(deps.read_text())
    self.assertEqual(bucket, 'chromium-fonts')
    self.assertEqual(len(name), 40)
    self.assertEqual(len(sha), 64)
    self.assertGreater(size, 0)


class WriteIfChangedTest(unittest.TestCase):

  def test_writes_a_missing_file_and_its_folders(self):
    with tempfile.TemporaryDirectory() as tmp:
      path = os.path.join(tmp, 'a', 'b.html')
      self.assertTrue(restore_test_sources.write_if_changed(path, b'x'))
      self.assertEqual(pathlib.Path(path).read_bytes(), b'x')

  def test_leaves_the_same_file_and_its_mtime(self):
    with tempfile.TemporaryDirectory() as tmp:
      path = os.path.join(tmp, 'b.html')
      pathlib.Path(path).write_bytes(b'x')
      os.utime(path, (1000, 1000))
      self.assertFalse(restore_test_sources.write_if_changed(path, b'x'))
      self.assertEqual(os.path.getmtime(path), 1000)

  def test_replaces_a_different_file(self):
    with tempfile.TemporaryDirectory() as tmp:
      path = os.path.join(tmp, 'b.html')
      pathlib.Path(path).write_bytes(b'old')
      self.assertTrue(restore_test_sources.write_if_changed(path, b'new'))
      self.assertEqual(pathlib.Path(path).read_bytes(), b'new')


if __name__ == '__main__':
  unittest.main()
