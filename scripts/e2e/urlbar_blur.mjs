// End-to-end test of the floating URL bar across window blur (#842):
// 1. A bar opened while the window is already unfocused (so no focusout ever
//    fired) sinks on an unfocused tab switch and stays closed when the window
//    regains focus.
// 2. A bar opened while focused stays open across window blur, and refocusing
//    the window resets addressKeptOnBlur_ so no stale blur state remains.
//
//   scripts/e2e/run.sh urlbar_blur
import { CDP_PORT, browserCall, check, connect, finish, pages, sleep, waitFor }
  from './lib/koan.mjs';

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

async function evalShell(shell, expression) {
  const r = await inShell(shell, c => c.send('Runtime.evaluate',
      { expression, returnByValue: true }));
  return r.result?.result?.value ?? null;
}

const STATE = `(() => {
  const app = document.querySelector('webui-browser-app');
  if (!app?.shadowRoot) return null;
  const active = app.shadowRoot.activeElement;
  return {
    hasFocus: document.hasFocus(),
    floating: app.shadowRoot.querySelector('#addressBox').matches(':popover-open'),
    active: active ? (active.id || active.tagName.toLowerCase()) : null,
    kept: !!app.addressKeptOnBlur_,
    newTabMode: !!app.shadowRoot.querySelector('#address')?.newTabMode,
    url: app.activeTab_ ? String(app.activeTab_.url?.url ?? app.activeTab_.url) : null,
  };
})()`;

const state = shell => evalShell(shell, STATE);

// 1. Window 1 with two tabs; identify which tab is active.
const initialPages = await pages();
check('Two test tabs are open', initialPages.length >= 2);
const [win1] = await shells();
check('Window 1 has a shell', !!win1);
const initialState = await waitFor(async () => {
  const s = await state(win1);
  return s?.url && s;
}, 5000);
const activeTab = initialPages.find(p => p.url === initialState?.url) ?? initialPages[0];
const otherTab = initialPages.find(p => p.id !== activeTab.id);
const { result: { windowId } } =
    await browserCall('Browser.getWindowForTarget', { targetId: activeTab.id });

// 2. Open a second window and minimize window 1 to unfocus it (under headless
// Ozone a second window alone keeps window 1 focused until window 1 minimizes).
const { result: { targetId: win2Tab } } = await browserCall('Target.createTarget',
    { url: 'data:text/html,<h1>W2</h1>', newWindow: true });
await sleep(400);
await browserCall('Target.activateTarget', { targetId: win2Tab });
await browserCall('Browser.setWindowBounds',
    { windowId, bounds: { windowState: 'minimized' } });
const unfocused = await waitFor(async () => {
  const s = await state(win1);
  return s && !s.hasFocus && s;
}, 5000);
if (!unfocused) {
  console.log('SKIP: harness could not unfocus window 1');
  await browserCall('Target.closeTarget', { targetId: win2Tab }).catch(() => {});
  process.exit(77);
}
check('Minimizing unfocuses window 1', !unfocused.hasFocus, JSON.stringify(unfocused));

// 3. Float the bar while window 1 is already unfocused (no focusout fired;
// floatAddressBar_ avoids input.focus() which re-activates headless Ozone's
// FocusController).
await evalShell(win1,
    `document.querySelector('webui-browser-app').floatAddressBar_()`);
const openedUnfocused = await waitFor(async () => {
  const s = await state(win1);
  return s?.floating && !s.hasFocus && !s.kept && s;
}, 3000);
check('Floating bar opens while window 1 is unfocused (addressKeptOnBlur_ is false)',
      !!openedUnfocused, JSON.stringify(await state(win1)));

// 4. Close the active tab in window 1 while still unfocused to trigger a tab
// switch without activating window 1: the bar must sink immediately.
await browserCall('Target.closeTarget', { targetId: activeTab.id });
const afterSwitch = await waitFor(async () => {
  const s = await state(win1);
  return s && s.url === otherTab.url && !s.floating && s;
}, 5000);
check('Unfocused tab switch sinks a bar opened while unfocused',
      !!afterSwitch && !afterSwitch.floating && !afterSwitch.newTabMode,
      JSON.stringify(await state(win1)));

// 5. Restore window 1 to refocus it: bar stays closed, page has focus.
await browserCall('Browser.setWindowBounds',
    { windowId, bounds: { windowState: 'normal' } });
const refocused = await waitFor(async () => {
  const s = await state(win1);
  return s?.hasFocus && s;
}, 5000);
check('After refocusing window 1, the bar stays closed and the page has focus',
      !!refocused && !refocused.floating && refocused.active === 'contentRegion',
      JSON.stringify(refocused));

// 6. Open bar while focused -> blur -> refocus: bar stays open and blur flag resets.
await evalShell(win1,
    `document.querySelector('webui-browser-app').setFocusToLocationBar(false)`);
await waitFor(async () => {
  const s = await state(win1);
  return s?.floating && s.hasFocus;
}, 3000);
await browserCall('Target.activateTarget', { targetId: win2Tab });
await browserCall('Browser.setWindowBounds',
    { windowId, bounds: { windowState: 'minimized' } });
const blurred = await waitFor(async () => {
  const s = await state(win1);
  return s && !s.hasFocus && s.floating && s.kept && s;
}, 5000);
check('Blur keeps the floating bar open and marks it kept', !!blurred,
      JSON.stringify(await state(win1)));

await browserCall('Browser.setWindowBounds',
    { windowId, bounds: { windowState: 'normal' } });
await sleep(300);
const refocusedBar = await waitFor(async () => {
  const s = await state(win1);
  return s?.hasFocus && s;
}, 5000);
check('Refocusing keeps the bar open and clears addressKeptOnBlur_',
      !!refocusedBar && refocusedBar.floating && !refocusedBar.kept,
      JSON.stringify(refocusedBar));

await browserCall('Target.closeTarget', { targetId: win2Tab }).catch(() => {});
finish();
