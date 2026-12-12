#!/usr/bin/env python3
# Copyright 2026 The Koan Authors
# Use of this source code is governed by the MIT license that can be
# found in the LICENSE file.
"""Tests for macOS CI SDK lookup helpers and script hygiene."""

import os
import pathlib
import re
import shutil
import stat
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
CI_DIR = ROOT / 'scripts' / 'ci'
MAC_ENV = CI_DIR / 'mac_env.sh'


class MacCiSdkTest(unittest.TestCase):

  def test_mac_env_unsets_sdkroot_and_queries_xcodebuild(self):
    expected_path = (
        '/Applications/Xcode_27.1.app/Contents/Developer/Platforms/'
        'MacOSX.platform/Developer/SDKs/MacOSX27.0.sdk'
    )
    expected_version = '27.0'

    with tempfile.TemporaryDirectory() as tmp:
      tmp_path = pathlib.Path(tmp)
      # Copy mac_env.sh into a scratch repo layout so mkdir -p "$HOME" "$TMPDIR"
      # writes inside the temporary directory rather than the real workspace.
      scratch_env = tmp_path / 'scripts' / 'ci' / 'mac_env.sh'
      scratch_env.parent.mkdir(parents=True)
      shutil.copy2(MAC_ENV, scratch_env)

      fake_bin = tmp_path / 'bin'
      fake_bin.mkdir()
      log_file = tmp_path / 'xcodebuild.log'
      fake_xcodebuild = fake_bin / 'xcodebuild'
      fake_xcodebuild.write_text(
          '#!/usr/bin/env bash\n'
          'set -euo pipefail\n'
          f'printf "%s\\n" "$*" >> "{log_file}"\n'
          'if [[ "${SDKROOT+set}" == set ]]; then\n'
          '  echo "SDKROOT was still set: $SDKROOT" >&2\n'
          '  exit 99\n'
          'fi\n'
          'case "$*" in\n'
          f'  "-sdk macosx -version Path") echo "{expected_path}" ;;\n'
          f'  "-sdk macosx -version SDKVersion") echo "{expected_version}" ;;\n'
          '  *) echo "unexpected args: $*" >&2; exit 2 ;;\n'
          'esac\n',
          encoding='utf-8',
      )
      fake_xcodebuild.chmod(fake_xcodebuild.stat().st_mode | stat.S_IXUSR)

      env = os.environ.copy()
      env['PATH'] = f'{fake_bin}:{env.get("PATH", "")}'
      env['SDKROOT'] = '/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk'

      script = (
          f'source "{scratch_env}"\n'
          'printf "SDKROOT_STATE=%s\\n" "${SDKROOT+set}"\n'
          'printf "SDK_PATH=%s\\n" "$(koan_mac_sdk_path)"\n'
          'printf "SDK_VERSION=%s\\n" "$(koan_mac_sdk_version)"\n'
      )
      proc = subprocess.run(
          ['bash', '-euo', 'pipefail', '-c', script],
          env=env,
          capture_output=True,
          text=True,
          check=False,
      )
      self.assertEqual(proc.returncode, 0, proc.stderr)
      lines = dict(
          line.split('=', 1)
          for line in proc.stdout.strip().splitlines()
          if '=' in line
      )
      self.assertEqual(lines.get('SDKROOT_STATE'), '')
      self.assertEqual(lines.get('SDK_PATH'), expected_path)
      self.assertEqual(lines.get('SDK_VERSION'), expected_version)
      self.assertEqual(
          log_file.read_text(encoding='utf-8').splitlines(),
          ['-sdk macosx -version Path', '-sdk macosx -version SDKVersion'],
      )

  def test_no_bare_xcrun_show_sdk_in_mac_ci_scripts(self):
    pattern = re.compile(r'\bxcrun\s+--show-sdk-')
    offenders = []
    for path in sorted(CI_DIR.glob('mac_*.sh')):
      for lineno, line in enumerate(
          path.read_text(encoding='utf-8').splitlines(), start=1
      ):
        code = line.split('#', 1)[0]
        if pattern.search(code):
          offenders.append(f'{path.name}:{lineno}: {line.strip()}')
    self.assertEqual(offenders, [], 'Bare xcrun --show-sdk- calls found')


if __name__ == '__main__':
  unittest.main()
