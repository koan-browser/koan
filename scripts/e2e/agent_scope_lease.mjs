// Agent scope (#834): a lend is one visible session (60 s unused timeout,
// origin check on unused lends, live session continues across sites), "Stop
// agent in this tab" gives the tab to the user for restore too, a discarded
// agent tab stays the agent's and stays unmarked-for-restore without a
// reload, a discarded lent tab ends the lend, "Stop all agents" pauses only
// debugger extensions and "Resume agents" turns them back on, and an empty
// window from chrome.windows.create is the extension's.
//
// Extensions loaded via agent_scope_lease.flags:
// - scripts/e2e/extensions/agent_debugger: tabs + debugger + toolbar action
// - scripts/e2e/extensions/test_helper: tabs only (no debugger)
//
//   1. Lease: live session continues across origins and ends on detach; an
//      unused lend offers "Stop all agents", survives same-origin, ends on
//      another port (same site, different origin), and expires after the
//      timeout switch (2.5 s).
//   2. Discard: discarding an attached lent tab ends the lend; discarding an
//      opener's tab keeps ownership; discarding another opener's tab WITHOUT
//      reloading proves WasDiscarded() re-marks it for restart.
//   3. Restart (needs KOAN_CHROME_ARGS, which scripts/e2e/run.sh sets):
//      agent-driven and agent-discarded-noreload are not restored;
//      agent-stopped and the user's tab are.
//   4. "Stop all agents" and "Resume agents": agent_debugger is paused while
//      test_helper (which opened a tab, without debugger) stays enabled; the
//      paused state and "Resume agents" survive a restart; "Resume agents"
//      re-enables agent_debugger and clears itself; pausing again and
//      re-enabling by hand via chrome.management drops the id from
//      koan.agents.paused_extensions (re-disabling by hand does not re-offer
//      "Resume agents").
//   5. chrome.windows.create({}) with no URL: the extension may drive its tab.
//
// Talks to the DevTools protocol only, so it runs against any build:
//
//   scripts/e2e/run.sh agent_scope_lease
import { spawn } from 'node:child_process';
import http from 'node:http';

const PORT = process.env.CDP_PORT;
if (!PORT) {
  console.error('CDP_PORT is not set');
  process.exit(2);
}
const base = `http://127.0.0.1:${PORT}`;
const sleep = ms => new Promise(r => setTimeout(r, ms));
let failed = 0;
function check(ok, what, detail = '') {
  console.log(`${ok ? 'PASS' : 'FAIL'} ${what}${detail ? ` (${detail})` : ''}`);
  if (!ok) failed++;
}

// Two local servers on 127.0.0.1 with different ports (same SchemefulSite,
// different url::Origin), plus localhost for cross-site.
function startServer() {
  const s = http.createServer((req, res) => {
    const t = new URL(req.url, 'http://x').searchParams.get('t') || 'page';
    res.setHeader('content-type', 'text/html');
    res.end(`<!doctype html><title>${t}</title><p>${t}</p>`);
  });
  return new Promise(r => s.listen(0, '127.0.0.1', () => r(s)));
}
const serverA = await startServer();
const serverB = await startServer();
const originA = t => `http://127.0.0.1:${serverA.address().port}/a?t=${t}`;
const originOtherPort = t => `http://127.0.0.1:${serverB.address().port}/p?t=${t}`;
const siteB = t => `http://localhost:${serverA.address().port}/b?t=${t}`;

async function targets() {
  return (await fetch(`${base}/json/list`, { signal: AbortSignal.timeout(3000) })).json();
}
async function alive() {
  try {
    await fetch(`${base}/json/version`, { signal: AbortSignal.timeout(3000) });
    return true;
  } catch {
    return false;
  }
}
async function connect(wsUrl) {
  const s = new WebSocket(wsUrl);
  let id = 0;
  const pending = new Map();
  await new Promise((r, j) => { s.onopen = r; s.onerror = j; });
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
    }),
    close: () => s.close(),
  };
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
async function waitFor(fn, timeout = 8000) {
  const end = Date.now() + timeout;
  for (;;) {
    const v = await fn();
    if (v || Date.now() > end) return v;
    await sleep(200);
  }
}

