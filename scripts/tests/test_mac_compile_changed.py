#!/usr/bin/env python3
# Copyright 2026 The Koan Authors
# Use of this source code is governed by the MIT license that can be
# found in the LICENSE file.
"""Tests for scripts/ci/mac_compile_changed.sh's source and object selection
(issues #707 and #716)."""

import pathlib
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SCRIPT = ROOT / 'scripts' / 'ci' / 'mac_compile_changed.sh'

# out/Koan/obj/<dir>/<target>.ninja, as gn writes them for the Mac.
NINJA = {
    'koan/browser/ui/views/views.ninja': [
        'build obj/koan/browser/ui/views/views/koan_rows.o: cxx '
        '../../koan/browser/ui/views/koan_rows.cc || obj/koan/x.stamp',
        'build obj/koan/browser/ui/views/views/koan_shared.o: cxx '
        '../../koan/browser/ui/views/koan_shared.cc',
        'build obj/koan/browser/ui/views/views/koan_other.o: cxx '
        '../../koan/browser/ui/views/koan_other.cc',
        '  source_file_part = koan_rows.cc',
    ],
    'koan/test/browsertests_impl.ninja': [
        'build obj/koan/test/browsertests_impl/koan_top_row_browsertest.o: '
        'cxx ../../koan/test/browser/koan_top_row_browsertest.cc',
        'build obj/koan/test/browsertests_impl/koan_shared.o: cxx '
        '../../koan/browser/ui/views/koan_shared.cc',
    ],
    'koan/koan_unittests.ninja': [
        'build obj/koan/koan_unittests/koan_rows_unittest.o: cxx '
        '../../koan/browser/ui/views/koan_rows_unittest.cc',
    ],
    'top_level.ninja': [
        'build obj/top_level/top.o: cxx ../../top.cc',
    ],
}

# `gn desc out/Koan //chrome:chrome deps --all`, with the root first as
# compile() writes it; labels of other toolchains carry the toolchain.
DEPS = """//chrome:chrome
//base:base
//koan/browser/ui/views:views
//koan/test:browsertests_impl(//build/toolchain/mac:clang_x64)
"""


class SelectObjectsTest(unittest.TestCase):

  def setUp(self):
    self.tmp = pathlib.Path(tempfile.mkdtemp())
    self.addCleanup(subprocess.run, ['rm', '-rf', str(self.tmp)])
    for rel, lines in NINJA.items():
      path = self.tmp / 'obj' / rel
      path.parent.mkdir(parents=True, exist_ok=True)
      path.write_text('\n'.join(lines) + '\n')
    (self.tmp / 'deps.txt').write_text(DEPS)

  def select(self, *sources):
    present = self.tmp / 'present.txt'
    present.write_text(''.join(s + '\n' for s in sources))
    result = subprocess.run(
        ['bash', str(SCRIPT), 'select', str(present), str(self.tmp / 'obj'),
         str(self.tmp / 'deps.txt')],
        capture_output=True, text=True, check=False)
    self.assertEqual(result.returncode, 0, result.stderr)
    return [tuple(line.split('\t')) for line in result.stdout.splitlines()]

  def test_nightly_target_is_built(self):
    self.assertEqual(
        self.select('koan/browser/ui/views/koan_rows.cc'),
        [('koan/browser/ui/views/koan_rows.cc',
          'obj/koan/browser/ui/views/views/koan_rows.o',
          '//koan/browser/ui/views:views', 'build')])

  def test_browser_test_is_skipped(self):
    # #716: browsertests_impl isn't in //chrome:chrome's graph (only another
    # toolchain's label of that name, which doesn't count).
    self.assertEqual(
        self.select('koan/test/browser/koan_top_row_browsertest.cc'),
        [('koan/test/browser/koan_top_row_browsertest.cc',
          'obj/koan/test/browsertests_impl/koan_top_row_browsertest.o',
          '//koan/test:browsertests_impl', 'skip')])

  def test_unit_test_is_skipped(self):
    self.assertEqual(
        self.select('koan/browser/ui/views/koan_rows_unittest.cc'),
        [('koan/browser/ui/views/koan_rows_unittest.cc',
          'obj/koan/koan_unittests/koan_rows_unittest.o',
          '//koan:koan_unittests', 'skip')])

  def test_file_in_two_targets_builds_only_the_nightly_one(self):
    self.assertEqual(
        self.select('koan/browser/ui/views/koan_shared.cc'),
        [('koan/browser/ui/views/koan_shared.cc',
          'obj/koan/browser/ui/views/views/koan_shared.o',
          '//koan/browser/ui/views:views', 'build'),
         ('koan/browser/ui/views/koan_shared.cc',
          'obj/koan/test/browsertests_impl/koan_shared.o',
          '//koan/test:browsertests_impl', 'skip')])

  def test_views_and_browser_test_together(self):
    # The #710 case: the views file still compiles.
    rows = self.select('koan/test/browser/koan_top_row_browsertest.cc',
                       'koan/browser/ui/views/koan_rows.cc')
    self.assertEqual([(r[0], r[3]) for r in rows],
                     [('koan/browser/ui/views/koan_rows.cc', 'build'),
                      ('koan/test/browser/koan_top_row_browsertest.cc',
                       'skip')])

  def test_unlisted_and_unbuilt_files_have_no_rows(self):
    self.assertEqual(self.select('koan/browser/ui/views/koan_linux.cc'), [])

  def test_top_level_target_label(self):
    self.assertEqual(self.select('top.cc'),
                     [('top.cc', 'obj/top_level/top.o', '//:top_level',
                       'skip')])


