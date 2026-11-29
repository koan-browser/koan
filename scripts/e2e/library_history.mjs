// End-to-end test of what the Library's History deletes, read back from the
// history itself: visits of different ages are written into the profile's
// History database, then Forget This Page (checked with a fresh query),
// Clear history → Last hour (the older visit stays), the
// AllowDeletingBrowserHistory policy (nothing offers to delete), and
// private windows (no Library; Ctrl+H does what Chrome does there).
// Last, long lists scroll (#418): 250 visits and 150 downloads are written in,
// and the list is scrolled with the wheel (through the window's root view,
// which routes it like real input) and Page Down / Page Up (through the
// window's focus manager, from the search field), in every sort, with a
// search and with closed tabs; reaching the bottom loads the next page.
//
//   scripts/e2e/run.sh library_history
import { spawn } from 'node:child_process';
import { mkdirSync, openSync, readFileSync, writeFileSync } from 'node:fs';
import http from 'node:http';
import { DatabaseSync } from 'node:sqlite';
import {
  ALT, CDP_PORT, CTRL, SHIFT, UI_PORT, browserCall, centerOf, check, connect, finish, key as keyTo,
  pages, pickMenu, sleep, visiblePage, waitFor, whole, ACCEL, IS_MAC, META, NATIVE_MENUS,
  NATIVE_MENU_WHY,
} from './lib/koan.mjs';
import { skipped } from './lib/mac.mjs';
// Library History: Ctrl+H, on macOS Cmd+Y (koan_shortcut_table.cc).
const HISTORY_KEY = IS_MAC ? [89, META, 'y'] : [72, CTRL, 'h'];
// Library Downloads: Ctrl+Shift+Y, on macOS Cmd+J.
const DOWNLOADS_KEY = IS_MAC ? [74, META, 'j'] : [89, CTRL | SHIFT, 'Y'];

const KEY_L = 76, KEY_H = 72, KEY_P = 80, ESC = 27;

// What the test is doing, for the watchdog: a step that never returns (a
// DevTools call left unanswered) fails the test instead of holding the
// shared build lock.
let step = 'starting';
setTimeout(() => {
  check(`The test finishes (stuck at: ${step})`, false);
  finish();
}, 10 * 60e3);
// `promise`, or null after `ms`.
const within = (promise, ms) =>
  Promise.race([promise, new Promise(r => setTimeout(() => r(null), ms))]);

// Every native view as {cls, p (its properties), shown, x, y, w, h, nodeId,
// path}; x/y are in the view's widget.
async function views() {
  const ui = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await ui.send('DOM.enable');
  await ui.send('CSS.enable');
  const doc = (await ui.send('DOM.getDocument', { depth: -1 })).result.root;
  const out = [];
  const walk = async (n, shown, path, ox, oy) => {
    const a = n.attributes ?? [];
    const cls = a[a.indexOf('class') + 1];
    if (n.nodeName === 'View' && cls) {
      const r = await ui.send('CSS.getMatchedStylesForNode', { nodeId: n.nodeId });
      const p = {};
      for (const rule of r.result?.matchedCSSRules ?? []) {
        for (const prop of rule.rule.style.cssProperties) p[prop.name] = prop.value;
      }
      shown = shown && p.Visible !== 'false';
      const v = { cls, p, shown, x: ox + +p.X, y: oy + +p.Y, w: +p.Width, h: +p.Height,
                  nodeId: n.nodeId, path };
      out.push(v);
      [path, ox, oy] = [[...path, cls], v.x, v.y];
    } else if (n.nodeName === 'Widget') {
      [path, ox, oy] = [[], 0, 0];
    }
    for (const c of n.children ?? []) await walk(c, shown, path, ox, oy);
  };
  await walk(doc, true, [], 0, 0);
  ui.close();
  return out;
}

async function mouse(view, type, x, y, button = 'left') {
  const ui = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await ui.send('DOM.enable');
  await ui.send('DOM.getDocument', { depth: -1 });
  await ui.send('DOM.dispatchMouseEvent', { nodeId: view.nodeId,
      event: { type, x: whole(x), y: whole(y), button, wheelDirection: 'none' } });
  ui.close();
}
async function click(view, button = 'left') {
  const { x, y } = centerOf(view, { local: true });
  await mouse(view, 'mousePressed', x, y, button);
  await mouse(view, 'mouseReleased', x, y, button);
}

