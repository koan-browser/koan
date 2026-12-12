// A cancelled tab drag in the sidebar leaves the rows as the tab tree has
// them, and a drop outside the sidebar is a cancel (#837).
//
// The core drives a drag through the shell's DropTarget (tab_drag_api.mojom:
// OnDragEntered, OnDrag, OnDrop, OnDragCancelled), which
// webui-browser-tab-strip implements. This test calls those methods on the
// shell's tab strip itself, with the points the core would send, so it runs
// on any build and needs no real pointer:
//   1. Drag the first tab two rows down, close another tab and let a title
//      change while it is held, then cancel (what Escape does): the rows are
//      the tree's, with no row for the closed tab, the new title, and the
//      dragged tab back first.
//   2. Drag it down, then over the page: the rows go back to the tree's order
//      and the dragged row to its slot; drop there: nothing moves.
//   3. Drag it down and drop in the sidebar: the tab moves there (the drop
//      still commits).
// What it cannot reach is the core's half: that the native drag never tears
// a tab off into a new window (kKoanTabsTearOff in upstream's
// tab_drag_session.cc), and that Escape reaches the drag. Those
// are the tester's steps in the pull request (real pointer and keyboard).
//
//   chrome --user-data-dir=<new dir> --remote-debugging-port=9333 \
//     --remote-allow-origins='*'
//   CDP_PORT=9333 node scripts/e2e/tab_drag_cancel.mjs
//
// or scripts/e2e/run.sh tab_drag_cancel (which sets CDP_PORT).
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

// Pages with a fixed title, and one whose title changes on request.
const server = http.createServer((req, res) => {
  const t = new URL(req.url, 'http://x').searchParams.get('t') || 'page';
  res.setHeader('content-type', 'text/html');
  res.end(`<!doctype html><title>${t}</title><p>${t}</p>`);
});
await new Promise(r => server.listen(0, '127.0.0.1', r));
const pageUrl = t => `http://127.0.0.1:${server.address().port}/p?t=${t}`;

const targets = async () =>
  (await fetch(`${base}/json/list`, { signal: AbortSignal.timeout(3000) })).json();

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
    { expression, awaitPromise: true, returnByValue: true });
  if (r.error) throw new Error(r.error.message);
  if (r.result.exceptionDetails) {
    throw new Error(r.result.exceptionDetails.exception?.description ||
                    r.result.exceptionDetails.text);
  }
  return r.result.result.value;
}

const browser = await connect(
  (await (await fetch(`${base}/json/version`)).json()).webSocketDebuggerUrl);
const names = ['Alpha', 'Bravo', 'Charlie', 'Delta'];
const ids = {};
for (const t of names) {
  ids[t] = (await browser.send('Target.createTarget', { url: pageUrl(t) })).result.targetId;
}
// Close what else is open, so the window holds the four tabs alone.
await sleep(1500);
for (const t of await targets()) {
  if (t.type === 'page' && !Object.values(ids).includes(t.id)) {
    await browser.send('Target.closeTarget', { targetId: t.id });
  }
}
await sleep(1000);

const shellTarget = (await targets()).find(t => t.url.startsWith('chrome://webui-browser'));
if (!shellTarget) {
  console.error('no shell (chrome://webui-browser) target');
  process.exit(2);
}
const shell = await connect(shellTarget.webSocketDebuggerUrl);

// The shell's tab strip, its rows and the drop target calls, as `__drag`.
await evaluate(shell, `(() => {
  function find(root) {
    for (const el of root.querySelectorAll('*')) {
      if (el.localName === 'webui-browser-tab-strip') return el;
      if (el.shadowRoot) { const f = find(el.shadowRoot); if (f) return f; }
    }
    return null;
  }
  const strip = find(document);
  const frame = () => new Promise(r => requestAnimationFrame(() => setTimeout(r, 50)));
  const rowEl = title => [...strip.shadowRoot.querySelectorAll('webui-browser-tab')]
      .find(e => e.tabData.title === title);
  window.__drag = {
    strip,
    // Tab titles as rows, and as the tree has them.
    rows: () => strip.items_.filter(r => r.type === 'tab').map(r => r.tabData.title),
    tree: () => strip.tree_.tabs().map(t => t.title),
    idOf: title => strip.tree_.tabs().find(t => t.title === title)?.id,
    center: title => {
      const r = rowEl(title).getBoundingClientRect();
      return {x: Math.round(r.left + r.width / 2), y: Math.round(r.top + r.height / 2)};
    },
    transform: title => rowEl(title)?.style.transform ?? null,
    dragging: () => strip.hasAttribute('drag-in-progress') ||
        !!strip.shadowRoot.querySelector('[dragging]'),
    // A point over the page, right of the sidebar.
    overPage: () => {
      const r = strip.getBoundingClientRect();
      return {x: Math.round(r.right + 200), y: Math.round(r.top + 200)};
    },
    async enter(title) {
      strip.onDragEntered([this.idOf(title)], this.center(title), 0.5);
      await frame();
    },
    // Moves in steps, as the pointer would.
    async move(from, to, steps = 8) {
      for (let i = 1; i <= steps; i++) {
        strip.onDrag({x: Math.round(from.x + (to.x - from.x) * i / steps),
                      y: Math.round(from.y + (to.y - from.y) * i / steps)});
        await frame();
      }
    },
    async drop(title, point) { strip.onDrop([this.idOf(title)], point); await frame(); },
    async cancel() { strip.onDragCancelled(); await frame(); },
  };
  return true;
})()`);
const d = expr => evaluate(shell, expr);
const settle = async () => { await sleep(600); };
// The tree changes only on the core's events, so its order is the core's.
// CDP lists the core's tabs (in no particular order): the same titles.
const coreTitles = async () =>
  (await targets()).filter(t => t.type === 'page').map(t => t.title).sort();
