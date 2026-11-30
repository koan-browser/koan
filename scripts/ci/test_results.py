#!/usr/bin/env python3
# Copyright 2026 The Koan Authors
# Use of this source code is governed by the MIT license that can be
# found in the LICENSE file.
"""Summarises a Chromium test launcher run for the CI job summary.

  test_results.py <title> <summary.json> <launcher exit code>

<summary.json> is what --test-launcher-summary-output writes
(base/test/launcher/test_results_tracker.cc). Prints a Markdown section:
the counts, then each test that failed (its last try did not pass, with the
start of its output), each flaky one (failed, then passed on a retry), and
the disabled ones. Exits 1 when the run failed: a test failed, the launcher
exited non-zero, the summary is missing or unreadable, or no test ran (a
filter that matches nothing must not pass quietly).
"""

import json
import sys

PASSED = 'SUCCESS'
SKIPPED = {'SKIPPED', 'NOTRUN'}
# How much of a failed test's output goes into the summary; the whole log is
# an artifact of the job.
SNIPPET_LINES = 40


def outcomes(summary):
  """{test name: [statuses of each try, in order]} over every iteration."""
  tries = {}
  for iteration in summary.get('per_iteration_data', []):
    for name, results in iteration.items():
      for result in results:
        tries.setdefault(name, []).append(result)
  return tries


def snippet(result):
  text = result.get('output_snippet', '') or ''
  lines = text.rstrip().splitlines()
  if len(lines) > SNIPPET_LINES:
    lines = ['...'] + lines[-SNIPPET_LINES:]
  return '\n'.join(lines)


def report(title, summary, exit_code):
  """(markdown, failed) for one launcher run; summary may be None."""
  out = [f'### {title}', '']
  if summary is None:
    out.append(f'**Failed:** no test results (launcher exit {exit_code}).')
    return '\n'.join(out) + '\n', True

  tries = outcomes(summary)
  failed = sorted(n for n, r in tries.items()
                  if r[-1].get('status') not in {PASSED} | SKIPPED)
  flaky = sorted(n for n, r in tries.items() if n not in failed and
                 any(t.get('status') != PASSED for t in r) and
                 r[-1].get('status') == PASSED)
  passed = sum(1 for r in tries.values() if r[-1].get('status') == PASSED)
  skipped = sum(1 for r in tries.values() if r[-1].get('status') in SKIPPED)
  disabled = summary.get('disabled_tests', [])

  bad = bool(failed) or exit_code != 0 or passed == 0
  verdict = 'Failed' if bad else 'Passed'
  out.append(f'**{verdict}:** {passed} passed, {len(failed)} failed, '
             f'{len(flaky)} flaky, {skipped} skipped, {len(disabled)} disabled '
             f'(launcher exit {exit_code}).')
  if passed == 0 and not failed:
    out.append('')
    out.append('No test ran: check the filter and the launcher log.')
  if failed:
    out += ['', 'Failed tests:', '']
    for name in failed:
      last = tries[name][-1]
      out.append(f'- `{name}`: {last.get("status")}')
    for name in failed:
      text = snippet(tries[name][-1])
      if text:
        out += ['', f'<details><summary><code>{name}</code></summary>', '',
                '```', text, '```', '', '</details>']
  if flaky:
    out += ['', 'Flaky (passed on a retry):', '']
    out += [f'- `{name}`' for name in flaky]
  if disabled:
    out += ['', 'Disabled:', '']
    out += [f'- `{name}`' for name in sorted(disabled)]
  return '\n'.join(out) + '\n', bad


def main(argv):
  if len(argv) != 4:
    print(__doc__, file=sys.stderr)
    return 2
  title, path, code = argv[1], argv[2], int(argv[3])
  try:
    with open(path, encoding='utf-8') as f:
      summary = json.load(f)
  except (OSError, ValueError):
    summary = None
  text, bad = report(title, summary, code)
  sys.stdout.write(text)
  return 1 if bad else 0


if __name__ == '__main__':
  sys.exit(main(sys.argv))
