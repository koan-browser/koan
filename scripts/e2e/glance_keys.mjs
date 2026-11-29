// End-to-end test of the keyboard while a Glance is open, with keys sent
// the way the platform sends them: to the window's host, which hands them to
// the window that has the focus (aura). glance.mjs sends its keys over CDP
// straight to the Glance page, which skips that step, so it passed while
// real Esc, Ctrl+W, Ctrl+O and Ctrl+L did nothing (#611): the card's child
// widget couldn't take the focus, so the Glance page never had it.
//
//   scripts/e2e/run.sh glance_keys
//   (serves scripts/e2e/pages/glance_keys.html over http://127.0.0.1: Glance
//   takes web links only)
//
// Not on macOS: there the card is its own key window, and glance.mjs's real
// Cmd+O covers it.
import { createServer } from 'node:http';
import { readFileSync } from 'node:fs';
import { ALT, IS_MAC, check, connect, evalIn, finish, pages, shownViews, sleep,
         views, waitFor, whole } from './lib/koan.mjs';

const UI_PORT = process.env.UI_PORT;
const VKEY = { Escape: 0x1b, L: 0x4c, O: 0x4f, W: 0x57, A: 0x41 };
const EF_CONTROL_DOWN = 1 << 2;

if (IS_MAC) {
  console.log('SKIP  glance_keys: the card is a key window of its own on macOS (glance.mjs)');
  process.exit(0);
}

// A key press and release to the browser window's host, as the platform
// delivers one: UI DevTools' DOM.dispatchKeyEvent on a Window node goes
// through WindowTreeHost::DispatchKeyEventPostIME to the focused window,
// with the focus manager's handlers on the way.
async function hostKey(keyCode, flags = 0) {
  const c = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  try {
    await c.send('DOM.enable');
    const doc = (await c.send('DOM.getDocument', { depth: -1 })).result.root;
    const holds = n => (n.attributes ?? []).includes('BrowserView') || (n.children ?? []).some(holds);
    const find = n => n.nodeName === 'Window' && holds(n) ? n.nodeId :
        (n.children ?? []).map(find).find(Boolean) ?? null;
    const win = find(doc);
    if (!win) throw new Error('hostKey(): no browser window in UI DevTools');
    for (const type of ['keyPressed', 'keyReleased']) {
      await c.send('DOM.dispatchKeyEvent', { nodeId: win,
          event: { type, keyCode, code: 0, flags, key: 0, isChar: false } });
    }
  } finally {
    c.close();
  }
  await sleep(1200);
}

// The test page, over http (a file:// link isn't a Glance).
const html = readFileSync(new URL('./pages/glance_keys.html', import.meta.url));
const server = createServer((req, res) => {
  res.writeHead(200, { 'content-type': 'text/html' });
  res.end(html);
});
await new Promise(r => server.listen(0, '127.0.0.1', r));
const PAGE = `http://127.0.0.1:${server.address().port}/glance_keys.html`;
{
  const [first] = await pages();
  const c = await connect(first.webSocketDebuggerUrl);
  await c.send('Page.navigate', { url: PAGE });
  c.close();
  await waitFor(async () => (await pages()).some(p => p.url === PAGE), 8000);
  await sleep(1000);
}

const glanceOpen = async () => shownViews(await views(), 'KoanGlanceView').length > 0;
// The URL bar is open: floating over the page, or (over a Glance) in place
// in the sidebar with the Glance page's address.
const barOpen = async () => {
  const vs = await views();
  return shownViews(vs, 'KoanUrlBarBackdrop').length > 0 ||
      shownViews(vs, 'OmniboxViewViews').some(v => (v.props.Text ?? '').includes('glance=1'));
};
const tab = async () => (await pages()).find(p => p.url === PAGE);
const glancePage = async () => (await pages()).find(p => p.url.includes('glance=1'));

async function openGlance() {
  const page = await tab();
  const box = JSON.parse(await evalIn(page,
      `JSON.stringify(document.getElementById('glance').getBoundingClientRect())`));
  const c = await connect(page.webSocketDebuggerUrl);
  const base = { x: whole(box.x + 10), y: whole(box.y + 10), modifiers: ALT,
                 button: 'left', clickCount: 1 };
  await c.send('Input.dispatchMouseEvent', { ...base, type: 'mousePressed' });
  await c.send('Input.dispatchMouseEvent', { ...base, type: 'mouseReleased' });
  c.close();
  // Until the page in the card has loaded and the open animation is over.
  await waitFor(async () => (await glancePage()) && (await glanceOpen()), 8000);
  await sleep(1000);
  return glanceOpen();
}