// A service worker matching `pred` (evaluated in the worker).
async function findWorker(pred, timeout = 10000) {
  return waitFor(async () => {
    for (const t of (await targets()).filter(t => t.type === 'service_worker')) {
      const c = await connect(t.webSocketDebuggerUrl);
      if (await evaluate(c, pred) === true) return c;
      c.close();
    }
    return null;
  }, timeout);
}
const agentWorker = (timeout = 10000) => findWorker('self.koanE2eAgent === true', timeout);
const helperWorker = (timeout = 10000) =>
  findWorker('self.koanE2eAgent !== true && typeof chrome.tabs?.create === "function"', timeout);

// A window's shell (the first one: the test keeps one window until step 5).
async function shell() {
  const t = await waitFor(async () =>
    (await targets()).find(t => t.url.startsWith('chrome://webui-browser')));
  return t ? connect(t.webSocketDebuggerUrl) : null;
}
const runCommand = (sh, name) => evaluate(sh, `chrome.send('koanRunCommand', ['${name}'])`);
const commandStates = sh => evaluate(sh,
  `import('chrome://resources/js/cr.js').then(m => m.sendWithPromise('koanCommandStates'))`);

let sw = await agentWorker();
let helperSw = await helperWorker();
let sh = await shell();
if (!sw || !sh) {
  check(false, 'the agent extension and the shell are there',
    `worker ${!!sw}, shell ${!!sh} (see agent_scope_lease.flags)`);
  process.exit(1);
}
check(!!helperSw, 'the non-agent extension (without debugger) is loaded');

const events = () => evaluate(sw, 'self.events');
const clearEvents = () => evaluate(sw, 'self.events = []');
const attach = id => evaluate(sw, `self.attach(${id})`);
const detach = id => evaluate(sw, `self.detach(${id})`);
const activate = id => evaluate(sw, `chrome.tabs.update(${id}, {active: true}).then(() => true)`);
const navigate = (id, url) => evaluate(sw,
  `chrome.tabs.update(${id}, {url: '${url}'}).then(() => new Promise(r => setTimeout(r, 300)))
     .then(() => self.loaded(${id}))`);
const create = url => evaluate(sw,
  `chrome.tabs.create({url: '${url}', active: false}).then(t => self.loaded(t.id).then(() => t.id))`);
const refusedAsUsers = r => typeof r === 'string' && r.startsWith('refused') && r.includes("user's");

// The user's tab, opened over CDP (not by an extension).
const browser = await connect((await (await fetch(`${base}/json/version`)).json())
  .webSocketDebuggerUrl);
await browser.send('Target.createTarget', { url: originA('user') });
const userTab = await waitFor(() => evaluate(sw,
  `chrome.tabs.query({}).then(ts => ts.find(t => t.url === '${originA('user')}' &&
     t.status === 'complete')?.id)`));
check(typeof userTab === 'number', 'the user\'s tab opened', String(userTab));

// --- 1. Lease: live session, unused lend origin & expiry.
check(refusedAsUsers(await attach(userTab)), 'the user\'s tab refuses the extension');
await activate(userTab);
let states = await commandStates(sh);
check(states?.['lend-tab'] === true, '"Let agent use this tab" is offered with one agent extension',
  JSON.stringify(states?.['lend-tab']));
await clearEvents();
await runCommand(sh, 'lend-tab');
const lent = await waitFor(async () => (await events()).find(e => e.kind !== 'action'));
check(lent?.kind === 'attached' && lent.tabId === userTab,
  'lending runs the extension\'s action, which attaches', JSON.stringify(lent));
