#!/usr/bin/env python3
# Copyright 2026 The Koan Authors
# Use of this source code is governed by the MIT license that can be
# found in the LICENSE file.
"""Signed nightlies (#763): what makes a develop nightly a nightly, that only
the nightly jobs of develop runs see the nightly keys, and the scripts that
publish it, with throwaway keys.

The messages, versions and manifests are test_update_manifest.py's.
"""

import contextlib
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

ROOT = pathlib.Path(__file__).resolve().parents[2]
WORKFLOWS = ROOT / '.github' / 'workflows'
CI = ROOT / 'scripts' / 'ci'
sys.path.insert(0, str(CI))
sys.path.insert(0, str(ROOT / 'src' / 'version'))
import koan_version  # noqa: E402
import update_manifest  # noqa: E402

NIGHTLY_ON = "(inputs.keep_base && !inputs.release) && '1' || '0'"
NIGHTLY_SECRETS = ('KOAN_NIGHTLY_CODESIGN_P12',
                   'KOAN_NIGHTLY_CODESIGN_P12_PASSWORD',
                   'KOAN_NIGHTLY_UPDATE_SIGNING_KEY',
                   'KOAN_NIGHTLY_FLATPAK_GPG_KEY')
RELEASE_SECRETS = ('KOAN_CODESIGN_P12', 'KOAN_CODESIGN_P12_PASSWORD',
                   'KOAN_UPDATE_SIGNING_KEY', 'KOAN_FLATPAK_GPG_KEY')


def _jobs(workflow):
  """{job id: its text} of a workflow's top-level jobs."""
  text = (WORKFLOWS / workflow).read_text()
  body = text[text.index('\njobs:\n') + len('\njobs:\n'):]
  parts = re.split(r'^  (?=[A-Za-z_-]+:\n)', body, flags=re.M)
  return {part.split(':', 1)[0]: part for part in parts if part.strip() and
          not part.startswith(' ')}


