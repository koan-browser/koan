#!/usr/bin/env python3
# Copyright 2026 The Koan Authors
# Use of this source code is governed by the MIT license that can be
# found in the LICENSE file.
"""The signed update manifest of a release or a nightly (koan-update.json).

Each tagged release carries koan-update.json. The app fetches
https://github.com/koan-browser/koan/releases/latest/download/koan-update.json,
downloads the disk image it names, and installs it only if the signature
verifies against the public key built into the app
(src/browser/updates/koan_update_public_key.txt). The private key is the
KOAN_UPDATE_SIGNING_KEY secret of the `release` environment.

Each develop nightly carries one too, for the nightly channel (#763, #764):
releases/download/nightly/koan-update.json (mac-arm64, macos.yml) and
releases/download/nightly-linux/koan-update.json (linux-x86_64, linux.yml),
signed with a key of its own (KOAN_NIGHTLY_UPDATE_SIGNING_KEY, the `nightly`
environment; public key src/browser/updates/koan_update_nightly_public_key.txt)
and over messages of their own (--channel nightly, below), so that nothing a
nightly key signs verifies as a release, whichever key the app holds.

  update_manifest.py make --platform mac-arm64 --file Koan.dmg --url <url>
      --version 0.0.3-alpha.1 --chromium 158.0.8127.18 --notes-url <url>
      --key-file <ed25519 private key, PEM> --output koan-update.json
      [--channel release|nightly]
      Writes the manifest (a second `make` into the same file, with the same
      version and Chromium, adds or replaces just its platform). The new
      signature is verified with the public key derived from --key-file
      before anything is written. For linux-x86_64, --flatpak-commit <hex>
      also signs the release's OSTree commit in Koan's Flatpak repository
      (scripts/ci/flatpak_repo.sh prints it).

  update_manifest.py verify --manifest koan-update.json --file Koan.dmg
      --platform mac-arm64 --public-key-file koan_update_public_key.txt
      [--channel release|nightly]
      Recomputes the file's size and SHA-256 and checks the signature, and
      the Flatpak commit's signature if the entry has one (with
      --flatpak-commit, it must have that one). Exits non-zero, saying what
      differs, on any mismatch. The manifest must be of that channel.

  update_manifest.py check-release --manifest koan-update.json
      --version <v> --repo owner/name --tag v<v> --platform mac-arm64
      [--platform linux-x86_64 ...]
      Checks what release.yml publishes: the version, exactly these
      platforms, and that each entry's URL is the file of that name in this
      release (https://github.com/<repo>/releases/download/<tag>/<file>), a
      plain file name ending in the platform's suffix (.dmg, .flatpak), as
      the app accepts it (koan_update_logic.cc: IsReleaseDownloadUrl,
      FlatpakInstallCommand). A nightly's manifest fails it.

  update_manifest.py check-nightly --manifest koan-update.json
      --repo owner/name --tag nightly --platform mac-arm64 [--version <v>]
      The same for a nightly (macos.yml: tag nightly, mac-arm64; linux.yml:
      tag nightly-linux, linux-x86_64): channel nightly, a nightly version
      (and that one, with --version), exactly that platform, the notes URL
      releases/tag/<tag> and a plain file under releases/download/<tag>/.

  update_manifest.py newer --version <a> --than <b>
      Exits 0 if SemVer version <a> is newer than <b>, as the app compares
      them (koan_update_logic.cc: CompareVersions), else 1 (2 if either
      isn't a version).

  update_manifest.py message --platform mac-arm64 --version <v>
      --sha256 <hex> --size <n>
  update_manifest.py message --platform linux-x86_64 --version <v>
      --flatpak-commit <hex>
      [--channel nightly]
      Prints the exact bytes that get signed (for the app's test vectors).

Manifest (schema 1; JSON with sorted keys, 2-space indent):

  {"schema": 1, "version": "0.0.3-alpha.1", "chromium": "158.0.8127.18",
   "notes_url": "...", "platforms": {"mac-arm64": {"url": "...",
   "size": 123, "sha256": "<hex>", "signature": "<base64, 64 bytes>"}}}

The signed message is the UTF-8 bytes of

  "koan-update-v1\\n" + platform + "\\n" + version + "\\n" + sha256 + "\\n"
  + size + "\\n"

with sha256 as 64 lowercase hex digits and size in decimal. The version is in
the message so that nobody can serve an older, genuinely signed disk image
labelled as a newer version: the signature would not match the label. The
platform is in it so an image of one platform can't be served for another.

A nightly's manifest has "channel": "nightly" next to "schema" (a release's
has no "channel": it is the release channel, and stays byte for byte what
builds already installed read), a nightly version (src/version/
koan_version.py, nightly(): X.Y.Z-<stage>.<N>.nightly.<YYYYMMDDhhmmss>), and
its entries sign

  "koan-update-nightly-v1\\n" + platform + "\\n" + version + "\\n" + sha256
  + "\\n" + size + "\\n"

and, for the Flatpak's commit (in the nightly repository,
https://koan-browser.github.io/koan/nightly/repo/),

  "koan-update-flatpak-nightly-v1\\n" + platform + "\\n" + version + "\\n"
  + commit + "\\n"

The first line names the channel, so a nightly signature never verifies as a
release one (or the other way round) even if the keys were ever mixed up:
builds before the nightly channel know only the release prefixes, and later
ones check each channel's manifest with its own key and prefixes only.

The linux-x86_64 entry may also have "flatpak_commit" (the release's OSTree
commit in Koan's Flatpak repository, 64 lowercase hex digits) and
"flatpak_signature", the Ed25519 signature of

  "koan-update-flatpak-v1\n" + platform + "\n" + version + "\n" + commit
  + "\n"

A Koan in the Flatpak updates itself through Flatpak's portal only when the
repository serves that commit (koan_flatpak_update_logic.h). Older apps
ignore both fields.

Ed25519 is done by the `openssl` command (OpenSSL 3), so this stays standard
library only. The raw 32-byte public key is wrapped in the Ed25519
SubjectPublicKeyInfo prefix to give openssl a key it can read.
"""

