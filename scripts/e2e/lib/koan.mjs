// Helpers for Koan's end-to-end tests: the DevTools protocol (pages, keys,
// clicks, prefs) and UI DevTools (native views). Koan runs as started by
// scripts/e2e/run.sh, with UI DevTools on UI_PORT and the DevTools protocol
// on CDP_PORT.
import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';

export const UI_PORT = process.env.UI_PORT;
export const CDP_PORT = process.env.CDP_PORT;
export const sleep = ms => new Promise(r => setTimeout(r, ms));

// --- Click points, in whole pixels.
//
// UI DevTools drops a mouse event at a fractional point without a word: the
// middle of a 29 px menu item (y + h / 2 = 34.5, since Geist became the
// native font in #519) opened nothing, and the step after it failed. So a
// point sent to UI DevTools or the DevTools protocol is built with these,
// and the senders here (mouseOn, viewEvent, rootMouse, click) round again.

// A coordinate, floored to a whole pixel.
export const whole = n => Math.floor(n);
// Half of a size (a view's w or h), floored: `view.ay + half(view.h)`.
export const half = size => Math.floor(size / 2);
// The middle of a box, in whole pixels, as {x, y}. `b` is a view from
// viewTree() (its ax/ay, in its widget's root view), from views() (x/y, in
// its widget) or a DOMRect (x/y or left/top, width/height); with
// `{ local: true }`, or without a position, the middle in the box's own
// coordinates (for viewMouse(), mouseOn() on that view).
export function centerOf(b, { local = false } = {}) {
  const w = b.w ?? b.width, h = b.h ?? b.height;
  const x = local ? 0 : b.ax ?? b.x ?? b.left ?? 0;
  const y = local ? 0 : b.ay ?? b.y ?? b.top ?? 0;
  return { x: whole(x + w / 2), y: whole(y + h / 2) };
}

// Key modifiers for Input.dispatchKeyEvent.
export const ALT = 1, CTRL = 2, META = 4, SHIFT = 8;
export const IS_MAC = process.platform === 'darwin';
// The modifier of the platform's primary shortcuts (Koan's and Chromium's
// kAccel): Cmd (META) on macOS, Ctrl elsewhere. Keys bound to Ctrl on every
// platform (Koan's Ctrl+Alt+B / Ctrl+Alt+N, Ctrl+Tab, Ctrl+PageDown) keep CTRL.
export const ACCEL = IS_MAC ? META : CTRL;

// The last DevTools calls (what a script that stops waits on): see the
// watchdog below.
const recentCalls = [];
function noteCall(what) {
  recentCalls.push(`${new Date().toISOString().slice(11, 23)} ${what}`);
  if (recentCalls.length > 6) recentCalls.shift();
}
export const lastCalls = () => recentCalls.join(' | ') || 'none';

// A WebSocket that never opens (its target gone: DevTools refuses the
// upgrade) rejects, after `openTimeout` ms at the latest, instead of
// leaving the script waiting with nothing else to do (node then exits 13,
// "unsettled top-level await", with no line saying where) or, with a
// server or another socket open, until the suite's timeout.
export async function connect(url, openTimeout = 15000) {
  noteCall(`connect ${url}`);
  const ws = new WebSocket(url);
  let id = 0;
  const pending = new Map();
  ws.onmessage = e => {
    const m = JSON.parse(e.data);
    if (m.id && pending.has(m.id)) { pending.get(m.id)(m); pending.delete(m.id); }
  };
  await new Promise((resolve, reject) => {
    // (The calls before this one, which is the last: what left the browser
    // not answering, e.g. a press that opened a native menu.)
    const before = lastCalls();
    const fail = why => {
      clearTimeout(timer);
      reject(new Error(`connect(): ${url} ${why} (the target is gone, or the browser ` +
                       `does not answer; the DevTools calls before: ${before})`));
    };
    const timer = setTimeout(() => {
      fail(`did not open in ${openTimeout} ms`);
      try { ws.close(); } catch {}
    }, openTimeout);
    ws.onopen = () => { clearTimeout(timer); resolve(); };
    ws.onerror = () => fail('failed to open');
    ws.onclose = () => fail('closed before it opened');
  });
  ws.onerror = ws.onclose = null;
  // Times out instead of hanging when a command closes this target.
  const send = (method, params = {}) => new Promise(resolve => {
    noteCall(`${method} on ${url}`);
    pending.set(++id, resolve);
    ws.send(JSON.stringify({ id, method, params }));
    setTimeout(() => resolve({ timedOut: true }), 5000);
  });
  return { send, close: () => ws.close() };
}

// The DevTools HTTP endpoint (/json/list, /json/version), with a timeout: a
// browser stuck (e.g. in a native menu's tracking loop) throws rather than
// leaving the script waiting.
async function cdpJson(endpoint) {
  noteCall(`GET /json/${endpoint}`);
  return (await fetch(`http://127.0.0.1:${CDP_PORT}/json/${endpoint}`,
                      { signal: AbortSignal.timeout(30000) })).json();
}

export async function pages() {
  return (await cdpJson('list')).filter(t => t.type === 'page');
}

// The pages now, for failure details: "url (id)" each, or why not.
export async function pageList() {
  try {
    const list = await pages();
    return list.length ? list.map(p => `${p.url} (${p.id.slice(0, 6)})`).join(' ') : 'none';
  } catch (e) {
    return `unknown (${e.message})`;
  }
}

