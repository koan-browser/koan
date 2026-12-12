// End-to-end test of the URL bar in a new window (#863): a window that opens
// on a new tab page (Ctrl+N, Ctrl+Shift+N, a fresh profile's first window,
// the Mac's Cmd+T with no window open) opens the floating URL bar with focus
// in it, so typing goes there at once, and the page attaching doesn't close
// it again; Esc still does. A window that opens or is restored with real
// pages keeps focus on the page and the bar closed.
//
//   scripts/e2e/run.sh new_window_url_bar
//
// Reads the shell (the browser_ui target of each window). On macOS the
// new windows are opened through DevTools (Cmd+N and Cmd+Shift+N are
// main-menu keys, which CDP keys never reach) and the Incognito step is
// skipped; check those keys by hand there.
import { spawn } from 'node:child_process';
import { ACCEL, CDP_PORT, IS_MAC, SHIFT, browserCall, check, connect, finish, key, pages, sendKey, sleep, waitFor }
  from './lib/koan.mjs';

const VK_N = 78;
const VK_ESCAPE = 27;
const args = process.env.KOAN_CHROME_ARGS.split('\n').filter(Boolean);
const up = () => fetch(`http://127.0.0.1:${CDP_PORT}/json/version`,
                       { signal: AbortSignal.timeout(2000) }).then(() => true, () => false);

let relaunched;
process.on('exit', () => relaunched?.kill());

async function shells() {
  const list = await (await fetch(`http://127.0.0.1:${CDP_PORT}/json/list`)).json();
  return list.filter(t => t.type === 'browser_ui' && t.url.startsWith('chrome://webui-browser'));
}

async function inShell(shell, fn) {
  const c = await connect(shell.webSocketDebuggerUrl);
  try {
    return await fn(c);
  } finally {
    c.close();
  }
}

// The window's URL bar and focus: whether the bar floats, where focus is
// (the chain of focused elements through the shadow roots), what the bar
// holds, the active tab's address, and whether the window is Incognito.
const STATE = `(() => {
  const app = document.querySelector('webui-browser-app');
  if (!app?.shadowRoot) return null;
  const chain = [];
  for (let e = document.activeElement; e; e = e.shadowRoot?.activeElement) {
    chain.push(e.tagName.toLowerCase() + (e.id ? '#' + e.id : ''));
  }
  // The searchbox's input element is inside its cr-searchbox-input.
  const input = app.shadowRoot.querySelector('#address')?.shadowRoot
      ?.querySelector('#input')?.shadowRoot?.querySelector('input');
  return {
    floating: app.shadowRoot.querySelector('#addressBox').matches(':popover-open'),
    inBar: chain.includes('webui-browser-searchbox#address') && chain.at(-1) === 'input#input',
    inPage: chain.includes('cr-tab-webview'),
    focus: chain.join(' > '),
    text: input?.value ?? null,
    url: app.activeTab_ ? String(app.activeTab_.url?.url ?? app.activeTab_.url) : null,
    incognito: !!app.incognito_,
  };
})()`;

async function state(shell) {
  const r = await inShell(shell, c => c.send('Runtime.evaluate',
      { expression: STATE, returnByValue: true }));
  return r.result?.result?.value ?? null;
}

// The shell of a window that wasn't there before (`known`: target ids).
async function newShell(known) {
  return waitFor(async () => (await shells()).find(s => !known.has(s.id)), 15000);
}

// Waits for `ok(state)` to hold for the window, and stay so for a second:
// the bar must not be closed again a moment later as the page attaches.
async function settled(shell, ok) {
  const first = await waitFor(async () => {
    const s = await state(shell);
    return ok(s) && s;
  }, 8000);
  if (!first) return state(shell);
  await sleep(1000);
  return state(shell);
}

const barReady = s => !!s?.floating && s.inBar;
const pageFocused = s => !!s && !s.floating && s.inPage;

// 1. Koan started with two pages: focus on the page, the bar closed.
let [shell] = await shells();
check('The window has a shell', !!shell);
let s = await settled(shell, pageFocused);
check('A window opened with pages: the page has focus, the URL bar is closed',
      pageFocused(s), JSON.stringify(s));

// 2. A clean quit and a start on the same profile: the restored window too.
await sleep(3000);  // The session service writes on a timer.
await browserCall('Browser.close').catch(() => {});
check('Koan quits', !!await waitFor(async () => !(await up()), 15000));
relaunched = spawn(args[0], args.slice(1), { stdio: 'ignore' });
await waitFor(up, 30000);
shell = await waitFor(async () => (await shells())[0], 20000);
s = await settled(shell, st => pageFocused(st) && st.url && !st.url.startsWith('chrome://newtab'));
check('A restored window with real tabs: the page has focus, the URL bar is closed',
      pageFocused(s) && !!s.url && !s.url.startsWith('chrome://newtab'), JSON.stringify(s));

// 3. A new window (Ctrl+N): the bar floats, empty, with focus in it.
async function openWindow(incognito) {
  const known = new Set((await shells()).map(t => t.id));
  if (IS_MAC) {
    await browserCall('Target.createTarget', { url: 'chrome://newtab/', newWindow: true });
  } else {
    const all = await pages();
    const active = all.find(p => p.url === s?.url) ?? all[0];
    await key(active, VK_N, ACCEL | (incognito ? SHIFT : 0), 'n');
  }
  return newShell(known);
}

const win = await openWindow(false);
check('Ctrl+N opens a window', !!win);
s = win && await settled(win, barReady);
check('...on a new tab page', !!s?.url?.startsWith('chrome://newtab'), JSON.stringify(s));
check('...with the URL bar floating and focused, and it stays so as the page attaches',
      barReady(s), JSON.stringify(s));
check('...and empty', s?.text === '', JSON.stringify(s?.text));

// 4. Typing goes into the bar.
if (win) {
  await inShell(win, c => c.send('Input.insertText', { text: 'koan' }));
  await sleep(500);
  s = await state(win);
  check('Typed text goes into the URL bar', s?.text === 'koan' && barReady(s), JSON.stringify(s));
}

// 5. Esc closes it and gives the page focus.
if (win) {
  await waitFor(async () => {
    await inShell(win, c => sendKey(c, VK_ESCAPE, 0, 'Escape'));
    await sleep(400);
    return pageFocused(await state(win));
  }, 4000);
  s = await state(win);
  check('Esc closes the bar and the page has focus', pageFocused(s), JSON.stringify(s));
}

// 6. A new Incognito window (Ctrl+Shift+N): the same.
if (IS_MAC) {
  console.log('SKIP  Cmd+Shift+N is a main-menu key on macOS: check it by hand');
} else {
  const incognito = await openWindow(true);
  check('Ctrl+Shift+N opens a window', !!incognito);
  s = incognito && await settled(incognito, barReady);
  check('...an Incognito window, with the URL bar floating and focused',
        !!s?.incognito && barReady(s), JSON.stringify(s));
}
finish();
