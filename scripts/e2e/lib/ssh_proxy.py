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
      Answers with an SSH version line and then nothing: ssh waits in key
      exchange for good (ConnectTimeout only covers the banner).
"""

import os
import socket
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
    if mode == 'tarpit':
        os.write(1, b'SSH-2.0-OpenSSH_9.9 tarpit\r\n')
        time.sleep(3600)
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
