// End-to-end test of the command palette (Zen's actions in the URL bar)
// against a real build.
//
//   scripts/e2e/run.sh palette
//
// Expects Koan running off-screen with UI DevTools on UI_PORT and the
// DevTools protocol on CDP_PORT (run.sh starts it, with the profile seeded by
// scripts/e2e/prefs/palette.json: "New Split View" was passed over five
// times; Ctrl+T opens a tab). Text is typed into the omnibox as character
// events; Tab, Enter, arrows and Esc go to the browser window's widget, so
// they take the same path as real keys (pre-target handlers, focus manager,
// focused view). The rows are read from Chromium's Views popup (see rows()). At
// the end Koan is restarted on
// the same profile to check the opt-outs. Prints one PASS/FAIL line per
// check; exits non-zero on any failure.
//
// On macOS (scripts/mac/suite.sh) the URL bar opens with a click on the URL
// pill (Cmd+L is a main-menu key that CDP keys never reach), or with a real
// Cmd+L while compact mode hides the sidebar (lib/mac.mjs focusUrlBar());
// the new tab is a real Cmd+T, and the clipboard is read with pbpaste.
import { execSync, spawn } from 'node:child_process';
import { readFileSync, writeFileSync } from 'node:fs';
import { IS_MAC, createSpace, viewTree, views } from './lib/koan.mjs';
import { focusUrlBar, keyWindowReport, makeKey, realInput, realKey } from './lib/mac.mjs';

const UI_PORT = process.env.UI_PORT;
const CDP_PORT = process.env.CDP_PORT;
const sleep = ms => new Promise(r => setTimeout(r, ms));

// --- protocol helpers --------------------------------------------------------
async function connect(url) {
  const ws = new WebSocket(url);
  let id = 0;
  const pending = new Map();
  ws.onmessage = e => {
    const m = JSON.parse(e.data);
    if (m.id && pending.has(m.id)) { pending.get(m.id)(m); pending.delete(m.id); }
  };
  // Fails instead of hanging when the browser is gone.
  await new Promise((resolve, reject) => {
    ws.onopen = resolve;
    ws.onerror = () => reject(new Error(`can't connect to ${url} (did Koan crash?)`));
  });
  const send = (method, params = {}) => new Promise(resolve => {
    pending.set(++id, resolve);
    ws.send(JSON.stringify({ id, method, params }));
    setTimeout(() => resolve({ timedOut: true }), 5000);
  });
  return { send, close: () => ws.close() };
}

// Polls `get` until `ok` holds for its value (or the time is up), and
// returns the last value.
async function waitFor(get, ok, ms = 6000) {
  let value;
  for (const end = Date.now() + ms; ;) {
    value = await get();
    if (ok(value) || Date.now() > end) return value;
    await sleep(250);
  }
}

// The native UI: the browser window's widget node, the omnibox and every
// view as {cls, shown, w, h}.
async function ui() {
  const c = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await c.send('DOM.enable');
  await c.send('CSS.enable');
  const doc = (await c.send('DOM.getDocument', { depth: -1 })).result.root;
  const out = { widget: null, omnibox: null, views: [] };
  const hasBrowserView = n => (n.children ?? []).some(
      ch => (ch.attributes ?? []).includes('BrowserView') || hasBrowserView(ch));
  const walk = async (n, shown) => {
    const a = n.attributes ?? [];
    const cls = a[a.indexOf('class') + 1];
    if (n.nodeName === 'Widget' && !out.widget && hasBrowserView(n)) out.widget = n.nodeId;
    if (n.nodeName === 'View' && cls) {
      const r = await c.send('CSS.getMatchedStylesForNode', { nodeId: n.nodeId });
      const p = {};
      for (const rule of r.result?.matchedCSSRules ?? []) {
        for (const prop of rule.rule.style.cssProperties) p[prop.name] = prop.value;
      }
      shown = shown && p.Visible !== 'false';
      out.views.push({ cls, shown, w: +p.Width, h: +p.Height });
      if (cls === 'OmniboxViewViews' && !out.omnibox) out.omnibox = { nodeId: n.nodeId, text: p.Text };
    }
    for (const ch of n.children ?? []) await walk(ch, shown);
  };
  await walk(doc, true);
  c.close();
  return out;
}