// Live session continues across origins while the dot shows.
await navigate(userTab, siteB('user-live-cross'));
await sleep(300);
const detachedOnCross = (await events()).find(e => e.kind === 'detached' && e.tabId === userTab);
check(!detachedOnCross, 'a live lent session continues across sites', JSON.stringify(detachedOnCross));
check(await detach(userTab) === 'detached', 'the extension lets the lent tab go');
await sleep(300);
const again = await attach(userTab);
check(refusedAsUsers(again), 'after the extension let go, the lent tab refuses it (the lend ended)',
  again);
if (again === 'attached') await detach(userTab);

// An unused lend: Stop all is offered for it; survives same-origin; ends on
// another port (same site, different origin); expires after the timeout.
await navigate(userTab, originA('user-unused'));
await evaluate(sw, 'self.attachOnAction = false');
await runCommand(sh, 'lend-tab');
await sleep(300);
states = await commandStates(sh);
check(states?.['stop-all-agents'] === true,
  '"Stop all agents" is offered for an unused lend', JSON.stringify(states?.['stop-all-agents']));
await navigate(userTab, originA('user-same-origin'));
const sameOrigin = await attach(userTab);
check(sameOrigin === 'attached', 'an unused lend survives a same-origin navigation', sameOrigin);
if (sameOrigin === 'attached') await detach(userTab);

await runCommand(sh, 'lend-tab');
await sleep(300);
await navigate(userTab, originOtherPort('user-other-port'));
const otherPort = await attach(userTab);
check(refusedAsUsers(otherPort),
  'an unused lend ends when the tab goes to another port (different origin)', otherPort);
if (otherPort === 'attached') await detach(userTab);

await runCommand(sh, 'lend-tab');
await sleep(3200);  // Longer than --koan-agent-lend-timeout-ms=2500.
const afterExpiry = await attach(userTab);
check(refusedAsUsers(afterExpiry),
  'an unused lend is refused after its expiry timeout', afterExpiry);
if (afterExpiry === 'attached') await detach(userTab);
await evaluate(sw, 'self.attachOnAction = true');

// --- 2. Discard: attached lent tab ends lend; opener's tab keeps ownership
// and stays marked for restore even without a reload.
await browser.send('Target.createTarget', { url: originA('user-lent-discard') });
const lentDiscardTab = await waitFor(() => evaluate(sw,
  `chrome.tabs.query({}).then(ts => ts.find(t => t.url === '${originA('user-lent-discard')}' &&
     t.status === 'complete')?.id)`));
await activate(lentDiscardTab);
await clearEvents();
await runCommand(sh, 'lend-tab');
const lentForDiscard = await waitFor(async () => (await events()).find(e => e.kind !== 'action'));
check(lentForDiscard?.kind === 'attached', 'attached to lent tab before discard',
  JSON.stringify(lentForDiscard));
await activate(userTab);  // Chrome discards only inactive tabs.
const discardedLent = await evaluate(sw,
  `chrome.tabs.discard(${lentDiscardTab}).then(t => ({id: t.id, discarded: t.discarded}),
                                               e => ({error: e.message}))`);
check(discardedLent?.discarded === true, 'chrome.tabs.discard discarded the attached lent tab',
  JSON.stringify(discardedLent));
const discardedLentId = discardedLent?.id ?? lentDiscardTab;
await evaluate(sw, `chrome.tabs.reload(${discardedLentId}).then(() => self.loaded(${discardedLentId}))`);
const afterLentDiscard = await attach(discardedLentId);
check(refusedAsUsers(afterLentDiscard),
  'discarding an attached lent tab ends the lend', afterLentDiscard);
if (afterLentDiscard === 'attached') await detach(discardedLentId);
await evaluate(sw, `chrome.tabs.remove(${discardedLentId}).catch(() => {})`);