// Keys straight to a native view (the search field).
async function typeInto(view, text) {
  const ui = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await ui.send('DOM.enable');
  await ui.send('DOM.getDocument', { depth: -1 });
  for (const ch of text) {
    await ui.send('DOM.dispatchKeyEvent', { nodeId: view.nodeId,
        event: { type: 'keyPressed', keyCode: 0, code: 0, flags: 0,
                 key: ch.charCodeAt(0), isChar: true } });
  }
  ui.close();
}

// Keys to the page showing, which passes the browser's shortcuts on.
async function key(code, modifiers, keyName = '', page = null) {
  await keyTo(page ?? await visiblePage(), code, modifiers, keyName);
  await sleep(900);
}

const shown = (vs, cls, pred = () => true) => vs.filter(v => v.cls === cls && v.shown && pred(v));
// The shown buttons of `row` (a KoanLibraryRow from views()), by position:
// another row can show its buttons too while it is hovered, e.g. under the
// real pointer of someone at the Mac.
const rowButtons = (vs, row) => shown(vs, 'ImageButton', v =>
    v.path.includes('KoanLibraryRow') && v.x >= row.x && v.y >= row.y &&
    v.x + v.w <= row.x + row.w && v.y + v.h <= row.y + row.h);

// The Library's state, and the titles of the History rows it lists.
async function library() {
  const vs = await views();
  const view = vs.find(v => v.cls === 'KoanLibraryView' && v.p.Open === 'true');
  return {
    open: Boolean(view),
    titles: view ? shown(vs, 'KoanLibraryRow', v => v.path.includes('KoanLibraryHistorySection'))
        .map(v => v.p.Title).filter(Boolean) : [],
  };
}
const seeded = s => s.titles.filter(t => t?.startsWith('Seeded')).sort();

// --- Restarting Koan on the same profile, with the database or prefs
// edited while it's down. ---
const args = process.env.KOAN_CHROME_ARGS.split('\n').filter(Boolean);
const profile = args.find(a => a.startsWith('--user-data-dir=')).split('=')[1];
let relaunched = null;
// The restarted browser's output, shown if the test fails.
const relaunchLog = `${profile}/relaunch.log`;
process.on('exit', code => {
  relaunched?.kill();
  if (code) {
    try {
      console.log(`--- last lines of the restarted Koan's log\n${
        readFileSync(relaunchLog, 'utf8').split('\n').slice(-40).join('\n')}`);
    } catch {}
  }
});
const up = () => fetch(`http://127.0.0.1:${CDP_PORT}/json/version`).then(() => true, () => false);
async function restart(edit) {
  const v = await (await fetch(`http://127.0.0.1:${CDP_PORT}/json/version`)).json();
  const b = await connect(v.webSocketDebuggerUrl);
  await b.send('Browser.close');
  b.close();
  await waitFor(async () => !(await up()), 20000);
  await sleep(2000);
  edit();
  relaunched?.kill();
  const out = openSync(relaunchLog, 'a');
  relaunched = spawn(args[0], [...args.slice(1), 'about:blank'],
                     { stdio: ['ignore', out, out] });
  await waitFor(up, 30000);
  await waitFor(async () => (await pages()).length, 15000);
  await sleep(3000);
}

// Chromium's times: microseconds since 1601.
const chromeTime = ms => (BigInt(ms) + 11644473600000n) * 1000n;
const now = Date.now();
const SEEDS = [
  ['https://recent.koan.test/', 'Seeded recent', now - 10 * 60e3],
  ['https://hours.koan.test/', 'Seeded hours', now - 3 * 3600e3],
  ['https://days.koan.test/', 'Seeded days', now - 3 * 86400e3],
];
await restart(() => {
  const db = new DatabaseSync(`${profile}/Default/History`);
  for (const [url, title, ms] of SEEDS) {
    const id = db.prepare(`INSERT INTO urls (url, title, visit_count, typed_count,
        last_visit_time, hidden) VALUES (?, ?, 1, 1, ?, 0)`)
        .run(url, title, chromeTime(ms)).lastInsertRowid;
    // A typed visit, the start and end of its chain.
    db.prepare(`INSERT INTO visits (url, visit_time, from_visit, transition, segment_id)
        VALUES (?, ?, 0, ?, 0)`).run(id, chromeTime(ms), 0x30000001);
  }
  db.close();
});

