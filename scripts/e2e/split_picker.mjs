// Split view's "Choose a tab" page and pinned tabs, and splitting a grouped
// tab (#830).
//
// Chrome's tab picker (chrome://tab-search.top-chrome/split_new_tab_page.html)
// is the second pane of a split made from a tab with no partner: a pinned tab
// with no other pinned tab (Koan's split key), or any tab (Chrome's "new
// split with a tab you pick"). Out of a split, upstream's page navigated
// itself to chrome://newtab, which Koan rewrites to about:blank, and that
// navigation from the top-chrome WebUI process failed the CanCommitNewOrigin
// CHECK: the browser crashed on unsplit, and a pinned picker, saved in the
// pinned list, came back after a restart and crashed again. Koan's patch makes
// the page close its tab instead, and the pinned list never takes the picker.
//
// Checks, each with the browser still running after it:
//   1. Pinned tab, split key: the picker shows, pinned beside it, and is not
//      in the profile's pinned list (koan.pinned_tabs in Preferences).
//   2. Unsplit: the picker's tab closes; the pinned tab stays.
//   3. Unpinned picker (Chrome's key), then its partner closed: the picker
//      closes itself.
//   4. A pinned split with the picker, three restarts: every start comes up,
//      with at most the one picker and no picker in the pinned list.
//   5. A pinned tab, a group with one tab: a click on the grouped tab's row
//      keeps the group, and splitting that tab keeps both panes in the group.
//
// Keys are sent to pages over the DevTools protocol (Koan's split keys and
// Chrome's are handled after the page, as a real key is). Talks to the
// DevTools protocol only, so it runs against any build started with
// --remote-debugging-port and the tabs probe extension:
//
//   chrome --user-data-dir=<new dir> --remote-debugging-port=9333 \
//     --remote-allow-origins='*' \
//     --load-extension=<repo>/scripts/e2e/extensions/tabs_probe
//   CDP_PORT=9333 KOAN_PROFILE=<that dir> \
//     KOAN_CHROME_ARGS="$(printf '%s\n' chrome --user-data-dir=<dir> ...)" \
//     node scripts/e2e/split_picker.mjs
//
// or scripts/e2e/run.sh split_picker (which sets all three).
import { spawn } from 'node:child_process';
import { readFileSync } from 'node:fs';
import http from 'node:http';
import path from 'node:path';

const PORT = process.env.CDP_PORT;
if (!PORT) {
  console.error('CDP_PORT is not set');
  process.exit(2);
}
const base = `http://127.0.0.1:${PORT}`;
const mac = process.platform === 'darwin';
const PICKER = 'chrome://tab-search.top-chrome/split_new_tab_page.html';
const sleep = ms => new Promise(r => setTimeout(r, ms));
let failed = 0;
function check(ok, what, detail = '') {
  console.log(`${ok ? 'PASS' : 'FAIL'} ${what}${detail ? ` (${detail})` : ''}`);
  if (!ok) failed++;
}

// A page server, so nothing needs the network.
const server = http.createServer((req, res) => {
  const t = new URL(req.url, 'http://x').searchParams.get('t') || 'page';
  res.setHeader('content-type', 'text/html');
  res.end(`<!doctype html><title>${t}</title><h1>${t}</h1>`);
});
await new Promise(r => server.listen(0, '127.0.0.1', r));
const pageUrl = t => `http://127.0.0.1:${server.address().port}/p?t=${t}`;

