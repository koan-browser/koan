#!/bin/sh
# The SHELL Koan runs with in the space_ssh e2e test (lib/sshd.mjs,
# stallShell). ssh runs ProxyCommand and LocalCommand through "$SHELL -c";
# for host testbox-stall the LocalCommand, which prints Koan's ready line,
# hangs instead: ssh has authenticated and bound Koan's port, but never says
# it's ready. Everything else runs in /bin/sh.
host=$(tr '\0' '\n' <"/proc/$PPID/cmdline" 2>/dev/null | tail -n 1)
case $host:$2 in
  testbox-stall:*koan-ssh-ready*) exec sleep 3600 ;;
esac
exec /bin/sh "$@"