// Opener's tab discarded and reloaded: still owned.
const discardTab = await create(originA('agent-discarded'));
check(await attach(discardTab) === 'attached', 'the extension drives a tab it opened');
await detach(discardTab);
const discarded = await evaluate(sw,
  `chrome.tabs.discard(${discardTab}).then(t => ({id: t.id, discarded: t.discarded}),
                                          e => ({error: e.message}))`);
check(discarded?.discarded === true, 'chrome.tabs.discard discarded it', JSON.stringify(discarded));
const discardedId = discarded?.id ?? discardTab;
await evaluate(sw, `chrome.tabs.reload(${discardedId}).then(() => self.loaded(${discardedId}))`);
const afterDiscard = await attach(discardedId);
check(afterDiscard === 'attached', 'after a discard the tab is still the extension\'s', afterDiscard);
if (afterDiscard === 'attached') await detach(discardedId);

// Opener's tab discarded and NOT reloaded before restart: proves WasDiscarded()
// re-marks the copied entries.
const discardNoReloadTab = await create(originA('agent-discarded-noreload'));
check(await attach(discardNoReloadTab) === 'attached',
  'the extension drives a tab to discard without reload');
await detach(discardNoReloadTab);
const discardedNoReload = await evaluate(sw,
  `chrome.tabs.discard(${discardNoReloadTab}).then(t => ({id: t.id, discarded: t.discarded}),
                                                  e => ({error: e.message}))`);
check(discardedNoReload?.discarded === true,
  'chrome.tabs.discard discarded it (no reload before restart)', JSON.stringify(discardedNoReload));

// --- 3. Stop gives the tab to the user, for restore too.
const drivenTab = await create(originA('agent-driven'));
check(await attach(drivenTab) === 'attached', 'the extension drives a second tab it opened');
const stoppedTab = await create(originA('agent-stopped'));
check(await attach(stoppedTab) === 'attached', 'the extension drives a third tab it opened');
await activate(stoppedTab);
await clearEvents();
await runCommand(sh, 'stop-agent');
const stopped = await waitFor(async () => (await events()).find(e => e.kind === 'detached'));
check(stopped?.tabId === stoppedTab && stopped.detail === 'canceled_by_user',
  '"Stop agent in this tab" detaches the extension (canceled_by_user)', JSON.stringify(stopped));
check(refusedAsUsers(await attach(stoppedTab)), 'the stopped tab refuses the extension');
await activate(userTab);

const restartArgs = (process.env.KOAN_CHROME_ARGS || '').split('\n').filter(Boolean);
let restarted = null;
async function restartBrowser(label = 'Koan started again with the same profile') {
  const b = await connect((await (await fetch(`${base}/json/version`)).json())
    .webSocketDebuggerUrl);
  await b.send('Browser.close');
  b.close();
  await waitFor(async () => !await alive(), 20000);
  await sleep(1000);
  restarted = spawn(restartArgs[0], restartArgs.slice(1), { stdio: 'ignore', detached: true });
  check(await waitFor(alive, 30000), label);
  await sleep(4000);  // Restore.
}

if (!restartArgs.length) {
  console.log('SKIP restart checks: KOAN_CHROME_ARGS is not set (scripts/e2e/run.sh sets it)');
} else {
  sw.close(); helperSw?.close(); sh.close();
  browser.close();
  await sleep(3000);  // The session service saves on a timer too.
  await restartBrowser();
  const urls = (await targets()).filter(t => t.type === 'page').map(t => t.url);
  const has = t => urls.some(u => u.includes(`t=${t}`));
  check(has('user-other-port'), 'after a restart the user\'s tab is back', urls.join(' '));
  check(!has('agent-driven'), 'a tab the agent opened and drove is not restored');
  check(has('agent-stopped'), 'a tab where the user stopped the agent is restored');
  check(!has('agent-discarded-noreload'),
    'the discarded agent tab (never reloaded) is not restored either');
  sw = await agentWorker();
  helperSw = await helperWorker();
  sh = await shell();
  if (!sw || !sh) {
    check(false, 'the agent extension and the shell are back after the restart');
    process.exit(1);
  }
}

