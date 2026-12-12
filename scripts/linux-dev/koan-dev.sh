#!/usr/bin/env bash
# Build and run Koan for Linux in a container on a Mac (Apple Silicon).
#
#   scripts/linux-dev/koan-dev.sh up      create the Colima VM, image, volumes and container
#   scripts/linux-dev/koan-dev.sh fetch   fetch Chromium at CHROMIUM_VERSION (first time: ~30 GB)
#   scripts/linux-dev/koan-dev.sh build   build Koan (out/Koan, a component build)
#   scripts/linux-dev/koan-dev.sh run     (re)start Koan on the desktop with the shell
#                                         served from (a copy of) shell/out
#   scripts/linux-dev/koan-dev.sh sh      a root shell in the container
#
# The desktop: a real XFCE session streamed with Selkies (WebRTC), at
# http://localhost:3000. Koan has a launcher on it; `run` restarts Koan there.
#
# Why a container: Chromium's Linux toolchain is x86-64 only, so the build runs
# in an x86-64 container under Rosetta, in its own Colima profile ("koan") so
# other Docker work is untouched. The Chromium checkout, depot_tools and build
# state live on Docker volumes, so recreating the container keeps the build
# cache (the shared Mac folder is too slow to build from); the repo itself is
# mounted at /koan.
#
# The shell loop: run `pnpm dev` in shell/ on the Mac, edit shell/src, then
# reload the shell (Ctrl+R in its DevTools) or `run` again (it restarts
# Koan). Only C++ or patch changes need `build`.
#
# Koan serves the shell only from a folder owned by the user running it (or
# root) and writable by nobody else (--koan-shell-source). On the mount,
# shell/out belongs to the Mac's uid, not the desktop user's, so `run` keeps a
# copy in /config/shell-out up to date once a second (koan-mirror.sh): a
# reload picks up a rebuild within a second.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
PROFILE=koan
CTX="colima-$PROFILE"
NAME=koan-dev
IMAGE=koan-dev
# The desktop's user (webtop's "abc") and display.
DESKTOP_USER=abc
DESKTOP_DISPLAY=:1
docker_() { docker --context "$CTX" "$@"; }
in_box() { docker_ exec -i "$NAME" bash -lc "$*"; }
# Runs a command as the desktop user with the XFCE session's environment
# (display, X authority, D-Bus), taken from the running session.
as_desktop() {
  docker_ exec -i -u "$DESKTOP_USER" -e HOME=/config "$NAME" bash -lc "
    export DISPLAY=$DESKTOP_DISPLAY
    eval \"\$(tr '\\0' '\\n' < /proc/\$(pgrep -xo xfce4-session)/environ |
      grep -E '^(XAUTHORITY|DBUS_SESSION_BUS_ADDRESS|DBUS_SYSTEM_BUS_ADDRESS|XDG_RUNTIME_DIR)=' |
      sed 's/^/export /')\"
    $*"
}

# DevTools protocol on localhost:9222 inspects the shell (chrome://webui-browser)
# from the Mac; the profile is a throwaway dev one.
KOAN_CMD="/koan/chromium/src/out/Koan/chrome --no-sandbox \
--user-data-dir=/config/koan-profile --no-first-run \
--remote-debugging-port=9222 \
--koan-shell-source=/config/shell-out"

up() {
  if ! colima list 2>/dev/null | grep -q "^$PROFILE .*Running"; then
    # colima start switches the default Docker context; switch it back.
    local previous
    previous="$(docker context show)"
    colima start "$PROFILE" --vm-type vz --vz-rosetta --arch aarch64 \
      --cpu 12 --memory 36 --disk 220 --mount-type virtiofs \
      --mount "$ROOT:w"
    docker context use "$previous" >/dev/null
  fi
  docker_ build --platform linux/amd64 -t "$IMAGE" "$ROOT/scripts/linux-dev"
  for v in koan-chromium koan-depot-tools koan-cache koan-desktop; do
    docker_ volume create "$v" >/dev/null
  done
  if ! docker_ ps --format '{{.Names}}' | grep -qx "$NAME"; then
    docker_ rm -f "$NAME" >/dev/null 2>&1 || true
    # Host networking: Colima forwards the VM's ports (Selkies on 3000) to the
    # Mac's localhost. SYS_NICE: Chromium raises and lowers its processes'
    # priority, and a DCHECK build crashes if it may not.
    docker_ run -d --name "$NAME" --platform linux/amd64 --network host \
      --shm-size=4g --cap-add=SYS_NICE \
      -e PUID=1000 -e PGID=1000 -e TZ=Etc/UTC \
      -v "$ROOT:/koan" -v koan-chromium:/koan/chromium \
      -v koan-depot-tools:/koan/depot_tools -v koan-cache:/koan/.cache \
      -v koan-desktop:/config \
      "$IMAGE" >/dev/null
  fi
  # bootstrap.sh would delete and re-clone depot_tools, which a volume can't be.
  in_box '[[ -d /koan/depot_tools/.git ]] || git clone -q https://chromium.googlesource.com/chromium/tools/depot_tools.git /koan/depot_tools'
  echo "container $NAME is up; desktop at http://localhost:3000"
}

# A Koan icon on the XFCE desktop that starts the dev build with the shell
# served from shell/out.
launcher() {
  as_desktop "mkdir -p /config/Desktop && cat > /config/Desktop/koan.desktop <<EOF
[Desktop Entry]
Type=Application
Name=Koan (dev)
Comment=Koan with the shell from shell/out (copied to /config/shell-out)
Exec=$KOAN_CMD
Icon=/koan/branding/out/logo_128.png
Terminal=false
EOF
chmod +x /config/Desktop/koan.desktop"
}

# XFCE's compositor gives windows transparency: Koan's popups (the URL bar's
# suggestions) have transparent margins and shadows, grey without it.
desktop_settings() {
  as_desktop 'xfconf-query -c xfwm4 -p /general/use_compositing -s true'
}

run() {
  # Chromium's sandbox needs a setuid helper or user namespaces, which this
  # container doesn't give; --no-sandbox here only, never in a shipped build.
  # Exact name for chrome; bracket pattern for koan-mirror.sh so pkill -f
  # matches the script's command line (env execs bash, so comm is "bash")
  # without matching this command itself.
  in_box 'pkill -x chrome || true; pkill -f "/koan/scripts/linux-dev/[k]oan-mirror\.sh" || true'
  desktop_settings
  launcher
  # Finish the initial copy before Koan starts so it never sees a missing folder.
  as_desktop '/koan/scripts/linux-dev/koan-mirror.sh --once'
  as_desktop 'nohup /koan/scripts/linux-dev/koan-mirror.sh >/tmp/koan-mirror.log 2>&1 </dev/null &'
  as_desktop "nohup $KOAN_CMD $* >/tmp/koan.log 2>&1 </dev/null &"
  echo "Koan started on the desktop (http://localhost:3000); log: /tmp/koan.log in the container"
}

case "${1:-}" in
  up) up ;;
  fetch) in_box 'cd /koan && scripts/bootstrap.sh' ;;
  # On Linux build.sh doesn't apply the patches and branding (the Mac path does).
  build) in_box 'cd /koan && scripts/apply_patches.sh apply && scripts/apply_branding.sh && scripts/build.sh --fast chrome' ;;
  run) shift; run "$@" ;;
  sh) docker_ exec -it "$NAME" bash ;;
  *) sed -n '2,30p' "$0" | sed 's/^# \{0,1\}//'; exit 1 ;;
esac
