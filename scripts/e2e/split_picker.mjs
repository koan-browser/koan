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
//   0. A profile whose saved pinned list already holds the picker (seeded by
//      setup/split_picker.mjs): it starts with no picker and its other pin.
//   1. Pinned tab, split key: the picker shows, pinned beside it, and is not
//      in the profile's pinned list (koan.pinned_tabs in Preferences).
//   2. Unsplit: the picker's tab closes; the pinned tab stays.
//   3. Unpinned picker (Chrome's key), then its partner closed: the picker
//      closes itself.
//   4. A pinned split with the picker, three restarts: every start comes up,
//      with at most the one picker and no picker in the pinned list.
//   5. A pinned tab, a group with one tab: a drop of the grouped tab's row
//      where it is (what a click on it ends in) moves nothing and keeps the
//      group, and splitting that tab keeps both panes in the group.
//   6. Two grouped tabs dropped past each other stay in their group, both
//      ways; an ungrouped tab dropped where it is moves nothing.
//
// Drops call the shell's own commit path (commitDrag) from its page: the
// DevTools protocol's mouse events never reach the native drag session that
// a press on a row starts, so a synthetic click passed without the fix. With
// KOAN_RD=<path to rd.py> (prtest.sh's private Mutter desktop, its D-Bus in
// the environment) check 5 also clicks the row with the real pointer.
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
// or scripts/e2e/run.sh split_picker (which sets all three, and seeds the
// pinned list for check 0).
import { execFileSync, spawn } from 'node:child_process';
import { readFileSync, statSync } from 'node:fs';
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

// 0. A profile whose saved pinned list holds the picker (setup/split_picker.mjs,
// as run.sh runs it): the list drops it, so no lone picker comes back.
let seeded = false;
try {
  seeded = !!process.env.KOAN_PROFILE &&
      statSync(path.join(process.env.KOAN_PROFILE, 'split_picker.seeded')).isFile();
} catch {}
if (seeded) {
  await requireAlive('start with a pinned list that holds the picker');
  let all = [];
  for (let i = 0; i < 20; i++) {
    all = await tabs();
    if (all.some(t => t.url.startsWith('chrome://version'))) break;
    await sleep(250);
  }
  check(all.some(t => t.pinned && t.url.startsWith('chrome://version')) &&
        !all.some(t => t.url.startsWith(PICKER)),
    'a saved picker entry is dropped at start, the other pin comes back', JSON.stringify(all));
} else {
  console.log('SKIP the seeded pinned list (no setup/split_picker.mjs run)');
}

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
// A click on a row ends in the shell's drop (commitDrag) once the native drag
// session it starts ends; the DevTools protocol's synthetic mouse events
// don't reach that session, so the drop is the shell's own commit path,
// called from the page (as onMojoDrop calls it). With KOAN_RD (rd.py on
// prtest.sh's private Mutter desktop) the click is also a real one.
const shellTarget = (await targets()).find(t => t.url.startsWith('chrome://webui-browser'));
const shell = shellTarget && await tryConnect(shellTarget.webSocketDebuggerUrl);
const FIND_STRIP = `(() => {
  const walk = root => {
    for (const el of root.querySelectorAll('*')) {
      if (el.localName === 'webui-browser-tab-strip') return el;
      if (el.shadowRoot) { const f = walk(el.shadowRoot); if (f) return f; }
    }
    return null;
  };
  return walk(document);
})()`;
// The shell's drop of the row titled `title`, after swapping it with the row
// titled `swapWith` (a drag over its neighbour), or where it is (a click).
// Returns how many moves the shell asked the tab strip API for.
async function shellDrop(title, swapWith = null) {
  const r = await evaluate(shell, `(() => {
    const strip = ${FIND_STRIP};
    if (!strip) return 'no tab strip';
    const items = [...strip.itemsForDrag];
    const at = t => items.findIndex(r => r.type === 'tab' && r.tabData.title === t);
    let i = at(${JSON.stringify(title)});
    if (i < 0) return 'no row';
    const swap = ${JSON.stringify(swapWith)};
    if (swap) {
      const j = at(swap);
      if (j < 0) return 'no row to swap with';
      [items[i], items[j]] = [items[j], items[i]];
      i = j;
      strip.setItemsForDrag(items);
    }
    const service = strip.tabStripService_;
    const moveNode = service.moveNode;
    let moves = 0;
    service.moveNode = (...args) => { moves++; return moveNode.apply(service, args); };
    try {
      strip.commitDrag(items[i].id, i);
    } finally {
      service.moveNode = moveNode;
    }
    return moves;
  })()`);
  await sleep(1000);
  return r;
}
const RD = process.env.KOAN_RD;
// Real input on the private desktop (rd.py steps). Each call is a new
// virtual pointer and keyboard, whose first key or press is lost: a
// throwaway key and motion first.
function rd(...steps) {
  execFileSync('python3', ['-I', RD, ...steps], { stdio: 'ignore', timeout: 30000 });
}
async function rowCentre(title) {
  return evaluate(shell, `(() => {
    const walk = root => {
      for (const el of root.querySelectorAll('*')) {
        if (el.localName === 'webui-browser-tab' && el.tabData?.title === ${JSON.stringify(title)}) return el;
        if (el.shadowRoot) { const f = walk(el.shadowRoot); if (f) return f; }
      }
      return null;
    };
    const r = walk(document)?.getBoundingClientRect();
    return r ? {x: Math.round(r.left + r.width / 2), y: Math.round(r.top + r.height / 2)} : null;
  })()`);
}

