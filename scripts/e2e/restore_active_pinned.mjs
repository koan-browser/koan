// End-to-end check of the active tab after a clean quit (#842): with a pinned
// tab selected and a chrome://bookmarks tab last, quitting and starting again
// selects the pinned tab, not the last one. The Mac no-input test of the new
// base saw chrome://bookmarks come back selected after the app menu's Quit.
// #842's pull request changes nothing for it: this is a check, not proof of
// a fix.
//
// - macOS (scripts/mac/suite.sh, e2e.list): quits the way the bug was seen,
//   with a real Cmd+Q (keypress2, AppKit's key path to the menu bar's Quit;
//   local_state/restore_active_pinned.json turns off "Hold Cmd+Q to Quit"),
//   so it needs the tester's real-input grant and skips without it. CDP's
//   Browser.close takes another path (DevTools' exit, not AppController's
//   terminate) and could pass with the bug present.
// - Linux: a smoke test. It quits with Browser.close; the bug was never seen
//   on Linux (not after Browser.close, the app menu's Exit or a tab picked
//   through DevTools), so it passes with or without any change.
//
//   scripts/e2e/run.sh restore_active_pinned
//
// Reads the shell (the browser_ui target) for the selected row: the tabs
// restored unloaded are not DevTools targets.
import { spawn } from 'node:child_process';
import { ACCEL, CDP_PORT, IS_MAC, SHIFT, browserCall, check, finish, key, pages, sleep,
         waitFor } from './lib/koan.mjs';
import { makeKey, realInput, realInputWhyNot, realKey } from './lib/mac.mjs';

if (IS_MAC && !realInput()) {
  console.log(`SKIP on macOS: quits with a real Cmd+Q, as the bug was seen; ${realInputWhyNot()}`);
  process.exit(77);
}

const VK_D = 68;
const args = process.env.KOAN_CHROME_ARGS.split('\n').filter(Boolean);
const up = () => fetch(`http://127.0.0.1:${CDP_PORT}/json/version`,
                       { signal: AbortSignal.timeout(2000) }).then(() => true, () => false);

let relaunched;
process.on('exit', () => relaunched?.kill());

// The shell's rows: [title, url, selected, pinned] each, from its tab tree.
async function rows() {
  const list = await (await fetch(`http://127.0.0.1:${CDP_PORT}/json/list`)).json();
  const shell = list.find(t => t.type === 'browser_ui' && t.url.startsWith('chrome://webui-browser'));
  if (!shell) return null;
  const ws = new WebSocket(shell.webSocketDebuggerUrl);
  await new Promise((resolve, reject) => { ws.onopen = resolve; ws.onerror = reject; });
  const reply = new Promise(resolve => {
    ws.onmessage = e => resolve(JSON.parse(e.data));
  });
  ws.send(JSON.stringify({ id: 1, method: 'Runtime.evaluate', params: {
    returnByValue: true,
    expression: `(() => {
      const strip = document.querySelector('webui-browser-app')?.shadowRoot
          ?.querySelector('#tabstrip');
      return strip?.tree_ ? [...strip.tree_.tabs()].map(
          t => [t.title, t.url?.url ?? String(t.url), t.isActive,
                strip.isPinned_(t.id)]) : null;
    })()`,
  } }));
  const r = await reply;
  ws.close();
  return r.result?.result?.value ?? null;
}
const selected = r => r?.find(row => row[2]);

// 1. Two pages, the first pinned and selected, chrome://bookmarks last.
const [first] = await pages();
check('The first test page is open', !!first);
await browserCall('Target.activateTarget', { targetId: first.id });
await key(first, VK_D, ACCEL | SHIFT, 'D');
await browserCall('Target.createTarget', { url: 'chrome://bookmarks/' });
await sleep(1500);
await browserCall('Target.activateTarget', { targetId: first.id });
const before = await waitFor(async () => {
  const r = await rows();
  return r?.length === 3 && selected(r)?.[1] === first.url && selected(r)[3] && r;
}, 5000);
check('Before the quit: three tabs, the pinned first page selected', !!before,
      JSON.stringify(await rows()));
// The session service writes on a timer: give it one.
await sleep(3000);

// 2. A clean quit (macOS: a real Cmd+Q to the menu bar, with Koan's window
// key; Linux: Browser.close), and a start on the same profile.
if (IS_MAC) {
  if (!(await makeKey(first))) console.log('  (the first page\'s window never got the focus)');
  await realKey('q', 'c', 500);
} else {
  await browserCall('Browser.close').catch(() => {});
}
check('Koan quits', !!await waitFor(async () => !(await up()), 15000));
relaunched = spawn(args[0], args.slice(1), { stdio: 'ignore' });
await waitFor(up, 30000);
const after = await waitFor(async () => {
  const r = await rows();
  return r?.length === 3 && r;
}, 20000);
check('After the start: the three tabs are back', !!after, JSON.stringify(await rows()));
check('...and the pinned first page is selected, not chrome://bookmarks',
      selected(after)?.[1] === first.url && !!selected(after)[3], JSON.stringify(after));
finish();