import argparse
import base64
import hashlib
import json
import os
import pathlib
import re
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'src' / 'version'))
import koan_version  # noqa: E402

SCHEMA = 1
PLATFORMS = ('mac-arm64', 'linux-x86_64')
MESSAGE_PREFIX = 'koan-update-v1\n'
FLATPAK_MESSAGE_PREFIX = 'koan-update-flatpak-v1\n'
# The channels and their messages' first lines. A release's manifest has no
# "channel" field (builds already installed read it as it always was).
RELEASE = 'release'
NIGHTLY = 'nightly'
CHANNELS = (RELEASE, NIGHTLY)
MESSAGE_PREFIXES = {
    RELEASE: MESSAGE_PREFIX,
    NIGHTLY: 'koan-update-nightly-v1\n',
}
FLATPAK_MESSAGE_PREFIXES = {
    RELEASE: FLATPAK_MESSAGE_PREFIX,
    NIGHTLY: 'koan-update-flatpak-nightly-v1\n',
}
# Only the Flatpak has a commit to sign.
FLATPAK_PLATFORMS = ('linux-x86_64',)
# DER of an Ed25519 SubjectPublicKeyInfo up to the 32 raw key bytes.
_SPKI_PREFIX = bytes.fromhex('302a300506032b6570032100')
_SHA256 = re.compile(r'[0-9a-f]{64}')
# The file each platform's entry must name (FlatpakInstallCommand takes only
# these characters, and only a .flatpak).
SUFFIXES = {'mac-arm64': '.dmg', 'linux-x86_64': '.flatpak'}
_PLAIN_FILE = re.compile(r'[A-Za-z0-9._-]+')
_CHUNK = 1 << 20


class ManifestError(Exception):
  pass


def check_platform(platform):
  if platform not in PLATFORMS:
    raise ManifestError('unknown platform %r (one of %s)' %
                        (platform, ', '.join(PLATFORMS)))
  return platform


