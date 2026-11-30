#!/usr/bin/env python3
# Copyright 2026 The Koan Authors
# Use of this source code is governed by the MIT license that can be
# found in the LICENSE file.
"""Tests for scripts/ci/test_results.py, the C++ test summary of the Linux
build (issue #558)."""

import json
import pathlib
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SCRIPT = ROOT / 'scripts' / 'ci' / 'test_results.py'
sys.path.insert(0, str(SCRIPT.parent))
import test_results  # noqa: E402


def run(*tests, disabled=()):
  """A launcher summary: each test is (name, [status of each try])."""
  iteration = {}
  for name, statuses in tests:
    iteration[name] = [{
        'status': s,
        'output_snippet': f'{name} said {s}\n'
    } for s in statuses]
  return {'disabled_tests': list(disabled), 'per_iteration_data': [iteration]}


class ReportTest(unittest.TestCase):

  def test_all_passed(self):
    text, bad = test_results.report(
        'Unit', run(('A.x', ['SUCCESS']), ('A.y', ['SUCCESS'])), 0)
    self.assertFalse(bad)
    self.assertIn('**Passed:** 2 passed, 0 failed', text)

  def test_a_failure_names_the_test_and_shows_its_output(self):
    text, bad = test_results.report(
        'Unit', run(('A.x', ['SUCCESS']), ('A.broken', ['FAILURE'])), 1)
    self.assertTrue(bad)
    self.assertIn('- `A.broken`: FAILURE', text)
    self.assertIn('A.broken said FAILURE', text)
    self.assertNotIn('- `A.x`', text)

  def test_crash_and_timeout_fail(self):
    for status in ('CRASH', 'TIMEOUT', 'FAILURE_ON_EXIT'):
      _, bad = test_results.report('B', run(('A.x', [status])), 1)
      self.assertTrue(bad, status)

  def test_passed_on_retry_is_flaky_not_failed(self):
    text, bad = test_results.report(
        'B', run(('A.x', ['FAILURE', 'SUCCESS']), ('A.y', ['SUCCESS'])), 0)
    self.assertFalse(bad)
    self.assertIn('1 flaky', text)
    self.assertIn('Flaky (passed on a retry)', text)

  def test_failed_after_retries_is_failed(self):
    text, bad = test_results.report(
        'B', run(('A.x', ['FAILURE', 'FAILURE']), ('A.y', ['SUCCESS'])), 1)
    self.assertTrue(bad)
    self.assertIn('- `A.x`: FAILURE', text)

  def test_launcher_exit_code_alone_fails(self):
    _, bad = test_results.report('B', run(('A.x', ['SUCCESS'])), 1)
    self.assertTrue(bad)

  def test_no_test_ran_fails(self):
    text, bad = test_results.report('B', run(), 0)
    self.assertTrue(bad)
    self.assertIn('No test ran', text)

  def test_missing_summary_fails(self):
    text, bad = test_results.report('B', None, 0)
    self.assertTrue(bad)
    self.assertIn('no test results', text)

  def test_skipped_and_disabled_are_listed_not_failed(self):
    text, bad = test_results.report(
        'B',
        run(('A.x', ['SUCCESS']), ('A.y', ['SKIPPED']),
            disabled=['A.DISABLED_z']), 0)
    self.assertFalse(bad)
    self.assertIn('1 skipped, 1 disabled', text)
    self.assertIn('- `A.DISABLED_z`', text)

  def test_long_output_keeps_the_end(self):
    summary = {
        'per_iteration_data': [{
            'A.x': [{
                'status': 'FAILURE',
                'output_snippet': '\n'.join(f'line {i}' for i in range(100))
            }]
        }]
    }
    text, _ = test_results.report('B', summary, 1)
    self.assertIn('line 99', text)
    self.assertNotIn('line 10\n', text)


class MainTest(unittest.TestCase):

  def test_exit_codes(self):
    with tempfile.TemporaryDirectory() as tmp:
      good = pathlib.Path(tmp) / 'good.json'
      good.write_text(json.dumps(run(('A.x', ['SUCCESS']))))
      bad = pathlib.Path(tmp) / 'bad.json'
      bad.write_text(json.dumps(run(('A.x', ['FAILURE']))))
      for path, code, want in ((good, 0, 0), (bad, 1, 1),
                               (pathlib.Path(tmp) / 'none.json', 0, 1)):
        r = subprocess.run(
            [sys.executable, '-I', str(SCRIPT), 'T',
             str(path), str(code)],
            capture_output=True,
            text=True)
        self.assertEqual(r.returncode, want, r.stdout + r.stderr)
        self.assertIn('### T', r.stdout)


if __name__ == '__main__':
  unittest.main()