async function closeLeftover() {
  for (let i = 0; i < 3 && (await glanceOpen()); i++) {
    const g = await glancePage();
    if (g) await evalIn(g, 'window.close()');
    await sleep(1500);
  }
  if (await barOpen()) await hostKey(VKEY.Escape);
}

// The path itself: without a Glance, Ctrl+L opens the URL bar, Esc gives
// the focus back to the page, and a key then reaches it. (If these fail, the
// checks below say nothing.)
await hostKey(VKEY.L, EF_CONTROL_DOWN);
check('Without a Glance Ctrl+L opens the URL bar', await barOpen());
await hostKey(VKEY.Escape);
check('...and Esc closes it', !(await barOpen()));
await hostKey(VKEY.A);
const tabKeys = JSON.parse(await evalIn(await tab(), 'JSON.stringify(keys)'));
check('Without a Glance a key reaches the page', tabKeys.includes('a') || tabKeys.length > 0,
      JSON.stringify(tabKeys));

// A key reaches the Glance page, not the tab under it.
check('Alt+click opens Glance', await openGlance());
await hostKey(VKEY.A);
const g = await glancePage();
const inGlance = g ? JSON.parse(await evalIn(g, 'JSON.stringify(keys)')) : [];
check('A key goes to the Glance page', inGlance.length > 0, JSON.stringify(inGlance));
check('The Glance page has the focus', g && (await evalIn(g, 'document.hasFocus()')) === true);

// Esc closes it.
await hostKey(VKEY.Escape);
check('Esc closes Glance', !(await glanceOpen()));
await closeLeftover();

// Ctrl+W closes the card, not the tab.
const before = (await pages()).length;
check('Alt+click opens Glance again', await openGlance());
await hostKey(VKEY.W, EF_CONTROL_DOWN);
check('Ctrl+W closes Glance and keeps the tab',
      !(await glanceOpen()) && !!(await tab()) && (await pages()).length === before,
      `${(await pages()).length} page(s), ${before} before`);
await closeLeftover();

// Ctrl+O expands it to a tab.
await openGlance();
await hostKey(VKEY.O, EF_CONTROL_DOWN);
const after = await pages();
check('Ctrl+O expands Glance into a tab',
      !(await glanceOpen()) && after.length === before + 1 && after.some(p => p.url.includes('glance=1')),
      `${before} -> ${after.length} page(s)`);
// Back to the test page's tab, the expanded one closed.
const expanded = after.find(p => p.url.includes('glance=1'));
if (expanded) {
  await fetch(`http://127.0.0.1:${process.env.CDP_PORT}/json/close/${expanded.id}`);
  await sleep(1500);
}
await closeLeftover();

// Ctrl+L opens the URL bar with the Glance page's address; Esc closes the
// bar and leaves the card.
check('Alt+click opens Glance a third time', await openGlance());
await hostKey(VKEY.L, EF_CONTROL_DOWN);
check('Ctrl+L in a Glance opens the URL bar', await barOpen());
const bar = await barOpen();
await hostKey(VKEY.Escape);
check('Esc then closes the URL bar and keeps Glance',
      bar && !(await barOpen()) && (await glanceOpen()));
// ...and gives the Glance page the focus back: a key reaches it, and a
// second Esc closes the card (#629: it stayed open, Esc went nowhere).
{
  const g = await glancePage();
  if (g) await evalIn(g, 'keys.length = 0');
  await hostKey(VKEY.A);
  const after = g ? JSON.parse(await evalIn(g, 'JSON.stringify(keys)')) : [];
  check('After Ctrl+L, Esc a key goes to the Glance page again', after.length > 0,
        JSON.stringify(after));
  check('...which has the focus', g && (await evalIn(g, 'document.hasFocus()')) === true);
}
await hostKey(VKEY.Escape);
check('A second Esc closes Glance (#629)', !(await glanceOpen()));
check('...and the URL bar stays closed', !(await barOpen()));
await closeLeftover();

// The same, Esc at once after Ctrl+L: no key in between.
check('Alt+click opens Glance a fourth time', await openGlance());
await hostKey(VKEY.L, EF_CONTROL_DOWN);
check('Ctrl+L opens the URL bar again', await barOpen());
check('...in the sidebar pill, not floating over the tab',
      shownViews(await views(), 'KoanUrlBarBackdrop').length === 0);
await hostKey(VKEY.Escape);
check('Esc closes the URL bar again, the card stays',
      !(await barOpen()) && (await glanceOpen()));
await hostKey(VKEY.Escape);
check('The next Esc closes Glance (#629)', !(await glanceOpen()));
await closeLeftover();

server.close();
finish();