def check_channel(channel):
  if channel not in CHANNELS:
    raise ManifestError('unknown channel %r (one of %s)' %
                        (channel, ', '.join(CHANNELS)))
  return channel


def check_version(text, channel=RELEASE):
  """A release's version (VERSION's form), or a nightly's (koan_version.py,
  nightly())."""
  check_channel(channel)
  if not isinstance(text, str):
    raise ManifestError('%r is not a Koan version' % (text,))
  try:
    if channel == NIGHTLY:
      return koan_version.parse_nightly(text)
    version = koan_version.parse(text)
  except ValueError as e:
    raise ManifestError(str(e))
  if version.text != text:
    raise ManifestError('%r is not a Koan version: no spaces around it' % text)
  return text


def manifest_channel(manifest):
  """The channel a parsed manifest says it is of (no field: release)."""
  if 'channel' not in manifest:
    return RELEASE
  channel = manifest['channel']
  if channel == RELEASE or channel not in CHANNELS:
    # A release's manifest never names its channel.
    raise ManifestError('%r is not a channel a manifest names' % (channel,))
  return channel


_SEMVER = re.compile(r'^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)'
                     r'(?:-([0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*))?'
                     r'(?:\+[0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*)?$')


def semver_key(text):
  """A key that sorts SemVer 2.0 versions by precedence, as the app does
  (koan_update_logic.cc: CompareVersions; build metadata doesn't count).
  ManifestError if `text` isn't one."""
  match = _SEMVER.match(text) if isinstance(text, str) else None
  pre = match.group(4).split('.') if match and match.group(4) else []
  if not match or any(p.isdigit() and len(p) > 1 and p[0] == '0'
                      for p in pre):
    raise ManifestError('%r is not a SemVer version' % (text,))
  core = tuple(int(match.group(i)) for i in (1, 2, 3))
  # A release is higher than its pre-releases; numeric identifiers are lower
  # than alphanumeric ones; more identifiers, all else equal, are higher.
  return core, (not pre, [(0, int(p), '') if p.isdigit() else (1, 0, p)
                          for p in pre])


def is_newer(candidate, current):
  return semver_key(candidate) > semver_key(current)


def check_chromium(text):
  try:
    koan_version.parse_chromium(text)
  except ValueError as e:
    raise ManifestError(str(e))
  if text != text.strip():
    raise ManifestError('%r is not a Chromium version' % text)
  return text


def check_sha256(text):
  if not _SHA256.fullmatch(text):
    raise ManifestError('%r is not a SHA-256 in lowercase hex' % text)
  return text


def check_size(size):
  if not isinstance(size, int) or isinstance(size, bool) or size < 0:
    raise ManifestError('%r is not a size' % (size,))
  return size


def check_url(url):
  if not url.startswith('https://') or any(c.isspace() for c in url):
    raise ManifestError('%r is not an https:// URL' % url)
  return url


def message(platform, version, sha256, size, channel=RELEASE):
  """The bytes that are signed."""
  check_platform(platform)
  check_version(version, channel)
  check_sha256(sha256)
  check_size(size)
  return ('%s%s\n%s\n%s\n%d\n' % (MESSAGE_PREFIXES[channel], platform,
                                  version, sha256, size)).encode('utf-8')


def check_flatpak_platform(platform):
  if platform not in FLATPAK_PLATFORMS:
    raise ManifestError('%s has no Flatpak commit (only %s)' %
                        (platform, ', '.join(FLATPAK_PLATFORMS)))
  return platform


def check_commit(text):
  if not isinstance(text, str) or not _SHA256.fullmatch(text):
    raise ManifestError('%r is not an OSTree commit (64 lowercase hex)' %
                        (text,))
  return text


def flatpak_message(platform, version, commit, channel=RELEASE):
  """The bytes signed for the Flatpak commit."""
  check_flatpak_platform(platform)
  check_version(version, channel)
  check_commit(commit)
  return ('%s%s\n%s\n%s\n' % (FLATPAK_MESSAGE_PREFIXES[channel], platform,
                               version, commit)).encode('utf-8')


