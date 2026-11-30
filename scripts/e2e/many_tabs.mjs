// Many tabs in one Space (#674): the sidebar's work per tab event must not
// grow with the number of tabs. Puts N tabs (KOAN_MANY_TABS, 1000 by
// default) in the first Space with the DevTools protocol, then times what
// used to hang: switching tabs, a tab that retitles itself 10 times a
// second, quitting and restoring the session, Create Space and Clear. Each
// time is how long the browser's main thread stays busy: from the action
// until a Browser.getVersion sent right after it is answered (the UI thread
// answers it only once the action's task has run).
//
//   scripts/e2e/run.sh many_tabs
//   KOAN_MANY_TABS=2000 scripts/e2e/run.sh many_tabs
//
// The limits are generous (a shared machine, a component build with
// DCHECKs): before #674 these took seconds to minutes at 1000 tabs. Set
// KOAN_PERF_REPORT=<file> to also write the numbers as JSON, and
// KOAN_MANY_TABS_SKIP=createSpace to leave Create Space out (for a baseline
// of a build where it takes many minutes).
import { spawn } from 'node:child_process';
import fs from 'node:fs';
import { CDP_PORT, CTRL, ALT, SHIFT, UI_PORT, check, finish, sleep } from './lib/koan.mjs';
import { browserSession, connect, processCpu } from '../perf/cdp.mjs';
import { servePages } from '../perf/pages_server.mjs';

const N = Number(process.env.KOAN_MANY_TABS || 1000);
// Limits (ms) at 1000 tabs. The fixed code is about linear in the tabs, so
// they scale with N.
const scale = Math.max(1, N / 1000);
const LIMITS = {
  open: 60 * scale,         // ms per tab, opening the last 100
  tabSwitch: 150 * scale,   // median
  retitleCpu: 0.5,          // browser CPU share with one tab retitling 10x/s
  retitleRtt: 100 * scale,  // median UI round trip meanwhile
  quit: 10000 * scale,
  restore: 15000 * scale,   // launch until every tab is back
  createSpace: 2000 * scale,
  clear: 3000 * scale,
};
const results = { tabs: N };
const ms = t => Math.round(t);
const median = xs => [...xs].sort((a, b) => a - b)[Math.floor(xs.length / 2)];

let browser = await browserSession(CDP_PORT);
// One round trip to the UI thread.
const rtt = async () => {
  const t0 = performance.now();
  const r = await browser.send('Browser.getVersion', {}, undefined, 30 * 60 * 1000);
  if (r.timedOut) throw new Error('the browser did not answer for 30 minutes');
  return performance.now() - t0;
};
// How long `action` keeps the UI thread busy: from its start until a round
// trip sent after it comes back.
const busy = async action => {
  const t0 = performance.now();
  await action();
  await rtt();
  return performance.now() - t0;
};
const targets = async () =>
  (await browser.send('Target.getTargets')).result.targetInfos.filter(t => t.type === 'page');
// One local site (pages/many_tabs.html), so that the tabs share a few
// renderers (many_tabs.flags).
const pages = await servePages();
process.on('exit', () => pages.close());
const page = name => `${pages.origin}/many_tabs.html#${name}`;

// Keys to the page `targetId` (its window's shortcuts take what it doesn't).
async function keyTo(targetId, keyCode, modifiers) {
  const { result } = await browser.send('Target.attachToTarget', { targetId, flatten: true });
  const base = { windowsVirtualKeyCode: keyCode, nativeVirtualKeyCode: keyCode, modifiers };
  await browser.send('Input.dispatchKeyEvent', { ...base, type: 'rawKeyDown' }, result.sessionId);
  await browser.send('Input.dispatchKeyEvent', { ...base, type: 'keyUp' }, result.sessionId);
  await browser.send('Target.detachFromTarget', { sessionId: result.sessionId });
}

// The UI DevTools node of the first view of class `cls` inside a view of
// class `inside`, without reading every view's properties (slow with
// thousands of tab views).
async function findView(ui, cls, inside) {
  const doc = (await ui.send('DOM.getDocument', { depth: -1 }, undefined, 120000)).result?.root;
  const find = (n, within) => {
    const a = n.attributes ?? [];
    const c = n.nodeName === 'View' ? a[a.indexOf('class') + 1] : undefined;
    if (within && c === cls) return n.nodeId;
    for (const child of n.children ?? []) {
      const found = find(child, within || c === inside);
      if (found) return found;
    }
    return null;
  };
  return doc ? find(doc, false) : null;
}

