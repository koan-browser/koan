// End-to-end test of the close-tab key over the floating URL bar (#862): with
// the bar open for a new tab that doesn't exist yet (Ctrl+T, the sidebar's
// "+ New Tab"), Ctrl+W / Cmd+W closes the bar, as Esc does, and every tab
// stays, also when Ctrl+W follows Ctrl+T before the shell has drawn the bar;
// once the bar is gone (Esc, a click on the page, Enter on a URL), the key
// closes the active tab again; with the bar open over an existing tab
// (Ctrl+L), the key still closes that tab; another window's key closes that
// window's tab. Keys go over CDP to the target that has focus (the page for
// Ctrl+T and Ctrl+L, the shell for the keys typed in the bar), as real keys
// would; the core runs them through its accelerators either way.
//
//   scripts/e2e/run.sh close_tab_new_tab_bar
//
// macOS: Cmd+W and Cmd+T are menu keys there, which CDP keys don't reach;
// scripts/mac/close_tab_new_tab_bar/close_tab_new_tab_bar.mjs runs
// File > New Tab and File > Close Tab instead, and the keys are checked by
// hand.
import { ACCEL, IS_MAC, browserCall, check, connect, evalIn, finish, key, keyEventParams, pages,
         sendKey, sleep, waitFor } from './lib/koan.mjs';

if (IS_MAC) {
  console.log('SKIP close_tab_new_tab_bar: Cmd+T and Cmd+W are menu keys on macOS; ' +
              'see scripts/mac/close_tab_new_tab_bar/close_tab_new_tab_bar.mjs');
  process.exit(0);
}

const VK_T = 84, VK_W = 87, VK_L = 76, VK_ESC = 27, VK_ENTER = 13;
const CDP = `http://127.0.0.1:${process.env.CDP_PORT}`;

async function shellTargets() {
  const list = await (await fetch(`${CDP}/json/list`)).json();
  return list.filter(t => t.type === 'browser_ui' && t.url.startsWith('chrome://webui-browser'));
}
// The first window's shell; `shellId` pins it once a second window opens.
let shellId;
async function shellTarget() {
  const all = await shellTargets();
  return shellId ? all.find(t => t.id === shellId) : all[0];
}

// Runs `expression` in the document of shell `target` (the first window's).
async function inShell(expression, target) {
  const c = await connect((target ?? await shellTarget()).webSocketDebuggerUrl);
  try {
    const r = await c.send('Runtime.evaluate',
        { expression, returnByValue: true, awaitPromise: true, userGesture: true });
    return r.result?.result?.value;
  } finally {
    c.close();
  }
}

const APP = `document.querySelector('webui-browser-app').shadowRoot`;
// Whether the bar floats, and whether it is open for a new tab.
const barState = target => inShell(`(() => {
  const root = ${APP};
  return {floating: root.querySelector('#addressBox').matches(':popover-open'),
          newTab: root.querySelector('#address').newTabMode};
})()`, target);
const closedBar = async () => {
  const s = await barState();
  return s && !s.floating && !s.newTab;
};

// Sends `presses` ([code, modifiers, key]) to the shell, one after another
// with no wait between them, then waits for the browser to run them.
async function shellKeys(presses, target) {
  const c = await connect((target ?? await shellTarget()).webSocketDebuggerUrl);
  try {
    for (const [code, modifiers, name] of presses) {
      await sendKey(c, code, modifiers, name);
    }
  } finally {
    c.close();
  }
  await sleep(500);
}
const shellKey = (code, modifiers = ACCEL, name, target) =>
  shellKeys([[code, modifiers, name]], target);

// run.sh opens https://example.com/ and https://example.com/?two; the test
// opens more as it closes them.
const count = async () => (await pages()).length;
// The active tab of the first window: the one whose page is shown.
async function active() {
  for (const p of await pages()) {
    if (await evalIn(p, 'document.visibilityState') === 'visible') return p;
  }
}
let made = 0;
async function newPage(newWindow = false) {
  const { result } = await browserCall('Target.createTarget',
      { url: `data:text/html,<title>extra ${++made}</title>extra ${made}`, newWindow });
  await sleep(1000);
  return result?.targetId;
}
// At least `n` tabs, so a step that closes one has one to close.
async function atLeast(n) {
  while (await count() < n) await newPage();
}