def file_digest(path):
  """(size, sha256 hex) of a file, read in chunks."""
  digest = hashlib.sha256()
  size = 0
  with open(path, 'rb') as f:
    while True:
      chunk = f.read(_CHUNK)
      if not chunk:
        break
      digest.update(chunk)
      size += len(chunk)
  return size, digest.hexdigest()


# macOS's own openssl is LibreSSL, which has no Ed25519 signing: prefer
# $KOAN_OPENSSL, then Homebrew's OpenSSL 3 (on GitHub's macOS runners).
_OPENSSL_CANDIDATES = ('/opt/homebrew/opt/openssl@3/bin/openssl',
                       '/usr/local/opt/openssl@3/bin/openssl')


def openssl_path():
  if os.environ.get('KOAN_OPENSSL'):
    return os.environ['KOAN_OPENSSL']
  for candidate in _OPENSSL_CANDIDATES:
    if os.access(candidate, os.X_OK):
      return candidate
  return 'openssl'


def _openssl(*args):
  try:
    return subprocess.run([openssl_path(), *args], capture_output=True)
  except FileNotFoundError:
    raise ManifestError('openssl is not installed')


def sign(key_file, data):
  """The 64-byte Ed25519 signature of `data` with a PEM private key."""
  with tempfile.TemporaryDirectory() as tmp:
    msg = os.path.join(tmp, 'message')
    out = os.path.join(tmp, 'signature')
    with open(msg, 'wb') as f:
      f.write(data)
    result = _openssl('pkeyutl', '-sign', '-rawin', '-inkey', str(key_file),
                      '-in', msg, '-out', out)
    if result.returncode:
      raise ManifestError('openssl could not sign with %s: %s' %
                          (key_file, result.stderr.decode(errors='replace')
                           .strip()))
    with open(out, 'rb') as f:
      signature = f.read()
  if len(signature) != 64:
    raise ManifestError('the key is not an Ed25519 key (got a %d-byte '
                        'signature)' % len(signature))
  return signature


def public_key_of(key_file):
  """The raw 32 bytes of the public key that goes with a PEM private key."""
  result = _openssl('pkey', '-in', str(key_file), '-pubout', '-outform', 'DER')
  if result.returncode:
    raise ManifestError('openssl could not read %s: %s' %
                        (key_file, result.stderr.decode(errors='replace')
                         .strip()))
  der = result.stdout
  if len(der) != len(_SPKI_PREFIX) + 32 or not der.startswith(_SPKI_PREFIX):
    raise ManifestError('%s is not an Ed25519 key' % key_file)
  return der[len(_SPKI_PREFIX):]


def read_public_key(path):
  """The raw 32 bytes from a file holding them in base64."""
  try:
    raw = base64.b64decode(pathlib.Path(path).read_text().strip(),
                           validate=True)
  except ValueError as e:
    raise ManifestError('%s is not base64: %s' % (path, e))
  if len(raw) != 32:
    raise ManifestError('%s holds %d bytes, not a 32-byte Ed25519 key' %
                        (path, len(raw)))
  return raw


def signature_is_valid(public_key, data, signature):
  """Whether `signature` is a valid Ed25519 signature of `data`."""
  if len(public_key) != 32 or len(signature) != 64:
    return False
  with tempfile.TemporaryDirectory() as tmp:
    paths = {}
    for name, content in (('key', _SPKI_PREFIX + public_key),
                          ('message', data), ('signature', signature)):
      paths[name] = os.path.join(tmp, name)
      with open(paths[name], 'wb') as f:
        f.write(content)
    result = _openssl('pkeyutl', '-verify', '-rawin', '-pubin', '-keyform',
                      'DER', '-inkey', paths['key'], '-in', paths['message'],
                      '-sigfile', paths['signature'])
  return result.returncode == 0


def _signed(key_file, data):
  signature = sign(key_file, data)
  if not signature_is_valid(public_key_of(key_file), data, signature):
    raise ManifestError('the new signature does not verify with the public '
                        'key of %s' % key_file)
  return base64.b64encode(signature).decode('ascii')