class NightlyBuildFlagTest(unittest.TestCase):

  def test_the_gn_arg_is_off_by_default_and_passes_nightly(self):
    gni = (ROOT / 'src' / 'version' / 'version.gni').read_text()
    self.assertRegex(gni, r'declare_args\(\) \{[^}]*\n  koan_nightly = false\n')
    self.assertIn('if (koan_nightly) {\n  koan_version_args += [ "--nightly" ]',
                  gni)
    self.assertIn('args += koan_version_args', gni)
    gn = (ROOT / 'src' / 'version' / 'BUILD.gn').read_text()
    self.assertIn('import("//koan/version/version.gni")', gn)
    self.assertIn('args += koan_version_args', gn)

  def test_no_args_file_sets_it(self):
    for args in (ROOT / 'build').glob('*.gn'):
      self.assertNotIn('koan_nightly', args.read_text(), args)

  def test_build_sh_adds_it_only_on_request(self):
    text = (ROOT / 'scripts' / 'build.sh').read_text()
    self.assertEqual(text.count('koan_nightly'), 1)
    self.assertIn(
        'if [[ ${KOAN_NIGHTLY:-0} == 1 ]]; then\n'
        '    echo "koan_nightly = true" >> "$new"', text)

  def test_only_the_develop_nightlies_turn_it_on(self):
    for chain in ('linux-chain.yml', 'macos-chain.yml'):
      text = (WORKFLOWS / chain).read_text()
      self.assertIn('KOAN_CI_NIGHTLY: ${{ %s }}' % NIGHTLY_ON, text, chain)
      self.assertEqual(text.count('KOAN_CI_NIGHTLY'), 1, chain)
    # release.yml's calls are releases, and nothing else sets it but the
    # nightlies' signing jobs and the signing check.
    for workflow in WORKFLOWS.glob('*.yml'):
      if workflow.name in ('linux-chain.yml', 'macos-chain.yml', 'macos.yml',
                           'mac-signing-check.yml'):
        continue
      self.assertNotIn('KOAN_CI_NIGHTLY', workflow.read_text(), workflow.name)
    self.assertIn('KOAN_CI_NIGHTLY: "1"', _jobs('macos.yml')['sign'])

  def _source_env(self, script, env, tmp):
    ci = pathlib.Path(tmp, 'scripts', 'ci')
    ci.mkdir(parents=True, exist_ok=True)
    shutil.copy(CI / script, ci / script)
    clean = {k: v for k, v in os.environ.items() if not k.startswith('KOAN_')}
    clean.update(env)
    return subprocess.run(
        ['bash', '-c', 'source "$1" >/dev/null; echo "$KOAN_NIGHTLY"', 'bash',
         str(ci / script)],
        env=clean, capture_output=True, text=True, check=True).stdout.strip()

  def test_the_fetch_job_hands_it_to_the_build_jobs(self):
    for script in ('linux_env.sh', 'mac_env.sh'):
      with tempfile.TemporaryDirectory() as tmp:
        self.assertEqual(self._source_env(script, {}, tmp), '0', script)
        self.assertEqual(
            self._source_env(script, {'KOAN_CI_NIGHTLY': '1'}, tmp), '1',
            script)
        self.assertEqual(self._source_env(script, {}, tmp), '1', script)
        # A release built on a nightly's tree.
        self.assertEqual(
            self._source_env(script, {'KOAN_CI_NIGHTLY': '0'}, tmp), '0',
            script)
        self.assertEqual(self._source_env(script, {}, tmp), '0', script)

  def test_the_header_and_plist_say_the_nightly_version(self):
    nightly = koan_version.nightly(koan_version.read(),
                                   koan_version.commit_time())
    with tempfile.TemporaryDirectory() as tmp:
      tmp = pathlib.Path(tmp)
      script = str(ROOT / 'src' / 'version' / 'koan_version.py')
      subprocess.run([sys.executable, '-I', script, 'header', '--output',
                      str(tmp / 'h'), '--depfile', str(tmp / 'h.d'),
                      '--nightly'], check=True)
      header = (tmp / 'h').read_text()
      self.assertIn('#define KOAN_VERSION_FULL "%s"' % nightly.text, header)
      self.assertIn('#define KOAN_VERSION_LABEL "Nightly"', header)
      (tmp / 'VERSION').write_text('MAJOR=158\nMINOR=0\nBUILD=8127\nPATCH=18\n')
      (tmp / 'in.plist').write_bytes(
          b'<?xml version="1.0" encoding="UTF-8"?>\n<plist version="1.0">'
          b'<dict/></plist>\n')
      subprocess.run([sys.executable, '-I', script, 'plist', '--input',
                      str(tmp / 'in.plist'), '--output', str(tmp / 'out.plist'),
                      '--depfile', str(tmp / 'p.d'), '--chromium-version-file',
                      str(tmp / 'VERSION'), '--nightly'], check=True)
      self.assertIn('<string>%s</string>' % nightly.text,
                    (tmp / 'out.plist').read_text())
      # The plist follows the commit, like the header.
      self.assertIn('HEAD', (tmp / 'p.d').read_text())


class NightlySecretsTest(unittest.TestCase):

  def test_only_the_sign_jobs_see_the_nightly_keys(self):
    for workflow, gate in (('macos.yml', 'develop'), ('linux.yml', 'trusted')):
      jobs = _jobs(workflow)
      sign = jobs['sign']
      self.assertIn('\n    environment: nightly\n', sign, workflow)
      self.assertIn("needs.plan.outputs.%s == 'true'" % gate,
                    sign.split('\n    steps:')[0], workflow)
      self.assertIn('\n      contents: read\n', sign, workflow)
      self.assertNotIn('write', sign.split('\n    steps:')[0], workflow)
      for name in RELEASE_SECRETS:
        self.assertNotIn('secrets.%s ' % name, sign, workflow)
        self.assertNotIn('secrets.%s}' % name, sign, workflow)
      for job, text in jobs.items():
        if job != 'sign':
          self.assertNotIn('secrets.KOAN_NIGHTLY', text, (workflow, job))
          self.assertNotIn('environment: nightly', text, (workflow, job))
      # The job that can write publishes, without any key.
      release = jobs['release']
      self.assertNotIn('secrets.', release, workflow)
      self.assertIn("needs.sign.result == 'success'", release, workflow)
    for workflow in WORKFLOWS.glob('*.yml'):
      if workflow.name in ('macos.yml', 'linux.yml'):
        continue
      text = workflow.read_text()
      for name in NIGHTLY_SECRETS:
        self.assertNotIn(name, text, workflow.name)

  def test_without_the_keys_the_nightly_is_published_as_before(self):
    for workflow in ('macos.yml', 'linux.yml'):
      sign = _jobs(workflow)['sign']
      look = sign[sign.index('- name: Look for the nightly keys'):]
      look = look[:look.index('\n      - ')]
      self.assertIn('echo "signed=false" >> "$GITHUB_OUTPUT"', look)
      self.assertIn('::warning title=Nightly not signed::', look)
      self.assertIn('$GITHUB_STEP_SUMMARY', look)
      # Every later step of the job, but the clean-up, waits for the keys.
      steps = sign.split('\n      - ')[1:]
      for step in steps:
        if (step.startswith('uses: actions/checkout') or
            step.startswith('name: Look for the nightly keys') or
            'if: always()' in step):
          continue
        self.assertIn("if: steps.keys.outputs.signed == 'true'", step,
                      (workflow, step.splitlines()[0]))

  def test_the_nightly_public_halves_are_where_the_jobs_look(self):
    text = (WORKFLOWS / 'macos.yml').read_text()
    self.assertIn('scripts/ci/codesign_identity_nightly.txt', text)
    self.assertIn('src/browser/updates/koan_update_nightly_public_key.txt',
                  text)
    text = (WORKFLOWS / 'linux.yml').read_text()
    self.assertIn('scripts/ci/flatpak_repo_nightly_key.asc', text)
    self.assertIn('src/browser/updates/koan_update_nightly_public_key.txt',
                  text)


