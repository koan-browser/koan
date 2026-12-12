#!/usr/bin/env python3
# Copyright 2026 The Koan Authors
# Use of this source code is governed by the MIT license that can be
# found in the LICENSE file.
"""flatpak/koan.sh puts the sandbox's environment back for a relaunch (#694).

Chromium's own relaunch reaches /app/bin/koan through zypak and the Flatpak
portal's Spawn, which in Flatpak 1.18 gives it the host environment that
`flatpak run` was started with: no /app/bin on PATH, so `exec cobalt` failed.
The test runs a copy of the script whose last line prints the environment in
place of starting cobalt, once with a host-like environment and once with
the sandbox's own.
"""

import os
import pathlib
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
LAUNCHER = ROOT / 'flatpak/koan.sh'
EXEC_LINE = 'exec cobalt "$@"'

# What `flatpak run` gave the launcher at a normal start (the 25.08 runtime,
# seen in a dev.koan.KoanTest sandbox on 2026-12-10).
SANDBOX_DATA_DIRS = ('/app/share:/usr/share:/usr/share/runtime/share:'
                     '/run/host/user-share:/run/host/share')
SANDBOX = {
    'PATH': '/app/bin:/usr/bin',
    'SHELL': '/bin/sh',
    'XDG_CONFIG_DIRS': '/app/etc/xdg:/etc/xdg',
    'XDG_DATA_DIRS': SANDBOX_DATA_DIRS,
    'XDG_RUNTIME_DIR': f'/run/user/{os.getuid()}',
    'XDG_CONFIG_HOME': '/home/u/.var/app/dev.koan.Koan/config',
    'FLATPAK_ID': 'dev.koan.Koan',
}

# What the portal's Spawn gave it on a relaunch: the host's values.
HOST = {
    'PATH': '/home/u/.local/bin:/usr/local/bin:/usr/bin',
    'SHELL': '/bin/zsh',
    'XDG_DATA_DIRS': '/home/u/.local/share/flatpak/exports/share:/usr/share/',
    'XDG_RUNTIME_DIR': '/run/user/elsewhere',
    'XDG_CONFIG_HOME': '/home/u/.var/app/dev.koan.Koan/config',
    'FLATPAK_ID': 'dev.koan.Koan',
    # Set by the runtime, and the same after a relaunch.
    'GST_PLUGIN_SYSTEM_PATH': '/app/lib/gstreamer-1.0',
    'LD_LIBRARY_PATH': '/nonexistent',
    'LD_PRELOAD': '/nonexistent/lib.so',
    'TMPDIR': '/tmp/host',
    'PYTHONPATH': '/nonexistent',
    'GDK_BACKEND': 'x11',
    'DBUS_STARTER_ADDRESS': 'unix:path=/tmp/dbus-x',
    'DBUS_STARTER_BUS_TYPE': 'session',
    'GIO_USE_VFS': 'local',
}

DROPPED = ['LD_LIBRARY_PATH', 'LD_PRELOAD', 'TMPDIR', 'PYTHONPATH',
           'GDK_BACKEND', 'DBUS_STARTER_ADDRESS', 'DBUS_STARTER_BUS_TYPE',
           'GIO_USE_VFS']


class FlatpakLauncherTest(unittest.TestCase):

  @classmethod
  def setUpClass(cls):
    cls.tmp = tempfile.mkdtemp()
    source = LAUNCHER.read_text()
    assert source.rstrip().endswith(EXEC_LINE), 'koan.sh no longer ends in ' + EXEC_LINE
    # `env` by its full path: the script resets PATH, and the test's PATH
    # has no /app/bin.
    env = shutil.which('env')
    cls.script = pathlib.Path(cls.tmp) / 'koan.sh'
    cls.script.write_text(source.replace(EXEC_LINE, f'exec {env}'))

  @classmethod
  def tearDownClass(cls):
    shutil.rmtree(cls.tmp)

  def run_launcher(self, environment):
    out = subprocess.run(['/bin/sh', str(self.script)], env=environment,
                         check=True, capture_output=True, text=True).stdout
    return dict(line.split('=', 1) for line in out.splitlines() if '=' in line)

  def test_relaunch_gets_the_sandbox_environment(self):
    # The script finds id(1) on the PATH it sets, as /usr/bin/id (in the
    # runtime, and on the test machine).
    got = self.run_launcher(dict(HOST))
    for name in ['PATH', 'SHELL', 'XDG_CONFIG_DIRS', 'XDG_DATA_DIRS',
                 'XDG_RUNTIME_DIR']:
      self.assertEqual(got.get(name), SANDBOX[name], name)
    for name in DROPPED:
      self.assertNotIn(name, got)
    # Flatpak sets these itself after the portal's values; they stay.
    self.assertEqual(got['XDG_CONFIG_HOME'], HOST['XDG_CONFIG_HOME'])
    self.assertEqual(got['FLATPAK_ID'], 'dev.koan.Koan')
    self.assertEqual(got['GST_PLUGIN_SYSTEM_PATH'], '/app/lib/gstreamer-1.0')

  def test_normal_start_is_left_alone(self):
    environment = dict(SANDBOX, PATH='/app/bin:/usr/bin:/custom/bin',
                       XDG_DATA_DIRS='/custom/share', GDK_BACKEND='wayland')
    got = self.run_launcher(environment)
    self.assertEqual(got['PATH'], '/app/bin:/usr/bin:/custom/bin')
    self.assertEqual(got['XDG_DATA_DIRS'], '/custom/share')
    self.assertEqual(got['GDK_BACKEND'], 'wayland')


if __name__ == '__main__':
  unittest.main()