def entry(platform, file, url, version, key_file, flatpak_commit=None,
          channel=RELEASE):
  """The manifest entry of one platform's file, signed (and its Flatpak
  commit, if there is one)."""
  if flatpak_commit is not None:
    data = flatpak_message(platform, version, flatpak_commit, channel)
  size, sha256 = file_digest(file)
  new_entry = {
      'url': check_url(url),
      'size': size,
      'sha256': sha256,
      'signature': _signed(key_file,
                           message(platform, version, sha256, size, channel)),
  }
  if flatpak_commit is not None:
    new_entry['flatpak_commit'] = flatpak_commit
    new_entry['flatpak_signature'] = _signed(key_file, data)
  return new_entry


def merge(existing, version, chromium, notes_url, platform, new_entry,
          channel=RELEASE):
  """The manifest with `platform` added or replaced.

  Another platform's entry stays only if `existing` is the same release (or
  nightly) of the same channel.
  """
  platforms = {}
  if (isinstance(existing, dict) and existing.get('schema') == SCHEMA and
      existing.get('channel', RELEASE) == channel and
      existing.get('version') == version and
      existing.get('chromium') == chromium and
      isinstance(existing.get('platforms'), dict)):
    platforms.update(existing['platforms'])
  platforms[platform] = new_entry
  manifest = {
      'schema': SCHEMA,
      'version': version,
      'chromium': chromium,
      'notes_url': notes_url,
      'platforms': platforms,
  }
  if channel != RELEASE:
    manifest['channel'] = channel
  return manifest


def dump(manifest):
  return json.dumps(manifest, sort_keys=True, indent=2) + '\n'


def _decode_signature(text, what):
  try:
    signature = base64.b64decode(text if isinstance(text, str) else '',
                                 validate=True)
  except ValueError:
    raise ManifestError('the %s is not base64' % what)
  if len(signature) != 64:
    raise ManifestError('the %s is %d bytes, not 64' % (what, len(signature)))
  return signature


def verify_flatpak_commit(item, platform, version, public_key, expected=None,
                          channel=RELEASE):
  """Raises ManifestError unless the entry's Flatpak commit, if it has one,
  is signed (and is `expected`, which it must then have)."""
  if 'flatpak_commit' not in item and 'flatpak_signature' not in item:
    if expected is not None:
      raise ManifestError('the %s entry has no flatpak_commit' % platform)
    return
  commit = check_commit(item.get('flatpak_commit'))
  signature = _decode_signature(item.get('flatpak_signature'),
                                '%s flatpak_signature' % platform)
  if expected is not None and commit != expected:
    raise ManifestError('the Flatpak commit is %s, not %s' % (commit, expected))
  if not signature_is_valid(public_key,
                            flatpak_message(platform, version, commit, channel),
                            signature):
    raise ManifestError('the Flatpak commit signature does not verify for %s '
                        '%s %s with this public key' %
                        (platform, version, commit))


def _load(manifest_path):
  try:
    manifest = json.loads(pathlib.Path(manifest_path).read_text())
  except ValueError as e:
    raise ManifestError('%s is not JSON: %s' % (manifest_path, e))
  if not isinstance(manifest, dict) or manifest.get('schema') != SCHEMA:
    raise ManifestError('%s is not a schema %d manifest' %
                        (manifest_path, SCHEMA))
  return manifest


def _check_manifest_channel(manifest, channel):
  found = manifest_channel(manifest)
  if found != channel:
    raise ManifestError('the manifest is of the %s channel, not %s' %
                        (found, channel))