const uiKey = (ui, nodeId, keyCode, isChar) => ui.send('DOM.dispatchKeyEvent', {
  nodeId,
  event: { type: 'keyPressed', keyCode, code: 0, flags: 0, key: isChar ? keyCode : 0, isChar },
}, undefined, 30 * 60 * 1000);

// --- N tabs in the first Space.
const [first] = await targets();
let opened = (await targets()).length;
let t100 = 0;
while (opened < N) {
  const t0 = performance.now();
  await browser.send('Target.createTarget',
                     { url: page(opened), background: true }, undefined, 120000);
  opened++;
  if (N - opened < 100) t100 += performance.now() - t0;
  if (opened % 250 === 0) console.log(`  ${opened} tabs`);
}
await rtt();
results.openPerTabMs = ms(t100 / 100);
check(`${N} tabs open`, (await targets()).length >= N, String((await targets()).length));
check('Opening a tab at that size is quick', results.openPerTabMs < LIMITS.open,
      `${results.openPerTabMs} ms per tab for the last 100 (limit ${LIMITS.open})`);

// --- Tab switch.
const all = await targets();
const switches = [];
for (let i = 0; i < 15; i++) {
  const t = all[Math.floor(((i * 7919) % all.length))];
  switches.push(await busy(() => browser.send('Target.activateTarget', { targetId: t.targetId })));
}
results.tabSwitchMs = ms(median(switches));
check('Switching tabs is quick', results.tabSwitchMs < LIMITS.tabSwitch,
      `median ${results.tabSwitchMs} ms (limit ${LIMITS.tabSwitch})`);

// --- One tab retitling itself 10 times a second, in the foreground.
const retitle = (await browser.send('Target.createTarget', {
  url: page('busy'),
})).result.targetId;
await sleep(2000);
const cpu0 = await processCpu(browser);
const w0 = performance.now();
const rtts = [];
while (performance.now() - w0 < 10000) {
  rtts.push(await rtt());
  await sleep(100);
}
const cpu1 = await processCpu(browser);
const wall = (performance.now() - w0) / 1000;
const browserKey = Object.keys(cpu1).find(k => k.startsWith('browser:'));
results.retitleBrowserCpu = Math.round(((cpu1[browserKey] - (cpu0[browserKey] ?? 0)) / wall) * 100) / 100;
results.retitleRttMs = ms(median(rtts));
check('A retitling tab doesn\'t keep the UI busy', results.retitleBrowserCpu < LIMITS.retitleCpu,
      `browser CPU ${Math.round(results.retitleBrowserCpu * 100)} % (limit ${LIMITS.retitleCpu * 100} %)`);
check('...and the UI answers quickly meanwhile', results.retitleRttMs < LIMITS.retitleRtt,
      `median round trip ${results.retitleRttMs} ms (limit ${LIMITS.retitleRtt})`);
await browser.send('Target.closeTarget', { targetId: retitle });
await rtt();

// --- Quit and restore (Koan restores the last session; the tabs come back
// unloaded). (The busy tab's target can outlive its close for a moment.)
const count = (await targets()).filter(t => !t.url.endsWith('#busy')).length;
const browserPid = Number(browserKey.split(':')[1]);
const alive = pid => { try { process.kill(pid, 0); return true; } catch { return false; } };
const q0 = performance.now();
browser.send('Browser.close');
while (alive(browserPid) && performance.now() - q0 < 30 * 60 * 1000) await sleep(100);
results.quitMs = ms(performance.now() - q0);
check('Quitting is quick', results.quitMs < LIMITS.quit,
      `${results.quitMs} ms (limit ${LIMITS.quit})`);
browser.close();
await sleep(1000);
const args = process.env.KOAN_CHROME_ARGS.split('\n').filter(Boolean);
const r0 = performance.now();
const relaunched = spawn(args[0], args.slice(1), { stdio: 'ignore' });
process.on('exit', () => relaunched.kill());
for (;;) {
  try {
    browser = await browserSession(CDP_PORT);
    break;
  } catch {
    await sleep(100);
  }
}
let restored = 0;
while (performance.now() - r0 < 30 * 60 * 1000) {
  restored = (await targets()).length;
  if (restored >= count) break;
  await sleep(100);
}
await rtt();
results.restoreMs = ms(performance.now() - r0);
check('Every tab comes back', restored >= count, `${restored} of ${count}`);
check('Restoring is quick', results.restoreMs < LIMITS.restore,
      `${results.restoreMs} ms (limit ${LIMITS.restore})`);