async function targets() {
  return (await fetch(`http://127.0.0.1:${CDP_PORT}/json/list`)).json();
}

// Tabs, not the browser's own WebUI (the popup, the side panel...).
async function pages() {
  return (await targets()).filter(t => t.type === 'page' && !t.url.includes('.top-chrome'));
}

// (undefined for a page that closed meanwhile: the list may still name a tab
// that is closing, e.g. settingsShortcut()'s right after Target.closeTarget.
// A page still listed that can't be reached is an error: Koan may be gone.)
async function evalIn(page, expression) {
  let c;
  try {
    c = await connect(page.webSocketDebuggerUrl);
  } catch (e) {
    if (!(await targets()).some(t => t.id === page.id)) return undefined;
    throw new Error(`${e.message}, the page ${page.url}`);
  }
  const r = await c.send('Runtime.evaluate', { expression, returnByValue: true, awaitPromise: true });
  c.close();
  return r.result?.result?.value;
}

// The suggestions, from Chromium's Views popup (Koan turns the WebUI one off:
// omnibox lockdown O1): one entry per OmniboxResultView, {texts, selected,
// search, a11y, icon}. The texts are its OmniboxTextViews' (the label first:
// AutocompleteController puts a non-search match's description first, then its
// contents), `selected` is its MatchSelected property. The Views rows have
// neither icon URL, match type nor accessible label here, so `icon` marks the
// palette's own rows by their title (the titles in koan_commands.cc), `search`
// is a search suggestion's " - <engine> Search" tail, and `a11y` is the texts.
// The palette's rows are those with that mark (ours()). Written for the Mac
// harness, where the property names (MatchSelected, Text) are to be checked.
const COMMAND_TITLES = new Set(
    [...readFileSync(new URL('../../src/browser/ui/views/koan_commands.cc',
                             import.meta.url), 'utf8').matchAll(/u"([A-Z][^"]*)"/g)]
        .map(m => m[1]));
async function rows() {
  const out = [];
  let row = null;
  for (const v of await views()) {
    if (v.cls === 'OmniboxResultView') {
      row = v.shown ? { texts: [], selected: v.props?.MatchSelected === 'true' } : null;
      if (row) out.push(row);
    } else if (row && v.cls === 'OmniboxTextView' && v.shown) {
      const text = (v.props?.Text ?? '').trim();
      if (text && !/^[-\u2013\u2014]$/.test(text)) row.texts.push(text);
    }
  }
  return out.filter(r => r.texts.length).map(r => ({
    ...r,
    search: /Search$/.test(r.texts[1] ?? ''),
    a11y: r.texts.join(', '),
    icon: COMMAND_TITLES.has(r.texts[0]) ? 'data:image/png;base64,' : '',
  }));
}

const ours = rs => rs.filter(r => r.icon === 'data:image/png;base64,');
const label = row => row?.texts[0];
const indexOf = (rs, name) => rs.findIndex(r => label(r) === name);
const rowsText = rs => rs.map(r => r.texts.join(' | ')).join(' / ');

// A key for the browser window, like a real key press. The widget is looked
// up in the session that sends the key: node ids are handed out again on
// each DOM.getDocument, and the popup's rows come and go in between.
async function press(keyCode, flags = 0) {
  const c = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await c.send('DOM.enable');
  const doc = (await c.send('DOM.getDocument', { depth: -1 })).result.root;
  const hasBrowserView = n => (n.children ?? []).some(
      ch => (ch.attributes ?? []).includes('BrowserView') || hasBrowserView(ch));
  const findWidget = n => (n.nodeName === 'Widget' && hasBrowserView(n) ? n.nodeId
      : (n.children ?? []).map(findWidget).find(Boolean));
  const widget = findWidget(doc);
  for (const type of ['keyPressed', 'keyReleased']) {
    await c.send('DOM.dispatchKeyEvent', { nodeId: widget,
        event: { code: 0, flags, key: 0, isChar: false, keyCode, type } });
  }
  c.close();
}

