#!/usr/bin/env python3
# Copyright 2026 The Koan Authors
# Use of this source code is governed by the MIT license that can be
# found in the LICENSE file.
"""Checks the uBlock Origin release Koan ships (.agents/notes/features/ublock.md).

src/third_party/ublock pins gorhill/uBlock's Chromium release (ublock.gni:
version, file name, SHA-256); fetch_ublock.py downloads it before gn gen and
fails on a mismatch, and the build checks it again. The zip isn't in the
repository. These check that the pin, the README and the notices agree, that
the fetch script keeps only a zip with the pinned SHA-256, that the build and
the packaging use it, and, when the zip has been fetched, that it is the
pinned MV2 release with the licence kept next to it and that it still tells
Koan's start-up hold when it is ready. CI's unit tests have no zip and skip
those; they run wherever fetch_ublock.py has fetched it: scripts/build.sh
runs them before gn gen, and a pin bump runs them (README.md there).
"""

import hashlib
import io
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
import zipfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
UBLOCK = ROOT / 'src' / 'third_party' / 'ublock'


def gni_value(name, text=None):
  text = text if text is not None else (UBLOCK / 'ublock.gni').read_text()
  match = re.search(name + r'\s*=\s*"([^"]+)"', text)
  if not match:
    raise AssertionError(f'{name} not in ublock.gni')
  return match.group(1)


class PinTest(unittest.TestCase):

  def test_names_agree(self):
    version = gni_value('ublock_version')
    self.assertEqual(gni_value('ublock_zip'),
                     f'uBlock0_{version}.chromium.zip')
    self.assertRegex(gni_value('ublock_zip_sha256'), r'^[0-9a-f]{64}$')
    readme = (UBLOCK / 'README.md').read_text()
    self.assertIn(f'Version: {version}', readme)
    self.assertIn(gni_value('ublock_zip_sha256'), readme)
    notices = (ROOT / 'THIRD_PARTY_NOTICES.md').read_text()
    self.assertIn('uBlock Origin', notices)
    self.assertIn('https://github.com/gorhill/uBlock', notices)
    self.assertIn(version, notices)

  def test_zip_is_not_in_the_repository(self):
    tracked = subprocess.run(
        ['git', 'ls-files', 'src/third_party/ublock'], cwd=ROOT,
        capture_output=True, text=True, check=True).stdout.split()
    self.assertFalse([f for f in tracked if f.endswith('.zip')], tracked)
    self.assertIn('/src/third_party/ublock/*.zip',
                  (ROOT / '.gitignore').read_text())

  def test_build_fetches_and_checks_it(self):
    build = (ROOT / 'scripts' / 'build.sh').read_text()
    fetch = build.index('src/third_party/ublock/fetch_ublock.py')
    self.assertLess(fetch, build.index('gn gen "$OUT"'))
    gn = (UBLOCK / 'BUILD.gn').read_text()
    self.assertIn('"--verify"', gn)
    self.assertIn('deps = [ ":verify_zip" ]', gn)

  def test_packaging_ships_it(self):
    package = (ROOT / 'scripts' / 'ci' / 'linux_package.sh').read_text()
    self.assertRegex(package, r'required=\([^)]*\bkoan_ublock\b')
    # macOS: the framework bundle collects it through the installer's deps.
    ublock_gn = (ROOT / 'src' / 'browser' / 'ublock' / 'BUILD.gn').read_text()
    self.assertIn('//koan/third_party/ublock:ublock_bundle_data', ublock_gn)
    self.assertIn('//koan/third_party/ublock:ublock_files', ublock_gn)


class FetchTest(unittest.TestCase):
  """fetch_ublock.py, run from a copy with a made-up pin and a file:// URL."""

  def setUp(self):
    self.tmp = pathlib.Path(tempfile.mkdtemp())
    self.addCleanup(shutil.rmtree, self.tmp)
    self.dir = self.tmp / 'ublock'
    self.dir.mkdir()
    shutil.copy(UBLOCK / 'fetch_ublock.py', self.dir)
    self.release = self.tmp / 'release.zip'
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, 'w') as zf:
      zf.writestr('uBlock0.chromium/manifest.json', '{"version": "9.9.9"}')
    self.release.write_bytes(buf.getvalue())
    self.pin(hashlib.sha256(buf.getvalue()).hexdigest())

  def pin(self, sha):
    (self.dir / 'ublock.gni').write_text(
        'ublock_version = "9.9.9"\n'
        'ublock_zip = "uBlock0_9.9.9.chromium.zip"\n'
        f'ublock_zip_sha256 = "{sha}"\n')

  def run_fetch(self, *args):
    env = dict(os.environ, KOAN_UBLOCK_URL=self.release.as_uri())
    return subprocess.run(
        [sys.executable, '-I', str(self.dir / 'fetch_ublock.py'), *args],
        env=env, capture_output=True, text=True)

  def test_downloads_the_pinned_zip_and_verifies_it(self):
    old = self.dir / 'uBlock0_9.9.8.chromium.zip'
    old.write_bytes(b'old')
    r = self.run_fetch()
    self.assertEqual(r.returncode, 0, r.stderr)
    target = self.dir / 'uBlock0_9.9.9.chromium.zip'
    self.assertEqual(target.read_bytes(), self.release.read_bytes())
    self.assertFalse(old.exists())
    stamp = self.tmp / 'stamp'
    r = self.run_fetch('--verify', '--stamp', str(stamp))
    self.assertEqual(r.returncode, 0, r.stderr)
    self.assertTrue(stamp.exists())

  def test_a_mismatch_fails_and_keeps_nothing(self):
    self.pin('0' * 64)
    r = self.run_fetch()
    self.assertNotEqual(r.returncode, 0)
    self.assertIn('not the pinned', r.stderr)
    self.assertEqual(sorted(p.name for p in self.dir.iterdir()),
                     ['fetch_ublock.py', 'ublock.gni'])

  def test_verify_fails_on_a_changed_or_missing_zip(self):
    r = self.run_fetch('--verify')
    self.assertNotEqual(r.returncode, 0)
    self.assertIn('missing', r.stderr)
    self.assertEqual(self.run_fetch().returncode, 0)
    with open(self.dir / 'uBlock0_9.9.9.chromium.zip', 'ab') as f:
      f.write(b'x')
    stamp = self.tmp / 'stamp'
    r = self.run_fetch('--verify', '--stamp', str(stamp))
    self.assertNotEqual(r.returncode, 0)
    self.assertFalse(stamp.exists())


