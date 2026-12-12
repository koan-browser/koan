#!/usr/bin/env bash
# Runs an end-to-end test against a real Koan build, off-screen.
#
#   scripts/e2e/run.sh <test> [url...]     e.g. scripts/e2e/run.sh shortcuts
#
# <test> is a name in scripts/e2e/ or a path to any .mjs script (e.g.
# scripts/perf/profile_ui.mjs). Without URLs it opens
# scripts/e2e/pages/<test>.html if that exists, else two example.com tabs.
# scripts/e2e/prefs/<test>.json, if it exists, seeds the fresh profile's
# Preferences ({profile} in it is the profile's directory), and
# scripts/e2e/local_state/<test>.json, if it exists, is the profile's Local
# State (as scripts/mac/suite.sh does). KOAN_FLAGS adds
# browser flags (e.g. --disable-features=...); features in an
# --enable-features or --disable-features there are added to the ones run.sh
# passes. Every test runs with KOAN_TEST_DISABLED_FEATURES off
# (koan_test_env.sh: the uBlock Origin start-up hold) unless it enables them.
#
# The test gets KOAN_CHROME_ARGS, Koan's command line without the URLs (one
# argument per line), to restart Koan with the same profile.
# scripts/e2e/<test>.flags, if it exists, adds browser flags too, one per
# line; {dump} in them is a directory for frame dumps
# (--ozone-dump-file={dump}), passed to the test as KOAN_DUMP_DIR,
# {profile} the profile's directory, passed as KOAN_PROFILE, and {root} the
# checkout (as scripts/mac/suite.sh expands them).
#
# Starts Koan (out/Koan, or KOAN_OUT=out/Release) on the headless Ozone
# platform with a fresh profile, UI DevTools and the DevTools protocol, runs
# scripts/e2e/<test>.mjs, and cleans up. Nothing appears on the desktop.
#
# PREFS=<json> seeds Default/Preferences instead (e.g.
# '{"koan":{"urlbar":{"behavior":"float"}}}', {profile} as above).
# SHOTS=<dir> lets the test save screenshots there (the window's off-screen
# frames go to $SHOTS/frames).
# KEEP_LOG=<file> keeps the browser's log there. KOAN_LOG (exported to the tests)
# is the log's path while the test runs.
set -euo pipefail

