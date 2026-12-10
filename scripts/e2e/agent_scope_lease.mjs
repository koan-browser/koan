// Agent scope (#834): a lend is a lease, "Stop agent in this tab" gives the
// tab to the user for restore too, a discarded agent tab stays the agent's,
// "Stop all agents" pauses the agent extension, and an empty window from
// chrome.windows.create is the extension's.
//
// The agent is scripts/e2e/extensions/agent_debugger (its .flags load it),
// an extension with chrome.debugger and a toolbar action that, like
// OpenCode Browse, attaches to a tab when its action runs there (Koan's lend
// runs it). The test evaluates its calls in the extension's service worker
// over CDP, runs the URL bar's agent commands in the shell
// (chrome.send('koanRunCommand', [...]), what the URL bar sends) and never
// attaches CDP to a tab itself (a CDP client on a tab counts as an agent).
//
//   1. Lease: a lent tab refuses the extension once it detached; a lend that
//      was never used ends when the tab goes to another site and survives a
//      same-site navigation.
//   2. Discard: chrome.tabs.discard of a tab the extension opened and drove;
//      the extension may attach again after the reload.
//   3. Restart (needs KOAN_CHROME_ARGS, which scripts/e2e/run.sh sets): a tab
//      the agent drove is not restored, one where the user stopped the
//      agent is, the discarded agent tab is not, the user's tab is.
//   4. "Stop all agents": the extension hears canceled_by_user and is
//      disabled; chrome.management.setEnabled (the chrome://extensions
//      toggle) turns it back on.
//   5. chrome.windows.create({}) with no URL: the extension may drive its tab.
//
// Talks to the DevTools protocol only, so it runs against any build:
//
//   scripts/e2e/run.sh agent_scope_lease
//
// or by hand (no restart step):
//
//   chrome --user-data-dir=<new dir> --remote-debugging-port=9333 \
//     --remote-allow-origins='*' --no-first-run \
//     --load-extension=<repo>/scripts/e2e/extensions/agent_debugger
//   CDP_PORT=9333 node scripts/e2e/agent_scope_lease.mjs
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

// Pages on two sites: 127.0.0.1 and localhost are different sites.
const server = http.createServer((req, res) => {
  const t = new URL(req.url, 'http://x').searchParams.get('t') || 'page';
  res.setHeader('content-type', 'text/html');
  res.end(`<!doctype html><title>${t}</title><p>${t}</p>`);
});
await new Promise(r => server.listen(0, '127.0.0.1', r));
const siteA = t => `http://127.0.0.1:${server.address().port}/a?t=${t}`;
const siteB = t => `http://localhost:${server.address().port}/b?t=${t}`;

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

// The agent extension's service worker (null when it isn't running).
async function agentWorker(timeout = 10000) {
  return waitFor(async () => {
    for (const t of (await targets()).filter(t => t.type === 'service_worker')) {
      const c = await connect(t.webSocketDebuggerUrl);
      if (await evaluate(c, 'self.koanE2eAgent === true') === true) return c;
      c.close();
    }
    return null;
  }, timeout);
}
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
let sh = await shell();
if (!sw || !sh) {
  check(false, 'the agent extension and the shell are there',
    `worker ${!!sw}, shell ${!!sh} (see agent_scope_lease.flags)`);
  process.exit(1);
}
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
await browser.send('Target.createTarget', { url: siteA('user') });
const userTab = await waitFor(() => evaluate(sw,
  `chrome.tabs.query({}).then(ts => ts.find(t => t.url === '${siteA('user')}' &&
     t.status === 'complete')?.id)`));
check(typeof userTab === 'number', 'the user\'s tab opened', String(userTab));

// --- 1. Lease.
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
check(await detach(userTab) === 'detached', 'the extension lets the lent tab go');
await sleep(300);
const again = await attach(userTab);
check(refusedAsUsers(again), 'after the extension let go, the lent tab refuses it (the lend ended)',
  again);
if (again === 'attached') await detach(userTab);