// The DevTools targets; [] when the browser doesn't answer (starting, or
// gone).
async function targets() {
  for (let i = 0; i < 5; i++) {
    try {
      return await (await fetch(`${base}/json/list`,
        { signal: AbortSignal.timeout(3000) })).json();
    } catch {
      await sleep(1000);
    }
  }
  return [];
}
// Every DevTools call gives up after 10 s: a browser stopped at a CHECK
// still accepts connections (its IO thread runs while the crash is written)
// but never answers.
async function connect(wsUrl) {
  const s = new WebSocket(wsUrl);
  let id = 0;
  const pending = new Map();
  await new Promise((r, j) => {
    s.onopen = r;
    s.onerror = j;
    setTimeout(() => j(new Error('connect timed out')), 10000);
  });
  s.onmessage = e => {
    const m = JSON.parse(e.data);
    if (m.id && pending.has(m.id)) { pending.get(m.id)(m); pending.delete(m.id); }
  };
  s.onclose = () => { for (const r of pending.values()) r({ error: { message: 'closed' } }); };
  return {
    send: (method, params = {}) => new Promise(r => {
      const i = ++id;
      pending.set(i, r);
      s.send(JSON.stringify({ id: i, method, params }));
      setTimeout(() => {
        if (pending.delete(i)) r({ error: { message: `${method} timed out` } });
      }, 10000);
    }),
    close: () => s.close(),
  };
}
// connect(), or null when it fails.
async function tryConnect(wsUrl) {
  try {
    return await connect(wsUrl);
  } catch {
    return null;
  }
}
// The browser answers on its UI thread, and its log (run.sh's KOAN_LOG) has
// no FATAL line.
async function alive() {
  try {
    if (process.env.KOAN_LOG &&
        readFileSync(process.env.KOAN_LOG, 'utf8').includes(':FATAL:')) {
      return false;
    }
  } catch {}
  try {
    const v = await (await fetch(`${base}/json/version`,
      { signal: AbortSignal.timeout(3000) })).json();
    const b = await connect(v.webSocketDebuggerUrl);
    const r = await b.send('Browser.getVersion');
    b.close();
    return !r.error;
  } catch {
    return false;
  }
}
async function evaluate(c, expression) {
  const r = await c.send('Runtime.evaluate',
    { expression, awaitPromise: true, returnByValue: true, userGesture: true });
  if (r.error) return { error: r.error.message };
  if (r.result.exceptionDetails) {
    return { error: r.result.exceptionDetails.exception?.description ||
                    r.result.exceptionDetails.text };
  }
  return r.result.result.value;
}
// Ends the test now: the browser is gone.
async function requireAlive(what) {
  await sleep(1500);
  if (await alive()) return;
  check(false, `${what}: the browser is still running`, 'it crashed (#830)');
  console.log(`${failed} check(s) failed`);
  server.close();
  process.exit(1);
}

// The tabs probe extension's service worker.
async function probe() {
  for (let i = 0; i < 60; i++) {
    for (const t of (await targets()).filter(t => t.type === 'service_worker')) {
      const c = await tryConnect(t.webSocketDebuggerUrl);
      if (!c) continue;
      if (await evaluate(c, 'self.koanTabsProbe === true') === true) return c;
      c.close();
    }
    await sleep(250);
  }
  console.error('FAIL the tabs probe extension is not loaded (see split_picker.flags)');
  process.exit(1);
}
let sw = await probe();
const tabs = () => evaluate(sw, `chrome.tabs.query({}).then(ts => ts.map(t => ({
  id: t.id, index: t.index, pinned: t.pinned, groupId: t.groupId, split: t.splitViewId ?? -1,
  active: t.active, url: t.url || t.pendingUrl || '', title: t.title || ''})))`);
const tabByTitle = async t => (await tabs()).find(x => x.title === t);
const pickers = async () => (await tabs()).filter(t => t.url.startsWith(PICKER));
// The profile's pinned list (written to disk at once).
function pinnedList() {
  try {
    const prefs = JSON.parse(readFileSync(
      path.join(process.env.KOAN_PROFILE, 'Default', 'Preferences'), 'utf8'));
    return prefs.koan?.pinned_tabs ?? [];
  } catch (e) {
    return [{ error: String(e) }];
  }
}
const listHasPicker = () => pinnedList().some(e => String(e.url).startsWith(PICKER));

