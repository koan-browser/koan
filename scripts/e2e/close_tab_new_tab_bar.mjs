// End-to-end test of the close-tab key over the floating URL bar (#862): with
// the bar open for a new tab that doesn't exist yet (Ctrl+T, the sidebar's
// "+ New Tab"), Ctrl+W / Cmd+W closes the bar, as Esc does, and every tab
// stays; with the bar open over an existing tab (Ctrl+L), the key still
// closes that tab. Keys go over CDP to the target that has focus (the page
// for Ctrl+T and Ctrl+L, the shell for Ctrl+W), as real keys would; the core
// runs them through its accelerators either way.
//
//   scripts/e2e/run.sh close_tab_new_tab_bar
//
// macOS: Cmd+W and Cmd+T are menu keys there, which CDP keys don't reach;
// check them by hand (see the pull request's test plan).
import { ACCEL, IS_MAC, check, connect, evalIn, finish, key, pages, sleep, waitFor }
  from './lib/koan.mjs';

if (IS_MAC) {
  console.log('SKIP close_tab_new_tab_bar: Cmd+T and Cmd+W are menu keys on macOS; ' +
              'test them by hand');
  process.exit(0);
}

const VK_T = 84, VK_W = 87, VK_L = 76;
const CDP = `http://127.0.0.1:${process.env.CDP_PORT}`;

async function shellTarget() {
  const list = await (await fetch(`${CDP}/json/list`)).json();
  return list.find(t => t.type === 'browser_ui' && t.url.startsWith('chrome://webui-browser'));
}

// Runs `expression` in the shell's document.
async function inShell(expression) {
  const c = await connect((await shellTarget()).webSocketDebuggerUrl);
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
const barState = () => inShell(`(() => {
  const root = ${APP};
  return {floating: root.querySelector('#addressBox').matches(':popover-open'),
          newTab: root.querySelector('#address').newTabMode};
})()`);

async function shellKey(code) {
  const c = await connect((await shellTarget()).webSocketDebuggerUrl);
  try {
    const p = { windowsVirtualKeyCode: code, nativeVirtualKeyCode: code, modifiers: ACCEL };
    await c.send('Input.dispatchKeyEvent', { ...p, type: 'rawKeyDown' });
    await c.send('Input.dispatchKeyEvent', { ...p, type: 'keyUp' });
  } finally {
    c.close();
  }
  await sleep(500);
}

// run.sh opens https://example.com/ ("one") and https://example.com/?two.
const nameOf = p => p.url.endsWith('?two') ? 'two' : 'one';
const names = async () => (await pages()).map(nameOf).sort().join();
// The active tab: the one whose page is shown.
async function active() {
  for (const p of await pages()) {
    if (await evalIn(p, 'document.visibilityState') === 'visible') return p;
  }
}

check('The shell is a DevTools target', !!(await shellTarget()));
check('Both test pages are open', await names() === 'one,two', await names());

// 1. Ctrl+T from the page, then Ctrl+W in the bar: no tab closes.
await key(await active(), VK_T, ACCEL, 't');
const opened = await waitFor(async () => (await barState())?.newTab, 3000);
check('Ctrl+T floats the URL bar for a new tab', !!opened, JSON.stringify(await barState()));
await shellKey(VK_W);
check('Ctrl+W over the new-tab bar closes no tab', await names() === 'one,two', await names());
check('...and closes the bar', !(await barState()).floating, JSON.stringify(await barState()));

// 2. The sidebar's "+ New Tab", then Ctrl+W: no tab closes.
await inShell(`${APP}.querySelector('#tabstrip').shadowRoot
    .querySelector('#newTabButton').click()`);
const fromRow = await waitFor(async () => (await barState())?.newTab, 3000);
check('"+ New Tab" floats the URL bar for a new tab', !!fromRow, JSON.stringify(await barState()));
await shellKey(VK_W);
check('Ctrl+W over the bar from "+ New Tab" closes no tab',
      await names() === 'one,two', await names());
check('...and closes the bar', !(await barState()).floating, JSON.stringify(await barState()));

// 3. Ctrl+L over an existing tab, then Ctrl+W: that tab closes.
const shown = await active();
check('One tab is shown', !!shown);
const other = nameOf(shown) === 'one' ? 'two' : 'one';
await key(shown, VK_L, ACCEL, 'l');
const overTab = await waitFor(async () => {
  const s = await barState();
  return s?.floating && !s.newTab;
}, 3000);
check('Ctrl+L floats the URL bar over the tab', !!overTab, JSON.stringify(await barState()));
await shellKey(VK_W);
const closed = await waitFor(async () => await names() === other, 3000);
check('Ctrl+W over the Ctrl+L bar closes the active tab', !!closed, await names());
finish();
