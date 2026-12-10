#!/usr/bin/env bash
# shell_source_guard.sh <shell out folder> [path to chrome]
# Linux behaviour test for the --koan-shell-source guards (#844,
# src/browser/koan_shell_source.cc): a folder is served only if it is the
# user's own, not writable by others, and holds a shell build; anything else
# is refused with an error line and the built-in shell is served. The badge
# itself is checked by eye (see the PR's test plan): Koan runs off-screen here.
#
#   (cd shell && pnpm build)
#   scripts/e2e/shell_source_guard.sh "$PWD/shell/out"                  # out/Koan
#   scripts/e2e/shell_source_guard.sh "$PWD/shell/out" <unpacked>/files/koan/chrome
#
# The folder is copied into a throw-away directory, with a marker added to
# webui_browser.js; each leg reads the marker from the shell page over CDP.
# Every run gets a throw-away HOME and --user-data-dir.
#
#   A  a copy owned by you, mode 755: served (marker set, no refusal).
#   B  the same copy, mode 757: refused, "writable by other users".
#   C  a folder that does not exist: refused, "does not exist".
#   D  an empty folder (no webui_browser.js): refused, "has no webui_browser.js".
#   E  a relative path: refused, "needs an absolute folder path".
#   F  a world-writable file in a good folder: refused, served from the binary.
#   G  as root of a user namespace (unshare -r) with the good copy: served.
#      Skipped without unprivileged user namespaces.
#   H  a group-writable copy (775): refused, "writable by its group".
#   I  a refusal is not sticky: one Koan serves a copy, the copy is removed
#      and the shell reloaded (refused, "does not exist", built-in shell),
#      then the copy is put back and the shell reloaded again (served).
#   J  a copy owned by root, mode 755/644: served. Needs `sudo -n`; skipped
#      without it (a root-owned folder can't be made otherwise).
#
# Exit 0 if every leg passed. One PASS/FAIL/SKIP line per leg.
set -u

root="$(cd "$(dirname "$0")/../.." && pwd)"
src="${1:-}"
chrome="${2:-$root/chromium/src/out/Koan/chrome}"
[[ -n $src && -f $src/webui_browser.js ]] || { echo "usage: $0 <shell out folder> [chrome]" >&2; exit 2; }
[[ -x $chrome ]] || { echo "no Koan binary at $chrome" >&2; exit 2; }
work="$(mktemp -d "${TMPDIR:-/tmp}/koan-ssg.XXXXXX")"
chmod 755 "$work"
status=0
pid=""
rooted=""

