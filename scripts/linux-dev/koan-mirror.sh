#!/usr/bin/env bash
# koan-mirror.sh [--once]
# Runs in the koan-dev container as the desktop user (koan-dev.sh run starts
# it). Keeps /config/shell-out, which the desktop user owns, a copy of
# /koan/shell/out, which on the Mac's mount belongs to the Mac's uid: Koan
# serves its shell (--koan-shell-source) only from a folder owned by the user
# running it or by root, and writable by nobody else. Copies once, then every
# second unless --once: newer files are copied, files the build no longer
# makes are dropped.
set -u
from=/koan/shell/out
to=/config/shell-out
umask 022

sync_once() {
  # Mid-build, or not built yet: keep the last good copy.
  [[ -f $from/webui_browser.js ]] || return 0
  mkdir -p "$to" && chmod 755 "$to"
  cp -rTu "$from" "$to"
  (cd "$to" && find . -type f -print0) | while IFS= read -r -d '' f; do
    [[ -e $from/$f ]] || rm -f "$to/$f"
  done
}

sync_once
[[ ${1:-} == --once ]] && exit 0
while sleep 1; do
  sync_once
done