// The omnibox's node in a UI DevTools document. Node ids are handed out in
// tree order on each DOM.getDocument, and the first keystroke can move the
// omnibox (Zen's URL bar floats on typing, adding a view before it): look it
// up in the session that uses it.
const omniboxNode = n => {
  const a = n.attributes ?? [];
  if (n.nodeName === 'View' && a[a.indexOf('class') + 1] === 'OmniboxViewViews') return n.nodeId;
  for (const c of n.children ?? []) {
    const id = omniboxNode(c);
    if (id) return id;
  }
  return null;
};

// Types into the omnibox, and waits for the box to show it.
async function type(text) {
  for (const ch of text) {
    const c = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
    await c.send('DOM.enable');
    const doc = (await c.send('DOM.getDocument', { depth: -1 })).result.root;
    await c.send('DOM.dispatchKeyEvent', { nodeId: omniboxNode(doc),
        event: { type: 'keyPressed', keyCode: 0, code: 0, flags: 0,
                 key: ch.codePointAt(0), isChar: true } });
    c.close();
  }
  const u = await waitFor(ui, u => u.omnibox?.text?.endsWith(text));
  // Text that isn't the test's (the Mac cycle 18: a name, then an address,
  // where "new s" was typed): real keys typed into Koan
  // while the suite ran. Said once per text, for the failures it explains.
  const got = u?.omnibox?.text;
  if (got !== undefined && !got.endsWith(text)) {
    console.log(`  (the URL bar holds ${JSON.stringify(got)} after typing ${JSON.stringify(text)}: ` +
                'keys from outside the test, e.g. someone at the Mac)');
  }
}

// Types `text` and waits for the popup to have settled on rows `ok` accepts.
async function suggest(text, ok) {
  await type(text);
  return waitFor(rows, rs => rs.length > 0 && ok(rs));
}

// Sends a key press to the active page; unhandled keys reach the browser's
// accelerators. Modifiers: Alt=1 Ctrl=2 Shift=8.
async function pageKey(code, modifiers, keyName = '') {
  const c = await connect((await shownPage()).webSocketDebuggerUrl);
  const base = { windowsVirtualKeyCode: code, nativeVirtualKeyCode: code, modifiers, key: keyName };
  await c.send('Input.dispatchKeyEvent', { ...base, type: 'rawKeyDown' });
  await c.send('Input.dispatchKeyEvent', { ...base, type: 'keyUp' });
  c.close();
}

// The tab on screen (a page of the window that is visible). The suite
// starts with two tabs, so pages()[0] may be the other one.
async function shownPage() {
  for (const page of await pages()) {
    if (await evalIn(page, 'document.visibilityState') === 'visible') return page;
  }
  return (await pages())[0];
}

// The URL bar, editing with the address selected (lib/mac.mjs
// focusUrlBar(): Ctrl+L, or on macOS a pill click or a real Cmd+L). A
// failure to get there is reported once per way, as it explains every
// check after it.
const urlBarFailures = new Set();
async function openUrlBar() {
  // On macOS a UI DevTools key reaches a widget's focused view only in the
  // key window (lib/mac.mjs keyWindowReport()); the checks press keys.
  if (IS_MAC) await makeKey(await shownPage(), 1500);
  const { field, how, selectedAll } = await focusUrlBar(await shownPage());
  if ((!field || !selectedAll) && !urlBarFailures.has(how)) {
    urlBarFailures.add(how);
    check(`The URL bar opens for editing, address selected (${how})`, false,
          field ? `${field.props?.SelectedRange} of ${JSON.stringify(field.props?.Text)}` : 'no URL bar');
  }
  await waitFor(ui, u => u.omnibox?.text !== undefined);
  await sleep(300);
  return how;
}

// A new tab in the active Space: Ctrl+T, or on macOS a real Cmd+T (a
// main-menu key there).
async function newTab() {
  const page = await shownPage();
  if (!IS_MAC) return pageKey(VK.T, CTRL, 't');
  if (realInput() && await makeKey(page) && await realKey('t', 'c')) return true;
  return false;
}

async function closeUrlBar() {
  await press(VK.ESC);
  await press(VK.ESC);
  await waitFor(rows, rs => rs.length === 0, 3000);
}