stop_koan() {
  if [[ -n $pid ]] && kill -0 "$pid" 2>/dev/null; then
    kill -TERM "$pid" 2>/dev/null
    for _ in $(seq 1 40); do kill -0 "$pid" 2>/dev/null || break; sleep 0.25; done
    kill -KILL "$pid" 2>/dev/null
  fi
  [[ -n $pid ]] && wait "$pid" 2>/dev/null
  pid=""
}
cleanup() {
  stop_koan
  if [[ -n $rooted && -e $rooted ]]; then
    sudo -n rm -rf "$rooted" 2>/dev/null || true
  fi
  chmod -R u+rwX "$work" 2>/dev/null || true
  rm -rf "$work"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

report() {  # PASS|FAIL|SKIP <name> [detail]
  echo "$1  $2${3:+: $3}"
  [[ $1 == FAIL ]] && status=1
}

good="$work/good"
cp -r "$src" "$good"
chmod -R go-w "$good"
echo 'globalThis.koanShellSourceMarker = "from-folder";' >> "$good/webui_browser.js"

# marker <port> [reload]: prints the shell page's marker ("from-folder" or
# "none"), after reloading the shell page first if asked.
marker() {
  node --input-type=module - "$1" "${2:-}" <<'EOF'
const port = process.argv[2];
const reload = process.argv[3] === 'reload';
for (let i = 0; i < 60; i++) {
  try {
    const list = await (await fetch(`http://127.0.0.1:${port}/json/list`)).json();
    const ui = list.find((t) => t.url.startsWith('chrome://webui-browser'));
    if (ui) {
      const ws = new WebSocket(ui.webSocketDebuggerUrl);
      await new Promise((r) => ws.addEventListener('open', r));
      let nextId = 1;
      const pending = new Map();
      const eventWaiters = [];
      ws.addEventListener('message', (m) => {
        const msg = JSON.parse(m.data);
        if (msg.id && pending.has(msg.id)) {
          const resolve = pending.get(msg.id);
          pending.delete(msg.id);
          resolve(msg);
        } else if (msg.method) {
          for (let k = eventWaiters.length - 1; k >= 0; k--) {
            if (eventWaiters[k].method === msg.method) {
              eventWaiters.splice(k, 1)[0].resolve(msg);
            }
          }
        }
      });
      const send = (method, params = {}) => new Promise((resolve) => {
        const id = nextId++;
        pending.set(id, resolve);
        ws.send(JSON.stringify({ id, method, params }));
      });
      const waitEvent = (method, timeoutMs = 15000) => new Promise((resolve) => {
        const timer = setTimeout(() => resolve(null), timeoutMs);
        eventWaiters.push({
          method,
          resolve: (msg) => { clearTimeout(timer); resolve(msg); },
        });
      });
      const evalValue = async (expression) => {
        const reply = await send('Runtime.evaluate', { expression });
        return reply.result?.result?.value;
      };
      if (reload) {
        await send('Page.enable');
        const beforeOrigin = await evalValue('performance.timeOrigin');
        const loaded = waitEvent('Page.loadEventFired');
        await send('Page.reload');
        await loaded;
        for (let k = 0; k < 40; k++) {
          const afterOrigin = await evalValue('performance.timeOrigin');
          if (afterOrigin && afterOrigin !== beforeOrigin) break;
          await new Promise((r) => setTimeout(r, 100));
        }
      }
      // The shell's modules may still be loading: ask a few times.
      for (let j = 0; j < 20; j++) {
        const v = await evalValue(
          'globalThis.koanShellSourceMarker ?? (customElements.get("webui-browser-app") ? "none" : "")');
        if (v) { console.log(v); process.exit(0); }
        await new Promise((r) => setTimeout(r, 250));
      }
      console.log('none');
      process.exit(0);
    }
  } catch {}
  await new Promise((r) => setTimeout(r, 500));
}
console.log('no-shell');
EOF
}

# leg <name> <expected marker> <expected stderr text or -> [prefix cmd...] -- <shell source>
leg() {
  local name=$1 want=$2 text=$3; shift 3
  local prefix=()
  while [[ $1 != -- ]]; do prefix+=("$1"); shift; done
  shift
  local dir="$work/run-$name" port=$((9500 + RANDOM % 400))
  mkdir -p "$dir/home"
  ${prefix[@]+"${prefix[@]}"} env HOME="$dir/home" XDG_CONFIG_HOME="$dir/home/.config" \
    XDG_CACHE_HOME="$dir/home/.cache" "$chrome" --ozone-platform=headless \
    --in-process-gpu --disable-gpu --no-first-run --no-default-browser-check \
    --disable-component-update --password-store=basic --enable-logging=stderr \
    --user-data-dir="$dir/profile" --remote-debugging-port=$port \
    ${EXTRA_FLAGS:-} "--koan-shell-source=$1" >"$dir.out" 2>"$dir.err" &
  pid=$!
  local got
  got="$(marker $port)"
  stop_koan
  if [[ $got != "$want" ]]; then
    report FAIL "$name" "shell marker '$got', expected '$want'"
  elif [[ $text != - ]] && ! grep -qF -- "$text" "$dir.err"; then
    report FAIL "$name" "no '$text' in the log"
  elif [[ $want == from-folder ]] && grep -q 'koan-shell-source.*refused' "$dir.err"; then
    report FAIL "$name" "served, but the log has a refusal"
  else
    report PASS "$name"
  fi
}

leg A from-folder "Koan's shell is served from" -- "$good"
chmod 757 "$good"
leg B none "refused, the folder is writable by other users" -- "$good"
chmod 755 "$good"
leg C none "refused, the folder does not exist" -- "$work/missing"
mkdir -p "$work/empty" && chmod 755 "$work/empty"
leg D none "refused, the folder has no webui_browser.js" -- "$work/empty"
cd "$work" || exit 2
leg E none "needs an absolute folder path" -- good
cd "$root" || exit 2
bad="$work/badfile"
cp -r "$good" "$bad"
chmod 646 "$bad/webui_browser.js"
leg F none "webui_browser.js is writable by other users" -- "$bad"

group="$work/group"
cp -r "$good" "$group"
chmod 775 "$group"
leg H none "refused, the folder is writable by its group" -- "$group"

# I: one Koan across three loads of the shell.
live="$work/live"
cp -r "$good" "$live"
dir="$work/run-I" port=$((9500 + RANDOM % 400))
mkdir -p "$dir/home"
env HOME="$dir/home" XDG_CONFIG_HOME="$dir/home/.config" \
  XDG_CACHE_HOME="$dir/home/.cache" "$chrome" --ozone-platform=headless \
  --in-process-gpu --disable-gpu --no-first-run --no-default-browser-check \
  --disable-component-update --password-store=basic --enable-logging=stderr \
  --user-data-dir="$dir/profile" --remote-debugging-port=$port \
  "--koan-shell-source=$live" >"$dir.out" 2>"$dir.err" &
pid=$!
first="$(marker $port)"
rm -rf "$live"
second="$(marker $port reload)"
cp -r "$good" "$live"
third="$(marker $port reload)"
stop_koan
if [[ $first/$second/$third != from-folder/none/from-folder ]]; then
  report FAIL I "markers $first/$second/$third, expected from-folder/none/from-folder"
elif ! grep -qF "refused, the folder does not exist" "$dir.err"; then
  report FAIL I "no 'refused, the folder does not exist' in the log"
else
  report PASS I
fi

if sudo -n true 2>/dev/null; then
  rooted="$work/rooted"
  sudo -n cp -r "$good" "$rooted"
  sudo -n chown -R root:root "$rooted"
  sudo -n chmod -R u=rwX,go=rX "$rooted"
  leg J from-folder "Koan's shell is served from" -- "$rooted"
  sudo -n rm -rf "$rooted"
  rooted=""
else
  report SKIP J "needs sudo -n to make a root-owned folder"
fi

if unshare -r true 2>/dev/null; then
  # Chromium's own root check wants --no-sandbox as uid 0, even in a user
  # namespace; the Koan check must still serve the folder there.
  EXTRA_FLAGS=--no-sandbox leg G from-folder "Koan's shell is served from" unshare -r -- "$good"
else
  report SKIP G "no unprivileged user namespaces"
fi
exit $status