// A fresh window's worth of tabs: the given pages, nothing else.
async function only(titles) {
  const before = await tabs();
  const ids = [];
  for (const t of titles) {
    ids.push(await evaluate(sw,
      `chrome.tabs.create({url: '${pageUrl(t)}', active: false}).then(t => t.id)`));
  }
  await evaluate(sw, `chrome.tabs.remove(${JSON.stringify(before.map(t => t.id))})`);
  for (let i = 0; i < 40; i++) {
    const all = await tabs();
    if (all.length === titles.length && all.every(t => t.title && !t.url.startsWith('about:'))) break;
    await sleep(250);
  }
  return ids;
}
async function activate(id) {
  await evaluate(sw, `chrome.tabs.update(${id}, {active: true})`);
  await sleep(500);
}

// A key to the page of tab `title` (the active one).
const MODS = { alt: 1, ctrl: 2, meta: 4, shift: 8 };
async function key(title, mods, code, keyName, vk) {
  const t = (await targets()).find(x => x.type === 'page' && x.title === title);
  if (!t) {
    check(false, `a page titled ${title} to send keys to`);
    return;
  }
  const c = await tryConnect(t.webSocketDebuggerUrl);
  if (!c) {
    check(false, `the page titled ${title} answers`);
    return;
  }
  const modifiers = mods.reduce((m, k) => m | MODS[k], 0);
  await c.send('Input.dispatchKeyEvent', { type: 'rawKeyDown', modifiers, code,
    key: keyName, windowsVirtualKeyCode: vk, nativeVirtualKeyCode: vk });
  await c.send('Input.dispatchKeyEvent', { type: 'keyUp', modifiers, code,
    key: keyName, windowsVirtualKeyCode: vk, nativeVirtualKeyCode: vk });
  c.close();
  await sleep(1500);
}
// Koan's split (side by side), unsplit, and Chrome's split with a picker
// (split-view.md).
const splitKey = t => mac ? key(t, ['shift', 'meta'], 'Backslash', '\\', 220)
                          : key(t, ['ctrl', 'alt'], 'KeyV', 'v', 86);
const unsplitKey = t => mac ? key(t, ['ctrl', 'shift'], 'Minus', '-', 189)
                            : key(t, ['ctrl', 'alt'], 'KeyU', 'u', 85);
const pickerKey = t => mac ? key(t, ['meta', 'alt'], 'KeyN', 'n', 78)
                           : key(t, ['alt', 'shift'], 'KeyN', 'n', 78);

// 1. A pinned tab, split: the picker.
let [alpha, bravo] = await only(['Alpha', 'Bravo']);
await evaluate(sw, `chrome.tabs.update(${alpha}, {pinned: true})`);
await activate(alpha);
await splitKey('Alpha');
await requireAlive('split a pinned tab');
let p = await pickers();
check(p.length === 1 && p[0].pinned && p[0].split !== -1,
  'the split shows the picker, pinned, in the split', JSON.stringify(p));
check(!listHasPicker(), 'the picker is not in the pinned list', JSON.stringify(pinnedList()));

// 2. Unsplit: the picker closes.
await unsplitKey('Alpha');
await requireAlive('unsplit the pinned split');
for (let i = 0; i < 20 && (await pickers()).length; i++) await sleep(250);
const a = await tabByTitle('Alpha');
check((await pickers()).length === 0 && a?.pinned && a.split === -1,
  'unsplit: the picker closed, the pinned tab stays', JSON.stringify(await tabs()));
check(!listHasPicker(), 'the pinned list still has no picker', JSON.stringify(pinnedList()));

// 3. An unpinned picker, its partner closed.
await evaluate(sw, `chrome.tabs.update(${alpha}, {pinned: false})`);
await activate(bravo);
await pickerKey('Bravo');
await requireAlive("Chrome's split with a picker");
p = await pickers();
check(p.length === 1 && !p[0].pinned, "Chrome's key splits with an unpinned picker", JSON.stringify(p));
await evaluate(sw, `chrome.tabs.remove(${bravo})`);
await requireAlive("close the picker's partner");
for (let i = 0; i < 20 && (await pickers()).length; i++) await sleep(250);
check((await pickers()).length === 0, 'without its partner, the picker closed itself',
  JSON.stringify(await tabs()));