// --- 4. Stop all agents pauses only debugger extensions; paused state
// survives a restart; Resume agents re-enables them; manual re-enable drops
// the id from koan.agents.paused_extensions (PausedAgentsWatcher).
async function openExtensionsPage() {
  const ext = await connect((await (await fetch(`${base}/json/version`)).json())
    .webSocketDebuggerUrl);
  let page = (await targets()).find(t => t.type === 'page' &&
    t.url.startsWith('chrome://extensions'));
  if (!page) {
    const { targetId: extPage } = (await ext.send('Target.createTarget',
      { url: 'chrome://extensions' })).result;
    page = await waitFor(async () => (await targets()).find(t => t.id === extPage &&
      t.url.startsWith('chrome://extensions')));
  }
  const ep = await connect(page.webSocketDebuggerUrl);
  await waitFor(() => evaluate(ep, 'typeof chrome.management?.get === "function"'));
  return {
    ext,
    ep,
    isEnabled: id => evaluate(ep,
      `chrome.management.get('${id}').then(e => e.enabled, e => 'error: ' + e.message)`),
    setEnabled: (id, enabled) => evaluate(ep,
      `chrome.management.setEnabled('${id}', ${enabled}).then(() => true, e => 'error: ' + e.message)`),
    close: () => { ep.close(); ext.close(); },
  };
}

const helperId = helperSw ? await evaluate(helperSw, 'chrome.runtime.id') : null;
if (helperSw) {
  await evaluate(helperSw,
    `chrome.tabs.create({url: '${originA('non-agent-opened')}', active: false}).then(t => t.id)`);
  await sleep(500);
}
const lastTab = await create(originA('agent-before-stop-all'));
check(await attach(lastTab) === 'attached', 'the extension drives a tab before "Stop all agents"');
const extensionId = await evaluate(sw, 'chrome.runtime.id');
await clearEvents();
await runCommand(sh, 'stop-all-agents');
await sleep(1500);

let extMgmt = await openExtensionsPage();
check(await extMgmt.isEnabled(extensionId) === false,
  '"Stop all agents" pauses (disables) the agent extension');
if (helperId) {
  check(await extMgmt.isEnabled(helperId) === true,
    '"Stop all agents" leaves a non-agent extension (that opened a tab) enabled');
}

states = await commandStates(sh);
check(states?.['resume-agents'] === true,
  '"Resume agents" is offered after "Stop all agents" paused an extension',
  JSON.stringify(states?.['resume-agents']));

// Restart while paused: paused extension stays off and "Resume agents" is
// still offered (proves koan.agents.paused_extensions persists across restart).
let stoppedAllTab = lastTab;
if (!restartArgs.length) {
  console.log('SKIP paused-across-restart checks: KOAN_CHROME_ARGS is not set');
} else {
  extMgmt.close(); sw.close(); helperSw?.close(); sh.close();
  await sleep(1500);  // Let prefs flush before restart.
  await restartBrowser('Koan started again while the agent extension was paused');
  sh = await shell();
  helperSw = await helperWorker();
  if (!sh) {
    check(false, 'the shell is back after the paused-agent restart');
    process.exit(1);
  }
  extMgmt = await openExtensionsPage();
  check(await extMgmt.isEnabled(extensionId) === false,
    'after a restart, the paused agent extension is still disabled');
  if (helperId) {
    check(await extMgmt.isEnabled(helperId) === true,
      'after a restart, the non-agent extension is still enabled');
  }
  states = await commandStates(sh);
  check(states?.['resume-agents'] === true,
    'after a restart, "Resume agents" is still offered',
    JSON.stringify(states?.['resume-agents']));
  stoppedAllTab = null;
}

await runCommand(sh, 'resume-agents');
await waitFor(async () => await extMgmt.isEnabled(extensionId) === true, 5000);
check(await extMgmt.isEnabled(extensionId) === true,
  '"Resume agents" turns the paused extension back on');