def _tools(*names):
  return all(shutil.which(name) for name in names)


@unittest.skipUnless(_tools('flatpak', 'ostree', 'gpg', 'tar'),
                     'needs flatpak, ostree and gpg')
class FlatpakRepoNightlyTest(unittest.TestCase):
  """flatpak_repo.sh with KOAN_FLATPAK_CHANNEL=nightly and throwaway keys."""

  @classmethod
  def setUpClass(cls):
    cls.tmp = tempfile.TemporaryDirectory()
    cls.dir = pathlib.Path(cls.tmp.name)
    cls.env = dict(os.environ, GNUPGHOME=str(cls.dir / 'gnupg'),
                   TMPDIR=str(cls.dir))
    (cls.dir / 'gnupg').mkdir(mode=0o700)
    cls.keys = {}
    for who in ('nightly', 'release'):
      subprocess.run([
          'gpg', '--batch', '--pinentry-mode', 'loopback', '--passphrase', '',
          '--quick-gen-key', 'Koan Test %s <t@example.invalid>' % who,
          'ed25519', 'sign', 'never'
      ], env=cls.env, check=True, capture_output=True)
      armored = subprocess.run(
          ['gpg', '--batch', '--armor', '--export', 'Koan Test %s' % who],
          env=cls.env, check=True, capture_output=True).stdout
      (cls.dir / ('%s.asc' % who)).write_bytes(armored)
      colons = subprocess.run(
          ['gpg', '--batch', '--with-colons', '--list-keys',
           'Koan Test %s' % who],
          env=cls.env, check=True, capture_output=True, text=True).stdout
      cls.keys[who] = next(line.split(':')[9] for line in colons.splitlines()
                           if line.startswith('fpr:'))
    cls.bundles = [cls._bundle('Koan-0.0.4-alpha.2-%s-x86_64.flatpak' % sha,
                               sha) for sha in ('aaaaaaa', 'bbbbbbb')]

  @classmethod
  def tearDownClass(cls):
    cls.tmp.cleanup()

  @classmethod
  def _bundle(cls, name, content):
    """A tiny app bundle of dev.koan.Koan//master (no runtime needed)."""
    work = cls.dir / ('build-' + content)
    app = work / 'app'
    (app / 'files' / 'bin').mkdir(parents=True)
    (app / 'export').mkdir()
    (app / 'metadata').write_text(
        '[Application]\nname=dev.koan.Koan\n'
        'runtime=org.freedesktop.Platform/x86_64/25.08\n'
        'sdk=org.freedesktop.Sdk/x86_64/25.08\ncommand=koan\n')
    (app / 'files' / 'bin' / 'koan').write_text('#!/bin/sh\necho %s\n' %
                                                content)
    for cmd in (['ostree', 'init', '--repo=%s' % (work / 'repo'),
                 '--mode=archive-z2'],
                ['flatpak', 'build-export', str(work / 'repo'), str(app),
                 'master'],
                ['flatpak', 'build-bundle', str(work / 'repo'),
                 str(cls.dir / name), 'dev.koan.Koan', 'master']):
      subprocess.run(cmd, env=cls.env, check=True, capture_output=True)
    return cls.dir / name

  def run_repo(self, bundle, dest, key='nightly', previous=None, **extra):
    env = dict(self.env, KOAN_FLATPAK_CHANNEL='nightly',
               KOAN_FLATPAK_PUBLIC_KEY=str(self.dir / 'nightly.asc'),
               KOAN_FLATPAK_GPG_KEY_ID=self.keys[key],
               KOAN_FLATPAK_REPO_URL=(
                   'https://koan-browser.github.io/koan/nightly/repo/'),
               KOAN_VERSION='0.0.4-alpha.1.nightly.20261205012300')
    env.pop('GITHUB_OUTPUT', None)
    if previous:
      env['KOAN_FLATPAK_PREVIOUS'] = str(previous)
    env.update(extra)
    return subprocess.run([str(CI / 'flatpak_repo.sh'), str(bundle),
                           str(dest)], env=env, capture_output=True, text=True)

  def test_two_nightlies(self):
    first = self.run_repo(self.bundles[0], self.dir / 'n1')
    self.assertEqual(first.returncode, 0, first.stderr)
    second = self.run_repo(self.bundles[1], self.dir / 'n2',
                           previous=self.dir / 'n1' /
                           'koan-flatpak-nightly-repo.tar')
    self.assertEqual(second.returncode, 0, second.stderr)
    commit = re.search(r'^commit=([0-9a-f]{64})$', second.stdout, re.M)
    self.assertTrue(commit, second.stdout)
    self.assertEqual(sorted(p.name for p in (self.dir / 'n2').iterdir()),
                     [self.bundles[1].name, 'koan-flatpak-nightly-repo.tar'])
    site = self.dir / 'n2-site'
    site.mkdir()
    subprocess.run(['tar', '-xf', str(self.dir / 'n2' /
                                      'koan-flatpak-nightly-repo.tar'), '-C',
                    str(site)], check=True)
    # What flatpak-pages.yml checks before it deploys it under nightly/.
    for name in ('repo/config', 'repo/summary', 'repo/summary.sig',
                 'koan-nightly.flatpakrepo', 'dev.koan.Koan.flatpakref',
                 'koan-flatpak-repo.asc', 'index.html', 'release.txt'):
      self.assertTrue((site / name).stat().st_size, name)
    self.assertEqual((site / 'release.txt').read_text(), 'nightly-linux\n')
    ref = (site / 'dev.koan.Koan.flatpakref').read_text()
    self.assertIn('SuggestRemoteName=koan-nightly\n', ref)
    self.assertIn('Url=https://koan-browser.github.io/koan/nightly/repo/\n',
                  ref)
    index = (site / 'index.html').read_text()
    self.assertIn('flatpak install --user --reinstall koan-nightly '
                  'dev.koan.Koan', index)
    self.assertIn('https://koan-browser.github.io/koan/koan.flatpakrepo',
                  index)
    # Only the new nightly is kept (KOAN_FLATPAK_KEEP=0).
    log = subprocess.run(['ostree', 'log', '--repo=%s' % (site / 'repo'),
                          'app/dev.koan.Koan/x86_64/master'],
                         capture_output=True, text=True).stdout
    self.assertEqual(log.count('\ncommit ') + log.startswith('commit '), 1,
                     log)

  def test_refuses_the_release_key_and_a_release_name(self):
    result = self.run_repo(self.bundles[0], self.dir / 'bad-key',
                           key='release')
    self.assertNotEqual(result.returncode, 0)
    self.assertIn("isn't the key in", result.stderr)
    renamed = self.dir / 'Koan 1.flatpak'
    shutil.copy(self.bundles[0], renamed)
    result = self.run_repo(renamed, self.dir / 'bad-name')
    self.assertNotEqual(result.returncode, 0)
    result = self.run_repo(self.bundles[0], self.dir / 'bad-channel',
                           KOAN_FLATPAK_CHANNEL='beta')
    self.assertNotEqual(result.returncode, 0)


