// chrome://bookmarks opens bookmarks without crashing the browser (#829), and
// the agent scope still records the tabs an extension opens.
//
// chrome://bookmarks calls bookmarkManagerPrivate with no extension, and its
// "Open in new tab" and "Open all" go through OpenTabHelper::OpenTab, the
// function chrome.tabs.create uses, where Koan's agent scope hook used to
// call ExtensionFunction::extension_id() on the null extension (SIGSEGV at
// 0x228). The test calls the same API functions the page's menu items call
// (command_manager.ts openBookmarkIds_), from the chrome://bookmarks page
// itself, and checks after each that the browser is still there:
//   - Open in new tab / Open all: openInNewTab(id, {active, split: false})
//   - Open in split view: openInNewTab(id, {active: false, split: true})
//   - Open in new window / Incognito: openInNewWindow(ids, incognito)
//   - Open in new tab group: openInNewTabGroup(ids)
// Then, from the agent_scope extension's service worker (its .flags load it):
//   - a tab chrome://bookmarks opened is the user's: chrome.debugger.attach
//     is refused with Koan's message;
//   - tabs.create and windows.create tabs are the extension's: attach works.
//
// Talks to the DevTools protocol only (no UI DevTools), so it runs against
// any build started with --remote-debugging-port and the extension:
//
//   chrome --user-data-dir=<new dir> --remote-debugging-port=9333 \
//     --remote-allow-origins='*' \
//     --load-extension=<repo>/scripts/e2e/extensions/agent_scope
//   CDP_PORT=9333 node scripts/e2e/bookmarks_open_tab.mjs
//
// or scripts/e2e/run.sh bookmarks_open_tab (which sets CDP_PORT).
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

// A page server, so nothing needs the network.
const server = http.createServer((req, res) => {
  const t = new URL(req.url, 'http://x').searchParams.get('t') || 'page';
  res.setHeader('content-type', 'text/html');
  res.end(`<!doctype html><title>${t}</title><p>${t}</p>`);
});
await new Promise(r => server.listen(0, '127.0.0.1', r));
const pageUrl = t => `http://127.0.0.1:${server.address().port}/p?t=${t}`;

async function targets() {
  return (await fetch(`${base}/json/list`, { signal: AbortSignal.timeout(3000) })).json();
}
// The browser process answers (it is gone after the crash).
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
// Evaluates `expression` (a promise is awaited) and returns its value, or
// {error} when it threw or the connection went.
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

const countPages = async () => (await targets()).filter(t => t.type === 'page').length;

// The page: a tab showing chrome://bookmarks.
const browser = await connect((await (await fetch(`${base}/json/version`)).json())
  .webSocketDebuggerUrl);
const { targetId } = (await browser.send('Target.createTarget',
  { url: 'chrome://bookmarks' })).result;
let bm = null;
for (let i = 0; i < 40 && !bm; i++) {
  await sleep(250);
  const t = (await targets()).find(t => t.id === targetId && t.url.startsWith('chrome://bookmarks'));
  if (t) bm = await connect(t.webSocketDebuggerUrl);
}
if (!bm) {
  console.error('FAIL chrome://bookmarks did not open');
  process.exit(1);
}
for (let i = 0; i < 40; i++) {
  if (await evaluate(bm, 'typeof chrome.bookmarkManagerPrivate?.openInNewTab') === 'function') break;
  await sleep(250);
}

// One bookmark and a folder of two in the bookmarks bar ('1').
const create = d => `new Promise(r => chrome.bookmarks.create(${JSON.stringify(d)}, b => r(b.id)))`;
const one = await evaluate(bm, create({ parentId: '1', title: 'One', url: pageUrl('One') }));
const folder = await evaluate(bm, create({ parentId: '1', title: 'Folder' }));
const two = await evaluate(bm, create({ parentId: folder, title: 'Two', url: pageUrl('Two') }));
const three = await evaluate(bm, create({ parentId: folder, title: 'Three', url: pageUrl('Three') }));
check([one, folder, two, three].every(id => typeof id === 'string'), 'bookmarks created',
  JSON.stringify([one, folder, two, three]));

