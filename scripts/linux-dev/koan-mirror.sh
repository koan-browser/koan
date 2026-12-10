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
from="${KOAN_MIRROR_FROM:-/koan/shell/out}"
to="${KOAN_MIRROR_TO:-/config/shell-out}"
umask 022

sync_once() {
  # Mid-build, or not built yet: keep the last good copy.
  [[ -f $from/webui_browser.js ]] || return 0
  mkdir -p "$to" && chmod 755 "$to"

  # Copy changed files atomically via a per-file temp name + rename so a shell
  # reload never reads a half-written file, and enforce 0755/0644 modes.
  (cd "$from" && find . -type f -print0) | while IFS= read -r -d '' f; do
    local src="$from/$f" dst="$to/$f" dir tmp
    if [[ -f $dst && ! -L $dst ]] && cmp -s -- "$src" "$dst" 2>/dev/null; then
      chmod 644 -- "$dst" 2>/dev/null || true
      continue
    fi
    dir="$(dirname -- "$dst")"
    mkdir -p -- "$dir" && chmod 755 -- "$dir"
    tmp="$dst.$$.tmp"
    if cp -- "$src" "$tmp" 2>/dev/null; then
      chmod 644 -- "$tmp"
      mv -f -- "$tmp" "$dst"
    else
      rm -f -- "$tmp"
    fi
  done

  # Drop stale files (and any leftover temp files) and empty directories.
  (cd "$to" && find . \( -type f -o -type l \) -print0) | while IFS= read -r -d '' f; do
    [[ -f $from/$f ]] || rm -f -- "$to/$f"
  done
  find "$to" -mindepth 1 -type d -empty -delete
}

sync_once
[[ ${1:-} == --once ]] && exit 0
while sleep 1; do
  sync_once
done
