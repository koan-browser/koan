#!/usr/bin/env python3
# Copyright 2026 The Koan Authors
# Use of this source code is governed by the MIT license that can be
# found in the LICENSE file.
"""Tests for Koan's Widevine build pieces (issue #315).

The GN args that turn Widevine on, the component filter that must leave its
CDM alone, the Flatpak's sandbox hole for it, and
scripts/mac/widevine_vmp_sign.sh without an EVS login (it must never fail a
build that has no secrets). .agents/notes/features/drm-video.md
"""

import os
import pathlib
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SIGN = ROOT / 'scripts' / 'mac' / 'widevine_vmp_sign.sh'


class VmpSignWithoutLoginTest(unittest.TestCase):

  def run_sign(self, *args):
    with tempfile.TemporaryDirectory() as tmp:
      app = pathlib.Path(tmp) / 'Koan.app'
      fw = (app / 'Contents/Frameworks/Koan Framework.framework/Versions/1.0')
      (fw / 'Resources').mkdir(parents=True)
      (fw / 'Koan Framework').write_bytes(b'\0')
      (fw.parent / 'Current').symlink_to('1.0')
      env = {
          k: v for k, v in os.environ.items()
          if not k.startswith('EVS_') and k != 'CI'
      }
      env['EVS_CONFIG_FILE'] = str(pathlib.Path(tmp) / 'no-login.json')
      env['KOAN_MAC'] = tmp
      return subprocess.run(['bash', str(SIGN), *args, str(app)],
                            env=env,
                            capture_output=True,
                            text=True,
                            check=False)

  def test_if_configured_skips_quietly(self):
    r = self.run_sign('--if-configured')
    self.assertEqual(r.returncode, 0, r.stderr)
    self.assertIn('no EVS login', r.stdout)

  def test_asked_to_sign_without_login_fails(self):
    r = self.run_sign()
    self.assertEqual(r.returncode, 1)
    self.assertIn('castlabs_evs.account signup', r.stderr)


class MacArgsTest(unittest.TestCase):

  def test_mac_builds_enable_widevine_without_host_verification(self):
    # Host verification signs the framework with Google's internal
    # signature_generator.py, which the public tree lacks: on, the build
    # fails at that action (decisions/2026-12-06-mac-new-base-ci.md).
    for name in ('koan-mac.gn', 'koan-mac-official.gn'):
      args = (ROOT / 'build' / name).read_text().splitlines()
      self.assertIn('enable_widevine = true', args, name)
      self.assertFalse(
          [a for a in args if a.startswith('enable_cdm_host_verification')],
          name)


class LinuxArgsTest(unittest.TestCase):
  """The Linux release build and its Flatpak (issue #494)."""

  def test_release_build_enables_widevine_without_host_verification(self):
    args = (ROOT / 'build/koan-release.gn').read_text().splitlines()
    self.assertIn('enable_widevine = true', args)
    # Upstream has host verification on macOS and Windows only, and the CDM
    # can't be bundled unbranded: the component updater downloads it.
    self.assertFalse(
        [a for a in args if a.startswith('enable_cdm_host_verification')])
    self.assertFalse([a for a in args if a.startswith('bundle_widevine_cdm')])

  def test_flatpak_exposes_the_profiles_widevine_folder(self):
    # cobalt exposes $XDG_CONFIG_HOME/<ConfigDir>/<WidevinePath> to zypak's
    # sandbox; Chromium downloads into <user data dir>/WidevineCdm, and
    # Koan's Linux user data dir is ~/.var/app/dev.koan.Koan/config/koan
    # (chrome_paths_linux.cc patch). A wrong name: "CDM ... could not be
    # loaded ... Operation not permitted" in the Flatpak.
    ini = (ROOT / 'flatpak/cobalt.ini').read_text().splitlines()
    self.assertIn('ConfigDir=koan', ini)
    patch = (ROOT / 'patches/chrome/common/chrome_paths_linux.cc'
             '.patch').read_text()
    self.assertIn('+  std::string data_dir_basename = "koan";', patch)
    self.assertIn('ExposeWidevine=true', ini)
    self.assertFalse(
        [l for l in ini if l.startswith('WidevinePath=')
         and l != 'WidevinePath=WidevineCdm'])

  def test_dev_build_enables_widevine(self):
    # Agents and the owner check DRM on the dev build (out/Koan) too.
    args = (ROOT / 'build/koan.gn').read_text().splitlines()
    self.assertIn('enable_widevine = true', args)

  def test_component_filter_keeps_the_cdm(self):
    # The CDM only arrives through the component updater; cutting its id
    # in koan_component_filter.cc would silently end DRM playback.
    source = (ROOT / 'src/browser/koan_component_filter.cc').read_text()
    self.assertNotIn('oimompecagnajdejgnnjijobebaeigek', source)


if __name__ == '__main__':
  unittest.main()