// Runs one menu item's calls on the page; the browser must survive, and the
// pages must grow by `more` (null: don't count, e.g. a new window).
async function menuItem(name, calls, more) {
  const before = await countPages();
  const r = await evaluate(bm, `Promise.all([${calls.join(',')}]
    .map(p => Promise.resolve(p).then(() => 'ok', e => 'error: ' + e.message)))`);
  await sleep(1500);
  if (!await alive()) {
    check(false, `${name}: the browser is still running`, 'it crashed (#829)');
    console.log(`${failed} check(s) failed`);
    process.exit(1);
  }
  const after = await countPages();
  check(more === null || after - before >= more, `${name}: the browser is still running`,
    `${JSON.stringify(r)}; pages ${before} -> ${after}`);
}
const api = 'chrome.bookmarkManagerPrivate';
await menuItem('Open in new window', [`${api}.openInNewWindow(['${one}'], false)`], null);
await menuItem('Open all in new tab group',
  [`${api}.openInNewTabGroup(['${two}', '${three}'])`], 2);
await menuItem('Open in Incognito window', [`${api}.openInNewWindow(['${one}'], true)`], null);
// The two that crashed.
await menuItem('Open in new tab', [`${api}.openInNewTab('${one}', {active: true, split: false})`], 1);
await bm.send('Page.bringToFront');
await menuItem('Open all (folder)', [
  `${api}.openInNewTab('${two}', {active: true, split: false})`,
  `${api}.openInNewTab('${three}', {active: false, split: false})`], 2);
await bm.send('Page.bringToFront');
// Split view may be refused (e.g. when the active tab can't split); it must
// not crash.
await menuItem('Open in split view', [`${api}.openInNewTab('${one}', {active: false, split: true})`], null);

// The agent_scope extension's service worker.
let sw = null;
for (let i = 0; i < 40 && !sw; i++) {
  for (const t of (await targets()).filter(t => t.type === 'service_worker')) {
    const c = await connect(t.webSocketDebuggerUrl);
    if (await evaluate(c, 'self.koanE2e === true') === true) { sw = c; break; }
    c.close();
  }
  if (!sw) await sleep(250);
}
if (!sw) {
  check(false, 'the agent_scope extension is loaded (see bookmarks_open_tab.flags)');
} else {
  const attach = tabId => `new Promise(r => chrome.debugger.attach({tabId: ${tabId}}, '1.3', () => {
      const e = chrome.runtime.lastError;
      if (e) { r('refused: ' + e.message); return; }
      chrome.debugger.detach({tabId: ${tabId}}, () => { void chrome.runtime.lastError; r('attached'); });
    }))`;
  // A tab chrome://bookmarks opened: the user's.
  const userTab = await evaluate(sw,
    `chrome.tabs.query({url: '${pageUrl('One')}'}).then(ts => ts.find(t => !t.incognito)?.id)`);
  const u = typeof userTab === 'number' ? await evaluate(sw, attach(userTab)) : 'no tab';
  check(typeof u === 'string' && u.startsWith('refused') && u.includes("user's"),
    'a tab chrome://bookmarks opened is the user\'s (debugger refused)', u);
  // tabs.create: the extension's.
  const created = await evaluate(sw,
    `chrome.tabs.create({url: '${pageUrl('Agent')}', active: false}).then(t => t.id)`);
  await sleep(800);
  const a = typeof created === 'number' ? await evaluate(sw, attach(created)) : JSON.stringify(created);
  check(a === 'attached', 'a tab chrome.tabs.create opened is the extension\'s (debugger attaches)', a);
  // windows.create: the extension's.
  const winTab = await evaluate(sw,
    `chrome.windows.create({url: '${pageUrl('AgentWindow')}', focused: false}).then(w => w.tabs[0].id)`);
  await sleep(800);
  const w = typeof winTab === 'number' ? await evaluate(sw, attach(winTab)) : JSON.stringify(winTab);
  check(w === 'attached', 'a tab chrome.windows.create opened is the extension\'s (debugger attaches)', w);
  sw.close();
}

check(await alive(), 'the browser is still running at the end');
bm.close();
browser.close();
server.close();
console.log(failed ? `${failed} check(s) failed` : 'all checks passed');
process.exit(failed ? 1 : 0);