// Reads the clipboard by pasting (Ctrl+V) into a fresh textarea on the page;
// on macOS with pbpaste (a page's paste needs its window to be key).
async function clipboard() {
  if (IS_MAC) return execSync('pbpaste', { encoding: 'utf8' });
  const page = await shownPage();
  await evalIn(page, `(() => {
    const t = document.createElement('textarea');
    t.id = 'koan-paste';
    document.body.append(t);
    t.focus();
  })()`);
  await pageKey(86, 2, 'v');
  return waitFor(() => evalIn(page, `document.getElementById('koan-paste').value`), Boolean, 3000);
}

const compactOn = async () => (await ui()).views.find(v => v.cls === 'VerticalTabStripRegionView')?.w === 0;

// The key the settings page shows for a shortcut (koan_shortcut_table).
async function settingsShortcut(id) {
  const v = await (await fetch(`http://127.0.0.1:${CDP_PORT}/json/version`)).json();
  const b = await connect(v.webSocketDebuggerUrl);
  const { targetId } = (await b.send('Target.createTarget',
      { url: 'chrome://settings/koan/shortcuts', background: true })).result;
  const page = await waitFor(async () => (await targets()).find(t => t.id === targetId), Boolean);
  const value = await waitFor(() => evalIn(page,
      `window.koanSettingsRoot?.querySelector('#shortcut-${id}')?.value`), Boolean);
  await b.send('Target.closeTarget', { targetId });
  b.close();
  // Gone from the list before the checks look for the tab on screen.
  await waitFor(async () => (await targets()).some(t => t.id === targetId), listed => !listed,
                3000);
  return value;
}

// --- checks ------------------------------------------------------------------
let failures = 0;
function check(name, ok, detail = '') {
  console.log(`${ok ? 'PASS' : 'FAIL'}  ${name}${detail ? `  (${detail})` : ''}`);
  if (!ok) failures++;
}

const CTRL = 2, ALT = 1;
const VK = { TAB: 9, ENTER: 13, ESC: 27, DOWN: 40, BACKSPACE: 8, L: 76, N: 78, T: 84 };

const compactKey = await settingsShortcut('compact-mode-toggle');

// Typed text suggests the matching action right after the first suggestion,
// with its shortcut, its icon and a full accessible name.
await openUrlBar();
let rs = await suggest('toggle compact', rs => indexOf(rs, 'Toggle Compact Mode') >= 0);
let row = rs[indexOf(rs, 'Toggle Compact Mode')];
check('Typing suggests the matching action', !!row, rowsText(rs));
check('...right below the first suggestion', indexOf(rs, 'Toggle Compact Mode') === 1,
      `row ${indexOf(rs, 'Toggle Compact Mode')}`);
check('...with its shortcut as in the settings page', row?.texts[1] === compactKey,
      `${JSON.stringify(row?.texts)} vs ${compactKey}`);
check('...its own icon', row?.icon === 'data:image/png;base64,', JSON.stringify(row?.icon));
check('...and the shortcut in its accessible name',
      row?.a11y.includes('Toggle Compact Mode') && row?.a11y.includes(compactKey),
      JSON.stringify(row?.a11y));
await closeUrlBar();
await openUrlBar();
rs = await suggest('new', rs => ours(rs).length > 0);
check('At most three actions while typing', ours(rs).length > 0 && ours(rs).length <= 3,
      rowsText(ours(rs)));
await closeUrlBar();

// Down and Enter run it.
await openUrlBar();
await suggest('toggle compact', rs => indexOf(rs, 'Toggle Compact Mode') === 1);
await press(VK.DOWN);
check('Down selects the action', (await waitFor(rows, rs => rs[1]?.selected))[1]?.selected === true);
await press(VK.ENTER);
check('Enter runs it (compact mode on)', await waitFor(compactOn, Boolean));

// Once used, it comes first, but Enter on part of its name still searches
// (it would open a site whose address starts the same); its whole name runs
// it.
await openUrlBar();
rs = await suggest('toggle compact', rs => indexOf(rs, 'Toggle Compact Mode') >= 0);
check('A used action stays a suggestion, not the default, for part of its name',
      indexOf(rs, 'Toggle Compact Mode') === 1 && !ours(rs.slice(0, 1)).length, rowsText(rs));
