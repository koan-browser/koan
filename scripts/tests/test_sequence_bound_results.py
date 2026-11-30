#!/usr/bin/env python3
# Copyright 2026 The Koan Authors
# Use of this source code is governed by the MIT license that can be
# found in the LICENSE file.
"""Every SequenceBound call of a method that returns a value takes it.

base::SequenceBound<T>::AsyncCall(&T::Method) CHECKs, in release builds too,
that a method returning anything but void is followed by .Then() (or is
wrapped in base::IgnoreResult()): "Then() not invoked for a method that
returns a non-void type" (base/threading/sequence_bound.h). Nothing else
catches it before the call runs: #568's download crashed Koan at the first
response because UpdatePartialFile::Open()'s bool went unread.
"""

import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SRC = ROOT / 'src'

_CALL = re.compile(r'AsyncCall\(\s*&(\w+)::(\w+)\s*\)')


def _sources(*suffixes):
  return [p for p in SRC.rglob('*') if p.suffix in suffixes and p.is_file()]


def _class_body(text, name):
  """The text between the braces of `class|struct name ... {`, or None."""
  match = re.search(r'\b(?:class|struct)\s+%s\b[^;{]*\{' % re.escape(name),
                    text)
  if not match:
    return None
  depth = 1
  i = match.end()
  while i < len(text) and depth:
    depth += {'{': 1, '}': -1}.get(text[i], 0)
    i += 1
  return text[match.end():i]


def _return_type(headers, cls, method):
  """The declared return type of cls::method in `headers`, or None."""
  for text in headers:
    body = _class_body(text, cls)
    if body is None:
      continue
    match = re.search(
        r'(?:^|[;{}]|public:|private:|protected:)\s*'
        r'(?:static\s+|virtual\s+)?([\w:<>,*&\s]+?)\s+%s\s*\(' %
        re.escape(method), body, re.MULTILINE)
    if match:
      return ' '.join(match.group(1).split())
  return None


def _statement_from(text, start):
  end = text.find(';', start)
  return text[start:end if end != -1 else len(text)]


def unread_results(sources, headers):
  """(file, line, Class::Method) for each non-void AsyncCall without Then()."""
  found = []
  for path, text in sources:
    # base::IgnoreResult(&T::Method) doesn't match _CALL.
    for match in _CALL.finditer(text):
      cls, method = match.group(1), match.group(2)
      returns = _return_type(headers, cls, method)
      if returns is None or returns == 'void':
        continue
      if '.Then(' not in _statement_from(text, match.end()):
        line = text.count('\n', 0, match.start()) + 1
        found.append((path, line, '%s::%s' % (cls, method)))
  return found


class SequenceBoundResultsTest(unittest.TestCase):

  def test_every_result_is_taken(self):
    sources = [(str(p.relative_to(ROOT)), p.read_text())
               for p in _sources('.cc', '.mm')]
    headers = [p.read_text() for p in _sources('.h', '.cc', '.mm')]
    self.assertEqual(unread_results(sources, headers), [])

  def test_finds_an_unread_result(self):
    header = """
class File {
 public:
  bool Open(const base::FilePath& path, bool append);
  void Close();
  std::optional<int> Size() const;
};
"""
    source = """
  file_.AsyncCall(&File::Open).WithArgs(path, true);
  file_.AsyncCall(&File::Close);
  file_.AsyncCall(&File::Open)
      .WithArgs(path, false)
      .Then(base::BindOnce(&Owner::OnOpened, weak));
  file_.AsyncCall(base::IgnoreResult(&File::Open)).WithArgs(path, true);
  file_.AsyncCall(&File::Size);
"""
    self.assertEqual(unread_results([('a.cc', source)], [header]),
                     [('a.cc', 2, 'File::Open'), ('a.cc', 8, 'File::Size')])


if __name__ == '__main__':
  unittest.main()