states = await commandStates(sh);
check(states?.['resume-agents'] === false,
  '"Resume agents" clears itself after re-enabling', JSON.stringify(states?.['resume-agents']));
sw = await agentWorker();
check(!!sw, 'the extension runs again');
if (sw) {
  if (stoppedAllTab === null) {
    stoppedAllTab = await waitFor(() => evaluate(sw,
      `chrome.tabs.query({}).then(ts => ts.find(t => t.url.includes('t=agent-before-stop-all'))?.id)`));
  }
  if (typeof stoppedAllTab === 'number') {
    check(refusedAsUsers(await attach(stoppedAllTab)),
      'a tab stopped by "Stop all agents" stays refused after the extension is back');
  } else {
    check(false, 'found the stopped tab after restart', String(stoppedAllTab));
  }
}

// Manual re-enable: PausedAgentsWatcher drops the id from
// koan.agents.paused_extensions so Resume is no longer offered, even if the
// user later disables the extension again by hand.
if (sw) {
  const manualTab = await create(originA('agent-before-manual-resume'));
  check(await attach(manualTab) === 'attached',
    'the extension drives a tab before the manual re-enable check');
  // Close the chrome://extensions CDP session before "Stop all agents" (which
  // force-detaches remote CDP sessions on every tab), then reconnect after.
  extMgmt.close();
  await runCommand(sh, 'stop-all-agents');
  await sleep(1500);
  extMgmt = await openExtensionsPage();
  check(await extMgmt.isEnabled(extensionId) === false,
    '"Stop all agents" pauses the extension again');
  states = await commandStates(sh);
  check(states?.['resume-agents'] === true,
    '"Resume agents" is offered before manual re-enable',
    JSON.stringify(states?.['resume-agents']));

  check(await extMgmt.setEnabled(extensionId, true) === true,
    're-enabled the paused extension by hand via chrome.management');
  await waitFor(async () => await extMgmt.isEnabled(extensionId) === true, 5000);
  await sleep(300);
  states = await commandStates(sh);
  check(states?.['resume-agents'] === false,
    're-enabling by hand clears "Resume agents"',
    JSON.stringify(states?.['resume-agents']));

  check(await extMgmt.setEnabled(extensionId, false) === true,
    'disabled the extension again by hand via chrome.management');
  await waitFor(async () => await extMgmt.isEnabled(extensionId) === false, 5000);
  await sleep(300);
  states = await commandStates(sh);
  check(states?.['resume-agents'] === false,
    're-disabling by hand does not re-offer "Resume agents" (id dropped from paused_extensions)',
    JSON.stringify(states?.['resume-agents']));

  await extMgmt.setEnabled(extensionId, true);
  await waitFor(async () => await extMgmt.isEnabled(extensionId) === true, 5000);
  sw.close();
  sw = await agentWorker();
}
extMgmt.close();

// --- 5. An empty window from chrome.windows.create.
if (sw) {
  const winTab = await evaluate(sw,
    `chrome.windows.create({focused: false}).then(w => w.tabs[0].id)`);
  if (typeof winTab === 'number') await navigate(winTab, originA('agent-window'));
  const w = typeof winTab === 'number' ? await attach(winTab) : JSON.stringify(winTab);
  check(w === 'attached', 'the tab of chrome.windows.create({}) is the extension\'s', w);
  if (w === 'attached') await detach(winTab);
  sw.close();
}

check(await alive(), 'the browser is still running at the end');
helperSw?.close();
sh?.close();
serverA.close();
serverB.close();
if (restarted) {
  try {
    const b = await connect((await (await fetch(`${base}/json/version`)).json())
      .webSocketDebuggerUrl);
    await b.send('Browser.close');
    b.close();
  } catch {}
}
console.log(failed ? `${failed} check(s) failed` : 'all checks passed');
process.exit(failed ? 1 : 0);