const sorted = a => [...a].sort();

check(JSON.stringify(await d('__drag.tree()')) === JSON.stringify(names),
      'the window starts with Alpha, Bravo, Charlie, Delta', JSON.stringify(await d('__drag.tree()')));

// 1. Cancel after the tabs changed during the drag.
{
  await d(`(async () => {
    await __drag.enter('Alpha');
    // Measured once the drag shows its drop zones, which push the rows down.
    const a = __drag.center('Alpha'), c = __drag.center('Charlie');
    await __drag.move(a, {x: a.x, y: c.y + 4});
  })()`);
  const during = await d('__drag.rows()');
  check(during[0] !== 'Alpha', 'the dragged row moves down while held', JSON.stringify(during));
  await browser.send('Target.closeTarget', { targetId: ids.Delta });
  const bravo = await connect((await targets()).find(t => t.id === ids.Bravo).webSocketDebuggerUrl);
  await evaluate(bravo, `document.title = 'Bravo renamed'`);
  bravo.close();
  await settle();
  await d('__drag.cancel()');
  await settle();
  const rows = await d('__drag.rows()');
  const tree = await d('__drag.tree()');
  check(JSON.stringify(rows) === JSON.stringify(tree), 'after a cancel the rows are the tree',
        `rows ${JSON.stringify(rows)}, tree ${JSON.stringify(tree)}`);
  check(!rows.includes('Delta'), 'no row for a tab closed during the drag', JSON.stringify(rows));
  check(rows.includes('Bravo renamed'), 'a title changed during the drag is current', JSON.stringify(rows));
  check(rows[0] === 'Alpha', 'the dragged tab is back in its place', JSON.stringify(rows));
  check(!(await d('__drag.dragging()')), 'no drag state left (drop zones gone)');
  check(JSON.stringify(await coreTitles()) === JSON.stringify(sorted(tree)),
        'the core has the same tabs', JSON.stringify(await coreTitles()));
}

// 2. Over the page the rows go back; a drop there moves nothing.
{
  const before = await d('__drag.tree()');
  await d(`(async () => {
    await __drag.enter('Alpha');
    // Measured once the drag shows its drop zones, which push the rows down.
    const a = __drag.center('Alpha'), c = __drag.center('Charlie');
    await __drag.move(a, {x: a.x, y: c.y + 4});
  })()`);
  const moved = await d('__drag.rows()');
  check(moved[0] !== 'Alpha', 'held over the sidebar, the row moves', JSON.stringify(moved));
  await d(`(async () => {
    const c = __drag.center('Charlie');
    await __drag.move(c, __drag.overPage());
  })()`);
  const outside = await d('__drag.rows()');
  check(JSON.stringify(outside) === JSON.stringify(before),
        'over the page the rows are back in the tree\'s order', JSON.stringify(outside));
  check(['', 'none'].includes(await d(`__drag.transform('Alpha')`)),
        'over the page the dragged row sits in its slot', await d(`__drag.transform('Alpha')`));
  await d(`__drag.drop('Alpha', __drag.overPage())`);
  await settle();
  const after = await d('__drag.tree()');
  check(JSON.stringify(after) === JSON.stringify(before), 'a drop over the page moves nothing',
        JSON.stringify(after));
  check(JSON.stringify(await d('__drag.rows()')) === JSON.stringify(after), 'and the rows are the tree');
  check(!(await d('__drag.dragging()')), 'no drag state left after a drop outside');
}

// 3. A drop in the sidebar still moves the tab.
{
  await d(`(async () => {
    await __drag.enter('Alpha');
    // Measured once the drag shows its drop zones, which push the rows down.
    const a = __drag.center('Alpha'), c = __drag.center('Charlie');
    await __drag.move(a, {x: a.x, y: c.y + 4});
    await __drag.drop('Alpha', {x: a.x, y: c.y + 4});
  })()`);
  await settle();
  const tree = await d('__drag.tree()');
  check(tree[tree.length - 1] === 'Alpha', 'a drop in the sidebar moves the tab there (the core\'s move event)', JSON.stringify(tree));
  check(JSON.stringify(await d('__drag.rows()')) === JSON.stringify(tree), 'and the rows are the tree');
}

shell.close();
browser.close();
server.close();
console.log(failed ? `${failed} check(s) failed` : 'all checks passed');
process.exit(failed ? 1 : 0);