def verify(manifest_path, file, platform, public_key, flatpak_commit=None,
           channel=RELEASE):
  """Raises ManifestError unless `file` is what the manifest of `channel`
  signed."""
  check_platform(platform)
  check_channel(channel)
  manifest = _load(manifest_path)
  _check_manifest_channel(manifest, channel)
  platforms = manifest.get('platforms')
  item = platforms.get(platform) if isinstance(platforms, dict) else None
  if not isinstance(item, dict):
    raise ManifestError('the manifest has no %s entry' % platform)
  version = manifest.get('version')
  if not isinstance(version, str):
    raise ManifestError('the manifest has no version')
  check_version(version, channel)
  sha256 = item.get('sha256')
  size = item.get('size')
  if not isinstance(sha256, str):
    raise ManifestError('the %s entry has no sha256' % platform)
  check_sha256(sha256)
  check_size(size)
  try:
    signature = base64.b64decode(item.get('signature', ''), validate=True)
  except (ValueError, TypeError):
    raise ManifestError('the %s signature is not base64' % platform)
  if len(signature) != 64:
    raise ManifestError('the %s signature is %d bytes, not 64' %
                        (platform, len(signature)))
  actual_size, actual_sha256 = file_digest(file)
  if actual_size != size:
    raise ManifestError('size mismatch: %s is %d bytes, the manifest says %d' %
                        (file, actual_size, size))
  if actual_sha256 != sha256:
    raise ManifestError('SHA-256 mismatch: %s is %s, the manifest says %s' %
                        (file, actual_sha256, sha256))
  if not signature_is_valid(public_key,
                            message(platform, version, sha256, size, channel),
                            signature):
    raise ManifestError('the signature does not verify for %s %s %s with '
                        'this public key' % (platform, version, sha256))
  verify_flatpak_commit(item, platform, version, public_key, flatpak_commit,
                        channel)


def check_release(manifest_path, version, repo, tag, platforms):
  """Raises ManifestError unless the manifest is this release's, as above."""
  check_version(version)
  for platform in platforms:
    check_platform(platform)
  manifest = _load(manifest_path)
  _check_manifest_channel(manifest, RELEASE)
  if manifest.get('version') != version:
    raise ManifestError('the manifest is of version %r, not %s' %
                        (manifest.get('version'), version))
  _check_published(manifest, repo, tag, platforms)


def check_nightly(manifest_path, repo, tag, platform, version=None):
  """Raises ManifestError unless the manifest is the nightly's that `tag`
  (nightly, nightly-linux) publishes for `platform`, as above."""
  check_platform(platform)
  if version is not None:
    check_version(version, NIGHTLY)
  manifest = _load(manifest_path)
  _check_manifest_channel(manifest, NIGHTLY)
  check_version(manifest.get('version'), NIGHTLY)
  if version is not None and manifest.get('version') != version:
    raise ManifestError('the manifest is of version %r, not %s' %
                        (manifest.get('version'), version))
  _check_published(manifest, repo, tag, [platform])


def _check_published(manifest, repo, tag, platforms):
  """The notes URL, the platforms and their files, as release.yml and the
  nightlies publish them."""
  notes_url = 'https://github.com/%s/releases/tag/%s' % (repo, tag)
  if manifest.get('notes_url') != notes_url:
    raise ManifestError('the notes URL is %r, not %s' %
                        (manifest.get('notes_url'), notes_url))
  entries = manifest.get('platforms')
  if not isinstance(entries, dict) or sorted(entries) != sorted(platforms):
    raise ManifestError('the manifest has the platforms %s, not %s' %
                        (', '.join(sorted(entries or ())) or 'none',
                         ', '.join(sorted(platforms))))
  prefix = 'https://github.com/%s/releases/download/%s/' % (repo, tag)
  for platform in platforms:
    url = entries[platform].get('url') if isinstance(
        entries[platform], dict) else None
    if not isinstance(url, str) or not url.startswith(prefix):
      raise ManifestError('the %s URL %r is not under %s' %
                          (platform, url, prefix))
    file = url[len(prefix):]
    suffix = SUFFIXES[platform]
    if (not _PLAIN_FILE.fullmatch(file) or len(file) <= len(suffix) or
        not file.endswith(suffix)):
      raise ManifestError('the %s file %r is not a plain *%s name' %
                          (platform, file, suffix))