@unittest.skipUnless(_tools('bash', 'openssl'), 'needs bash and openssl')
class CheckPublishedNightlyTest(unittest.TestCase):
  """check_published_nightly.sh, with curl served from local files."""

  def setUp(self):
    tmp = tempfile.TemporaryDirectory()
    self.addCleanup(tmp.cleanup)
    self.dir = pathlib.Path(tmp.name)
    self.key = self.dir / 'key.pem'
    if subprocess.run([update_manifest.openssl_path(), 'genpkey', '-algorithm',
                       'ED25519', '-out', str(self.key)],
                      capture_output=True).returncode:
      self.skipTest('openssl with Ed25519 is not available')
    self.public = self.dir / 'key.pub'
    self.public.write_text(
        update_manifest.base64.b64encode(
            update_manifest.public_key_of(self.key)).decode() + '\n')
    self.served = self.dir / 'served'
    self.served.mkdir()
    # curl -fsSL ... -o <file> <url>: copies served/<the URL's last two
    # parts>, or fails as a 404 would.
    shim = self.dir / 'bin'
    shim.mkdir()
    (shim / 'curl').write_text(
        '#!/usr/bin/env bash\nout="" url=""\n'
        'while (($#)); do case $1 in -o|--retry|--retry-delay) '
        '[[ $1 != -o ]] || out=$2; shift 2;; -*) shift;; *) url=$1; shift;; '
        'esac; done\n'
        'f="%s/$(basename "$(dirname "$url")")/$(basename "$url")"\n'
        '[[ -f $f ]] || exit 22\ncp "$f" "$out"\n' % self.served)
    (shim / 'curl').chmod(0o755)
    self.env = dict(os.environ, PATH='%s:%s' % (shim, os.environ['PATH']),
                    KOAN_NIGHTLY_PUBLIC_KEY_FILE=str(self.public))
    self.env.pop('GITHUB_STEP_SUMMARY', None)
    self.version = '0.0.4-alpha.1.nightly.20261205012300'
    self.publish(self.version)

  def publish(self, version, name='Koan-0.0.4-alpha.2-1a2b3c4-arm64.dmg'):
    tag = self.served / 'nightly'
    tag.mkdir(exist_ok=True)
    (tag / name).write_bytes(b'a disk image ' + version.encode())
    manifest = tag / 'koan-update.json'
    manifest.unlink(missing_ok=True)
    with contextlib.redirect_stdout(io.StringIO()):
      code = update_manifest.main([
        'make', '--channel', 'nightly', '--platform', 'mac-arm64', '--file',
        str(tag / name), '--url',
        'https://github.com/koan-browser/koan/releases/download/nightly/' +
        name, '--version', version, '--chromium', '158.0.8127.18',
        '--notes-url',
        'https://github.com/koan-browser/koan/releases/tag/nightly',
        '--key-file', str(self.key), '--output', str(manifest)
      ])
    self.assertEqual(code, 0)
    return tag / name

  def check(self, *previous):
    return subprocess.run([
        str(CI / 'check_published_nightly.sh'), 'koan-browser/koan', 'nightly',
        'mac-arm64', *map(str, previous)
    ], env=self.env, capture_output=True, text=True)

  def test_passes(self):
    result = self.check()
    self.assertEqual(result.returncode, 0, result.stderr)
    self.assertNotIn('::warning', result.stdout)

  def test_a_changed_file_or_missing_one_fails(self):
    dmg = self.served / 'nightly' / 'Koan-0.0.4-alpha.2-1a2b3c4-arm64.dmg'
    dmg.write_bytes(b'something else')
    self.assertNotEqual(self.check().returncode, 0)
    dmg.unlink()
    self.assertNotEqual(self.check().returncode, 0)

  def test_another_key_fails(self):
    other = self.dir / 'other.pub'
    other.write_text(update_manifest.base64.b64encode(b'\1' * 32).decode())
    self.env['KOAN_NIGHTLY_PUBLIC_KEY_FILE'] = str(other)
    self.assertNotEqual(self.check().returncode, 0)

  def test_warns_when_not_newer_than_the_one_it_replaced(self):
    previous = self.dir / 'previous.json'
    previous.write_text(json.dumps({'version': self.version}))
    result = self.check(previous)
    self.assertEqual(result.returncode, 0, result.stderr)
    self.assertIn('::warning title=Nightly not newer::', result.stdout)
    previous.write_text(
        json.dumps({'version': '0.0.4-alpha.1.nightly.20261204012300'}))
    result = self.check(previous)
    self.assertEqual(result.returncode, 0, result.stderr)
    self.assertNotIn('::warning', result.stdout)
    # None yet (the first signed nightly): nothing to compare.
    self.assertEqual(self.check(self.dir / 'none.json').returncode, 0)


if __name__ == '__main__':
  unittest.main()