// --- The seeded visits are listed. ---
await key(KEY_L, ALT | SHIFT, 'L');
let state = await waitFor(async () => {
  const s = await library();
  return seeded(s).length === 3 ? s : null;
}) ?? await library();
check('History lists the visits written into the database',
      seeded(state).length === 3, state.titles.join(', '));

// --- Forget This Page (the row's trash), checked by a fresh query. ---
{
  const row = shown(await views(), 'KoanLibraryRow', v => v.p.Title === 'Seeded days')[0];
  await mouse(row, 'mouseEntered', 20, 20);
  await sleep(300);
  const trash = rowButtons(await views(), row)
      .find(v => (v.p.TooltipText ?? v.p.Tooltip) === 'Remove from history');
  // (None: the check below fails rather than the script.)
  if (trash) await click(trash);
  await sleep(1000);
  // A search asks the history service again.
  const field = shown(await views(), 'Textfield',
                      v => v.path.includes('KoanLibraryHistorySection'))[0];
  await typeInto(field, 'Seeded');
  state = await waitFor(async () => {
    const s = await library();
    return seeded(s).length === 2 ? s : null;
  }) ?? await library();
  check('Forget This Page deletes it from history (a new search doesn\'t find it)',
        seeded(state).join() === 'Seeded hours,Seeded recent', state.titles.join(', '));
}
await key(KEY_L, ALT | SHIFT, 'L');  // Closes it.

// --- Clear history → Last hour, after a confirmation naming the range
// (the History tab's menu: not on macOS, see NATIVE_MENUS). ---
if (NATIVE_MENUS) {
  skipped('Clear history ▸ Last hour (the History tab\'s menu)', NATIVE_MENU_WHY);
} else {
  await key(KEY_L, ALT | SHIFT, 'L');
  await waitFor(async () => (await library()).open);
  {
    const tab = shown(await views(), 'KoanLibraryTab', v => v.p.Label === 'History')[0];
    await click(tab, 'right');
    await sleep(800);
    // Clear history ▸ Last hour.
    const error = await pickMenu(0, 0);
    check('The History tab\'s menu offers Clear history ▸ Last hour', !error, error ?? '');
    const dialog = await waitFor(async () => {
      const vs = await views();
      return shown(vs, 'Label', v => v.p.Text === 'Clear history from the last hour?').length
          ? vs : null;
    });
    check('...and asks first, naming the range', Boolean(dialog));
    // Views ignores a dialog's buttons for a moment after it shows (input
    // protection against clicks meant for what was there before), so wait,
    // and click again while the dialog is still up.
    step = 'accepting the Clear history dialog';
    await sleep(1000);
    for (let i = 0; i < 3; i++) {
      const vs = await views();
      const accept = shown(vs, 'MdTextButton', v => v.p.Text === 'Clear history')[0];
      if (!accept) break;
      await click(accept);
      await sleep(1500);
    }
  }
  // Closed and opened again, it asks the history service again.
  await key(KEY_L, ALT | SHIFT, 'L');
  await key(KEY_L, ALT | SHIFT, 'L');
  state = await waitFor(async () => {
    const s = await library();
    return s.open && !s.titles.includes('Seeded recent') ? s : null;
  }, 8000) ?? await library();
  check('Clearing the last hour deletes the visit from 10 minutes ago',
        state.open && !state.titles.includes('Seeded recent'), state.titles.join(', '));
  check('...and keeps the one from 3 hours ago', state.titles.includes('Seeded hours'),
        state.titles.join(', '));
  await key(KEY_L, ALT | SHIFT, 'L');
}

