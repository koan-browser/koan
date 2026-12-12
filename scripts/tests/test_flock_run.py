#!/usr/bin/env python3
# Copyright 2026 The Koan Authors
# Use of this source code is governed by the MIT license that can be
# found in the LICENSE file.
"""Tests for scripts/mac/tools/flock_run.py, the lock helper the Mac video
flows hold (scripts/mac/video/run_flows.sh)."""

import fcntl
import os
import pathlib
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
FLOCK_RUN = ROOT / 'scripts' / 'mac' / 'tools' / 'flock_run.py'


class FlockRunTest(unittest.TestCase):

  def setUp(self):
    self.tmp = tempfile.TemporaryDirectory()
    self.addCleanup(self.tmp.cleanup)
    self.lock = os.path.join(self.tmp.name, 'sub', 'e2e.lock')

  def run_locked(self, *cmd, **env):
    full = dict(os.environ, **env)
    return subprocess.run([sys.executable, '-I', str(FLOCK_RUN), self.lock,
                           '--', *cmd], capture_output=True, text=True,
                          env=full, check=False, timeout=60)

  def test_command_holds_the_lock(self):
    # The child sees the lock taken (by its own fd 9) from another open file.
    probe = ('import fcntl,os,sys\n'
             'fd = os.open(sys.argv[1], os.O_RDWR)\n'
             'try:\n'
             '  fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)\n'
             '  print("free")\n'
             'except BlockingIOError:\n'
             '  print("held")\n'
             'os.fstat(9)\n')
    r = self.run_locked(sys.executable, '-I', '-c', probe, self.lock)
    self.assertEqual(r.returncode, 0, r.stderr)
    self.assertEqual(r.stdout.strip(), 'held')

  def test_busy_lock_without_waiting(self):
    os.makedirs(os.path.dirname(self.lock))
    with open(self.lock, 'w') as f:
      fcntl.flock(f, fcntl.LOCK_EX)
      r = self.run_locked('true', KOAN_LOCK_WAIT='0')
    self.assertEqual(r.returncode, 75)
    self.assertIn('held by another', r.stderr)

  def test_usage(self):
    r = subprocess.run([sys.executable, '-I', str(FLOCK_RUN), self.lock],
                       capture_output=True, text=True, check=False)
    self.assertEqual(r.returncode, 2)


if __name__ == '__main__':
  unittest.main()