await sleep(3000);

// --- Create Space (Ctrl+Alt+N, a name, Enter).
const skip = (process.env.KOAN_MANY_TABS_SKIP ?? '').split(',');
const big = (await targets()).find(t => t.title === 'Tab 1') ?? (await targets())[0];
await busy(() => browser.send('Target.activateTarget', { targetId: big.targetId }));
const before = (await targets()).length;
if (!skip.includes('createSpace')) {
  await keyTo(big.targetId, 78, CTRL | ALT);
  const ui = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await ui.send('DOM.enable');
  let field = null;
  for (let i = 0; i < 50 && !field; i++) {
    field = await findView(ui, 'Textfield', 'KoanSpaceCreationView');
    if (!field) await sleep(200);
  }
  check('The Create-a-Space form opens', !!field);
  if (field) {
    for (const ch of 'Two') await uiKey(ui, field, ch.codePointAt(0), true);
    results.createSpaceMs = ms(await busy(() => uiKey(ui, field, 13, false)));
    check('Create Space is quick', results.createSpaceMs < LIMITS.createSpace,
          `${results.createSpaceMs} ms (limit ${LIMITS.createSpace})`);
    check('...and the new Space has its empty tab', (await targets()).length === before + 1,
          `${(await targets()).length} tabs, ${before} before`);
  }
  ui.close();
}

// --- Clear (Ctrl+Shift+K) in the big Space.
await busy(() => browser.send('Target.activateTarget', { targetId: big.targetId }));
await sleep(1000);
results.clearMs = ms(await busy(() => keyTo(big.targetId, 75, CTRL | SHIFT)));
const left = (await targets()).length;
check('Clear closes the Space\'s unpinned tabs', left <= 4, `${left} tabs left`);
check('Clear is quick', results.clearMs < LIMITS.clear,
      `${results.clearMs} ms (limit ${LIMITS.clear})`);

// The sidebar after the batch: the closed tabs' views are gone and the Space
// shows one row, its selected tab (the empty tabs have none).
await sleep(1500);
{
  const ui2 = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await ui2.send('DOM.enable');
  await ui2.send('CSS.enable');
  const doc = (await ui2.send('DOM.getDocument', { depth: -1 }, undefined, 120000)).result?.root;
  const tabViews = [];
  const walk = n => {
    const a = n.attributes ?? [];
    if (n.nodeName === 'View' && a[a.indexOf('class') + 1] === 'TabView') tabViews.push(n.nodeId);
    for (const c of n.children ?? []) walk(c);
  };
  if (doc) walk(doc);
  // Shown with a height, ancestors included: read each tab view's chain.
  const props = async nodeId => {
    const r = await ui2.send('CSS.getMatchedStylesForNode', { nodeId });
    const p = {};
    for (const rule of r.result?.matchedCSSRules ?? []) {
      for (const prop of rule.rule.style.cssProperties) p[prop.name] = prop.value;
    }
    return p;
  };
  const parents = new Map();
  const index = (n, parent) => {
    parents.set(n.nodeId, parent);
    for (const c of n.children ?? []) index(c, n.nodeId);
  };
  if (doc) index(doc, null);
  let rows = 0;
  for (const id of tabViews) {
    const own = await props(id);
    let shown = own.Visible !== 'false' && Number(own.Height) > 1;
    for (let p = parents.get(id); shown && p; p = parents.get(p)) {
      if ((await props(p)).Visible === 'false') shown = false;
    }
    if (shown) rows++;
  }
  ui2.close();
  check('After Clear the closed tabs\' views are gone', tabViews.length <= 4,
        `${tabViews.length} tab views`);
  check('...and the Space shows one tab row', rows === 1, `${rows} rows`);
}

console.log(`RESULTS ${JSON.stringify(results)}`);
if (process.env.KOAN_PERF_REPORT) {
  fs.writeFileSync(process.env.KOAN_PERF_REPORT, JSON.stringify(results, null, 2));
}
browser.close();
finish();
