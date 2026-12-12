#!/usr/bin/env python3
# Copyright 2026 The Koan Authors
# Use of this source code is governed by the MIT license that can be
# found in the LICENSE file.
"""Gets the uBlock Origin release Koan ships, and checks it (#643).

The zip isn't in the repository: every bump would add ~6 MB to its history.
ublock.gni pins the release (version, file name, SHA-256). This downloads
gorhill/uBlock's release asset into this folder, unless a copy with the
pinned SHA-256 is already there, and fails on any mismatch. scripts/build.sh
runs it before gn gen, so CI's fetch step (and a local build) gets it; the
source archive carries it to the build jobs.

  fetch_ublock.py                      download if needed, then check
  fetch_ublock.py --verify --stamp F   check only (the build's action,
                                       //koan/third_party/ublock:verify_zip):
                                       writes F if the zip matches the pin

KOAN_UBLOCK_URL overrides the download URL (tests).
"""

import argparse
import hashlib
import os
import pathlib
import re
import sys
import tempfile
import urllib.request

HERE = pathlib.Path(__file__).resolve().parent
RELEASES = 'https://github.com/gorhill/uBlock/releases/download'


def pin():
  text = (HERE / 'ublock.gni').read_text()
  values = {}
  for name in ('ublock_version', 'ublock_zip', 'ublock_zip_sha256'):
    match = re.search(name + r'\s*=\s*"([^"]+)"', text)
    if not match:
      sys.exit(f'fetch_ublock: no {name} in ublock.gni')
    values[name] = match.group(1)
  return values


def sha256(path):
  digest = hashlib.sha256()
  with open(path, 'rb') as f:
    for block in iter(lambda: f.read(1 << 20), b''):
      digest.update(block)
  return digest.hexdigest()


def main(argv):
  parser = argparse.ArgumentParser()
  parser.add_argument('--verify', action='store_true')
  parser.add_argument('--stamp')
  args = parser.parse_args(argv)

  p = pin()
  zip_path = HERE / p['ublock_zip']
  want = p['ublock_zip_sha256']

  if args.verify:
    if not zip_path.exists():
      sys.exit(f'fetch_ublock: {zip_path} is missing: run '
               f'src/third_party/ublock/fetch_ublock.py (scripts/build.sh does)')
    got = sha256(zip_path)
    if got != want:
      sys.exit(f'fetch_ublock: {zip_path.name} has SHA-256 {got}, '
               f'not the pinned {want} (ublock.gni)')
    if args.stamp:
      pathlib.Path(args.stamp).write_text(want + '\n')
    return 0

  if zip_path.exists() and sha256(zip_path) == want:
    print(f'fetch_ublock: {zip_path.name} OK')
    return 0

  url = os.environ.get('KOAN_UBLOCK_URL') or (
      f'{RELEASES}/{p["ublock_version"]}/{p["ublock_zip"]}')
  print(f'fetch_ublock: downloading {url}')
  fd, tmp = tempfile.mkstemp(dir=HERE, prefix='.download-')
  os.close(fd)
  try:
    with urllib.request.urlopen(url, timeout=120) as response, \
        open(tmp, 'wb') as out:
      while block := response.read(1 << 20):
        out.write(block)
    got = sha256(tmp)
    if got != want:
      sys.exit(f'fetch_ublock: {url} has SHA-256 {got}, not the pinned '
               f'{want} (ublock.gni): not using it')
    # mkstemp makes it 0600; the packages ship it as it is, readable by all.
    os.chmod(tmp, 0o644)
    os.replace(tmp, zip_path)
  finally:
    if os.path.exists(tmp):
      os.remove(tmp)
  # Only the pinned release stays.
  for old in HERE.glob('uBlock0_*.chromium.zip'):
    if old != zip_path:
      old.unlink()
  print(f'fetch_ublock: {zip_path.name} OK')
  return 0


if __name__ == '__main__':
  sys.exit(main(sys.argv[1:]))