await closeUrlBar();
await openUrlBar();
rs = await suggest('toggle compact mode', rs => label(rs[0]) === 'Toggle Compact Mode');
check('...but its whole name makes it the default', label(rs[0]) === 'Toggle Compact Mode',
      rowsText(rs));
await press(VK.ENTER);
check('...and Enter runs it (compact mode off)', await waitFor(compactOn, on => !on) === false);

// Addresses still open.
await openUrlBar();
await suggest('example.com/?typed', rs => rs[0]?.texts[0]?.includes('example.com'));
await press(VK.ENTER);
const url = await waitFor(async () => (await shownPage())?.url, u => u?.endsWith('?typed'));
check('A typed address opens as usual', /^https?:\/\/example\.com\/\?typed$/.test(url), url);

// Short or URL-like text suggests no actions.
await openUrlBar();
rs = await suggest('to', () => true);
check('Two characters suggest no actions', ours(rs).length === 0, rowsText(ours(rs)));
await closeUrlBar();
await openUrlBar();
rs = await suggest('print:x', () => true);
check('Protocol-like text suggests no actions', ours(rs).length === 0, rowsText(ours(rs)));
await closeUrlBar();

// A passed-over action moves down (seeded: "New Split View" five times):
// without that it would come first, as it does in Zen's list.
await openUrlBar();
rs = await suggest('new s', rs => indexOf(rs, 'New Space') >= 0 && indexOf(rs, 'New Split View') >= 0);
// ...and below the search suggestions, if the search engine sent any.
const firstSearch = rs.findIndex((r, i) => i > 1 && r.search);
check('A passed-over action moves down',
      indexOf(rs, 'New Space') === 1 && indexOf(rs, 'New Split View') > 1 &&
      (firstSearch < 0 || firstSearch < indexOf(rs, 'New Split View')), rowsText(rs));
await closeUrlBar();

// Tab in an empty URL bar lists every action; Enter runs the first only once
// two characters are typed; Tab again leaves.
await openUrlBar();
await press(VK.BACKSPACE);
await press(VK.TAB);
let u = await waitFor(ui, u => u.omnibox?.text === '>');
check('Tab in an empty URL bar switches to actions (">")', u.omnibox?.text === '>',
      JSON.stringify(u.omnibox?.text));
rs = await waitFor(rows, rs => ours(rs).length >= 6);
check('...listing actions', ours(rs).length >= 6, rowsText(rs));
check('...none of which Enter would run yet', !ours(rs.slice(0, 1)).length, rowsText(rs));
await press(VK.TAB);
u = await waitFor(ui, u => u.omnibox?.text === '');
// (The rows, which is selected, and who has the keyboard tell a Tab that
// Chromium's popup took, moving the selection, from one that went nowhere.)
check('A second Tab leaves', u.omnibox?.text === '', u.omnibox?.text === '' ? '' :
      `${JSON.stringify(u.omnibox?.text)}; rows: ${(await rows()).map(
          r => `${r.selected ? '*' : ''}${r.texts[0]}`).join(' / ')}; ${await keyWindowReport()}`);
await press(VK.TAB);
rs = await suggest('c', rs => indexOf(rs, 'Copy Current URL') >= 0);
check('One character doesn\'t pick an action', !ours(rs.slice(0, 1)).length, rowsText(rs));
// The best match, most used first (Zen's order): Toggle Compact Mode.
rs = await suggest('o', rs => ours(rs.slice(0, 1)).length > 0);
check('Two do', ours(rs.slice(0, 1)).length > 0, rowsText(rs));
rs = await suggest('py', rs => label(rs[0]) === 'Copy Current URL');
const pageUrl = (await shownPage()).url;
if (IS_MAC) execSync('pbcopy', { input: '' });
await press(VK.ENTER);
await sleep(500);
const clip = await clipboard();
check('...and Enter runs it (URL copied)', clip === pageUrl, JSON.stringify(clip));