// A script that throws (a page or view it looked up was gone) ends with a
// FAIL line naming where, which scripts/mac/suite.sh reports as the failure:
// otherwise it reports the bare error, with no line to look at.
function reportCrash(e) {
  const err = e instanceof Error ? e : new Error(String(e));
  const frames = (err.stack ?? '').split('\n').slice(1)
      .map(l => l.trim().replace(/^at /, '').replace(/file:\/\/\S*\/scripts\/e2e\//, ''))
      .filter(l => /\.m?js:\d+/.test(l)).slice(0, 4);
  console.log(`FAIL  The script stopped: ${err.message}  (at ${frames.join(' < ') || 'unknown'})`);
  console.log(err.stack ?? '');
  process.exit(1);
}
process.on('uncaughtException', reportCrash);
process.on('unhandledRejection', reportCrash);
// Node exits 13 when the script's top-level await never settles (nothing
// left that could settle it): say so, with what it last waited on, as a
// FAIL line suite.sh reports.
process.on('exit', code => {
  if (code === 13) {
    console.log(`FAIL  The script stopped: a top-level await never settled (exit 13; ` +
                `the last DevTools calls: ${lastCalls()})`);
  }
});
// The suite's timeout for this script (scripts/mac/suite.sh sets
// KOAN_E2E_SECS): 20 s before it, a script still running says what it waits
// on (the last check and DevTools calls; on macOS then whether a native menu
// holds the browser, which it closes, so the next script finds Koan free)
// and stops, instead of the bare "timed out" (the suite stops it at its
// timeout if closing the menu takes longer: the FAIL line is out first).
const SUITE_SECS = Number(process.env.KOAN_E2E_SECS || 0);
if (SUITE_SECS > 60) {
  setTimeout(async () => {
    console.log(`FAIL  The script hung: still running after ${SUITE_SECS - 20} s ` +
                `(after the check "${lastCheck || 'none'}"; the last DevTools calls: ${lastCalls()})`);
    if (IS_MAC) {
      try {
        const mac = await import('./mac.mjs');
        console.log(`  (${await mac.nativeMenuReport()})`);
        console.log(`  (the native menu ${await mac.closeNativeMenu() ? 'is closed' : 'stays open'})`);
      } catch (e) {
        console.log(`  (no native menu report: ${e.message})`);
      }
    }
    process.exit(1);
  }, (SUITE_SECS - 20) * 1000).unref();
}

export async function browserCall(method, params = {}) {
  const v = await cdpJson('version');
  const c = await connect(v.webSocketDebuggerUrl);
  const r = await c.send(method, params);
  c.close();
  return r;
}

export async function onPage(page, fn) {
  // A page looked up a moment ago can be gone (closed, its window closed)
  // or never have come: say so, with the caller's line (reportCrash()
  // prints it), not "reading 'webSocketDebuggerUrl'".
  if (!page?.webSocketDebuggerUrl) {
    throw new Error(`onPage(): no such page (${page === undefined ? 'undefined' :
        JSON.stringify(page)}); the pages now: ${await pageList()}`);
  }
  let c;
  try {
    c = await connect(page.webSocketDebuggerUrl);
  } catch (e) {
    throw new Error(`onPage(): ${e.message}; the pages now: ${await pageList()}`);
  }
  try {
    return await fn(c);
  } finally {
    c.close();
  }
}

export async function evalIn(page, expression, userGesture = false) {
  const r = await onPage(page, c => c.send('Runtime.evaluate',
      { expression, returnByValue: true, awaitPromise: true, userGesture }));
  return r.result?.result?.value;
}

// Polls `fn` until it returns something truthy; returns that, or the last
// value after `timeout` ms.
export async function waitFor(fn, timeout = 5000) {
  const end = Date.now() + timeout;
  let value;
  while (!(value = await fn()) && Date.now() < end) {
    await sleep(200);
  }
  return value;
}

// Waits until `page` has finished loading a document (an error page counts),
// and returns its text, or '' after `timeout` ms. With `since` (a value from
// markDocument()), only a document loaded after that call counts: the one a
// reload or navigation brings, not the old one.
export const markDocument = async page =>
  await evalIn(page, 'window.__koanMark = Math.random()');
export async function waitLoaded(page, { since, timeout = 15000 } = {}) {
  const old = since === undefined ? 'false' : `window.__koanMark === ${JSON.stringify(since)}`;
  return await waitFor(() => evalIn(page, `!(${old}) && document.readyState === 'complete' &&
      (document.body?.innerText ?? '')`), timeout) || '';
}

export async function front(page) {
  await onPage(page, c => c.send('Page.bringToFront'));
  await sleep(500);
}

// --- Keys.
//
// key() takes a Windows virtual key code (VK_*, ui::KeyboardCode), as every
// script passes. On Linux it sends that code as both the Windows and the
// native key code, as it always has.
//
// On macOS Chromium builds the NSEvent that the browser's shortcuts read
// from the native key code (content/browser/devtools/protocol/
// input_handler.cc: no native code, no os_event, so the key never leaves the
// page), and reads that code as a Mac virtual key code (kVK_*,
// ui/events/keycodes/keyboard_code_conversion_mac.mm), so a Windows code
// there is another key (VK_T, 84, is kVK_F5...). So on macOS key() sends the
// kVK_* code, the DOM `code`, the event's characters (`text`,
// `unmodifiedText`), and for Cmd+A/C/V/X/Z the editing command the Mac's
// key bindings would run (the page has no menu to do it).
//
// What CDP keys can't do on macOS: the main menu's key equivalents. A
// synthetic key goes to the page and then the browser window's accelerators
// (Koan's shortcut table, Chrome's global_keyboard_shortcuts_mac.mm), never
// through NSApp's main menu, so the keys only the menu bar has (Cmd+W Close
// Tab, Cmd+Shift+W Close Window, Cmd+Q Quit, Cmd+L Open Location, ...) do
// nothing. Steps that need them use the test_helper extension
// (lib/mac.mjs askTestHelper(), closeWindowOf()) or the real-input tools
// (lib/mac.mjs realKey(), #270), or skip on macOS (MAIN_MENU_ONLY_ON_MAC).
export const MAIN_MENU_ONLY_ON_MAC =
  'needs a main-menu key (Cmd+W/Cmd+Shift+W/Cmd+Q/Cmd+L), which CDP keys never reach on macOS; ' +
  'port it to the test_helper extension or real input (#270)';

// On macOS the menus Koan builds from a menu model (the sidebar's, the
// Space header's, a tab's, the Library's tab and row menus) are native
// NSMenus (MenuRunnerImplMac). UI DevTools can't see them, and while one is
// open its nested run loop keeps UI DevTools from answering, so a script
// that opens one hangs until the suite's timeout. Scripts skip those steps,
// reach the command another way, or pick the menu's items through
// Accessibility (lib/mac.mjs nativeMenu()) when NATIVE_MENUS is set.
export const NATIVE_MENUS = IS_MAC;
export const NATIVE_MENU_WHY =
  'needs a context menu, a native NSMenu on macOS that UI DevTools can\'t see or click';

// Ends a script that can't run on macOS with a SKIP (exit 77, which
// scripts/mac/suite.sh reports as SKIP, not as a pass); elsewhere nothing.
export function skipOnMac(why = MAIN_MENU_ONLY_ON_MAC) {
  if (!IS_MAC) return;
  console.log(`SKIP on macOS: ${why}`);
  process.exit(77);
}

// Windows VK -> [kVK_* (HIToolbox/Events.h), DOM code], for the keys the
// scripts use. Letters and digits are filled in below.
const MAC_KEYS = {
  8: [51, 'Backspace'], 9: [48, 'Tab'], 13: [36, 'Enter'], 27: [53, 'Escape'],
  32: [49, 'Space'], 33: [116, 'PageUp'], 34: [121, 'PageDown'], 35: [119, 'End'],
  36: [115, 'Home'], 37: [123, 'ArrowLeft'], 38: [126, 'ArrowUp'],
  39: [124, 'ArrowRight'], 40: [125, 'ArrowDown'], 46: [117, 'Delete'],
  106: [67, 'NumpadMultiply'], 186: [41, 'Semicolon'], 187: [24, 'Equal'],
  188: [43, 'Comma'], 189: [27, 'Minus'], 190: [47, 'Period'], 191: [44, 'Slash'],
  219: [33, 'BracketLeft'], 221: [30, 'BracketRight'],
};
'asdfhgzxcv_bqweryt'.split('').forEach((ch, i) => {
  if (ch !== '_') MAC_KEYS[ch.toUpperCase().charCodeAt(0)] = [i, `Key${ch.toUpperCase()}`];
});
Object.assign(MAC_KEYS, { 79: [31, 'KeyO'], 85: [32, 'KeyU'], 73: [34, 'KeyI'],
  80: [35, 'KeyP'], 76: [37, 'KeyL'], 74: [38, 'KeyJ'], 75: [40, 'KeyK'],
  78: [45, 'KeyN'], 77: [46, 'KeyM'] });
[29, 18, 19, 20, 21, 23, 22, 26, 28, 25].forEach((mac, n) =>
  (MAC_KEYS[48 + n] = [mac, `Digit${n}`]));
// The characters each non-letter key types (NSEvent characters).
const MAC_TEXT = { 8: '\x7f', 9: '\t', 13: '\r', 27: '\x1b', 32: ' ', 186: ';',
  187: '=', 188: ',', 189: '-', 190: '.', 191: '/', 219: '[', 221: ']' };
// Cmd+<key> -> the editing command macOS's key bindings send the page.
const MAC_COMMANDS = { 65: 'selectAll', 67: 'copy', 86: 'paste', 88: 'cut', 90: 'undo' };

// The Input.dispatchKeyEvent params (without `type`) for Windows key code
// `code` with `modifiers` and DOM key `keyName`.
export function keyEventParams(code, modifiers = 0, keyName) {
  if (!IS_MAC) {
    return { windowsVirtualKeyCode: code, nativeVirtualKeyCode: code, modifiers, key: keyName };
  }
  const mac = MAC_KEYS[code];
  if (!mac) throw new Error(`key(): no macOS key code for Windows key code ${code}`);
  const p = { windowsVirtualKeyCode: code, nativeVirtualKeyCode: mac[0], code: mac[1],
              modifiers, key: keyName };
  let unmodified = MAC_TEXT[code];
  if (/^Key/.test(mac[1])) unmodified = mac[1].slice(3).toLowerCase();
  if (/^Digit/.test(mac[1])) unmodified = mac[1].slice(5);
  if (unmodified !== undefined) {
    // Shift gives the capital (what Chromium's Mac key tables match); other
    // modifiers keep the plain character, as AppKit's charactersIgnoringModifiers.
    const shifted = modifiers & SHIFT && /^Key/.test(mac[1]) ? unmodified.toUpperCase() : unmodified;
    Object.assign(p, { text: shifted, unmodifiedText: unmodified });
    if (!keyName && /^(Key|Digit)/.test(mac[1])) p.key = shifted;
  }
  if ((modifiers & (META | CTRL | ALT | SHIFT)) === META && MAC_COMMANDS[code]) {
    p.commands = [MAC_COMMANDS[code]];
  }
  return p;
}

// Sends keyEventParams() for one press over CDP session `c` (a connect()):
// rawKeyDown and keyUp, as the scripts always have, but on macOS a printable
// key without Cmd/Ctrl/Option goes as keyDown so it types its text. Not
// Escape: it types nothing, and the browser runs its accelerators (the
// Library's and the URL bar's Esc, ...) for a page's unhandled rawKeyDown
// only (views::UnhandledKeyboardEventHandler).
export async function sendKey(c, code, modifiers = 0, keyName) {
  const p = keyEventParams(code, modifiers, keyName);
  const types = IS_MAC && p.text && code !== 27 && !(modifiers & (CTRL | META | ALT))
      ? 'keyDown' : 'rawKeyDown';
  await c.send('Input.dispatchKeyEvent', { ...p, type: types });
  await c.send('Input.dispatchKeyEvent', { ...p, type: 'keyUp' });
}

// Sends a key press to `page`; keys the page doesn't handle reach the
// browser's accelerators like real input (on macOS not the main menu's: see
// above).
export async function key(page, code, modifiers, keyName) {
  await onPage(page, c => sendKey(c, code, modifiers, keyName));
  await sleep(300);
}

// Clicks the element `selector` in `page` with real (trusted) mouse events.
export async function click(page, selector) {
  const box = await evalIn(page, `(() => {
    const r = document.querySelector(${JSON.stringify(selector)}).getBoundingClientRect();
    return { x: r.x, y: r.y, width: r.width, height: r.height };
  })()`).then(centerOf);
  await onPage(page, async c => {
    for (const type of ['mousePressed', 'mouseReleased']) {
      await c.send('Input.dispatchMouseEvent',
                   { type, x: box.x, y: box.y, button: 'left', clickCount: 1 });
    }
  });
  await sleep(300);
}

// The page that is showing (the active tab of its window).
export async function visiblePage() {
  for (const page of await pages()) {
    if (await evalIn(page, 'document.visibilityState') === 'visible') {
      return page;
    }
  }
  return null;
}

// Koan's panes are a section of chrome://settings (koan_settings_ui.h). In a
// settings tab, `koanSettingsRoot` is the panes' shadow root (Chromium's
// own shadow roots hide it from document.querySelector()).
//
// An expression that shows Koan's pane `id` (looks, tabs, shortcuts, agents)
// through Chromium's router, as its menu does.
export const showPane = id => `import('chrome://settings/settings.js').then(
    ({Router}) => { const r = Router.getInstance();
                    r.navigateTo(r.getRouteForPath('/koan/${id}')); })`;
// An expression for the labels of the Koan items in Chromium's menu.
export const koanMenuItems = `[...document.querySelector('settings-ui').shadowRoot
    .querySelector('#leftMenu').shadowRoot.querySelectorAll('a[id^="koan"]')]
    .map(a => a.textContent.trim())`;
// An expression that searches with Chromium's toolbar search, as typing does.
export const searchSettings = text => `import('chrome://settings/settings.js').then(
    ({Router, routes}) => Router.getInstance().navigateTo(routes.BASIC,
        new URLSearchParams({search: ${JSON.stringify(text)}})))`;

// Calls Koan's settings handler from `page` (a settings tab), as the panes
// themselves do.
export function settingsCall(page, method, ...args) {
  return evalIn(page, `import('chrome://resources/js/cr.js').then(
      m => m.sendWithPromise(${JSON.stringify(method)},
                             ...${JSON.stringify(args)}))`);
}

// A profile pref's value (its default if unset), from
// chrome://prefs-internals/<pref>.
export async function readPref(pref) {
  const target = (await browserCall('Target.createTarget',
      { url: `chrome://prefs-internals/${pref}`, background: true })).result.targetId;
  await sleep(500);
  const page = (await pages()).find(p => p.id === target);
  const text = await waitFor(() => evalIn(page, 'document.body?.innerText'));
  await browserCall('Target.closeTarget', { targetId: target });
  return JSON.parse(text);
}

// Every native view as {cls, shown, w, h, x, y, nodeId, path, props};
// `shown` includes the ancestors', x/y are in the view's widget, `path` lists
// the ancestors' classes from the widget's root view, `props` has the view's
// properties (e.g. a label's Text, a button's TooltipText).
export async function views() {
  const ui = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await ui.send('DOM.enable');
  await ui.send('CSS.enable');
  const doc = (await ui.send('DOM.getDocument', { depth: -1 })).result.root;
  const out = [];
  const walk = async (n, depth, shown, path, ox, oy) => {
    const a = n.attributes ?? [];
    const cls = a[a.indexOf('class') + 1];
    if (depth > 0 && n.nodeName === 'View' && cls) {
      const r = await ui.send('CSS.getMatchedStylesForNode', { nodeId: n.nodeId });
      const p = {};
      for (const rule of r.result?.matchedCSSRules ?? []) {
        for (const prop of rule.rule.style.cssProperties) p[prop.name] = prop.value;
      }
      shown = shown && p.Visible !== 'false';
      const v = { cls, shown, w: +p.Width, h: +p.Height, x: ox + +p.X, y: oy + +p.Y,
                  nodeId: n.nodeId, path, props: p };
      out.push(v);
      path = [...path, cls];
      ox = v.x;
      oy = v.y;
    } else if (n.nodeName === 'Widget') {
      [path, ox, oy] = [[], 0, 0];
    }
    for (const c of n.children ?? []) await walk(c, depth + 1, shown, path, ox, oy);
  };
  await walk(doc, 0, true, [], 0, 0);
  ui.close();
  return out;
}

// Just the bounds (in the parent view's coordinates) of the views of class
// `cls`: quicker than views() for timing-sensitive checks.
export async function boundsOf(cls) {
  const ui = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await ui.send('DOM.enable');
  await ui.send('CSS.enable');
  const doc = (await ui.send('DOM.getDocument', { depth: -1 })).result.root;
  const nodes = [];
  const walk = n => {
    const a = n.attributes ?? [];
    if (n.nodeName === 'View' && a[a.indexOf('class') + 1] === cls) nodes.push(n);
    for (const c of n.children ?? []) walk(c);
  };
  walk(doc);
  const out = [];
  for (const n of nodes) {
    const r = await ui.send('CSS.getMatchedStylesForNode', { nodeId: n.nodeId });
    const p = {};
    for (const rule of r.result?.matchedCSSRules ?? []) {
      for (const prop of rule.rule.style.cssProperties) p[prop.name] = prop.value;
    }
    out.push({ x: +p.X, y: +p.Y, w: +p.Width, h: +p.Height });
  }
  ui.close();
  return out;
}

// Sends a native mouse event to `view` (from views()) at `x`, `y` in its own
// coordinates. The view gets it directly; sent to a root view, it is routed
// like real input.
// Sends a mouse event to `view` (from views()), at (x, y) in it.
//
// Node ids are handed out again in tree order on each DOM.getDocument, so
// once the tree changed (a view added or removed anywhere before it) the id
// views() saw is another view's, often one of the same class: on macOS the
// sidebar's hot zone's id named the top edge's. The view is found again in
// this session, by its class and its bounds.
//
// The point is floored to whole pixels (whole(), at the top).
export async function mouseOn(view, type, x = 10, y = 10, button = 'left') {
  if (!view) throw new Error(`mouseOn(): no view to send ${type} to (not found)`);
  const ui = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await ui.send('DOM.enable');
  await ui.send('CSS.enable');
  const doc = (await ui.send('DOM.getDocument', { depth: -1 })).result.root;
  const same = [];
  const walk = n => {
    const a = n.attributes ?? [];
    if (n.nodeName === 'View' && a[a.indexOf('class') + 1] === view.cls) same.push(n.nodeId);
    for (const c of n.children ?? []) walk(c);
  };
  walk(doc);
  let nodeId = same.length === 1 ? same[0] : null;
  for (const id of same.length > 1 ? same : []) {
    const r = await ui.send('CSS.getMatchedStylesForNode', { nodeId: id });
    const p = {};
    for (const rule of r.result?.matchedCSSRules ?? []) {
      for (const prop of rule.rule.style.cssProperties) p[prop.name] = prop.value;
    }
    if (['X', 'Y', 'Width', 'Height'].every(k => p[k] === view.props?.[k])) {
      nodeId = id;
      break;
    }
  }
  await ui.send('DOM.dispatchMouseEvent', { nodeId: nodeId ?? view.nodeId,
      event: { type, x: whole(x), y: whole(y), button, wheelDirection: 'none' } });
  ui.close();
}

export const shownViews = (vs, cls) => vs.filter(v => v.cls === cls && v.shown);

// Clicks the first shown native view of class `cls` (UI DevTools; needs the
// ui-debug-tools-enable-synthetic-events feature, which run.sh enables).
export async function clickView(cls) {
  const ui = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await ui.send('DOM.enable');
  await ui.send('CSS.enable');
  const doc = (await ui.send('DOM.getDocument', { depth: -1 })).result.root;
  let target = null;
  const walk = async (n, shown) => {
    if (target) return;
    const a = n.attributes ?? [];
    if (n.nodeName === 'View' && a[a.indexOf('class') + 1]) {
      const r = await ui.send('CSS.getMatchedStylesForNode', { nodeId: n.nodeId });
      for (const rule of r.result?.matchedCSSRules ?? []) {
        for (const prop of rule.rule.style.cssProperties) {
          if (prop.name === 'Visible' && prop.value === 'false') shown = false;
        }
      }
      if (shown && a[a.indexOf('class') + 1] === cls) {
        target = n;
        return;
      }
    }
    for (const c of n.children ?? []) await walk(c, shown);
  };
  await walk(doc, true);
  for (const type of ['mousePressed', 'mouseReleased']) {
    await ui.send('DOM.dispatchMouseEvent', { nodeId: target.nodeId,
        event: { type, x: 10, y: 10, button: 'left', wheelDirection: 'none' } });
  }
  ui.close();
  await sleep(500);
}

// A view's properties (UI DevTools), within `ui`'s session.
async function viewProps(ui, nodeId) {
  const r = await ui.send('CSS.getMatchedStylesForNode', { nodeId });
  const p = {};
  for (const rule of r.result?.matchedCSSRules ?? []) {
    for (const prop of rule.rule.style.cssProperties) p[prop.name] = prop.value;
  }
  return p;
}

// The views from the root view of the widget of the view `nodeId` down to
// it, in `doc`, or null.
function viewChain(doc, nodeId) {
  const chain = [];
  const findChain = n => {
    if (n.nodeId === nodeId) {
      chain.push(n);
      return true;
    }
    for (const c of n.children ?? []) {
      if (findChain(c)) {
        chain.unshift(n);
        return true;
      }
    }
    return false;
  };
  if (!nodeId || !findChain(doc)) return null;
  // Below the widget: the views of other widgets above don't count.
  return chain.slice(chain.findLastIndex(n => n.nodeName !== 'View') + 1);
}

// Where the view `nodeId` is in its widget's root view, its size and how
// opaque it is drawn (its layer's combined opacity; 1 without a layer), or
// null.
async function rootBounds(ui, nodeId) {
  const doc = (await ui.send('DOM.getDocument', { depth: -1 })).result.root;
  const views = viewChain(doc, nodeId);
  if (!views) return null;
  let x = 0, y = 0, p = {};
  for (const n of views.slice(1)) {
    p = await viewProps(ui, n.nodeId);
    x += +p.X;
    y += +p.Y;
  }
  const opacity = p.combined_opacity ?? p.opacity;
  return { x, y, w: +p.Width, h: +p.Height,
           opacity: opacity === undefined ? 1 : +opacity };
}

// Waits until the view `nodeId` is drawn in full and has stopped moving: a
// new tab fades and slides into the tab list, and the view in its place
// moves while the list animates. A press sent before then can land outside
// the tab (View::ProcessMousePressed() shows the context menu only for a
// press that hits the view), and no menu opens (#807). True once settled.
async function waitForSettled(ui, nodeId, timeout = 5000) {
  let last = null;
  return !!await waitFor(async () => {
    const now = await rootBounds(ui, nodeId);
    const settled = now && last && now.opacity >= 1 && now.w > 0 && now.h > 0 &&
        ['x', 'y', 'w', 'h'].every(k => now[k] === last[k]);
    last = now;
    return settled;
  }, timeout);
}

// Where the view with element id `id` is: its node and position in the root
// view of its widget, or null.
async function findInMenu(ui, id) {
  const doc = (await ui.send('DOM.getDocument', { depth: -1 })).result.root;
  const search = (await ui.send('DOM.performSearch', { query: `id:${id}` })).result;
  const [itemId] = search?.resultCount ? (await ui.send('DOM.getSearchResults',
      { searchId: search.searchId, fromIndex: 0, toIndex: 1 })).result.nodeIds : [];
  const views = viewChain(doc, itemId);
  if (!views) return null;
  let x = 20, y = 0;
  for (const n of views.slice(1)) {
    const p = await viewProps(ui, n.nodeId);
    x += +p.X;
    y += +p.Y;
    if (n.nodeId === itemId) y += half(+p.Height);
  }
  return { root: views[0], x, y };
}

// Runs an item of a tab's context menu: right-clicks the tab view (`tab`:
// {nodeId} of a TabView, or {title} of the tab) and clicks the menu item
// with element id `item`, e.g. 'kKoanAddToEssentialsMenuItem' (Koan's items
// in koan_pinned_tabs.cc), first opening the submenu item `via` if given.
// Returns false if the tab or an item isn't there.
export async function tabMenuCommand(tab, item, { via } = {}) {
  let ui = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await ui.send('DOM.enable');
  await ui.send('CSS.enable');
  let doc = (await ui.send('DOM.getDocument', { depth: -1 })).result.root;
  let tabId = tab.nodeId;
  const findTitled = async (n, parent) => {
    const a = n.attributes ?? [];
    if (a[a.indexOf('class') + 1] === 'TabTitle' &&
        (await viewProps(ui, n.nodeId)).Text === tab.title) {
      return parent.nodeId;
    }
    for (const c of n.children ?? []) {
      const found = await findTitled(c, n.nodeName === 'View' ? n : parent);
      if (found) return found;
    }
    return null;
  };
  tabId ??= await findTitled(doc, null);
  if (!tabId) {
    ui.close();
    return false;
  }
  // The menu, in a later document: a new widget. (UI DevTools serves one
  // client at a time: each look is its own connection.)
  const menuOpen = () => waitFor(async () => {
    const c = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
    try {
      await c.send('DOM.enable');
      await c.send('CSS.enable');
      const doc = (await c.send('DOM.getDocument', { depth: -1 })).result.root;
      const isMenu = n => {
        const a = n.attributes ?? [];
        return a[a.indexOf('class') + 1] === 'MenuHostRootView' ||
               (n.children ?? []).some(isMenu);
      };
      return isMenu(doc);
    } finally {
      c.close();
    }
  }, 4000);
  // Right-clicks the tab once it has settled; a press that still missed it
  // (the list moved again) is sent once more.
  let opened = false;
  for (let attempt = 0; attempt < 2 && !opened; attempt++) {
    if (attempt) {
      ui = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
      await ui.send('DOM.enable');
      await ui.send('CSS.enable');
    }
    await waitForSettled(ui, tabId);
    for (const type of ['mousePressed', 'mouseReleased']) {
      await ui.send('DOM.dispatchMouseEvent', { nodeId: tabId,
          event: { type, x: 20, y: 10, button: 'right', wheelDirection: 'none' } });
    }
    ui.close();
    opened = !!await menuOpen();
  }
  if (!opened) {
    check(`tabMenuCommand(): a right-click on the tab opened its menu`, false,
          `no menu after two right-clicks on ${JSON.stringify(tab)}`);
    return false;
  }
  await sleep(500);

  ui = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await ui.send('DOM.enable');
  await ui.send('CSS.enable');
  if (via) {
    // Pointing at a submenu item opens it.
    const parent = await findInMenu(ui, via);
    if (!parent) {
      ui.close();
      return false;
    }
    await ui.send('DOM.dispatchMouseEvent', { nodeId: parent.root.nodeId,
        event: { type: 'mouseMoved', x: parent.x, y: parent.y, button: 'none',
                 wheelDirection: 'none' } });
    await sleep(1500);
  }
  const found = await findInMenu(ui, item);
  if (!found) {
    ui.close();
    return false;
  }
  for (const type of ['mousePressed', 'mouseReleased']) {
    await ui.send('DOM.dispatchMouseEvent', { nodeId: found.root.nodeId,
        event: { type, x: whole(found.x), y: whole(found.y), button: 'left',
                 wheelDirection: 'none' } });
  }
  ui.close();
  await sleep(1500);
  // The click must have run the item: its menu closes. (A dropped click left
  // it open, and the caller's next check failed with no word why.)
  const stillOpen = await waitFor(async () => {
    const c = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
    try {
      await c.send('DOM.enable');
      await c.send('CSS.enable');
      return await findInMenu(c, item) ? null : 'closed';
    } finally {
      c.close();
    }
  }, 3000) === null;
  if (stillOpen) {
    check(`tabMenuCommand(): the click on ${item} ran it (its menu closed)`, false,
          `the menu stayed open at (${found.x}, ${found.y}) in its root view: a dropped click`);
    return false;
  }
  return true;
}

// Number of shown views of class `cls`.
export async function countViews(cls) {
  return shownViews(await views(), cls).length;
}

// Every native view as {cls, nodeId, shown, x, y, w, h, ax, ay, widget,
// path, props}: (ax, ay) is its position in its widget's root view, `path`
// the class names of its ancestors in that widget, `props` its UI DevTools
// properties (Visible, Text, TooltipText, ...).
export async function viewTree() {
  const ui = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await ui.send('DOM.enable');
  await ui.send('CSS.enable');
  const doc = (await ui.send('DOM.getDocument', { depth: -1 })).result.root;
  const out = [];
  let widget = 0;
  // (Each view's widget's name and its place among the widgets of that name:
  // lib/mac.mjs rootMouse() finds the widget again in a later document.)
  const named = {};
  let wname = '', wn = 0;
  const walk = async (n, shown, path, ox, oy) => {
    const a = n.attributes ?? [];
    const cls = a[a.indexOf('class') + 1];
    if (n.nodeName === 'Widget') {
      widget++;
      wname = a[a.indexOf('name') + 1] ?? '';
      wn = named[wname] = (named[wname] ?? -1) + 1;
      path = [];
      ox = 0;
      oy = 0;
    } else if (n.nodeName === 'View' && cls) {
      const r = await ui.send('CSS.getMatchedStylesForNode', { nodeId: n.nodeId });
      const p = {};
      for (const rule of r.result?.matchedCSSRules ?? []) {
        for (const prop of rule.rule.style.cssProperties) p[prop.name] = prop.value;
      }
      shown = shown && p.Visible !== 'false';
      // A widget's root view is at its origin.
      if (path.length) {
        ox += +p.X;
        oy += +p.Y;
      }
      out.push({ cls, nodeId: n.nodeId, shown, x: +p.X, y: +p.Y, w: +p.Width,
                 h: +p.Height, ax: ox, ay: oy, widget, wname, wn, path, props: p });
      path = [...path, cls];
    }
    for (const c of n.children ?? []) await walk(c, shown, path, ox, oy);
  };
  await walk(doc, true, [], 0, 0);
  ui.close();
  return out;
}

// The UI DevTools properties (Width, Visible, ...) of the `n`th view of
// class `cls` in the document now (viewTree() order), or null if there is no
// such view. Reads that one view only, so it is quick enough to sample
// something that lasts under a second, which a whole viewTree() (seconds on
// a busy machine) is not. (By class, not node id: a new connection numbers
// the nodes again, so an id from an older tree can name another view once
// views come or go.)
export async function propsOf(cls, n = 0) {
  const ui = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  try {
    await ui.send('DOM.enable');
    await ui.send('CSS.enable');
    const doc = (await ui.send('DOM.getDocument', { depth: -1 })).result?.root;
    const nodes = [];
    const walk = node => {
      const a = node.attributes ?? [];
      if (node.nodeName === 'View' && a[a.indexOf('class') + 1] === cls) nodes.push(node);
      for (const c of node.children ?? []) walk(c);
    };
    if (doc) walk(doc);
    if (!nodes[n]) return null;
    const r = await ui.send('CSS.getMatchedStylesForNode', { nodeId: nodes[n].nodeId });
    const p = {};
    for (const rule of r.result?.matchedCSSRules ?? []) {
      for (const prop of rule.rule.style.cssProperties) p[prop.name] = prop.value;
    }
    return p;
  } finally {
    ui.close();
  }
}

// The texts of the toast's labels (KoanToastView), [] while none shows.
// Quicker than viewTree(), which reads every view's properties: that can
// take longer than the toast stays (2.4 s, koan_toast.h) on a busy machine.
export async function toastTexts() {
  const ui = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  try {
    await ui.send('DOM.enable');
    await ui.send('CSS.enable');
    const doc = (await ui.send('DOM.getDocument', { depth: -1 })).result?.root;
    const labels = [];
    const walk = (n, inToast) => {
      const a = n.attributes ?? [];
      const cls = n.nodeName === 'View' ? a[a.indexOf('class') + 1] : undefined;
      if (inToast && cls === 'Label') labels.push(n.nodeId);
      for (const c of n.children ?? []) walk(c, inToast || cls === 'KoanToastView');
    };
    if (doc) walk(doc, false);
    const texts = [];
    for (const nodeId of labels) {
      const r = await ui.send('CSS.getMatchedStylesForNode', { nodeId });
      for (const rule of r.result?.matchedCSSRules ?? []) {
        for (const p of rule.rule.style.cssProperties) {
          if (p.name === 'Text' && p.value) texts.push(p.value);
        }
      }
    }
    return texts;
  } finally {
    ui.close();
  }
}

// Sends a native event to a view from viewTree() (UI DevTools); `method` is
// DOM.dispatchMouseEvent or DOM.dispatchKeyEvent. Fire-and-forget when
// `wait` is false.
export async function viewEvent(view, method, event, wait = true) {
  if (!view?.nodeId) {
    throw new Error(`viewEvent(): no view to send ${method} ${event?.type} to (not found)`);
  }
  const ui = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await ui.send('DOM.enable');
  await ui.send('DOM.getDocument', { depth: -1 });
  // (Whole pixels for a mouse event: see whole().)
  if (method === 'DOM.dispatchMouseEvent' && typeof event?.x === 'number') {
    event = { ...event, x: whole(event.x), y: whole(event.y) };
  }
  const p = ui.send(method, { nodeId: view.nodeId, event });
  if (wait) await p;
  ui.close();
}

// A plain key (Enter, Esc, arrows) to the innermost widget holding a view of
// class `cls` (a browser window's: BrowserView; the theme picker's:
// KoanThemePickerView), like a real key press: the widget's focus manager,
// then its focused view and that view's pre-target handlers. The widget is
// looked up in the session that sends the key: node ids are handed out
// again on each DOM.getDocument, and the URL bar's suggestion rows come and
// go in between. Whether there was such a widget.
export async function keyToWidget(cls, keyCode) {
  const c = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await c.send('DOM.enable');
  const doc = (await c.send('DOM.getDocument', { depth: -1 })).result.root;
  const holds = n => (n.attributes ?? []).includes(cls) || (n.children ?? []).some(holds);
  const find = n => {
    for (const child of n.children ?? []) {
      const inner = find(child);
      if (inner) return inner;
    }
    return n.nodeName === 'Widget' && holds(n) ? n.nodeId : null;
  };
  const widget = find(doc);
  for (const type of widget ? ['keyPressed', 'keyReleased'] : []) {
    await c.send('DOM.dispatchKeyEvent', { nodeId: widget,
        event: { type, keyCode, code: 0, flags: 0, key: 0, isChar: false } });
  }
  c.close();
  return !!widget;
}

// A key press (keyPressed only, as viewEvent() sends one) on the first view
// of class `cls`, inside a view of class `inside` if given, looked up in the
// session that sends it. A view read from viewTree() before can't be used for
// this when widgets come and go: each DOM.getDocument numbers the widgets
// first, then their views, so one more or one fewer widget (a bubble
// closing, a tooltip, the toast) moves every view's node id, and the key
// goes to the view next to it (#600). Whether there was such a view.
export async function keyToView(cls, keyCode, { inside } = {}) {
  const c = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await c.send('DOM.enable');
  const doc = (await c.send('DOM.getDocument', { depth: -1 })).result.root;
  const classOf = n => {
    const a = n.attributes ?? [];
    return n.nodeName === 'View' ? a[a.indexOf('class') + 1] : undefined;
  };
  const find = (n, within) => {
    within = within || !inside || classOf(n) === inside;
    if (within && classOf(n) === cls) return n.nodeId;
    for (const child of n.children ?? []) {
      const found = find(child, within);
      if (found) return found;
    }
    return null;
  };
  const view = find(doc, false);
  if (view) {
    await c.send('DOM.dispatchKeyEvent', { nodeId: view,
        event: { type: 'keyPressed', keyCode, code: 0, flags: 0, key: 0, isChar: false } });
  }
  c.close();
  return !!view;
}

export const viewMouse = (view, type, x, y, button = 'left', wheelDirection = 'none') =>
  viewEvent(view, 'DOM.dispatchMouseEvent', { type, x, y, button, wheelDirection });

// Types `text` into a Textfield from viewTree() (char events), then presses
// `keyCode` (if any) on it.
export async function typeInto(view, text, keyCode = 0) {
  for (const ch of text) {
    await viewEvent(view, 'DOM.dispatchKeyEvent', { type: 'keyPressed',
      keyCode: ch.codePointAt(0), code: 0, flags: 0, key: ch.codePointAt(0),
      isChar: true });
  }
  if (keyCode) {
    await viewEvent(view, 'DOM.dispatchKeyEvent', { type: 'keyPressed', keyCode,
      code: 0, flags: 0, key: 0, isChar: false });
  }
  await sleep(1200);
}

// The open menus, one {root, items} per menu widget, items in order
// (separators left out). Menus take input through their root view.
export function openMenus(vs) {
  const byWidget = new Map();
  for (const v of vs.filter(v => v.cls === 'MenuItemView' && v.path.includes('SubmenuView'))) {
    if (!byWidget.has(v.widget)) byWidget.set(v.widget, []);
    byWidget.get(v.widget).push(v);
  }
  return [...byWidget.entries()].map(([widget, items]) => ({
    root: vs.find(v => v.widget === widget && v.cls === 'MenuHostRootView'),
    items,
  }));
}

// Hovers (`types` = ['mouseMoved']) or picks a menu item, at its position
// in the menu's root view. (Needs a sized headless screen, see
// koan_test_env.sh: menus are clamped to the screen.)
// The events go, in one session, to the menu's root view as that session
// numbers it (lib/mac.mjs rootMouse()): UI DevTools numbers the nodes again
// on each DOM.getDocument, and on Linux a window that came or went since the
// menu was read (a toast, the loading indicator: child windows of the
// browser's, ahead of the menu's) moves the menu root's number, so the
// events went to another view and the menu stayed open.
//
// A press (in `types`) must do something: the open menus change (a submenu
// opens, or the menu closes as its command runs). If they stay as they were the
// click was dropped (it went to a fractional point, or to another view), and
// a failed check says so instead of a later check failing for no clear
// reason. Whether the click took effect (a hover alone: true).
export async function menuMouse(menu, item,
                                types = ['mouseMoved', 'mousePressed', 'mouseReleased']) {
  // (lib/mac.mjs imports this file: imported when called, not at load.)
  const { rootMouse } = await import('./mac.mjs');
  const pressed = types.includes('mousePressed') || types.includes('mouseReleased');
  const before = pressed ? menuShape(await viewTree()) : null;
  await rootMouse(menu.root, types, item.ax + 8, item.ay + half(item.h));
  await sleep(1200);
  if (!pressed) return true;
  const error = await menuClickError(before, viewTree);
  if (error) {
    check(`menuMouse(): the click on the menu item at y ${item.ay + half(item.h)} took effect`,
          false, error);
  }
  return !error;
}

// What menus are open, from views() or viewTree(): the number of items of
// each menu widget (a widget's root view has an empty `path`), e.g. '9,4'
// with a submenu open, '' with none.
export function menuShape(vs) {
  const menus = [];
  let items = 0;
  for (const v of vs) {
    if (!v.path.length) {
      if (items) menus.push(items);
      items = 0;
    } else if (v.cls === 'MenuItemView' && v.path.includes('SubmenuView')) {
      items++;
    }
  }
  if (items) menus.push(items);
  return menus.join(',');
}

// After a click on a menu item: null once the open menus differ from
// `before` (menuShape()) — a submenu opened, or the menu closed — or, if
// they stayed the same for `timeout` ms, what went wrong. `read` lists the
// views (views or viewTree).
export async function menuClickError(before, read = views, timeout = 3000) {
  const changed = await waitFor(async () => menuShape(await read()) !== before, timeout);
  return changed ? null
      : `the click did nothing: the menus stayed open as they were (${before || 'none'} items) ` +
        'and no submenu opened (a dropped click: a fractional point, or the wrong view?)';
}

// Picks the menu items at `indices` in turn, each in the newest (sub)menu,
// by position (UI DevTools can't read their labels: MenuItemView paints
// them): points at the item, waits, and clicks it, in the menu's root view.
// Each click must open a submenu or close the menu (menuClickError()).
// Returns what went wrong, or null.
export async function pickMenu(...indices) {
  for (const [step, index] of indices.entries()) {
    const vs = await views();
    // The newest widget with menu items: its root view, and its items.
    const widgets = [];
    for (const v of vs) {
      if (!v.path.length) widgets.push({ root: v, items: [] });
      else if (v.cls === 'MenuItemView' && v.path.includes('SubmenuView')) widgets.at(-1)?.items.push(v);
    }
    const menu = widgets.findLast(w => w.items.length);
    if (!menu?.items.length) return `no menu open for item ${index} (step ${step + 1})`;
    const item = menu.items[index];
    if (!item) return `no item ${index} of ${menu.items.length} (step ${step + 1})`;
    const before = menuShape(vs);
    const at = [item.x - menu.root.x + 10, item.y - menu.root.y + half(item.h)];
    await mouseOn(menu.root, 'mouseMoved', ...at);
    await sleep(600);
    await mouseOn(menu.root, 'mousePressed', ...at);
    await mouseOn(menu.root, 'mouseReleased', ...at);
    const error = await menuClickError(before);
    if (error) return `item ${index} (step ${step + 1}, at ${at.join(', ')}): ${error}`;
    await sleep(800);
  }
  return null;
}

// Opens Zen's Create-a-Space form (Ctrl+Alt+N, Ctrl on macOS too) in
// `page`'s window. On macOS a CDP key reaches Koan's shortcuts only in the key
// window (CommandDispatcher's redispatchKeyEvent: drops it for any other,
// crbug.com/514063409), and a window CDP opened isn't made key: the page's
// window is made key first, and with real input the key is a real one if the
// CDP key opened nothing. Returns {field, how, why}: the form's name field
// (viewTree()) or null, how the key went, and why there's no form.
export async function openSpaceForm(page) {
  const formField = async () => (await viewTree()).find(
      v => v.cls === 'Textfield' && v.shown && v.path.includes('KoanSpaceCreationView'));
  if (!page) {
    return { field: null, how: '', why: `no page to send Ctrl+Alt+N to; pages: ${await pageList()}` };
  }
  if (!IS_MAC) {
    await key(page, 78, CTRL | ALT, 'n');
    const field = await waitFor(formField);
    return { field: field || null, how: 'Ctrl+Alt+N', why: field ? '' : 'no form' };
  }
  // (lib/mac.mjs imports this file: imported when called, not at load.)
  const mac = await import('./mac.mjs');
  const shown = await mac.shownTabOf(page) ?? page;
  const focused = await mac.makeKey(shown);
  await key(shown, 78, CTRL | ALT, 'n');
  let field = await waitFor(formField, 3000);
  let how = `a CDP Ctrl+Option+N${focused ? '' : ' (the window never got the focus)'}`;
  if (!field && mac.realInput() && await mac.realKey('n', 'ka', 800)) {
    how += ', then a real one';
    field = await waitFor(formField, 3000);
  }
  return { field: field || null, how,
           why: field ? '' : `no form after ${how}; ${await mac.keyWindowReport()}` };
}

// Creates a Space named `name` with Zen's Create-a-Space form (Ctrl+Alt+N
// from `page`, the name, Enter). Whether the form came up; why not is printed.
export async function createSpace(page, name) {
  const { field, why } = await openSpaceForm(page);
  if (!field) {
    console.log(`  (createSpace(${JSON.stringify(name)}): ${why})`);
    return false;
  }
  await typeInto(field, name, 13);
  return true;
}

// Each window's Space tint (its user colour override, an ARGB number; 0 for
// none: Zen's default theme or the tint off), in viewTree() order, read from
// KoanSpaceBarView's WindowTint property. A Space's colour never becomes the
// profile's (`browser.theme.user_color2` stays the user's).
export async function windowTints() {
  return (await viewTree()).filter(v => v.cls === 'KoanSpaceBarView')
      .map(v => Number(v.props.WindowTint ?? 0));
}

let failures = 0;
let lastCheck = '';
export function check(name, ok, detail = '') {
  lastCheck = name;
  console.log(`${ok ? 'PASS' : 'FAIL'}  ${name}${detail ? `  (${detail})` : ''}`);
  if (!ok) failures++;
}

export function finish() {
  console.log(failures ? `${failures} check(s) failed` : 'all checks passed');
  process.exit(failures ? 1 : 0);
}

// Sets a pref through a page opened in the background, then closes it:
// a Koan pref with a settings row (Koan's settings handler), or one
// of Chromium's (chrome://settings).
async function setPrefThrough(url, expression) {
  const targetId = (await browserCall('Target.createTarget',
      { url, background: true })).result.targetId;
  const page = await waitFor(async () => (await pages()).find(p => p.id === targetId));
  const value = await waitFor(() => evalIn(page, expression));
  await browserCall('Target.closeTarget', { targetId });
  await sleep(500);
  return value;
}
export const setKoanPref = (pref, value) => setPrefThrough('chrome://settings/koan/looks',
    `import('chrome://resources/js/cr.js').then(m => m.sendWithPromise(
         'koanSetPref', ${JSON.stringify(pref)}, ${JSON.stringify(value)}))`);
export const setChromePref = (pref, value) => setPrefThrough('chrome://settings',
    `new Promise(r => chrome.settingsPrivate.setPref(${JSON.stringify(pref)},
         ${JSON.stringify(value)}, '', r))`);

// Right-clicks an empty part of the sidebar (through the window's root view,
// so the click is routed like a real one), then picks the menu items at
// `indices` in turn, each in the newest (sub)menu (pickMenu()). Returns what
// went wrong, or null.
export async function sidebarMenu(...indices) {
  const vs = await views();
  const strip = vs.find(v => v.cls === 'VerticalTabStripRegionView' && v.shown);
  const root = vs.find(v => v.cls === 'BrowserRootView' && v.shown);
  if (!strip || !root) {
    return 'no sidebar';
  }
  const x = strip.x + half(strip.w), y = strip.y + strip.h - 120;
  await mouseOn(root, 'mousePressed', x, y, 'right');
  await mouseOn(root, 'mouseReleased', x, y, 'right');
  await sleep(800);
  return pickMenu(...indices);
}

// With SHOTS=<dir>, run.sh dumps each window's latest frame into
// <dir>/frames; this copies the browser window's (the biggest) to
// <dir>/<name>.png.
export function saveShot(name) {
  if (!process.env.SHOTS) {
    return;
  }
  const dir = path.join(process.env.SHOTS, 'frames');
  const file = fs.readdirSync(dir).filter(f => f.endsWith('.png'))
      .map(f => path.join(dir, f))
      .sort((a, b) => fs.statSync(b).size - fs.statSync(a).size)[0];
  if (file) {
    fs.copyFileSync(file, path.join(process.env.SHOTS, `${name}.png`));
  }
}

// The latest frame of the browser window (the biggest dump), decoded:
// {width, height, pixel(x, y) -> [r, g, b]}. 8-bit RGB(A) PNGs only.
export function windowFrame() {
  const dir = process.env.KOAN_DUMP_DIR;
  const file = fs.readdirSync(dir).filter(f => f.endsWith('.png'))
      .map(f => path.join(dir, f))
      .sort((a, b) => fs.statSync(b).size - fs.statSync(a).size)[0];
  return decodePng(file);
}

// A PNG file decoded: {width, height, pixel(x, y) -> [r, g, b]}. 8-bit,
// non-interlaced RGB(A) only (it throws on others).
export function decodePng(file) {
  const png = fs.readFileSync(file);
  let pos = 8, width = 0, height = 0, channels = 0;
  const data = [];
  while (pos < png.length) {
    const length = png.readUInt32BE(pos);
    const type = png.toString('ascii', pos + 4, pos + 8);
    const chunk = png.subarray(pos + 8, pos + 8 + length);
    if (type === 'IHDR') {
      width = chunk.readUInt32BE(0);
      height = chunk.readUInt32BE(4);
      channels = chunk[9] === 6 ? 4 : 3;
      if (chunk[8] !== 8 || ![2, 6].includes(chunk[9]) || chunk[12] !== 0) {
        throw new Error(`decodePng: ${file} is not an 8-bit non-interlaced RGB(A) PNG`);
      }
    } else if (type === 'IDAT') {
      data.push(chunk);
    }
    pos += 12 + length;
  }
  const raw = zlib.inflateSync(Buffer.concat(data));
  const stride = width * channels;
  const out = Buffer.alloc(stride * height);
  for (let y = 0; y < height; y++) {
    const filter = raw[y * (stride + 1)];
    for (let x = 0; x < stride; x++) {
      const v = raw[y * (stride + 1) + 1 + x];
      const a = x >= channels ? out[y * stride + x - channels] : 0;
      const b = y > 0 ? out[(y - 1) * stride + x] : 0;
      const c = x >= channels && y > 0 ? out[(y - 1) * stride + x - channels] : 0;
      const p = a + b - c;
      const pa = Math.abs(p - a), pb = Math.abs(p - b), pc = Math.abs(p - c);
      const paeth = pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
      out[y * stride + x] = (v + [0, a, b, (a + b) >> 1, paeth][filter]) & 0xff;
    }
  }
  return {
    width, height,
    pixel: (x, y) => [...out.subarray(y * stride + x * channels,
                                      y * stride + x * channels + 3)],
  };
}