// --- A private window (Ctrl+Shift+P) has no Library; Ctrl+H does what
// Chrome does there: its notice that history isn't saved (chrome_pages.cc
// ShowHistory()), not the History page. ---
{
  const contextOf = async () => (await browserCall('Target.getTargets')).result.targetInfos
      .filter(t => t.type === 'page');
  const before = await contextOf();
  const normal = before[0].browserContextId;
  await key(KEY_P, ACCEL | SHIFT, 'P');
  const privatePage = await waitFor(async () =>
    (await contextOf()).find(t => t.browserContextId !== normal), 8000);
  const page = privatePage &&
      (await pages()).find(p => p.id === privatePage.targetId);
  check('Ctrl+Shift+P opens a private window', Boolean(page));
  if (page) {
    await key(KEY_L, ALT | SHIFT, 'L', page);
    check('A private window has no Library (Alt+Shift+L)', !(await library()).open);
    step = 'Ctrl+H in the private window';
    await within(key(...HISTORY_KEY, page), 10000);
    step = 'looking for the incognito history notice';
    const notice = await within(waitFor(async () =>
      shown(await views(), 'IncognitoClearBrowsingDataDialog').length > 0), 20000);
    check('...and Ctrl+H there shows Chrome\'s incognito history notice',
          Boolean(notice) && !(await within(library(), 10000))?.open);
    step = 'closing the private window';
    await within(key(ESC, 0, 'Escape', page), 10000);
    await within(browserCall('Target.closeTarget', { targetId: page.id }), 10000);
    await sleep(1000);
  }
}

step = 'restarting with deleting history not allowed';
// --- With deleting history not allowed (AllowDeletingBrowserHistory),
// nothing in History offers to. ---
await restart(() => {
  const file = `${profile}/Default/Preferences`;
  const prefs = JSON.parse(readFileSync(file, 'utf8'));
  prefs.history = { ...prefs.history, deleting_enabled: false };
  writeFileSync(file, JSON.stringify(prefs));
});
await key(KEY_L, ALT | SHIFT, 'L');
await waitFor(async () => (await library()).titles.includes('Seeded hours'));
{
  const row = shown(await views(), 'KoanLibraryRow', v => v.p.Title === 'Seeded hours')[0];
  if (row) await mouse(row, 'mouseEntered', 20, 20);
  await sleep(300);
  const actions = !row ? []
      : rowButtons(await views(), row).map(v => v.p.TooltipText ?? v.p.Tooltip);
  check('Without the right to delete history, a row has no Remove button',
        actions.includes('Reopen page') && !actions.includes('Remove from history'),
        actions.join(', '));
  if (NATIVE_MENUS) {
    skipped('...and its menu only Reopen Page', NATIVE_MENU_WHY);
  } else {
    await click(row, 'right');
    await sleep(800);
    const items = shown(await views(), 'MenuItemView').length;
    check('...and its menu only Reopen Page', items === 1, `${items} item(s)`);
    await key(ESC, 0, 'Escape');
  }
}

// --- Long lists scroll (#418). The list's contents used to stay the
// viewport's height: the rows past it were cut off, the wheel and keys did
// nothing and the next page never loaded. 250 visits (more than a page of
// 100) and 150 downloads go into the History database. ---
step = 'seeding a long history and downloads';
const LONG = 250, DOWNLOADS = 150;
const longNow = Date.now();
const downloadDir = `${profile}/long-downloads`;
await restart(() => {
  mkdirSync(downloadDir, { recursive: true });
  const db = new DatabaseSync(`${profile}/Default/History`);
  for (let i = 0; i < LONG; i++) {
    const ms = longNow - 5 * 60e3 - i * 15e3;
    // Two hosts, so By Site has groups; more visits for the newer ones, so
    // By Most Visited has an order.
    const url = `https://long-${i % 2 ? 'odd' : 'even'}.koan.test/page${i}`;
    const id = db.prepare(`INSERT INTO urls (url, title, visit_count, typed_count,
        last_visit_time, hidden) VALUES (?, ?, ?, 1, ?, 0)`)
        .run(url, `Long ${i}`, 1 + (LONG - i) % 7, chromeTime(ms)).lastInsertRowid;
    db.prepare(`INSERT INTO visits (url, visit_time, from_visit, transition, segment_id)
        VALUES (?, ?, 0, ?, 0)`).run(id, chromeTime(ms), 0x30000001);
  }
  for (let i = 0; i < DOWNLOADS; i++) {
    const ms = longNow - 5 * 60e3 - i * 15e3;
    const path = `${downloadDir}/long-${i}.txt`;
    writeFileSync(path, 'x');
    db.prepare(`INSERT INTO downloads (id, guid, current_path, target_path, start_time,
        received_bytes, total_bytes, state, danger_type, interrupt_reason, hash, end_time,
        opened, last_access_time, transient, referrer, site_url, embedder_download_data,
        tab_url, tab_referrer_url, http_method, by_ext_id, by_ext_name, by_web_app_id, etag,
        last_modified, mime_type, original_mime_type)
        VALUES (?, ?, ?, ?, ?, 1, 1, 1, 0, 0, X'', ?, 0, 0, 0, '', '', '', '', '', '', '', '',
        '', '', '', 'text/plain', 'text/plain')`)
        .run(10000 + i, `4b6f616e-0418-4000-8000-${String(i).padStart(12, '0')}`, path, path,
             chromeTime(ms), chromeTime(ms));
    db.prepare('INSERT INTO downloads_url_chains (id, chain_index, url) VALUES (?, 0, ?)')
        .run(10000 + i, `https://downloads.koan.test/long-${i}.txt`);
  }
  db.close();
});