check('The shell is a DevTools target', !!(await shellTarget()));
shellId = (await shellTarget()).id;
check('Both test pages are open', await count() === 2, await count());

// 1. Ctrl+T from the page, then Ctrl+W in the bar: no tab closes.
await key(await active(), VK_T, ACCEL, 't');
const opened = await waitFor(async () => (await barState())?.newTab, 3000);
check('Ctrl+T floats the URL bar for a new tab', !!opened, JSON.stringify(await barState()));
let before = await count();
await shellKey(VK_W);
check('Ctrl+W over the new-tab bar closes no tab', await count() === before, await count());
check('...and closes the bar and leaves new-tab mode', await closedBar(),
      JSON.stringify(await barState()));

// 2. The sidebar's "+ New Tab", then Ctrl+W: no tab closes.
await atLeast(2);
await inShell(`${APP}.querySelector('#tabstrip').shadowRoot
    .querySelector('#newTabButton').click()`);
const fromRow = await waitFor(async () => (await barState())?.newTab, 3000);
check('"+ New Tab" floats the URL bar for a new tab', !!fromRow, JSON.stringify(await barState()));
before = await count();
await shellKey(VK_W);
check('Ctrl+W over the bar from "+ New Tab" closes no tab', await count() === before,
      await count());
check('...and closes the bar and leaves new-tab mode', await closedBar(),
      JSON.stringify(await barState()));

// 3. The race: Ctrl+T and Ctrl+W back to back, before the shell can have
// said the bar is open. The core takes it as open from Ctrl+T on.
await atLeast(2);
before = await count();
{
  // Both presses are on the wire before the browser acknowledges either (an
  // awaited key would wait for the shell's renderer to ack its keyUp, by when
  // the shell may have answered).
  const c = await connect((await shellTarget()).webSocketDebuggerUrl);
  try {
    const t = keyEventParams(VK_T, ACCEL, 't'), w = keyEventParams(VK_W, ACCEL, 'w');
    await Promise.all([
      c.send('Input.dispatchKeyEvent', { ...t, type: 'rawKeyDown' }),
      c.send('Input.dispatchKeyEvent', { ...w, type: 'rawKeyDown' }),
      c.send('Input.dispatchKeyEvent', { ...w, type: 'keyUp' }),
      c.send('Input.dispatchKeyEvent', { ...t, type: 'keyUp' }),
    ]);
  } finally {
    c.close();
  }
}
await sleep(1000);
check('Ctrl+T then Ctrl+W at once closes no tab', await count() === before, await count());
check('...and leaves the bar closed', await waitFor(closedBar, 3000),
      JSON.stringify(await barState()));

// 4. The bar gone, Ctrl+W closes the active tab again: after Esc...
await atLeast(3);
await key(await active(), VK_T, ACCEL, 't');
check('Ctrl+T floats the bar (before Esc)',
      !!await waitFor(async () => (await barState())?.newTab, 3000));
await shellKey(VK_ESC, 0, 'Escape');
check('Esc closes the bar and leaves new-tab mode', await waitFor(closedBar, 3000),
      JSON.stringify(await barState()));
before = await count();
await shellKey(VK_W);
check('Ctrl+T, Esc, then Ctrl+W closes the active tab',
      await waitFor(async () => await count() === before - 1, 3000), await count());

// ...after a click on the page...
await atLeast(3);
await key(await active(), VK_T, ACCEL, 't');
check('Ctrl+T floats the bar (before the click)',
      !!await waitFor(async () => (await barState())?.newTab, 3000));
