#!/usr/bin/env python3
# Copyright 2026 The Koan Authors
# Use of this source code is governed by the MIT license that can be
# found in the LICENSE file.
"""Tests for scripts/ci/find_base.sh, against a fake `gh`.

The fake `gh` on PATH answers `gh api` from a recorded list of runs and their
artifacts the way the GitHub API does: the runs of a workflow, newest
first, narrowed by ?branch= and ?event=, a page of ?per_page= at ?page=; a
run's artifacts; a tag (git/ref/tags/<name>, and an annotated tag's
object, git/tags/<sha>), or a 404; CHROMIUM_VERSION at a commit
(contents/CHROMIUM_VERSION?ref=, base64 wrapped as GitHub does), or a 404;
and how two commits compare (compare/<base>...<head>: .status). --jq goes
through the real jq. Skipped without bash or jq.
"""

import json
import os
import pathlib
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SCRIPT = ROOT / 'scripts' / 'ci' / 'find_base.sh'

FAKE_GH = r'''#!/usr/bin/env python3
import base64, json, os, subprocess, sys, urllib.parse
args = sys.argv[1:]
assert args[0] == 'api', args
path, jq = args[1], args[args.index('--jq') + 1]
data = json.load(open(os.environ['FAKE_GH_DATA']))
with open(os.environ['FAKE_GH_LOG'], 'a') as log:
  log.write(path + '\n')
fail = os.environ.get('FAKE_GH_FAIL')
if fail:
  # FAKE_GH_FAIL=<part of the path>:<times>: that many calls fail like a
  # GitHub outage, then they work ('always': never).
  part, times = fail.rsplit(':', 1)
  if part in path:
    count_file = os.environ['FAKE_GH_DATA'] + '.failed'
    failed = int(open(count_file).read()) if os.path.exists(count_file) else 0
    if times == 'always' or failed < int(times):
      open(count_file, 'w').write(str(failed + 1))
      sys.stderr.write('gh: HTTP 502: Server Error (https://api.github.com/'
                       + path + ')\n')
      sys.exit(1)
url = urllib.parse.urlsplit(path)
query = dict(urllib.parse.parse_qsl(url.query))
parts = url.path.split('/')
if '/git/ref/tags/' in url.path or '/git/tags/' in url.path:
  table = data['tags'] if '/git/ref/' in url.path else data['tag_objects']
  if parts[-1] not in table:
    sys.stderr.write('gh: Not Found (HTTP 404)\n')
    sys.exit(1)
  body = {'object': table[parts[-1]]}
elif parts[-1] == 'CHROMIUM_VERSION' and parts[-2] == 'contents':
  content = data['chromium'].get(query['ref'], data['default_chromium'])
  if content is None:
    sys.stderr.write('gh: Not Found (HTTP 404)\n')
    sys.exit(1)
  encoded = base64.b64encode(content.encode()).decode()
  body = {'content': '\n'.join(encoded[i:i + 60]
                               for i in range(0, len(encoded), 60)) + '\n'}
elif parts[-2] == 'compare':
  body = {'status': data['compare'].get(parts[-1], 'diverged')}
elif parts[-1] == 'artifacts':
  body = {'artifacts': data['artifacts'].get(parts[-2], [])}
else:
  runs = [r for r in data['runs'] if r['workflow'] == parts[-2]
          and query.get('branch', r['head_branch']) == r['head_branch']
          and query.get('event', r['event']) == r['event']]
  runs.sort(key=lambda r: r['created_at'], reverse=True)
  per_page = int(query.get('per_page', 30))
  page = int(query.get('page', 1))
  body = {'total_count': len(runs),
          'workflow_runs': runs[(page - 1) * per_page:page * per_page]}
out = subprocess.run(['jq', '-r', jq], input=json.dumps(body), text=True,
                     capture_output=True, check=True).stdout
sys.stdout.write(out)
'''

