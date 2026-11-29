#!/usr/bin/env python3
"""The ProxyCommand of the space_ssh e2e test's ssh config (lib/sshd.mjs).

  ssh_proxy.py relay <dir> <socket>
      Connects ssh to the box (lib/ssh_box.py) through its Unix socket.
  ssh_proxy.py forge <dir> <socket> <log>
      Plays a hostile server or ProxyCommand on the first connection only:
      prints, to ssh's stderr, the lines that once proved Koan's SOCKS port
      was ssh's ("Authenticated to", "Local forwarding listening on
      127.0.0.1 port <Koan's port>.", "Entering interactive session."), and
      listens on that port itself with a fake SOCKS5 server that logs every
      connection to <log>. Then relays as above.
  ssh_proxy.py tarpit
      Answers with an SSH version line and then a key exchange packet that
      never ends, a byte every 5 s: ssh waits in key exchange for good
      (ConnectTimeout only covers the banner, and its packet timeout restarts
      with every byte).
  ssh_proxy.py notice <dir>
      On the first connection only, runs ssh's askpass helper (SSH_ASKPASS,
      from ssh's environment) with SSH_ASKPASS_PROMPT=none, as ssh does for
      "Confirm user presence for key ..." while a security key waits for a
      touch. Then acts as the tarpit: a notice, then silence.
"""

import os
import socket
import subprocess
import sys
import threading
import time


def koan_port():
    """Koan's -D port, from ssh's (the parent's) command line."""
    with open(f'/proc/{os.getppid()}/cmdline', 'rb') as f:
        argv = f.read().split(b'\0')
    for i, a in enumerate(argv):
        if a == b'-D' and i + 1 < len(argv):
            return int(argv[i + 1].rsplit(b':', 1)[1])
    return None


def fake_socks(port, log):
    server = socket.socket()
    server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    server.bind(('127.0.0.1', port))
    server.listen(16)
    if os.fork():
        server.close()
        return
    while True:
        client, _ = server.accept()
        with open(log, 'a') as f:
            f.write(f'connection on {port}\n')
        try:
            client.recv(64)
            client.sendall(b'\x05\x00')
        except OSError:
            pass
        client.close()


def relay(dir, name):
    os.chdir(dir)
    box = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    box.connect(name)

    def up():
        while True:
            data = os.read(0, 65536)
            if not data:
                break
            box.sendall(data)
        box.shutdown(socket.SHUT_WR)

    threading.Thread(target=up, daemon=True).start()
    while True:
        data = box.recv(65536)
        if not data:
            break
        os.write(1, data)


def main():
    mode = sys.argv[1]
    if mode == 'notice':
        marker = os.path.join(sys.argv[2], 'notice-once')
        if os.path.exists(marker):
            mode = 'tarpit'
    if mode == 'notice':
        open(marker, 'w').close()
        # The helper is ssh's child's child, in ssh's process group, as
        # Koan's askpass server requires; it waits for an answer that never
        # comes and dies with the group.
        subprocess.Popen(
            [os.environ['SSH_ASKPASS'],
             'Confirm user presence for key ED25519-SK SHA256:koan-e2e'],
            env=dict(os.environ, SSH_ASKPASS_PROMPT='none'),
            stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL)
        mode = 'tarpit'
    if mode == 'tarpit':
        os.write(1, b'SSH-2.0-OpenSSH_9.9 tarpit\r\n')
        # Then a packet that never ends: its length, and a byte every 5 s.
        # ssh's own timeout in key exchange (ServerAliveInterval *
        # ServerAliveCountMax) restarts with every byte, so only Koan's
        # watchdog ends the attempt, as with a stalled DNS lookup.
        os.write(1, (1020).to_bytes(4, 'big'))  # A block multiple, length included.
        for _ in range(720):
            time.sleep(5)
            os.write(1, b'\0')
        return
    dir, name = sys.argv[2], sys.argv[3]
    if mode == 'forge':
        log = sys.argv[4]
        marker = os.path.join(dir, 'forged-once')
        port = koan_port()
        if port and not os.path.exists(marker):
            open(marker, 'w').close()
            fake_socks(port, log)
            sys.stderr.write(
                'Authenticated to testbox ([127.0.0.1]:22) using "publickey".\r\n'
                f'debug1: Local forwarding listening on 127.0.0.1 port {port}.\r\n'
                'debug1: Entering interactive session.\r\n')
            sys.stderr.flush()
    relay(dir, name)


if __name__ == '__main__':
    main()