// A real click, through the shell's widget, in the middle of the page.
{
  const c = await connect((await shellTarget()).webSocketDebuggerUrl);
  try {
    const at = await inShell(`(() => {
      const r = ${APP}.querySelector('#contentRegion').getBoundingClientRect();
      return {x: Math.floor(r.x + r.width / 2), y: Math.floor(r.y + r.height * 0.75)};
    })()`);
    for (const type of ['mousePressed', 'mouseReleased']) {
      await c.send('Input.dispatchMouseEvent',
                   { type, x: at.x, y: at.y, button: 'left', clickCount: 1 });
    }
  } finally {
    c.close();
  }
}
check('A click on the page closes the bar and leaves new-tab mode',
      await waitFor(closedBar, 3000), JSON.stringify(await barState()));
before = await count();
await shellKey(VK_W);
check('Ctrl+T, a click on the page, then Ctrl+W closes the active tab',
      await waitFor(async () => await count() === before - 1, 3000), await count());

// ...and after Enter on a URL, which opens it in a new tab.
await atLeast(2);
await key(await active(), VK_T, ACCEL, 't');
check('Ctrl+T floats the bar (before Enter)',
      !!await waitFor(async () => (await barState())?.newTab, 3000));
before = await count();
{
  const c = await connect((await shellTarget()).webSocketDebuggerUrl);
  try {
    await c.send('Input.insertText', { text: 'https://example.com/?entered' });
  } finally {
    c.close();
  }
}
await sleep(500);
await shellKey(VK_ENTER, 0, 'Enter');
check('Enter on a URL opens it in a new tab',
      await waitFor(async () => await count() === before + 1, 5000), await count());
check('...and closes the bar and leaves new-tab mode', await waitFor(closedBar, 3000),
      JSON.stringify(await barState()));
before = await count();
await shellKey(VK_W);
check('Ctrl+T, Enter on a URL, then Ctrl+W closes the active tab',
      await waitFor(async () => await count() === before - 1, 3000), await count());

// 5. Ctrl+L over an existing tab, then Ctrl+W: that tab closes.
await atLeast(2);
const shown = await active();
check('One tab is shown', !!shown);
await key(shown, VK_L, ACCEL, 'l');
const overTab = await waitFor(async () => {
  const s = await barState();
  return s?.floating && !s.newTab;
}, 3000);
check('Ctrl+L floats the URL bar over the tab', !!overTab, JSON.stringify(await barState()));
before = await count();
await shellKey(VK_W);
check('Ctrl+W over the Ctrl+L bar closes the active tab',
      await waitFor(async () => (await pages()).every(p => p.id !== shown.id), 3000),
      await count());

// 6. A second window: its Ctrl+W closes its own tab while the first window's
// new-tab bar is open.
await atLeast(2);
const windowOf = async id =>
  (await browserCall('Browser.getWindowForTarget', { targetId: id })).result?.windowId;
const firstWindow = await windowOf((await active()).id);
const inWindow = async w => {
  const ids = [];
  for (const p of await pages()) {
    if (await windowOf(p.id) === w) ids.push(p.id);
  }
  return ids;
};
const bPage = await newPage(true);
const bWindow = await windowOf(bPage);
const other = (await shellTargets()).find(t => t.id !== shellId);
check('A second window has its own shell', !!other && bWindow !== firstWindow,
      `${(await shellTargets()).length} shells`);
let aPage;
for (const p of await pages()) {
  if (await windowOf(p.id) === firstWindow &&
      await evalIn(p, 'document.visibilityState') === 'visible') aPage = p;
}
await key(aPage, VK_T, ACCEL, 't');
check('Ctrl+T floats the first window\'s bar',
      !!await waitFor(async () => (await barState())?.newTab, 3000));
const aTabs = (await inWindow(firstWindow)).length;
if (other) {
  await shellKey(VK_W, ACCEL, 'w', other);
}
check('Window B\'s Ctrl+W closes its tab',
      await waitFor(async () => (await pages()).every(p => p.id !== bPage), 3000),
      await count());
check('...none of the first window\'s', (await inWindow(firstWindow)).length === aTabs,
      `${(await inWindow(firstWindow)).length} of ${aTabs}`);
check('...and the first window\'s bar stays open', !!(await barState())?.newTab,
      JSON.stringify(await barState()));
finish();