source "$(dirname "$0")/../koan_test_env.sh"
test_name=${1:?usage: run.sh <test> [url...]}
shift
urls=("$@")
if [[ ${#urls[@]} -eq 0 ]]; then
  page="$KOAN_ROOT/scripts/e2e/pages/$test_name.html"
  if [[ -f $page ]]; then
    urls=("file://$page")
  else
    urls=(https://example.com/ https://example.com/?two)
  fi
fi

if [[ ${KOAN_OUT:-} == /* ]]; then
  chrome="$KOAN_OUT/chrome"
else
  chrome="$KOAN_ROOT/chromium/src/${KOAN_OUT:-out/Koan}/chrome"
fi
# Pick two free ports when UI_PORT / CDP_PORT are unset; refuse to start if a
# caller-supplied port is already in use.
_ports=$(python3 -c '
import socket, sys
socks, ports = [], []
for name, raw in (("UI_PORT", sys.argv[1]), ("CDP_PORT", sys.argv[2])):
    port = int(raw) if raw else 0
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    try:
        s.bind(("127.0.0.1", port))
    except OSError as e:
        sys.stderr.write(f"run.sh: {name} ({port}) is already in use: {e}\n")
        sys.exit(1)
    socks.append(s)
    ports.append(s.getsockname()[1])
for s in socks:
    s.close()
print(ports[0], ports[1])
' "${UI_PORT:-}" "${CDP_PORT:-}") || exit 1
read -r UI_PORT CDP_PORT <<<"$_ports"
export UI_PORT CDP_PORT
prof=$(koan_new_profile)
# scripts/e2e/setup/<test>.mjs, if it exists, prepares what Koan must find
# when it starts, in the profile (KOAN_PROFILE).
if [[ -f $KOAN_ROOT/scripts/e2e/setup/$test_name.mjs ]]; then
  KOAN_PROFILE="$prof" node "$KOAN_ROOT/scripts/e2e/setup/$test_name.mjs"
fi
dump=()
if [[ -n ${SHOTS:-} ]]; then
  mkdir -p "$SHOTS/frames"
  dump=(--ozone-dump-file="$SHOTS/frames")
fi
export SHOTS=${SHOTS:-}
pid=
# Every step tolerates failure: with set -e, one failing command (e.g.
# killing a browser the test already closed) would end the cleanup early and
# turn a passing test into a failure.
cleanup() {
  if [[ -n $pid ]]; then
    kill "$pid" 2>/dev/null || true
    wait "$pid" 2>/dev/null || true
  fi
  if [[ -n ${KEEP_LOG:-} ]]; then cp "$prof.log" "$KEEP_LOG" || true; fi
  # A test may have restarted Koan on the same profile; let it finish
  # writing there before the profile goes.
  pkill -f -- "--user-data-dir=$prof" 2>/dev/null || true
  for _ in $(seq 1 20); do
    pgrep -f -- "--user-data-dir=$prof" >/dev/null || break
    sleep 0.5
  done
  # The test's result stands even if the profile can't be removed.
  koan_rm "$prof" "$prof.log" "$prof.dump" || echo "run.sh: couldn't remove $prof" >&2
}
trap cleanup EXIT
# Writes the profile's Preferences from JSON $1, with {profile} expanded (the
# quoted replacement is literal, whatever the path holds).
seed_prefs() {
  mkdir -p "$prof/Default"
  printf '%s' "${1//'{profile}'/"$prof"}" >"$prof/Default/Preferences"
}
prefs="$KOAN_ROOT/scripts/e2e/prefs/$test_name.json"
if [[ -f $prefs ]]; then seed_prefs "$(<"$prefs")"; fi
if [[ -n ${PREFS:-} ]]; then seed_prefs "$PREFS"; fi
# Local State prefs (e.g. the look, koan.look.style: theme.json's Zen look,
# without which the Space menu's Theme… is greyed out, #585).
local_state="$KOAN_ROOT/scripts/e2e/local_state/$test_name.json"
if [[ -f $local_state ]]; then cp "$local_state" "$prof/Local State"; fi

script="$KOAN_ROOT/scripts/e2e/$test_name.mjs"
[[ $test_name == *.mjs ]] && script=$test_name
# A second --enable-features would replace the first, so merge them; the
# same for --disable-features, which starts with the features no test gets
# unless it enables them (KOAN_TEST_DISABLED_FEATURES, koan_test_env.sh).
features=ui-debug-tools-enable-synthetic-events
disabled=$KOAN_TEST_DISABLED_FEATURES
extra=()
file_flags=()
if [[ -f $KOAN_ROOT/scripts/e2e/$test_name.flags ]]; then
  export KOAN_DUMP_DIR="$prof.dump"
  mkdir -p "$KOAN_DUMP_DIR"
  while IFS= read -r flag; do
    [[ -z $flag || $flag == \#* ]] && continue
    flag="${flag//\{dump\}/"$KOAN_DUMP_DIR"}"
    flag="${flag//\{root\}/"$KOAN_ROOT"}"
    file_flags+=("${flag//\{profile\}/"$prof"}")
  done <"$KOAN_ROOT/scripts/e2e/$test_name.flags"
fi
for flag in ${KOAN_FLAGS:-} "${file_flags[@]}"; do
  case $flag in
    --enable-features=*) features+=",${flag#--enable-features=}" ;;
    --disable-features=*) disabled+=",${flag#--disable-features=}" ;;
    *) extra+=("$flag") ;;
  esac
done
# A feature the test enables is not disabled (e.g. KoanUBlockStartupHold in
# ublock_startup_hold.flags).
kept=()
IFS=, read -r -a names <<<"$disabled"
for name in "${names[@]}"; do
  [[ -n $name && ",$features," != *",$name,"* ]] && kept+=("$name")
done
disabled=$(IFS=,; echo "${kept[*]}")
disable=()
if [[ -n $disabled ]]; then disable=(--disable-features="$disabled"); fi
args=("$chrome" "${KOAN_HEADLESS_UI_FLAGS[@]}" --user-data-dir="$prof"
  --enable-ui-devtools="$UI_PORT" --remote-debugging-port="$CDP_PORT"
  --enable-features="$features" "${disable[@]}" "${extra[@]}" "${dump[@]}")
KOAN_CHROME_ARGS=$(printf '%s\n' "${args[@]}")
export KOAN_CHROME_ARGS
export KOAN_LOG="$prof.log" KOAN_PROFILE="$prof"
"${args[@]}" "${urls[@]}" >"$prof.log" 2>&1 &
pid=$!
export KOAN_PID="$pid"
for _ in $(seq 1 60); do
  curl -sf "http://127.0.0.1:$CDP_PORT/json/version" >/dev/null && break
  kill -0 "$pid" 2>/dev/null || break
  sleep 0.5
done
sleep 3
status=0
node "$script" || status=$?
if [[ $status -ne 0 ]]; then
  echo "--- last lines of Koan's log ($prof.log)"
  tail -n 30 "$prof.log"
fi
exit "$status"
