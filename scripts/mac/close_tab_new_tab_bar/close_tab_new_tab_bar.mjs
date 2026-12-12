// Close-tab over the new-tab URL bar on macOS (#862): runs File > New Tab and
// File > Close Tab through AppKit's accessibility actions (AXPress) and checks
// the shell's bar state and tab count over CDP.
//
// Exercises WebUIBrowserNativeWidgetMac::ExecuteCommand(IDC_CLOSE_TAB,
// is_before_first_responder=false). The Cmd+T / Cmd+W key path
// (prePerformKeyEquivalent, is_before_first_responder=true) stays a by-hand
// check because CDP keys do not reach the menu bar on macOS.
//
//   CDP_PORT=9341 PID=<test Koan pid> \
//     MAC='ssh -S /tmp/koan-cm.sock <user>@<mac-host>' \
//     node scripts/mac/close_tab_new_tab_bar/close_tab_new_tab_bar.mjs
//
// MAC is the prefix that runs a command on the Mac; leave it empty when this
// runs on the Mac itself. PID is the test Koan's (never the user's Koan: the
// script opens and closes tabs in a window of its own). Needs the
// Accessibility grant for osascript (System Events) and no real input.
import {execSync} from 'node:child_process';

const CDP_PORT = process.env.CDP_PORT || '9341';
const PID = process.env.PID;
const MAC = process.env.MAC ?? '';
if (!PID) {
  console.error('PID (the test Koan\'s pid) is required');
  process.exit(2);
}

const sleep = ms => new Promise(r => setTimeout(r, ms));
const quote = s => `'${s.replace(/'/g, `'\\''`)}'`;

function mac(command) {
  const full = MAC ? `${MAC} ${quote(command)}` : command;
  return execSync(full, {encoding: 'utf8'}).trim();
}

function menuPress(menu, item) {
  const script = `tell application "System Events" to tell ` +
      `(first process whose unix id is ${PID}) to perform action "AXPress" ` +
      `of menu item "${item}" of menu 1 of menu bar item "${menu}" ` +
      `of menu bar 1`;
  mac(`osascript -e ${quote(script)}`);
}

function raiseWindow(title) {
  const script = `tell application "System Events" to tell ` +
      `(first process whose unix id is ${PID}) to perform action "AXRaise" ` +
      `of (first window whose name contains "${title}")`;
  mac(`osascript -e ${quote(script)}`);
}

// --------------------------------------------------------------- CDP

async function connect(url) {
  const ws = new WebSocket(url);
  let id = 0;
  const pending = new Map();
  ws.onmessage = e => {
    const m = JSON.parse(e.data);
    if (m.id && pending.has(m.id)) {
      pending.get(m.id)(m);
      pending.delete(m.id);
    }
  };
  await new Promise((res, rej) => {
    ws.onopen = res;
    ws.onerror = () => rej(new Error('ws error ' + url));
    setTimeout(() => rej(new Error('ws timeout ' + url)), 4000);
  });
  const send = (method, params = {}) => new Promise(resolve => {
    pending.set(++id, resolve);
    ws.send(JSON.stringify({id, method, params}));
    setTimeout(() => resolve({timedOut: true}), 8000);
  });
  const evaluate = async expression => {
    const m = await send(
        'Runtime.evaluate',
        {expression, returnByValue: true, awaitPromise: true});
    if (m.timedOut || m.result?.exceptionDetails) {
      throw new Error(m.timedOut ? 'timed out' :
                                   m.result.exceptionDetails.text);
    }
    return m.result.result.value;
  };
  return {send, evaluate, close: () => ws.close()};
}

const base = `http://127.0.0.1:${CDP_PORT}`;
const browser =
    await connect((await (await fetch(`${base}/json/version`)).json())
                      .webSocketDebuggerUrl);
const APP = `document.querySelector('webui-browser-app')`;
const BAR_STATE = `(() => {
  const root = ${APP}.shadowRoot;
  return {
    floating: root.querySelector('#addressBox').matches(':popover-open'),
    newTab: root.querySelector('#address').newTabMode,
  };
})()`;

async function listTargets() {
  return (await fetch(`${base}/json/list`)).json();
}

async function pageIdsInWindow(windowId) {
  const ids = [];
  for (const t of (await listTargets()).filter(t => t.type === 'page')) {
    const r = await browser.send('Browser.getWindowForTarget', {targetId: t.id});
    if (r.result?.windowId === windowId) {
      ids.push(t.id);
    }
  }
  return ids;
}