// Availability follows the state, like Zen's: only the other appearances.
await openUrlBar();
rs = await suggest('>dark mode', rs => label(rs[0]) === 'Switch to Dark Mode');
// (No rows at all here once, on macOS, though Enter then ran the action: the
// details say whether the popup's rows were there and who had the keyboard.)
check('"Switch to Dark Mode" is offered', label(rs[0]) === 'Switch to Dark Mode',
      label(rs[0]) === 'Switch to Dark Mode' ? rowsText(rs)
          : `${rowsText(rs)}; URL bar ${JSON.stringify((await ui()).omnibox?.text)}; ` +
            `${(await views()).filter(v => v.cls === 'OmniboxResultView').length} result view(s) ` +
            `(${(await views()).filter(v => v.cls === 'OmniboxResultView' && v.shown).length} shown); ` +
            `${await keyWindowReport()}`);
await press(VK.ENTER);
await sleep(800);
await openUrlBar();
rs = await suggest('>mode', rs => indexOf(rs, 'Switch to Light Mode') >= 0);
check('...and not once dark', indexOf(rs, 'Switch to Dark Mode') < 0 &&
      indexOf(rs, 'Switch to Light Mode') >= 0, rowsText(rs));
await closeUrlBar();

// "Focus on" another Space, found by its name, announced with it. A new
// Space shows Zen's empty state: its empty tab has no row
// (KoanWorkspaceController::CreateSpace()), so Space 1 has one row, its Cmd+T
// tab, and Space 2 none.
const tabsShown = async () => (await ui()).views.filter(v => v.cls === 'TabView' && v.shown && v.h > 1).length;
const activeSpace = async () => {
  const button = (await viewTree()).find(
      v => v.cls === 'KoanSpaceButton' && v.shown && v.props.Active === 'true');
  return button ? `${button.props.Label ?? ''} ${button.props.TooltipText ?? ''}`.trim() || '?' : '(none)';
};
await createSpace(await shownPage(), 'Space 1');  // Zen's Create form
await waitFor(activeSpace, name => name.includes('Space 1'));
const opened = await newTab();          // a tab in it
const space1Tabs = await waitFor(tabsShown, n => n === 1);
await createSpace(await shownPage(), 'Space 2');  // now active
const space2 = await waitFor(activeSpace, name => name.includes('Space 2'));
const space2Tabs = await waitFor(tabsShown, n => n === 0);
const openedHow = await openUrlBar();
rs = await suggest('space 1', rs => rs.some(r => label(r) === 'Focus on'));
const focus = rs.findIndex(r => label(r) === 'Focus on' && r.texts[1]?.includes('Space 1'));
check('"Focus on" the other Space is suggested', focus > 0, rowsText(rs));
check('...announced with the Space\'s name', rs[focus]?.a11y.includes('Focus on') &&
      rs[focus]?.a11y.includes('Space 1'), JSON.stringify(rs[focus]?.a11y));
for (let i = 0; i < focus; i++) await press(VK.DOWN);
const beforeEnter = await waitFor(rows, rs => rs[focus]?.selected);
await press(VK.ENTER);
if (opened === false) {
  console.log('SKIP  ...and Enter switches to it: its tab needs real input on macOS ' +
              '(Cmd+T is a main-menu key)');
} else {
  const after = await waitFor(async () => ({ space: await activeSpace(), tabs: await tabsShown() }),
                              a => a.space.includes('Space 1') && a.tabs === space1Tabs);
  check('...and Enter switches to it', after.space.includes('Space 1') && after.tabs === space1Tabs,
        `active Space ${JSON.stringify(after.space)}, ${after.tabs} tab(s) shown, ` +
        `Space 1 had ${space1Tabs} (1 expected: its Cmd+T tab); before: ` +
        `${JSON.stringify(space2)} with ${space2Tabs} tab(s); the URL bar opened by ` +
        `${openedHow}; before Enter row ${beforeEnter.findIndex(r => r.selected)} of ${focus} ` +
        `was selected, after it row ${(await rows()).findIndex(r => r.selected)}; URL bar ` +
        `${JSON.stringify((await ui()).omnibox?.text)}; ${await keyWindowReport()}`);
}

// Folder actions (#42): "New Folder" makes one in the active Space; then
// only "Collapse All Folders" is offered, and after it only "Expand All".
const folderRows = async () =>
  (await ui()).views.filter(v => v.cls === 'KoanFolderRowView' && v.shown && v.h > 1).length;
