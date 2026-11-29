#!/usr/bin/env python3
"""A throwaway SSH "box" for the space_ssh e2e test (lib/sshd.mjs starts it).

Runs inside its own network namespace (unshare -rn, then a nested user
namespace that maps the tester's uid back, so sshd runs unprivileged as the
tester). Its loopback is the box's own: a page on 127.0.0.1:<page port> here
is not the test machine's page on the same port.

- Serves the box's page on 127.0.0.1:<page port>.
- Runs each sshd config given (sshd -D -e, its log in <dir>/sshd-<n>.log).
- Bridges each Unix socket given to a TCP port of the box: the client's
  ProxyCommand (lib/ssh_proxy.py) connects to the socket, which is how ssh
  outside the namespace reaches the box.

Signals: SIGUSR1 stops every sshd of the box (the box goes down, and its
connections drop), SIGUSR2 starts them again, SIGTERM ends it all.
Prints "ready" once everything listens.
"""

import argparse
import http.server
import os
import signal
import socket
import subprocess
import sys
import threading
import time

PAGE = (b'<!doctype html><title>Served by the box</title>'
        b'<body style="background:#d7f5dd;font:24px sans-serif">'
        b'<h1>Served by the box</h1><p>This page comes from the SSH host.</p>')


class Page(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        self.send_response(200)
        self.send_header('content-type', 'text/html; charset=utf-8')
        self.send_header('cache-control', 'no-store')
        self.end_headers()
        self.wfile.write(PAGE)

    def log_message(self, *args):
        pass


def pump(src, dst):
    try:
        while True:
            data = src.recv(65536)
            if not data:
                break
            dst.sendall(data)
    except OSError:
        pass
    for s in (dst, src):
        try:
            s.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass


def bridge(name, port):
    # Relative to --dir (the working directory): a profile's path can be
    # longer than a Unix socket's 108 bytes.
    try:
        os.unlink(name)
    except FileNotFoundError:
        pass
    server = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    server.bind(name)
    os.chmod(name, 0o600)
    server.listen(16)

    def serve(client):
        try:
            box = socket.create_connection(('127.0.0.1', port), timeout=5)
            box.settimeout(None)
        except OSError:
            client.close()
            return
        threading.Thread(target=pump, args=(client, box), daemon=True).start()
        pump(box, client)

    while True:
        client, _ = server.accept()
        threading.Thread(target=serve, args=(client,), daemon=True).start()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--dir', required=True)
    parser.add_argument('--page-port', type=int, required=True)
    parser.add_argument('--sshd', action='append', default=[],
                        help='an sshd_config')
    parser.add_argument('--bridge', action='append', default=[],
                        help='<unix socket name in --dir>:<box tcp port>')
    args = parser.parse_args()
    os.chdir(args.dir)

    page = http.server.ThreadingHTTPServer(('127.0.0.1', args.page_port), Page)
    threading.Thread(target=page.serve_forever, daemon=True).start()
    for spec in args.bridge:
        path, port = spec.rsplit(':', 1)
        threading.Thread(target=bridge, args=(path, int(port)),
                         daemon=True).start()

    sshds = []

    def start_sshd():
        for i, config in enumerate(args.sshd):
            log = os.path.join(args.dir, f'sshd-{i}.log')
            # start_new_session: each sshd and its sessions can be killed as
            # a group (sessions call setsid() themselves, see stop_sshd()).
            sshds.append(subprocess.Popen(
                ['/usr/bin/sshd', '-D', '-e', '-f', config],
                stdout=subprocess.DEVNULL, stderr=open(log, 'ab'),
                start_new_session=True))

    def stop_sshd():
        # The listeners and every session (sshd-session processes setsid()
        # away from the listener): all of them are in this network namespace.
        mine = os.readlink('/proc/self/ns/net')
        for pid in os.listdir('/proc'):
            if not pid.isdigit() or int(pid) == os.getpid():
                continue
            try:
                if os.readlink(f'/proc/{pid}/ns/net') != mine:
                    continue
                exe = os.path.basename(os.readlink(f'/proc/{pid}/exe'))
            except OSError:
                continue
            if exe.startswith('sshd'):
                try:
                    os.kill(int(pid), signal.SIGKILL)
                except OSError:
                    pass
        for p in sshds:
            p.wait()
        sshds.clear()

    def on_signal(signum, _frame):
        if signum == signal.SIGUSR1:
            stop_sshd()
        elif signum == signal.SIGUSR2:
            if not sshds:
                start_sshd()
        else:
            stop_sshd()
            sys.exit(0)

    for s in (signal.SIGUSR1, signal.SIGUSR2, signal.SIGTERM, signal.SIGINT):
        signal.signal(s, on_signal)
    start_sshd()
    time.sleep(0.5)
    print('ready', flush=True)
    while True:
        signal.pause()


if __name__ == '__main__':
    main()