class SourcesTest(unittest.TestCase):
  """`sources <base>` on a scratch repo."""

  def setUp(self):
    self.repo = pathlib.Path(tempfile.mkdtemp())
    self.addCleanup(subprocess.run, ['rm', '-rf', str(self.repo)])
    (self.repo / 'scripts' / 'ci').mkdir(parents=True)
    (self.repo / 'scripts' / 'ci' / SCRIPT.name).write_bytes(SCRIPT.read_bytes())
    self.write('src/browser/ui/views/koan_rows.h', 'h\n')
    self.write('src/browser/ui/views/koan_rows.cc',
               '#include "koan/browser/ui/views/koan_rows.h"\n')
    self.write('src/test/browser/koan_top_row_browsertest.cc', 't\n')
    self.git('init', '-q')
    self.commit('base')

  def git(self, *args):
    return subprocess.run(
        ['git', '-c', 'user.name=t', '-c', 'user.email=t@t', *args],
        cwd=self.repo, check=True, capture_output=True, text=True).stdout

  def write(self, rel, text):
    path = self.repo / rel
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text)

  def commit(self, msg):
    self.git('add', '-A')
    self.git('commit', '-q', '-m', msg)

  def sources(self):
    result = subprocess.run(
        ['bash', 'scripts/ci/' + SCRIPT.name, 'sources', 'HEAD^'],
        cwd=self.repo, capture_output=True, text=True, check=False)
    self.assertEqual(result.returncode, 0, result.stderr)
    return result.stdout.splitlines()

  def test_browser_test_and_views_file_are_listed(self):
    # Both are listed; compile() decides which the Mac nightly builds.
    self.write('src/test/browser/koan_top_row_browsertest.cc', 't2\n')
    self.write('src/browser/ui/views/koan_rows.cc', 'c2\n')
    self.commit('change')
    self.assertEqual(sorted(self.sources()),
                     ['koan/browser/ui/views/koan_rows.cc',
                      'koan/test/browser/koan_top_row_browsertest.cc'])

  def test_header_lists_its_source_and_includers(self):
    self.write('src/browser/ui/views/koan_rows.h', 'h2\n')
    self.commit('change')
    self.assertEqual(self.sources(), ['koan/browser/ui/views/koan_rows.cc'])


if __name__ == '__main__':
  unittest.main()
