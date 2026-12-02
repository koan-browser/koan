#!/usr/bin/env python3
# Copyright 2026 The Koan Authors
# Use of this source code is governed by the MIT license that can be
# found in the LICENSE file.
"""Puts back what Koan's C++ tests build from after prune_chromium_source.py.

    restore_test_sources.py <chromium/src> <Chromium commit>

The Linux build builds koan_unittests and koan_browsertests (issue #558).
Their upstream test support needs files the pruning deletes with the other
test data: //base/test's test fonts, and the WebUI test sources that
//chrome/test:test_support_ui compiles. Pruning less would change
prune_chromium_source.py, a full-build input (linux_fetch.sh), and the Mac
chain doesn't build the tests; so this script restores them on its own:

  - third_party/test_fonts/test_fonts: the GCS object DEPS names (so a roll
    picks up the new one), checked against its size and SHA-256, unpacked as
    gclient does;
  - RESTORE: those folders of Chromium at <commit>, from googlesource's
    archive of each (the host the fetch itself uses);
  - RESTORE_FILES: those single files at <commit>, from googlesource's
    base64 view of each (it has no archive of a single file).

Only missing or different files are written, and an archive's files keep
its mtimes, so a tree an incremental build unpacked from its base (which
already has them) is left alone and nothing rebuilds. A stamp per folder
records what it holds.
"""

import base64
import filecmp
import hashlib
import os
import re
import shutil
import sys
import tarfile
import tempfile
import time
import urllib.request

FONTS_DEP = 'src/third_party/test_fonts/test_fonts'
FONTS_DIR = 'third_party/test_fonts/test_fonts'
# Folders under chrome/test/data the tests' build reads (found with
# `ninja -t inputs` over koan_browsertests' test support, then filtered by
# prune_chromium_source.py's lists), and the test data the browser tests
# linux_run_tests.sh runs serve (issue #708; without them the test server
# answers 404 and the page is Chrome's error page): upstream's test-store
# CRXs (KoanExtensionsImportBrowserTest), notification and push test pages
# (KoanSpaceNotifications*, KoanContainerPush*), and the media session page
# KoanPlayingPageAdoptionBrowserTest plays (content/test/data).
RESTORE = (
    'chrome/test/data/extensions/api_test/webstore_inline_install',
    'chrome/test/data/extensions/extension_api_unittest',
    'chrome/test/data/notifications',
    'chrome/test/data/pdf',
    'chrome/test/data/push_messaging',
    'chrome/test/data/webui',
    'content/test/data/media/session',
)
# Single files at chrome/test/data's top (a folder of 400 entries): the pages
# the browser tests load from embedded_test_server(), and the script
# notifications/platform_notification_service.html includes.
RESTORE_FILES = (
    'chrome/test/data/empty.html',
    'chrome/test/data/result_queue.js',
    'chrome/test/data/title1.html',
    'chrome/test/data/title2.html',
    'chrome/test/data/title3.html',
)
ARCHIVE = 'https://chromium.googlesource.com/chromium/src/+archive/{rev}/{path}.tar.gz'
FILE = 'https://chromium.googlesource.com/chromium/src/+/{rev}/{path}?format=TEXT'
STAMP = '.koan-restored'


def gcs_object(deps_text):
  """(bucket, object name, sha256, size) of the test fonts in DEPS."""
  start = deps_text.find(repr(FONTS_DEP) + ':')
  if start < 0:
    raise ValueError(f'{FONTS_DEP} is not in DEPS')
  end = deps_text.find('],', start)
  block = deps_text[start:end]

  def field(name):
    m = re.search(r"'%s':\s*'?([^',\s]+)'?" % name, block)
    if not m:
      raise ValueError(f'no {name} for {FONTS_DEP} in DEPS')
    return m.group(1)

  return (field('bucket'), field('object_name'), field('sha256sum'),
          int(field('size_bytes')))