let [a5, b5] = await only(['Alpha', 'Bravo', 'Charlie']);
await evaluate(sw, `chrome.tabs.update(${a5}, {pinned: true})`);
let group = await evaluate(sw, `chrome.tabs.group({tabIds: [${b5}]})`);
await sleep(800);
if (!shell) {
  check(false, 'the shell answers on the DevTools protocol');
} else {
  if (RD) {
    // Page pixels are screen pixels in a maximized window (a Wayland client
    // doesn't know where its window is).
    const page = (await targets()).find(t => t.type === 'page');
    const v = await (await fetch(`${base}/json/version`)).json();
    const b = await tryConnect(v.webSocketDebuggerUrl);
    const w = await b?.send('Browser.getWindowForTarget', { targetId: page.id });
    await b?.send('Browser.setWindowBounds',
      { windowId: w?.result?.windowId, bounds: { windowState: 'maximized' } });
    b?.close();
    await sleep(1500);
    const c = await rowCentre('Bravo');
    if (c && !c.error) {
      rd('key:Shift_L', 'wait:0.3', `move:${c.x + 40},${c.y}`, 'wait:0.5', `move:${c.x},${c.y}`,
         'wait:0.5', `click:${c.x},${c.y}`, 'wait:1');
      await sleep(500);
      check((await tabByTitle('Bravo'))?.groupId === group,
        'a real click on the grouped tab keeps it in its group', JSON.stringify(await tabs()));
    } else {
      check(false, "the grouped tab's row in the sidebar", JSON.stringify(c));
    }
  }
  const moves = await shellDrop('Bravo');
  const bravo5 = await tabByTitle('Bravo');
  check(moves === 0 && bravo5?.groupId === group && bravo5?.index === 1,
    'a drop where the grouped tab is (a click) moves nothing and keeps it in its group',
    `moves ${JSON.stringify(moves)}; ${JSON.stringify(await tabs())}`);
}
await activate(b5);
await splitKey('Bravo');
await requireAlive('split the grouped tab');
const after = await tabs();
const b = after.find(t => t.title === 'Bravo');
const partner = after.find(t => t.split === b?.split && t.id !== b?.id);
check(b?.split !== -1 && b?.groupId === group && partner?.groupId === group,
  "splitting a group's only tab keeps both panes in the group", JSON.stringify(after));

// 6. A drop inside a group: two grouped tabs swap places and stay grouped,
// and back. An ungrouped tab's drop where it is moves nothing.
if (shell) {
  [a5, b5] = await only(['Alpha', 'Bravo', 'Charlie', 'Delta']);
  const c6 = (await tabByTitle('Charlie')).id;
  await evaluate(sw, `chrome.tabs.update(${a5}, {pinned: true})`);
  group = await evaluate(sw, `chrome.tabs.group({tabIds: [${b5}, ${c6}]})`);
  await sleep(800);
  const order = async () => (await tabs()).sort((x, y) => x.index - y.index)
    .map(t => `${t.title}${t.groupId === group ? '*' : ''}`).join(' ');
  await shellDrop('Bravo', 'Charlie');
  check(await order() === 'Alpha Charlie* Bravo* Delta',
    'a grouped tab dropped below the next one in its group stays in the group', await order());
  await shellDrop('Bravo', 'Charlie');
  check(await order() === 'Alpha Bravo* Charlie* Delta',
    'and dropped back above it, still in the group', await order());
  const moves = await shellDrop('Delta');
  check(moves === 0 && await order() === 'Alpha Bravo* Charlie* Delta',
    'an ungrouped tab dropped where it is moves nothing',
    `moves ${JSON.stringify(moves)}; ${await order()}`);
}
shell?.close();

check(await alive(), 'the browser is still running at the end');
sw.close();
server.close();
if (relaunched) relaunched.unref();
console.log(failed ? `${failed} check(s) failed` : 'all checks passed');
process.exit(failed ? 1 : 0);
