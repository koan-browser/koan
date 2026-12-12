#!/usr/bin/env python3
# Copyright 2026 The Koan Authors
# Use of this source code is governed by the MIT license that can be found in
# the LICENSE file.
"""Checks that Koan never asks Google's update service about its built-in
uBlock Origin (patches/chrome/browser/extensions/updater/extension_updater.cc).

  scripts/e2e/ublock_no_update_check.py <chrome> [--keep DIR]

Starts the build twice on one fresh profile, headless, with a net log of
plain bytes (QUIC off, so requests go over TLS that the net log decrypts).
The first start installs uBlock Origin; the extension updater's start-up
check runs before that, so only the second start shows whether the installed
copy is checked. Passes when uBlock Origin is installed and no request to
update.googleapis.com names its ID. Before the fix, the second start sends
{"appid":"koancjiblbkecmacjenahiifpijdapjl",...} about 3 s after start and
Google answers "error-unknownApplication".

Needs the network (uBlock Origin fetches its lists, the component updater
runs). On macOS pass the binary inside the app, e.g.
Koan.app/Contents/MacOS/Koan. Exits 0 on pass, 1 on fail, 2 when the run
itself did not work.
"""

import argparse
import base64
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time

UBLOCK_ID = 'koancjiblbkecmacjenahiifpijdapjl'
APPID = re.compile(rb'"appid":"([a-p]{32})"')


def run(chrome, profile, netlog, seconds):
  args = [
      chrome, '--no-first-run', '--no-default-browser-check',
      '--password-store=basic', '--disable-quic',
      '--user-data-dir=' + profile, '--log-net-log=' + netlog,
      '--net-log-capture-mode=Everything', 'about:blank'
  ]
  if sys.platform.startswith('linux'):
    args.insert(1, '--ozone-platform=headless')
  proc = subprocess.Popen(args, stdout=subprocess.DEVNULL,
                          stderr=subprocess.DEVNULL, start_new_session=True)
  time.sleep(seconds)
  proc.send_signal(signal.SIGTERM)
  try:
    proc.wait(timeout=30)
  except subprocess.TimeoutExpired:
    os.killpg(proc.pid, signal.SIGKILL)
    proc.wait()


def load(netlog):
  text = open(netlog, encoding='utf-8', errors='replace').read().rstrip()
  try:
    return json.loads(text)
  except ValueError:
    # Not closed when the browser was stopped mid-write.
    return json.loads(text + '}' if text.endswith(']') else
                      text.rstrip(',') + ']}')


def update_checks(netlog):
  """[(seconds since start, [app ids])] of every update service request."""
  log = load(netlog)
  types = {v: k for k, v in log['constants']['logEventTypes'].items()}
  start = min(int(e['time']) for e in log['events'])
  checks = []
  for event in log['events']:
    if types.get(event['type']) != 'SSL_SOCKET_BYTES_SENT':
      continue
    data = base64.b64decode(event.get('params', {}).get('bytes', ''))
    if b'/service/update2/' not in data and b'"appid"' not in data:
      continue
    ids = sorted({m.decode() for m in APPID.findall(data)})
    if ids:
      checks.append(((int(event['time']) - start) / 1000, ids))
  return checks


def main():
  parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
  parser.add_argument('chrome')
  parser.add_argument('--keep', help='keep the profile and net logs here')
  args = parser.parse_args()
  work = args.keep or tempfile.mkdtemp(prefix='koan-ublock-update-')
  os.makedirs(work, exist_ok=True)
  profile = os.path.join(work, 'profile')
  try:
    run(args.chrome, profile, os.path.join(work, 'first.json'), 25)
    installed = os.path.isdir(
        os.path.join(profile, 'Default', 'Extensions', UBLOCK_ID))
    print('uBlock Origin installed in the profile:', installed)
    if not installed:
      print('FAIL to run: no uBlock Origin after the first start')
      return 2
    run(args.chrome, profile, os.path.join(work, 'second.json'), 25)
    asked = False
    for name in ('first.json', 'second.json'):
      checks = update_checks(os.path.join(work, name))
      print('%s: %d update check(s)' % (name, len(checks)))
      for at, ids in checks:
        print('  t+%.1fs %s' % (at, ', '.join(ids)))
        asked |= UBLOCK_ID in ids
    if asked:
      print('FAIL: an update check names ' + UBLOCK_ID)
      return 1
    print('PASS: no update check names ' + UBLOCK_ID)
    return 0
  finally:
    if not args.keep:
      shutil.rmtree(work, ignore_errors=True)


if __name__ == '__main__':
  sys.exit(main())
