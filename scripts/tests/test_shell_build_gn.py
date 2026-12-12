#!/usr/bin/env python3
# Copyright 2026 The Koan Authors
# Use of this source code is governed by the MIT license that can be
# found in the LICENSE file.
"""The shell's GN target lists every source file, and nothing else.

`pnpm dev` builds whatever is in shell/src, but the binary's copy is built by
shell/src/BUILD.gn (build_webui), which needs explicit lists. A file missing
from the lists works in development and is absent from the shipped browser.
"""

import pathlib
import re
import unittest

SRC = pathlib.Path(__file__).resolve().parents[2] / 'shell' / 'src'


def gn_list(text, name):
  match = re.search(r'\b%s = \[(.*?)\]' % name, text, re.S)
  return sorted(re.findall(r'"([^"]+)"', match.group(1))) if match else []


class ShellBuildGnTest(unittest.TestCase):

  def test_lists_match_folder(self):
    gn = (SRC / 'BUILD.gn').read_text()
    files = sorted(
        p.relative_to(SRC).as_posix() for p in SRC.rglob('*') if p.is_file())
    ts = [f for f in files if f.endswith('.ts') and not f.endswith('.d.ts')]
    css = [f for f in files if f.endswith('.css')]
    self.assertEqual(gn_list(gn, 'ts_files'), ts)
    self.assertEqual(gn_list(gn, 'css_files'), css)
    self.assertEqual(gn_list(gn, 'static_files'),
                     [f for f in files if f.endswith('.html')])


if __name__ == '__main__':
  unittest.main()