def _make(args):
  platform = check_platform(args.platform)
  channel = check_channel(args.channel)
  version = check_version(args.version, channel)
  chromium = check_chromium(args.chromium)
  check_url(args.notes_url)
  new_entry = entry(platform, args.file, args.url, version, args.key_file,
                    args.flatpak_commit, channel)
  existing = None
  output = pathlib.Path(args.output)
  if output.exists():
    try:
      existing = json.loads(output.read_text())
    except ValueError:
      existing = None
  manifest = merge(existing, version, chromium, args.notes_url, platform,
                   new_entry, channel)
  output.write_text(dump(manifest))
  print('%s: %s %s, %d bytes, sha256 %s' %
        (output, platform, version, new_entry['size'], new_entry['sha256']))


def main(argv):
  parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
  sub = parser.add_subparsers(dest='command', required=True)
  p = sub.add_parser('make')
  p.add_argument('--platform', required=True)
  p.add_argument('--file', required=True)
  p.add_argument('--url', required=True)
  p.add_argument('--version', required=True)
  p.add_argument('--chromium', required=True)
  p.add_argument('--notes-url', required=True)
  p.add_argument('--key-file', required=True)
  p.add_argument('--output', required=True)
  p.add_argument('--flatpak-commit')
  p.add_argument('--channel', default=RELEASE)
  p = sub.add_parser('verify')
  p.add_argument('--manifest', required=True)
  p.add_argument('--file', required=True)
  p.add_argument('--platform', required=True)
  p.add_argument('--public-key-file', required=True)
  p.add_argument('--flatpak-commit')
  p.add_argument('--channel', default=RELEASE)
  p = sub.add_parser('check-release')
  p.add_argument('--manifest', required=True)
  p.add_argument('--version', required=True)
  p.add_argument('--repo', required=True)
  p.add_argument('--tag', required=True)
  p.add_argument('--platform', required=True, action='append')
  p = sub.add_parser('check-nightly')
  p.add_argument('--manifest', required=True)
  p.add_argument('--repo', required=True)
  p.add_argument('--tag', required=True)
  p.add_argument('--platform', required=True)
  p.add_argument('--version')
  p = sub.add_parser('newer')
  p.add_argument('--version', required=True)
  p.add_argument('--than', required=True)
  p = sub.add_parser('message')
  p.add_argument('--platform', required=True)
  p.add_argument('--version', required=True)
  p.add_argument('--sha256')
  p.add_argument('--size', type=int)
  p.add_argument('--flatpak-commit')
  p.add_argument('--channel', default=RELEASE)
  args = parser.parse_args(argv)

  try:
    if args.command == 'make':
      _make(args)
    elif args.command == 'verify':
      verify(args.manifest, args.file, args.platform,
             read_public_key(args.public_key_file), args.flatpak_commit,
             args.channel)
      print('%s: %s matches the %s manifest and its signature' %
            (args.file, args.platform, args.channel))
    elif args.command == 'check-release':
      check_release(args.manifest, args.version, args.repo, args.tag,
                    args.platform)
      print('%s: %s %s for %s' % (args.manifest, args.version,
                                  ', '.join(args.platform), args.tag))
    elif args.command == 'newer':
      try:
        newer = is_newer(args.version, args.than)
      except ManifestError as e:
        print('update_manifest.py: %s' % e, file=sys.stderr)
        return 2
      print('%s is %snewer than %s' % (args.version, '' if newer else 'not ',
                                       args.than))
      return 0 if newer else 1
    elif args.command == 'check-nightly':
      check_nightly(args.manifest, args.repo, args.tag, args.platform,
                    args.version)
      print('%s: the nightly for %s in %s' % (args.manifest, args.platform,
                                             args.tag))
    elif args.flatpak_commit is not None:
      sys.stdout.buffer.write(
          flatpak_message(args.platform, args.version, args.flatpak_commit,
                          args.channel))
    else:
      if args.sha256 is None or args.size is None:
        raise ManifestError('message needs --sha256 and --size, or '
                            '--flatpak-commit')
      sys.stdout.buffer.write(
          message(args.platform, args.version, args.sha256, args.size,
                  args.channel))
  except (ManifestError, OSError) as e:
    print('update_manifest.py: %s' % e, file=sys.stderr)
    return 1
  return 0


if __name__ == '__main__':
  sys.exit(main(sys.argv[1:]))