// The list of `section` (a class): the scroll view's and the list's
// heights, how many rows it holds, where the vertical scroll bar's thumb is
// (its top: it moves down as the list scrolls), and the window's root view
// with the scroll view's centre in it, for the wheel. Only these nodes'
// properties are read: views() over a few hundred rows takes too long.
async function listState(section) {
  const ui = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await ui.send('DOM.enable');
  await ui.send('CSS.enable');
  const doc = (await ui.send('DOM.getDocument', { depth: -1 })).result.root;
  const classOf = n => n.nodeName === 'View'
      ? (n.attributes ?? [])[(n.attributes ?? []).indexOf('class') + 1] : undefined;
  const props = async n => {
    const r = await ui.send('CSS.getMatchedStylesForNode', { nodeId: n.nodeId });
    const p = {};
    for (const rule of r.result?.matchedCSSRules ?? []) {
      for (const prop of rule.rule.style.cssProperties) p[prop.name] = prop.value;
    }
    return p;
  };
  // The section and the views above it, up to its widget's root view.
  const find = (n, chain) => {
    if (classOf(n) === section) return [...chain, n];
    for (const c of n.children ?? []) {
      const found = find(c, n.nodeName === 'Widget' ? [] : classOf(n) ? [...chain, n] : chain);
      if (found) return found;
    }
    return null;
  };
  const chain = find(doc, []);
  const descendants = (n, pred, out = []) => {
    for (const c of n.children ?? []) {
      if (pred(c)) out.push(c);
      descendants(c, pred, out);
    }
    return out;
  };
  let state = null;
  const sectionNode = chain?.at(-1);
  const scroll = sectionNode && descendants(sectionNode, c => classOf(c) === 'ScrollView')[0];
  if (scroll) {
    const viewport = (scroll.children ?? []).find(c => /Viewport$/.test(classOf(c) ?? ''));
    const list = (viewport?.children ?? []).find(classOf);
    // The thumbs of the scroll bars (children of the scroll view itself, not
    // of anything in the list); the vertical one is the one that moves.
    const thumbs = descendants(scroll, c => /Thumb/.test(classOf(c) ?? ''))
        .filter(t => !descendants(viewport, c => c === t).length);
    // The scroll view's position in its widget, for the wheel.
    let x = 0, y = 0;
    for (const n of [...chain.slice(1), ...[scroll]]) {
      const p = await props(n);
      x += +p.X;
      y += +p.Y;
    }
    const sp = await props(scroll), lp = list ? await props(list) : {};
    let thumbY = 0;
    for (const t of thumbs) thumbY = Math.max(thumbY, +(await props(t)).Y || 0);
    const sectionProps = await props(sectionNode);
    state = {
      scrollH: +sp.Height, listH: +lp.Height || 0, thumbY,
      rows: descendants(list ?? {}, c => classOf(c) === 'KoanLibraryRow').length,
      shown: sectionProps.Visible !== 'false',
      root: chain[0].nodeId, at: { x: whole(x + +sp.Width / 2), y: whole(y + +sp.Height / 2) },
    };
  }
  ui.close();
  return state;
}
// `n` wheel notches down (or up) over the list, sent to the window's root
// view: it finds the view under the point and the event goes up from there
// to the scroll view, as a real wheel's does.
async function wheel(s, n, direction = 'down') {
  const ui = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await ui.send('DOM.enable');
  await ui.send('DOM.getDocument', { depth: -1 });
  for (let i = 0; i < n; i++) {
    await ui.send('DOM.dispatchMouseEvent', { nodeId: s.root,
        event: { type: 'mouseWheel', ...s.at, button: 'none', wheelDirection: direction } });
  }
  ui.close();
  await sleep(400);
}
// A key to the widget showing `section`, through its focus manager, so it
// goes to the focused view (the search field) and up from there.
async function widgetKey(section, keyCode) {
  const c = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await c.send('DOM.enable');
  const doc = (await c.send('DOM.getDocument', { depth: -1 })).result.root;
  const holds = n => (n.attributes ?? []).includes(section) || (n.children ?? []).some(holds);
  const widget = (doc.children ?? []).find(n => n.nodeName === 'Widget' && holds(n)) ??
      (function find(n) {
        for (const ch of n.children ?? []) {
          const f = find(ch);
          if (f) return f;
        }
        return n.nodeName === 'Widget' && holds(n) ? n : null;
      })(doc);
  for (const type of widget ? ['keyPressed', 'keyReleased'] : []) {
    await c.send('DOM.dispatchKeyEvent', { nodeId: widget.nodeId,
        event: { type, keyCode, code: 0, flags: 0, key: 0, isChar: false } });
  }
  c.close();
  await sleep(500);
}
const PAGE_UP = 33, PAGE_DOWN = 34;
const HISTORY = 'KoanLibraryHistorySection', DOWNLOADS_SECTION = 'KoanLibraryDownloadsSection';
const fmt = s => s ? `list ${s.listH} px in ${s.scrollH} px, ${s.rows} rows, thumb at ${s.thumbY}`
    : 'no list';