await openUrlBar();
rs = await suggest('>new folder', rs => label(rs[0]) === 'New Folder');
check('"New Folder" is offered', label(rs[0]) === 'New Folder', rowsText(rs));
await press(VK.ENTER);
check('...and Enter makes a folder', await waitFor(folderRows, n => n === 1) === 1);
await press(VK.ESC);  // Keeps the name it starts renaming.
await sleep(500);
await openUrlBar();
rs = await suggest('>folders', rs => indexOf(rs, 'Collapse All Folders') >= 0);
check('...then "Collapse All Folders", not "Expand"',
      indexOf(rs, 'Collapse All Folders') >= 0 && indexOf(rs, 'Expand All Folders') < 0,
      rowsText(rs));
await closeUrlBar();
await openUrlBar();
rs = await suggest('>collapse all folders', rs => label(rs[0]) === 'Collapse All Folders');
await press(VK.ENTER);
await sleep(800);
await openUrlBar();
rs = await suggest('>folders', rs => indexOf(rs, 'Expand All Folders') >= 0);
check('...which leaves "Expand All Folders"',
      indexOf(rs, 'Expand All Folders') >= 0 && indexOf(rs, 'Collapse All Folders') < 0,
      rowsText(rs));
await closeUrlBar();

// Opt-outs, after a restart on the same profile: the pref stops the typed
// suggestions but not the ">" list; the flag stops both.
const args = process.env.KOAN_CHROME_ARGS.split('\n').filter(Boolean);
const profile = args.find(a => a.startsWith('--user-data-dir=')).split('=')[1];
let relaunched = null;
process.on('exit', () => relaunched?.kill());
async function restart(extraArgs, editPrefs) {
  const v = await (await fetch(`http://127.0.0.1:${CDP_PORT}/json/version`)).json();
  const b = await connect(v.webSocketDebuggerUrl);
  await b.send('Browser.close');
  b.close();
  await waitFor(() => fetch(`http://127.0.0.1:${CDP_PORT}/json/version`).then(() => true, () => false),
                up => !up, 20000);
  await sleep(2000);
  const file = `${profile}/Default/Preferences`;
  const prefs = JSON.parse(readFileSync(file, 'utf8'));
  editPrefs(prefs);
  writeFileSync(file, JSON.stringify(prefs));
  relaunched?.kill();
  // A second --disable-features would replace run.sh's: merge into it.
  const extraOff = extraArgs.filter(a => a.startsWith('--disable-features='))
      .map(a => a.slice('--disable-features='.length));
  let base = args.slice(1);
  if (extraOff.length && base.some(a => a.startsWith('--disable-features='))) {
    base = base.map(a => a.startsWith('--disable-features=') ? [a, ...extraOff].join(',') : a);
    extraArgs = extraArgs.filter(a => !a.startsWith('--disable-features='));
  }
  relaunched = spawn(args[0], [...base, ...extraArgs, 'https://example.com/'], { stdio: 'ignore' });
  await waitFor(() => fetch(`http://127.0.0.1:${CDP_PORT}/json/version`).then(() => true, () => false),
                Boolean, 30000);
  await waitFor(async () => (await pages()).length, Boolean, 15000);
  await sleep(3000);
}

await restart([], prefs => {
  prefs.koan ??= {};
  prefs.koan.command_palette = { ...prefs.koan.command_palette, suggestions: false };
});
await openUrlBar();
rs = await suggest('toggle compact', () => true);
check('With koan.command_palette.suggestions off, typing suggests no actions',
      ours(rs).length === 0, rowsText(ours(rs)));
await closeUrlBar();
await openUrlBar();
rs = await suggest('>toggle', rs => ours(rs).length > 0);
check('...but ">" still lists them', ours(rs).length > 0, rowsText(rs));
await closeUrlBar();

await restart(['--disable-features=KoanCommandPalette'], () => {});
await openUrlBar();
rs = await suggest('>toggle', () => true);
check('With the koan-command-palette flag off, there are none', ours(rs).length === 0,
      rowsText(ours(rs)));

console.log(failures ? `${failures} check(s) failed` : 'all checks passed');
process.exit(failures ? 1 : 0);