// 4. A pinned split with the picker, saved; three restarts.
[alpha, bravo] = await only(['Alpha', 'Bravo']);
await evaluate(sw, `chrome.tabs.update(${alpha}, {pinned: true})`);
await activate(alpha);
await splitKey('Alpha');
await requireAlive('split a pinned tab again');
check((await pickers()).length === 1, 'the picker shows before the restart');
await sleep(3000); // The session file is written a few seconds after a change.
const args = (process.env.KOAN_CHROME_ARGS || '').split('\n').filter(Boolean);
let relaunched = null;
async function restart() {
  const v = await (await fetch(`${base}/json/version`)).json();
  const b = await tryConnect(v.webSocketDebuggerUrl);
  await b?.send('Browser.close');
  b?.close();
  for (let i = 0; i < 60; i++) {
    try {
      await fetch(`${base}/json/version`, { signal: AbortSignal.timeout(1000) });
    } catch {
      break;
    }
    await sleep(250);
  }
  relaunched = spawn(args[0], args.slice(1), { stdio: 'ignore' });
  for (let i = 0; i < 60 && !await alive(); i++) await sleep(250);
  await sleep(6000);
}
if (args.length < 2) {
  check(false, 'KOAN_CHROME_ARGS is set (restarts skipped)');
} else {
  for (let n = 1; n <= 3; n++) {
    await restart();
    await requireAlive(`start ${n} with the saved pinned split`);
    sw = await probe();
    const pk = await pickers();
    check(pk.length <= 1 && !listHasPicker(),
      `start ${n}: at most one picker, none in the pinned list`,
      `${JSON.stringify(pk)}; ${JSON.stringify(pinnedList())}`);
  }
}

// 5. A pinned tab and a group with one tab: a click on its row, then split.
const [, b5] = await only(['Alpha', 'Bravo', 'Charlie']);
const a5 = (await tabByTitle('Alpha')).id;
await evaluate(sw, `chrome.tabs.update(${a5}, {pinned: true})`);
const group = await evaluate(sw, `chrome.tabs.group({tabIds: [${b5}]})`);
await sleep(800);
// The row in the sidebar (the shell's tab strip draws a webui-browser-tab
// per row), clicked with the pointer.
const shellTarget = (await targets()).find(t => t.url.startsWith('chrome://webui-browser'));
const shell = shellTarget && await tryConnect(shellTarget.webSocketDebuggerUrl);
const rect = shell && await evaluate(shell, `(() => {
  const walk = root => {
    for (const el of root.querySelectorAll('*')) {
      if (el.localName === 'webui-browser-tab' && el.tabData?.title === 'Bravo') return el;
      if (el.shadowRoot) { const f = walk(el.shadowRoot); if (f) return f; }
    }
    return null;
  };
  const r = walk(document)?.getBoundingClientRect();
  return r ? {x: r.left + r.width / 2, y: r.top + r.height / 2} : null;
})()`);
if (rect && !rect.error) {
  for (const type of ['mouseMoved', 'mousePressed', 'mouseReleased']) {
    await shell.send('Input.dispatchMouseEvent',
      { type, x: rect.x, y: rect.y, button: type === 'mouseMoved' ? 'none' : 'left', clickCount: 1 });
    await sleep(100);
  }
  await sleep(1000);
  check((await tabByTitle('Bravo'))?.groupId === group,
    'a click on the grouped tab keeps it in its group', JSON.stringify(await tabs()));
} else {
  check(false, "the grouped tab's row in the sidebar", JSON.stringify(rect));
}
shell?.close();
await activate(b5);
await splitKey('Bravo');
await requireAlive('split the grouped tab');
const after = await tabs();
const b = after.find(t => t.title === 'Bravo');
const partner = after.find(t => t.split === b?.split && t.id !== b?.id);
check(b?.split !== -1 && b?.groupId === group && partner?.groupId === group,
  "splitting a group's only tab keeps both panes in the group", JSON.stringify(after));

check(await alive(), 'the browser is still running at the end');
sw.close();
server.close();
if (relaunched) relaunched.unref();
console.log(failed ? `${failed} check(s) failed` : 'all checks passed');
process.exit(failed ? 1 : 0);