// The list overflows its scroll view and the wheel moves it.
// A new sort, search or source (`fresh`) shows its list from the top.
async function checkScrolls(what, section = HISTORY, { fresh = false } = {}) {
  const s = await waitFor(async () => {
    const t = await listState(section);
    return t?.shown && t.rows > 20 ? t : null;
  }, 8000) ?? await listState(section);
  check(`${what}: the list is taller than its scroll view`,
        Boolean(s) && s.listH > s.scrollH + 200, fmt(s));
  if (fresh) check(`${what}: the new list starts at its top`, s?.thumbY === 0, fmt(s));
  if (!s) return null;
  await wheel(s, 4);
  const after = await listState(section);
  check(`${what}: the wheel scrolls it`, after?.thumbY > s.thumbY,
        `${fmt(s)} → ${fmt(after)}`);
  await wheel(after, 8, 'up');
  return after;
}
// Opens History's filter panel (the Filter pill, read afresh: node ids
// change as the list is rebuilt).
async function openFilters() {
  const filter = await waitFor(async () => shown(await views(), 'KoanLibraryPill',
      v => v.path.includes(HISTORY) && v.p.Text === 'Filter')[0]);
  if (filter) await click(filter);
  await sleep(800);
}
// Clicks a pill of the open History filter panel by its text.
async function pill(text) {
  const p = shown(await views(), 'KoanLibraryPill',
                  v => v.path.includes(HISTORY) && v.p.Text === text)[0];
  if (p) await click(p);
  await sleep(1200);
  return Boolean(p);
}