def download(url, path):
  for attempt in range(4):
    try:
      with urllib.request.urlopen(url, timeout=300) as r, \
          open(path, 'wb') as f:
        shutil.copyfileobj(r, f)
      return
    except OSError as e:
      if attempt == 3:
        raise
      print(f'{url}: {e}; retrying in 15 s', file=sys.stderr)
      time.sleep(15)


def merge(unpacked, dest):
  """Copies unpacked's files into dest where missing or different, with
  their mtimes. Returns how many it wrote."""
  written = 0
  for dirpath, _, filenames in os.walk(unpacked):
    rel = os.path.relpath(dirpath, unpacked)
    os.makedirs(os.path.join(dest, rel), exist_ok=True)
    for name in filenames:
      src = os.path.join(dirpath, name)
      dst = os.path.join(dest, rel, name)
      if os.path.isfile(dst) and filecmp.cmp(src, dst, shallow=False):
        continue
      if os.path.lexists(dst):
        os.remove(dst)
      shutil.copy2(src, dst)
      written += 1
  return written


def restore(dest, key, url, check=None):
  """Unpacks the .tar.gz at url into dest unless its stamp says key."""
  stamp = os.path.join(dest, STAMP)
  if os.path.isfile(stamp) and open(stamp).read().strip() == key:
    print(f'{dest}: already there')
    return
  with tempfile.TemporaryDirectory() as tmp:
    archive = os.path.join(tmp, 'a.tar.gz')
    print(f'downloading {url}')
    download(url, archive)
    if check:
      check(archive)
    unpacked = os.path.join(tmp, 'unpacked')
    with tarfile.open(archive) as tar:
      tar.extractall(unpacked, filter='data')
    written = merge(unpacked, dest)
  with open(stamp, 'w') as f:
    f.write(key + '\n')
  print(f'{dest}: {written} files written')


def write_if_changed(path, data):
  """Writes data to path unless it already holds it (keeping its mtime, so
  nothing that reads it rebuilds). Returns whether it wrote."""
  if os.path.isfile(path):
    with open(path, 'rb') as f:
      if f.read() == data:
        return False
  os.makedirs(os.path.dirname(path), exist_ok=True)
  if os.path.lexists(path):
    os.remove(path)
  with open(path, 'wb') as f:
    f.write(data)
  return True


def restore_file(src, rev, path):
  """Writes Chromium's path at rev into src, from its base64 view."""
  with tempfile.TemporaryDirectory() as tmp:
    encoded = os.path.join(tmp, 'b64')
    url = FILE.format(rev=rev, path=path)
    download(url, encoded)
    with open(encoded, 'rb') as f:
      data = base64.b64decode(f.read(), validate=True)
  written = write_if_changed(os.path.join(src, path), data)
  print(f'{path}: {"written" if written else "already there"}')


def restore_fonts(src):
  with open(os.path.join(src, 'DEPS'), encoding='utf-8') as f:
    bucket, name, sha256, size = gcs_object(f.read())
  url = f'https://storage.googleapis.com/{bucket}/{name}'

  def check(path):
    got_size = os.path.getsize(path)
    with open(path, 'rb') as f:
      got = hashlib.sha256(f.read()).hexdigest()
    if got_size != size or got != sha256:
      raise ValueError(f'{url}: {got_size} bytes, sha256 {got}; DEPS says '
                       f'{size} bytes, sha256 {sha256}')

  restore(os.path.join(src, FONTS_DIR), name, url, check)


def main(argv):
  if len(argv) != 3:
    print(__doc__, file=sys.stderr)
    return 2
  src, rev = argv[1], argv[2]
  if not re.fullmatch(r'[0-9a-f]{40}', rev):
    print(f'not a commit: {rev}', file=sys.stderr)
    return 2
  restore_fonts(src)
  for path in RESTORE:
    restore(os.path.join(src, path), rev, ARCHIVE.format(rev=rev, path=path))
  for path in RESTORE_FILES:
    restore_file(src, rev, path)
  return 0


if __name__ == '__main__':
  sys.exit(main(sys.argv))