BOTH = ['koan-linux-source.tar.zst', 'koan-linux-out-final.tar.zst']
# CHROMIUM_VERSION's content, as in the repository: the version, then the
# Chromium commit.
M159 = '159.0.8154.59\nfeb46ee808abee961e9321277b70b55697d3f8ad\n'
M158 = '158.0.8127.18\n6449d9f9a6a906edff724b7b220199b3fde4615c\n'
NEW = 'ci/rethink-v1'

MAC = ['koan-mac-source.tar.zst', 'koan-mac-out-final.tar.zst']


def _time(n):
  """The n-th minute after 2026-11-26T00:00:00Z, as the API writes it."""
  return f'2026-11-26T{n // 60:02d}:{n % 60:02d}:00Z'


@unittest.skipUnless(shutil.which('bash') and shutil.which('jq'),
                     'needs bash and jq')
class FindBaseTest(unittest.TestCase):

  def setUp(self):
    self.tmp = pathlib.Path(tempfile.mkdtemp())
    self.addCleanup(shutil.rmtree, self.tmp)
    bin_dir = self.tmp / 'bin'
    bin_dir.mkdir()
    gh = bin_dir / 'gh'
    gh.write_text(FAKE_GH)
    gh.chmod(0o755)
    self.runs = []
    self.artifacts = {}
    self.tags = {}
    self.tag_objects = {}
    self.chromium = {}
    self.compare = {}
    self.clock = 0

  def add_run(self, event='schedule', branch='develop', conclusion='success',
              artifacts=(), workflow='linux.yml', sha=None, chromium=M159):
    """A run; its commit's CHROMIUM_VERSION is `chromium` (None: no file)."""
    self.clock += 1
    run_id = 1000 + len(self.runs)
    self.chromium[sha or f'{run_id:040x}'] = chromium
    self.runs.append({'id': run_id, 'workflow': workflow, 'event': event,
                      'head_branch': branch, 'conclusion': conclusion,
                      'head_sha': sha or f'{run_id:040x}',
                      'created_at': _time(self.clock)})
    self.artifacts[str(run_id)] = [{'name': n, 'expired': False}
                                   for n in artifacts]
    return run_id

  def add_release(self, tag='v0.0.3-alpha.1', event='push', annotated=False,
                  **kwargs):
    """A release.yml run of `tag`, which points at the run's commit."""
    sha = f'{0xabc000 + len(self.runs):040x}'
    if annotated:
      tag_sha = f'{0xdef000 + len(self.runs):040x}'
      self.tags[tag] = {'type': 'tag', 'sha': tag_sha}
      self.tag_objects[tag_sha] = {'type': 'commit', 'sha': sha}
    else:
      self.tags[tag] = {'type': 'commit', 'sha': sha}
    branch = kwargs.pop('branch', tag)
    return self.add_run(event=event, branch=branch, workflow='release.yml',
                        sha=sha, **kwargs)

  def run_find(self, run='0', workflow='linux.yml', prefix='koan-linux',
               **extra):
    data = self.tmp / 'data.json'
    data.write_text(json.dumps({'runs': self.runs,
                                'artifacts': self.artifacts,
                                'tags': self.tags,
                                'tag_objects': self.tag_objects,
                                'chromium': self.chromium,
                                'default_chromium': M159,
                                'compare': self.compare}))
    (self.tmp / 'data.json.failed').unlink(missing_ok=True)
    self.log = self.tmp / 'gh.log'
    self.log.write_text('')
    env = dict(os.environ, FAKE_GH_DATA=str(data), FAKE_GH_LOG=str(self.log),
               PATH=f'{self.tmp / "bin"}{os.pathsep}{os.environ["PATH"]}',
               GH_REPO='owner/repo', RUN=run, CHROMIUM=M159.rstrip('\n'),
               GH_API_DELAY='0')
    for key in ('GITHUB_OUTPUT', 'GITHUB_STEP_SUMMARY', 'FAKE_GH_FAIL',
                'GH_API_TRIES', 'BRANCHES', 'LINE', 'SHA'):
      env.pop(key, None)
    # The scripts still take release runs as bases when asked to; the new
    # base has no release workflow, so none is the default.
    env['RELEASE_WORKFLOW'] = 'release.yml'
    env.update(extra)
    env = {k: v for k, v in env.items() if v is not None}
    return subprocess.run(['bash', str(SCRIPT), workflow, prefix], env=env,
                          capture_output=True, text=True)

  def find(self, **kwargs):
    result = self.run_find(**kwargs)
    self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
    return result.stdout.strip().splitlines()[-1]

  def test_base_behind_more_than_50_pull_request_runs(self):
    # #537: a dozen labelled pull requests made more than 50 runs after the
    # last develop run, and the newest 50 runs held no base.
    base = self.add_run(artifacts=BOTH)
    for _ in range(120):
      self.add_run(event='pull_request', branch='feature',
                   artifacts=['koan-linux-source.tar.zst'])
    self.assertEqual(self.find(), f'base_run={base}')
    # Only the trusted lines' schedule and workflow_dispatch runs of
    # linux.yml, and release.yml's push and workflow_dispatch runs, were
    # asked for.
    lists = [p for p in self.log.read_text().split() if '/workflows/' in p]
    self.assertTrue(lists)
    for path in lists:
      if '/workflows/release.yml/' in path:
        self.assertRegex(path, r'event=(push|workflow_dispatch)&')
      else:
        self.assertIn('/workflows/linux.yml/', path)
        self.assertRegex(path, r'branch=(develop|ci/rethink-v1)&')
        self.assertRegex(path, r'event=(schedule|workflow_dispatch)&')
    for branch in ('develop', NEW):
      self.assertTrue([p for p in lists if f'branch={branch}&' in p], branch)

  def test_newest_of_both_events_with_both_archives(self):
    self.add_run(artifacts=BOTH)
    dispatch = self.add_run(event='workflow_dispatch', artifacts=BOTH)
    self.add_run(artifacts=['koan-linux-source.tar.zst'])  # no out-final
    self.add_run(conclusion='failure', artifacts=BOTH)
    self.add_run(conclusion=None, artifacts=BOTH)  # still running
    self.assertEqual(self.find(), f'base_run={dispatch}')

  def test_never_this_run_nor_other_branches_or_events(self):
    older = self.add_run(artifacts=BOTH)
    self.add_run(event='pull_request', branch='develop', artifacts=BOTH)
    self.add_run(event='push', artifacts=BOTH)
    self.add_run(event='workflow_dispatch', branch='feature', artifacts=BOTH)
    self.add_run(workflow='macos.yml', artifacts=BOTH)
    # Branches stacked on the new base's line, and its pull requests.
    self.add_run(event='workflow_dispatch',
                 branch='feat/ssh-remote-profiles-core', artifacts=BOTH)
    self.add_run(event='pull_request', branch=NEW, artifacts=BOTH)
    self.add_run(event='push', branch=NEW, artifacts=BOTH)
    this = self.add_run(artifacts=BOTH)
    self.assertEqual(self.find(run=str(this)), f'base_run={older}')

  def test_expired_archive_is_no_base(self):
    run = self.add_run(artifacts=BOTH)
    self.artifacts[str(run)][1]['expired'] = True
    self.assertEqual(self.find(), 'base_run=')

  def test_pages_past_the_first_hundred(self):
    base = self.add_run(artifacts=BOTH)
    for _ in range(150):
      self.add_run(conclusion='failure')
    self.assertEqual(self.find(), f'base_run={base}')

  def test_no_runs(self):
    self.assertEqual(self.find(), 'base_run=')

  def test_newest_of_nightlies_and_releases(self):
    # A release after the last nightly is the base (it may be the first
    # build on a new Chromium), and the next nightly after it is too.
    self.add_run(artifacts=BOTH)
    release = self.add_release(artifacts=BOTH)
    self.assertEqual(self.find(), f'base_run={release}')
    nightly = self.add_run(artifacts=BOTH)
    self.assertEqual(self.find(), f'base_run={nightly}')
    # The same for the Mac's: release.yml's runs are shared.
    mac = self.add_release(tag='v0.0.3-alpha.2', artifacts=MAC + BOTH)
    self.assertEqual(self.find(workflow='macos.yml', prefix='koan-mac'),
                     f'base_run={mac}')

  def test_release_dispatch_from_develop_or_the_tag(self):
    older = self.add_release(tag='v1.0.0', event='workflow_dispatch',
                             annotated=True, artifacts=BOTH)
    self.assertEqual(self.find(), f'base_run={older}')
    # From develop: develop's workflow files built the tag.
    develop = self.add_release(tag='v1.0.1', event='workflow_dispatch',
                               branch='develop', artifacts=BOTH)
    self.assertEqual(self.find(), f'base_run={develop}')

  def test_never_an_untrusted_release_run(self):
    base = self.add_run(artifacts=BOTH)
    # A dispatch from a branch, even one named like a tag: its own
    # workflow files ran.
    self.add_run(workflow='release.yml', event='workflow_dispatch',
                 branch='feature', artifacts=BOTH)
    self.add_run(workflow='release.yml', event='workflow_dispatch',
                 branch='v9.9.9', artifacts=BOTH)
    # A tag whose commit isn't the run's (moved, or a branch of its name).
    moved = self.add_release(tag='v2.0.0', artifacts=BOTH)
    self.tags['v2.0.0'] = {'type': 'commit', 'sha': 'f' * 40}
    # Not a tag name release.yml takes, other events, failures, the wrong
    # platform's archives.
    self.add_release(tag='nightly', artifacts=BOTH)
    self.add_release(tag='v2.0.1', event='pull_request', artifacts=BOTH)
    self.add_release(tag='v2.0.2', event='schedule', artifacts=BOTH)
    self.add_release(tag='v2.0.3', conclusion='failure', artifacts=BOTH)
    self.add_release(tag='v2.0.4', conclusion=None, artifacts=BOTH)
    mac_only = self.add_release(tag='v2.0.5', artifacts=MAC)
    self.assertEqual(self.find(), f'base_run={base}')
    self.assertEqual(self.find(workflow='macos.yml', prefix='koan-mac'),
                     f'base_run={mac_only}')
    del self.tags['v2.0.5']  # A deleted tag: no base either.
    self.assertEqual(self.find(workflow='macos.yml', prefix='koan-mac'),
                     'base_run=')
    self.assertNotEqual(self.find(), f'base_run={moved}')

  def test_this_release_run_is_not_its_own_base(self):
    nightly = self.add_run(artifacts=BOTH)
    this = self.add_release(artifacts=BOTH)
    self.assertEqual(self.find(run=str(this)), f'base_run={nightly}')

  def test_releases_can_be_left_out(self):
    nightly = self.add_run(artifacts=BOTH)
    self.add_release(artifacts=BOTH)
    self.assertEqual(self.find(RELEASE_WORKFLOW=''), f'base_run={nightly}')
    self.assertNotIn('release.yml', self.log.read_text())

  def test_no_release_workflow_by_default(self):
    nightly = self.add_run(artifacts=BOTH)
    self.add_release(artifacts=BOTH)
    result = self.run_find(RELEASE_WORKFLOW=None)
    self.assertEqual(result.returncode, 0, result.stderr)
    self.assertEqual(result.stdout.strip().splitlines()[-1],
                     f'base_run={nightly}')
    self.assertNotIn('release.yml', self.log.read_text())

  # Two trusted lines (2026-12-10): develop (the old build, Chromium 158)
  # and ci/rethink-v1 (the new base, 159), until #741 is merged.

  def test_the_line_of_this_chromium(self):
    # A pull request or a manual run of a branch (no LINE) builds on the
    # newest trusted run of its own Chromium, whichever line it is on.
    new = self.add_run(event='workflow_dispatch', branch=NEW, artifacts=BOTH)
    old = self.add_run(artifacts=BOTH, chromium=M158)  # newer, but 158
    self.assertEqual(self.find(), f'base_run={new}')
    self.assertIn(f'run {old} (linux.yml, schedule, develop): Chromium '
                  '158.0.8127.18, not 159.0.8154.59', self.run_find().stdout)
    self.assertEqual(self.find(CHROMIUM=M158), f'base_run={old}')
    # A Chromium no trusted run has: a full build, never another's base.
    out = self.run_find(CHROMIUM='160.0.1.0\nabc').stdout
    self.assertEqual(out.strip().splitlines()[-1], 'base_run=')
    self.assertIn('no earlier trusted run of Chromium 160.0.1.0', out)

  def test_a_commit_without_chromium_version_is_no_base(self):
    self.add_run(artifacts=BOTH, chromium=None)
    out = self.run_find().stdout
    self.assertIn('no CHROMIUM_VERSION at', out)
    self.assertEqual(out.strip().splitlines()[-1], 'base_run=')

  def test_the_new_base_line_is_a_base_like_a_nightly(self):
    older = self.add_run(event='workflow_dispatch', branch=NEW, artifacts=BOTH)
    newer = self.add_run(event='workflow_dispatch', branch=NEW, artifacts=BOTH)
    self.add_run(event='workflow_dispatch', branch=NEW,
                 artifacts=['koan-linux-source.tar.zst'])
    self.add_run(event='workflow_dispatch', branch=NEW, conclusion='failure',
                 artifacts=BOTH)
    self.assertEqual(self.find(), f'base_run={newer}')
    # A trusted run of that line itself: its own line needs no history check.
    this = self.add_run(event='workflow_dispatch', branch=NEW)
    self.assertEqual(self.find(run=str(this), LINE=NEW, SHA='e' * 40),
                     f'base_run={newer}')
    self.assertNotIn('/compare/', self.log.read_text())
    self.assertNotEqual(older, newer)

  def test_a_trusted_run_takes_another_line_only_from_its_history(self):
    sha = 'd' * 40  # The commit the trusted develop run builds.
    develop = self.add_run(artifacts=BOTH)
    new = self.add_run(event='workflow_dispatch', branch=NEW, artifacts=BOTH)
    new_sha = self.runs[-1]['head_sha']
    # Before #741 is merged: the new base's commit isn't in develop's
    # history, so a develop nightly keeps to develop's own bases.
    out = self.run_find(LINE='develop', SHA=sha).stdout
    self.assertEqual(out.strip().splitlines()[-1], f'base_run={develop}')
    self.assertIn(f'run {new} (linux.yml, workflow_dispatch, {NEW}): another '
                  f'line than develop, and {new_sha[:12]} is not in the '
                  f'history of {sha[:12]} (diverged)', out)
    for status in ('behind', 'diverged'):
      self.compare[f'{new_sha}...{sha}'] = status
      self.assertEqual(self.find(LINE='develop', SHA=sha),
                       f'base_run={develop}')
    # Merged (with a merge commit): it is, and as the newest it is the base.
    for status in ('ahead', 'identical'):
      self.compare[f'{new_sha}...{sha}'] = status
      self.assertEqual(self.find(LINE='develop', SHA=sha), f'base_run={new}')
    # Untrusted runs don't ask.
    del self.compare[f'{new_sha}...{sha}']
    self.assertEqual(self.find(), f'base_run={new}')
    self.assertNotIn('/compare/', self.log.read_text())

  def test_a_trusted_run_needs_its_commit(self):
    result = self.run_find(LINE='develop')
    self.assertNotEqual(result.returncode, 0)
    self.assertIn('set SHA', result.stderr)

  def test_branches_can_be_narrowed(self):
    develop = self.add_run(artifacts=BOTH)
    self.add_run(event='workflow_dispatch', branch=NEW, artifacts=BOTH)
    self.assertEqual(self.find(BRANCHES='develop'), f'base_run={develop}')
    self.assertNotIn(f'branch={NEW}', self.log.read_text())

  def test_a_chromium_or_history_lookup_that_always_fails_fails(self):
    base = self.add_run(event='workflow_dispatch', branch=NEW, artifacts=BOTH)
    for part, call, extra in (
        ('/contents/CHROMIUM_VERSION', 'the CHROMIUM_VERSION of run', {}),
        ('/compare/', f'whether run {base}', {'LINE': 'develop',
                                              'SHA': 'd' * 40})):
      with self.subTest(part=part):
        result = self.run_find(FAKE_GH_FAIL=f'{part}:always',
                               GH_API_TRIES='2', **extra)
        self.assertEqual(result.returncode, 1, result.stdout)
        self.assertIn(f'::error::could not look up {call}', result.stdout)
        self.assertNotIn('base_run=', result.stdout)


  # #589: a GitHub API error was read as "no runs" or "no archives", and
  # the build silently became a full one.

  def test_a_call_that_fails_once_is_retried(self):
    base = self.add_run(artifacts=BOTH)
    for part in ('/workflows/linux.yml/', f'/runs/{base}/artifacts'):
      with self.subTest(part=part):
        result = self.run_find(FAKE_GH_FAIL=f'{part}:1')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.strip().splitlines()[-1],
                         f'base_run={base}')
        self.assertIn('failed (try 1 of 4', result.stderr)
        self.assertIn('HTTP 502', result.stderr)

  def test_a_call_that_always_fails_fails_the_lookup(self):
    older = self.add_run(artifacts=BOTH)
    newer = self.add_run(artifacts=BOTH)
    summary = self.tmp / 'summary.md'
    output = self.tmp / 'output'
    for part, call in (('/workflows/linux.yml/', 'the runs of linux.yml'),
                       (f'/runs/{newer}/artifacts',
                        f'the archives of run {newer}')):
      with self.subTest(part=part):
        result = self.run_find(FAKE_GH_FAIL=f'{part}:always',
                               GITHUB_STEP_SUMMARY=str(summary),
                               GITHUB_OUTPUT=str(output))
        self.assertEqual(result.returncode, 1, result.stdout)
        # Which call, and what GitHub said; no base, and not the older run
        # either (the newer one may be the base).
        self.assertIn(f'::error::could not look up {call}', result.stdout)
        self.assertIn('re-run this job', result.stdout)
        self.assertRegex(result.stderr, r'failed 4 times; GitHub said: '
                                        r'gh: HTTP 502')
        self.assertNotIn('base_run=', result.stdout)
        self.assertFalse(output.exists())
        self.assertIn('Base lookup: could not look up', summary.read_text())
        tries = [p for p in self.log.read_text().split() if part in p]
        self.assertEqual(len(tries), 4)
    self.assertEqual(self.find(), f'base_run={newer}')
    self.assertNotEqual(older, newer)

  def test_a_tag_lookup_that_always_fails_fails_the_lookup(self):
    self.add_run(artifacts=BOTH)
    self.add_release(tag='v1.0.0', artifacts=BOTH)
    result = self.run_find(FAKE_GH_FAIL='/git/ref/tags/v1.0.0:always',
                           GH_API_TRIES='2')
    self.assertEqual(result.returncode, 1, result.stdout)
    self.assertIn('::error::could not look up the tag of run', result.stdout)
    self.assertIn('failed 2 times', result.stderr)

  def test_every_run_passed_over_is_logged_with_why(self):
    self.add_run(conclusion='failure', artifacts=BOTH)
    source_only = self.add_run(artifacts=['koan-linux-source.tar.zst'])
    moved = self.add_release(tag='v2.0.0', artifacts=BOTH)
    self.tags['v2.0.0'] = {'type': 'commit', 'sha': 'f' * 40}
    this = self.add_run(artifacts=BOTH)
    out = self.run_find(run=str(this)).stdout
    self.assertIn(f'run {this} (linux.yml, schedule, develop): this run', out)
    self.assertIn('not successful (failure)', out)
    self.assertIn(f'run {source_only} (linux.yml, schedule, develop): '
                  'archives missing or expired (unexpired: '
                  'koan-linux-source.tar.zst)', out)
    self.assertIn(f'run {moved} (release.yml, push, v2.0.0): not trusted', out)
    self.assertIn('among 4 candidates: a full build', out)
    self.assertEqual(out.strip().splitlines()[-1], 'base_run=')


if __name__ == '__main__':
  unittest.main()