step = 'scrolling a long History list';
await key(KEY_L, ALT | SHIFT, 'L');
await waitFor(async () => (await listState(HISTORY))?.rows >= 100, 10000);
{
  const first = await checkScrolls('History, By Date');
  // Page Down from the search field (where the keyboard is when the
  // Library opens), then Page Up.
  if (first) {
    const top = await listState(HISTORY);
    await widgetKey(HISTORY, PAGE_DOWN);
    await widgetKey(HISTORY, PAGE_DOWN);
    const down = await listState(HISTORY);
    check('Page Down scrolls the list', down?.thumbY > top.thumbY, `${fmt(top)} → ${fmt(down)}`);
    await widgetKey(HISTORY, PAGE_UP);
    const up = await listState(HISTORY);
    check('...and Page Up back', up?.thumbY < down?.thumbY, `${fmt(down)} → ${fmt(up)}`);
    // To the bottom with the wheel: the next page comes in, and the list
    // grows to hold it.
    const before = await listState(HISTORY);
    let now = before;
    for (let i = 0; i < 30 && now && now.rows <= 100; i++) {
      await wheel(now, 10);
      now = await listState(HISTORY);
    }
    check('Scrolling to the bottom loads the next page', now?.rows > 100,
          `${fmt(before)} → ${fmt(now)}`);
    check('...and the list grows with it', now?.listH > before.listH,
          `${fmt(before)} → ${fmt(now)}`);
  }
  // The other sorts, from the filter panel.
  for (const sort of ['By Site', 'By Most Visited', 'By Last Visited']) {
    await openFilters();
    const picked = await pill(sort);
    await pill('Done');
    check(`The filter panel offers ${sort}`, picked);
    await checkScrolls(`History, ${sort}`, HISTORY, { fresh: true });
  }
  // Back to By Date, then a search that matches every seeded page.
  await openFilters();
  await pill('By Date');
  await pill('Done');
  const field = shown(await views(), 'Textfield', v => v.path.includes(HISTORY))[0];
  if (field) await typeInto(field, 'Long');
  await sleep(1500);
  await checkScrolls('History, searching "Long"', HISTORY, { fresh: true });
}
await key(KEY_L, ALT | SHIFT, 'L');  // Closes it.

// --- Closed tabs: 40 tabs opened and closed. ---
step = 'closing 40 tabs';
const server = http.createServer((req, res) => {
  res.writeHead(200, { 'Content-Type': 'text/html' });
  res.end(`<title>Closed ${req.url.slice(1)}</title>`);
});
await new Promise(r => server.listen(0, '127.0.0.1', r));
for (let i = 0; i < 40; i++) {
  const { targetId } = (await browserCall('Target.createTarget', {
    url: `http://127.0.0.1:${server.address().port}/${i}`, background: true })).result;
  // Loaded, so the closed tab has a page to reopen.
  await sleep(500);
  await browserCall('Target.closeTarget', { targetId });
}
server.close();
await sleep(1500);
await key(KEY_L, ALT | SHIFT, 'L');
{
  // Without the search from before ("Long" matches no closed tab).
  const field = shown(await views(), 'Textfield', v => v.path.includes(HISTORY))[0];
  for (let i = 0; field && i < 4; i++) {
    const ui = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
    await ui.send('DOM.enable');
    await ui.send('DOM.getDocument', { depth: -1 });
    await ui.send('DOM.dispatchKeyEvent', { nodeId: field.nodeId,
        event: { type: 'keyPressed', keyCode: 8, code: 0, flags: 0, key: 0, isChar: false } });
    ui.close();
  }
  await sleep(1500);
  await openFilters();
  const picked = await pill('Closed tabs');
  await pill('Done');
  check('The filter panel offers Closed tabs', picked);
  await checkScrolls('History, closed tabs', HISTORY, { fresh: true });
}
await key(KEY_L, ALT | SHIFT, 'L');

// --- Downloads, on the same list. ---
step = 'scrolling a long Downloads list';
await key(...DOWNLOADS_KEY);
{
  await waitFor(async () => (await listState(DOWNLOADS_SECTION))?.rows >= 100, 10000);
  const first = await checkScrolls('Downloads', DOWNLOADS_SECTION);
  const before = await listState(DOWNLOADS_SECTION);
  let now = before;
  for (let i = 0; first && i < 30 && now && now.rows <= 100; i++) {
    await wheel(now, 10);
    now = await listState(DOWNLOADS_SECTION);
  }
  check('Downloads: scrolling to the bottom shows the next page', now?.rows > 100,
        `${fmt(before)} → ${fmt(now)}`);
}
await key(...DOWNLOADS_KEY);  // Closes it.

finish();