// A lend the extension doesn't take at once.
await evaluate(sw, 'self.attachOnAction = false');
await runCommand(sh, 'lend-tab');
await sleep(500);
await navigate(userTab, siteA('user-same-site'));
const sameSite = await attach(userTab);
check(sameSite === 'attached', 'an unused lend survives a same-site navigation', sameSite);
if (sameSite === 'attached') await detach(userTab);
await runCommand(sh, 'lend-tab');
await sleep(500);
await navigate(userTab, siteB('user-other-site'));
const otherSite = await attach(userTab);
check(refusedAsUsers(otherSite), 'an unused lend ends when the tab goes to another site', otherSite);
if (otherSite === 'attached') await detach(userTab);
await evaluate(sw, 'self.attachOnAction = true');

// --- 2. Discard.
const discardTab = await create(siteA('agent-discarded'));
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

// --- 3. Stop gives the tab to the user, for restore too.
const drivenTab = await create(siteA('agent-driven'));
check(await attach(drivenTab) === 'attached', 'the extension drives a second tab it opened');
const stoppedTab = await create(siteA('agent-stopped'));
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
if (!restartArgs.length) {
  console.log('SKIP restart checks: KOAN_CHROME_ARGS is not set (scripts/e2e/run.sh sets it)');
} else {
  sw.close(); sh.close();
  await sleep(3000);  // The session service saves on a timer too.
  await browser.send('Browser.close');
  browser.close();
  await waitFor(async () => !await alive(), 20000);
  await sleep(1000);
  restarted = spawn(restartArgs[0], restartArgs.slice(1), { stdio: 'ignore', detached: true });
  check(await waitFor(alive, 30000), 'Koan started again with the same profile');
  await sleep(4000);  // Restore.
  const urls = (await targets()).filter(t => t.type === 'page').map(t => t.url);
  const has = t => urls.some(u => u.includes(`t=${t}`));
  check(has('user-other-site'), 'after a restart the user\'s tab is back', urls.join(' '));
  check(!has('agent-driven'), 'a tab the agent opened and drove is not restored');
  check(has('agent-stopped'), 'a tab where the user stopped the agent is restored');
  check(!has('agent-discarded'), 'the discarded agent tab is not restored either');
  sw = await agentWorker();
  sh = await shell();
  if (!sw || !sh) {
    check(false, 'the agent extension and the shell are back after the restart');
    process.exit(1);
  }
}

// --- 4. Stop all agents pauses the extension.
const lastTab = await create(siteA('agent-before-stop-all'));
check(await attach(lastTab) === 'attached', 'the extension drives a tab before "Stop all agents"');
const extensionId = await evaluate(sw, 'chrome.runtime.id');
await clearEvents();
await runCommand(sh, 'stop-all-agents');
await sleep(1500);
const ext = await connect((await (await fetch(`${base}/json/version`)).json()).webSocketDebuggerUrl);
const { targetId: extPage } = (await ext.send('Target.createTarget',
  { url: 'chrome://extensions' })).result;
const page = await waitFor(async () => (await targets()).find(t => t.id === extPage &&
  t.url.startsWith('chrome://extensions')));
const ep = await connect(page.webSocketDebuggerUrl);
await waitFor(() => evaluate(ep, 'typeof chrome.management?.get === "function"'));
const enabled = () => evaluate(ep,
  `chrome.management.get('${extensionId}').then(e => e.enabled, e => 'error: ' + e.message)`);
check(await enabled() === false, '"Stop all agents" pauses (disables) the agent extension');
await evaluate(ep, `chrome.management.setEnabled('${extensionId}', true).then(() => true)`);
check(await enabled() === true, 'chrome://extensions turns it back on');
sw = await agentWorker();
check(!!sw, 'the extension runs again');
if (sw) {
  check(refusedAsUsers(await attach(lastTab)),
    'a tab stopped by "Stop all agents" stays refused after the extension is back');
}
ep.close();
ext.close();

// --- 5. An empty window from chrome.windows.create.
if (sw) {
  const winTab = await evaluate(sw,
    `chrome.windows.create({focused: false}).then(w => w.tabs[0].id)`);
  // It shows the new tab page, which chrome.debugger never attaches to: the
  // agent navigates it first.
  if (typeof winTab === 'number') await navigate(winTab, siteA('agent-window'));
  const w = typeof winTab === 'number' ? await attach(winTab) : JSON.stringify(winTab);
  check(w === 'attached', 'the tab of chrome.windows.create({}) is the extension\'s', w);
  if (w === 'attached') await detach(winTab);
  sw.close();
}

check(await alive(), 'the browser is still running at the end');
sh?.close();
server.close();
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