async function waitFor(fn, timeout = 5000) {
  const end = Date.now() + timeout;
  while (Date.now() < end) {
    const v = await fn();
    if (v) {
      return v;
    }
    await sleep(100);
  }
  return false;
}

let failed = 0;
function check(what, ok, detail = '') {
  console.log(`${ok ? 'PASS' : 'FAIL'} ${what}${detail ? `: ${detail}` : ''}`);
  if (!ok) {
    failed++;
  }
}

// Open a window of our own with two tabs so closing one leaves the window up.
const title = 'kntb-one';
const created1 = await browser.send('Target.createTarget', {
  url: `data:text/html,<title>${title}</title><body>one`,
  newWindow: true,
});
const tab1 = created1.result?.targetId;
const windowId =
    (await browser.send('Browser.getWindowForTarget', {targetId: tab1}))
        .result?.windowId;

let shell;
const end = Date.now() + 10000;
while (Date.now() < end && !shell) {
  for (const t of (await listTargets()).filter(t => t.type === 'browser_ui')) {
    const c = await connect(t.webSocketDebuggerUrl);
    const active =
        await c.evaluate(`${APP}?.activeTab_?.title ?? ''`).catch(() => '');
    if (active === title) {
      shell = c;
      break;
    }
    c.close();
  }
  if (!shell) {
    await sleep(300);
  }
}
if (!shell) {
  console.log(`FAIL no shell shows "${title}"`);
  process.exit(1);
}

// Add a second tab to the same window via the shell's own window focus.
await shell.send('Page.bringToFront');
raiseWindow(title);
await sleep(300);
const created2 = await browser.send('Target.createTarget', {
  url: `data:text/html,<title>kntb-two</title><body>two`,
});
const tab2 = created2.result?.targetId;
await sleep(500);
const createdTabs = [tab1, tab2].filter(Boolean);

const barState = () => shell.evaluate(BAR_STATE);
const closedBar = async () => {
  const s = await barState();
  return s && !s.floating && !s.newTab;
};
const tabCount = async () => (await pageIdsInWindow(windowId)).length;

try {
  // 1. File > New Tab opens the bar; File > Close Tab closes the bar, not a tab.
  const before1 = await tabCount();
  check('test window has at least two tabs', before1 >= 2, `${before1}`);
  menuPress('File', 'New Tab');
  const opened1 = await waitFor(async () => (await barState())?.newTab, 3000);
  check('File > New Tab floats the bar in new-tab mode', !!opened1,
        JSON.stringify(await barState()));
  menuPress('File', 'Close Tab');
  check('File > Close Tab closes the bar and leaves new-tab mode',
        await waitFor(closedBar, 3000), JSON.stringify(await barState()));
  await sleep(400);
  check('File > Close Tab over the new-tab bar closes no tab',
        await tabCount() === before1, `${await tabCount()} of ${before1}`);

  // 2. File > New Tab, Esc, then File > Close Tab closes the active tab.
  menuPress('File', 'New Tab');
  const opened2 = await waitFor(async () => (await barState())?.newTab, 3000);
  check('File > New Tab floats the bar (before Esc)', !!opened2,
        JSON.stringify(await barState()));
  const esc = {
    windowsVirtualKeyCode: 27,
    nativeVirtualKeyCode: 27,
    key: 'Escape',
    code: 'Escape',
  };
  await shell.send('Input.dispatchKeyEvent', {...esc, type: 'rawKeyDown'});
  await shell.send('Input.dispatchKeyEvent', {...esc, type: 'keyUp'});
  check('Esc closes the bar and leaves new-tab mode',
        await waitFor(closedBar, 3000), JSON.stringify(await barState()));
  const before2 = await tabCount();
  menuPress('File', 'Close Tab');
  check('File > Close Tab after Esc closes the active tab',
        await waitFor(async () => await tabCount() === before2 - 1, 3000),
        `${await tabCount()} of ${before2}`);
} finally {
  shell.close();
  for (const id of createdTabs) {
    await browser.send('Target.closeTarget', {targetId: id}).catch(() => {});
  }
  browser.close();
}

console.log(failed ? `TOTAL ${failed} failed` : 'TOTAL all passed');
process.exit(failed ? 1 : 0);