@unittest.skipUnless((UBLOCK / gni_value('ublock_zip')).exists(),
                     'the release zip is not fetched (fetch_ublock.py)')
class FetchedZipTest(unittest.TestCase):

  def test_zip_is_the_pinned_mv2_release(self):
    zip_path = UBLOCK / gni_value('ublock_zip')
    self.assertEqual(hashlib.sha256(zip_path.read_bytes()).hexdigest(),
                     gni_value('ublock_zip_sha256'))
    with zipfile.ZipFile(zip_path) as zf:
      roots = {name.split('/')[0] for name in zf.namelist()}
      self.assertEqual(roots, {'uBlock0.chromium'})
      manifest = json.loads(
          zf.read('uBlock0.chromium/manifest.json').decode('utf-8-sig'))
      licence = zf.read('uBlock0.chromium/LICENSE.txt')
    self.assertEqual(manifest['version'], gni_value('ublock_version'))
    self.assertEqual(manifest['manifest_version'], 2)
    self.assertEqual(manifest['name'], 'uBlock Origin')
    # Koan gives it its own ID: the release must not bring one.
    self.assertNotIn('key', manifest)
    self.assertEqual((UBLOCK / 'LICENSE.txt').read_bytes(), licence)

  def test_still_registers_the_listener_the_start_up_hold_waits_for(self):
    # Koan's start-up hold (src/browser/ublock/koan_ublock_startup_hold.cc,
    # kStartupHoldReadyEvent in koan_ublock_logic.h) lets page loads go when
    # uBlock Origin adds its webRequest.onResponseStarted listener, which the
    # pinned release does only in webRequest.start(), after readyToFilter. A
    # release that drops or moves it makes every start wait the full limit,
    # or lets pages load before it can filter.
    why = ('uBlock Origin ' + gni_value('ublock_version') + ' no longer adds '
           'webRequest.onResponseStarted only once it can filter, as '
           "Koan's start-up hold expects: re-check "
           'src/browser/ublock/koan_ublock_startup_hold.cc and the '
           '"uBlock Origin filters restored tabs" row of docs/REBASE.md. ')
    root = 'uBlock0.chromium/'
    with zipfile.ZipFile(UBLOCK / gni_value('ublock_zip')) as zf:
      scripts = {name: zf.read(name).decode('utf-8')
                 for name in zf.namelist() if name.endswith('.js')}
    hold_event = re.search(
        r'kStartupHoldReadyEvent\[\] = "([^"]+)"',
        (ROOT / 'src' / 'browser' / 'ublock' /
         'koan_ublock_logic.h').read_text()).group(1)
    self.assertEqual(hold_event, 'webRequest.onResponseStarted')
    adds = [name for name, text in scripts.items()
            if '.webRequest.onResponseStarted.addListener(' in text]
    self.assertEqual(adds, [root + 'js/traffic.js'],
                     why + 'Files that add it: ' + repr(adds))
    traffic = scripts[root + 'js/traffic.js']
    # Added only in onResponseStarted.start() ...
    self.assertEqual(traffic.count('.webRequest.onResponseStarted.addListener('),
                     1, why)
    start_fn = re.search(
        r'onResponseStarted\.start = function\(\) \{(.*?)\n\};', traffic,
        re.S)
    self.assertTrue(start_fn, why + 'No onResponseStarted.start().')
    self.assertIn('.webRequest.onResponseStarted.addListener(',
                  start_fn.group(1), why)
    # ... which only webRequest.start() calls ...
    self.assertEqual(traffic.count('onResponseStarted.start()'), 1, why)
    web_request = traffic[traffic.index('const webRequest = {'):]
    self.assertIn('onResponseStarted.start();',
                  web_request[:web_request.index('\n};')], why)
    # ... which start.js calls once, after readyToFilter is set.
    start = scripts[root + 'js/start.js']
    self.assertEqual(start.count('webRequest.start()'), 1, why)
    ready = start.find('µb.readyToFilter = true;')
    self.assertGreater(ready, -1, why)
    self.assertLess(ready, start.index('webRequest.start()'), why)


if __name__ == '__main__':
  unittest.main()
