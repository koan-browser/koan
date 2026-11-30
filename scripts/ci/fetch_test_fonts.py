#!/usr/bin/env python3
# Copyright 2026 The Koan Authors
# Use of this source code is governed by the MIT license that can be
# found in the LICENSE file.
"""Puts back Chromium's test fonts after prune_chromium_source.py.

    fetch_test_fonts.py <chromium/src>

The Linux build builds Koan's C++ tests (issue #558), and //base/test's
test_support needs third_party/test_fonts/test_fonts, which the pruning
deletes with the other test data. Pruning less would change
prune_chromium_source.py, a full-build input (linux_fetch.sh), and the Mac
chain doesn't build the tests; so this script fetches them on their own.

Reads the GCS object of 'src/third_party/test_fonts/test_fonts' from
chromium/src/DEPS (so a roll picks up the new one), downloads it from the
public bucket, checks its size and SHA-256, and unpacks it there, as
gclient does. Does nothing when the folder already holds that object (a
tree that an incremental build unpacked from its base), so the fonts keep
their mtimes and nothing rebuilds.
"""

import hashlib
import os
import re
import shutil
import sys
import tarfile
import tempfile
import time
import urllib.request

DEP = 'src/third_party/test_fonts/test_fonts'
STAMP = '.koan-gcs-object'


def gcs_object(deps_text):
  """(bucket, object name, sha256, size) of the test fonts in DEPS."""
  start = deps_text.find(repr(DEP) + ':')
  if start < 0:
    raise ValueError(f'{DEP} is not in DEPS')
  end = deps_text.find('],', start)
  block = deps_text[start:end]

  def field(name):
    m = re.search(r"'%s':\s*'?([^',\s]+)'?" % name, block)
    if not m:
      raise ValueError(f'no {name} for {DEP} in DEPS')
    return m.group(1)

  return (field('bucket'), field('object_name'), field('sha256sum'),
          int(field('size_bytes')))


def download(url, path):
  for attempt in range(4):
    try:
      with urllib.request.urlopen(url, timeout=120) as r, \
          open(path, 'wb') as f:
        shutil.copyfileobj(r, f)
      return
    except OSError as e:
      if attempt == 3:
        raise
      print(f'{url}: {e}; retrying in 15 s', file=sys.stderr)
      time.sleep(15)


def fetch(src):
  with open(os.path.join(src, 'DEPS'), encoding='utf-8') as f:
    bucket, name, sha256, size = gcs_object(f.read())
  dest = os.path.join(src, 'third_party', 'test_fonts', 'test_fonts')
  stamp = os.path.join(dest, STAMP)
  if os.path.isfile(stamp) and open(stamp).read().strip() == name:
    print(f'test fonts {name} already there')
    return
  with tempfile.TemporaryDirectory() as tmp:
    archive = os.path.join(tmp, 'fonts.tar.gz')
    url = f'https://storage.googleapis.com/{bucket}/{name}'
    print(f'downloading {url}')
    download(url, archive)
    got_size = os.path.getsize(archive)
    with open(archive, 'rb') as f:
      got = hashlib.sha256(f.read()).hexdigest()
    if got_size != size or got != sha256:
      raise ValueError(f'{url}: {got_size} bytes, sha256 {got}; DEPS says '
                       f'{size} bytes, sha256 {sha256}')
    unpacked = os.path.join(tmp, 'fonts')
    with tarfile.open(archive) as tar:
      tar.extractall(unpacked, filter='data')
    # Only the fonts' folder; its BUILD.gn and the rest of
    # third_party/test_fonts are tracked files the pruning kept.
    shutil.rmtree(dest, ignore_errors=True)
    shutil.move(unpacked, dest)
  with open(stamp, 'w') as f:
    f.write(name + '\n')
  print(f'test fonts {name}: {len(os.listdir(dest)) - 1} files in {dest}')


def main(argv):
  if len(argv) != 2:
    print(__doc__, file=sys.stderr)
    return 2
  fetch(argv[1])
  return 0


if __name__ == '__main__':
  sys.exit(main(sys.argv))
