#!/usr/bin/env bash
# remote_debugging_default_profile.sh [path to chrome]
# Linux behaviour test for
# patches/chrome/browser/devtools/remote_debugging_server.cc.patch: Koan
# refuses --remote-debugging-port and --remote-debugging-pipe on its default
# user data directory and still serves them on any other one (#833). The Mac
# twin is scripts/mac/remote_debugging.sh.
#
#   scripts/e2e/remote_debugging_default_profile.sh            # out/Koan
#   scripts/e2e/remote_debugging_default_profile.sh <unpacked bundle>/files/koan/chrome
#
# Every run gets a throw-away HOME and XDG_CONFIG_HOME (and no
# CHROME_CONFIG_HOME), so the default directory it starts on is
# <tmp>/config/koan, never the real ~/.config/koan or the Flatpak's
# ~/.var/app/dev.koan.Koan/config/koan. The script checks afterwards that the
# throw-away default directory is the one that was used. Koan runs off-screen
# on the headless Ozone platform.
#
#   A  --user-data-dir=<other dir> --remote-debugging-port=0: served
#      (DevToolsActivePort written, /json/version answers).
#   B  no --user-data-dir, --remote-debugging-port=0: refused with the stderr
#      line, no DevToolsActivePort.
#   C  no --user-data-dir, --remote-debugging-pipe (fds 3 and 4 open): refused.
#   D  --user-data-dir=<default dir spelled with a trailing slash and "..">:
#      refused (Chromium makes the path absolute and resolves it first).
#   E  CHROME_CONFIG_HOME=<dir>, no --user-data-dir: <dir>/koan is the
#      default then, and it is refused.
#
# Exit 0 if every leg passed. One PASS/FAIL line per leg.
set -u

root="$(cd "$(dirname "$0")/../.." && pwd)"
chrome="${1:-$root/chromium/src/out/Koan/chrome}"
[[ -x $chrome ]] || { echo "no Koan binary at $chrome" >&2; exit 2; }
work="$(mktemp -d "${TMPDIR:-/tmp}/koan-rd.XXXXXX")"
refusal='requires a non-default data directory'
flags=(--ozone-platform=headless --in-process-gpu --disable-gpu --no-first-run
  --no-default-browser-check --disable-component-update --password-store=basic
  about:blank)
real_state="$HOME/.config/koan/Local State"
mtime() { stat -c %Y "$1" 2>/dev/null || echo none; }
real_before="$(mtime "$real_state")"
status=0
pid=""

stop_koan() {
  if [[ -n $pid ]] && kill -0 "$pid" 2>/dev/null; then
    kill -TERM "$pid" 2>/dev/null
    for _ in $(seq 1 40); do kill -0 "$pid" 2>/dev/null || break; sleep 0.25; done
    kill -KILL "$pid" 2>/dev/null
  fi
  [[ -n $pid ]] && wait "$pid" 2>/dev/null
  pid=""
}
trap stop_koan EXIT

report() {  # PASS|FAIL <name> [detail]
  echo "$1  $2${3:+: $3}"
  [[ $1 == FAIL ]] && status=1
}

# start <leg> <fd mode: pipe|none> [env assignments...] -- <args...>
# Starts Koan in the background with a throw-away HOME and XDG_CONFIG_HOME
# under $work/<leg>; its stderr goes to $work/<leg>.err.
start() {
  local leg=$1 fdmode=$2; shift 2
  local envs=()
  while [[ $# -gt 0 && $1 != -- ]]; do envs+=("$1"); shift; done
  shift
  local home="$work/$leg/home"
  mkdir -p "$home" "$work/$leg/config" "$work/$leg/cache"
  local cmd=(env -u CHROME_CONFIG_HOME -u CHROME_USER_DATA_DIR HOME="$home"
    XDG_CONFIG_HOME="$work/$leg/config" XDG_CACHE_HOME="$work/$leg/cache"
    ${envs[@]+"${envs[@]}"} "$chrome" "${flags[@]}" "$@")
  if [[ $fdmode == pipe ]]; then
    # --remote-debugging-pipe needs fds 3 and 4 open (chrome_main_delegate.cc),
    # or the browser exits at once: give it open, unused ones.
    "${cmd[@]}" >"$work/$leg.out" 2>"$work/$leg.err" 3</dev/null 4>/dev/null &
  else
    "${cmd[@]}" >"$work/$leg.out" 2>"$work/$leg.err" &
  fi
  pid=$!
}

# expect_refused <leg> <name> <default dir that must have been used>
expect_refused() {
  local leg=$1 name=$2 dir=$3 seen=""
  for _ in $(seq 1 120); do
    if grep -q "$refusal" "$work/$leg.err"; then seen=1; break; fi
    [[ -e $dir/DevToolsActivePort ]] && break
    kill -0 "$pid" 2>/dev/null || break
    sleep 0.25
  done
  sleep 1  # a server, had one started, would have written its port by now
  stop_koan
  if [[ ! -d $dir ]]; then
    report FAIL "$name" "Koan did not use $dir"
  elif [[ -z $seen ]]; then
    report FAIL "$name" "no refusal line on stderr ($work/$leg.err)"
  elif [[ -e $dir/DevToolsActivePort ]] || grep -q 'DevTools listening' "$work/$leg.err"; then
    report FAIL "$name" "a DevTools server started anyway"
  else
    report PASS "$name"
  fi
}

# A: another directory is served.
other="$work/a/profile"
start a none -- --user-data-dir="$other" --remote-debugging-port=0
port=""
for _ in $(seq 1 120); do
  [[ -s $other/DevToolsActivePort ]] && { port="$(head -n1 "$other/DevToolsActivePort")"; break; }
  kill -0 "$pid" 2>/dev/null || break
  sleep 0.25
done
if [[ -z $port ]]; then
  report FAIL "A another --user-data-dir serves --remote-debugging-port" "no DevToolsActivePort ($work/a.err)"
elif curl -sf --max-time 5 "http://127.0.0.1:$port/json/version" | grep -q '"Browser"'; then
  report PASS "A another --user-data-dir serves --remote-debugging-port" "port $port"
else
  report FAIL "A another --user-data-dir serves --remote-debugging-port" "/json/version did not answer on $port"
fi
stop_koan

# B, C: the default directory refuses both switches.
start b none -- --remote-debugging-port=0
expect_refused b "B default dir refuses --remote-debugging-port" "$work/b/config/koan"
start c pipe -- --remote-debugging-pipe
expect_refused c "C default dir refuses --remote-debugging-pipe" "$work/c/config/koan"

# D: the default directory spelled differently is still the default.
mkdir -p "$work/d/config/koan"
start d none -- --user-data-dir="$work/d/config/../config/koan/" --remote-debugging-port=0
expect_refused d "D default dir spelled with .. and / refuses the port" "$work/d/config/koan"

# E: CHROME_CONFIG_HOME moves the default directory, which is refused there.
start e none CHROME_CONFIG_HOME="$work/e/chrome-config" -- --remote-debugging-port=0
expect_refused e "E default dir under CHROME_CONFIG_HOME refuses the port" "$work/e/chrome-config/koan"

if [[ $(mtime "$real_state") != "$real_before" ]]; then
  report FAIL "The real ~/.config/koan was left alone" "its Local State changed during the run"
fi
echo "logs: $work"
exit "$status"
