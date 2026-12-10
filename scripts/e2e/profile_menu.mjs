// The sidebar's Profile button opens a menu of profiles above the button, in
// every profile's window, without crashing (#831).
//
// Before: the button opened Chromium's profile bubble, which opens below its
// anchor (off screen for a footer button) and, in a window of a profile that
// has another profile next to it, crashed the browser (SIGSEGV at 0x28 in
// ProfileMenuView::BuildOtherProfilesSection: no ColorProviderBrowserHelper
// without a BrowserView). Now it opens the app menu's "Your Koan" submenu as
// a native menu anchored on the button (koan_profile_menu.cc).
//
// Steps, each checked:
//   1. One profile: the button opens a native menu (customize, close, the
//      "Other profiles" title, add, guest, manage), wholly on screen and
//      above the button; a click outside closes it, and so does a click on
//      the button itself (the menu takes it, nothing opens again).
//   2. Its "Add new profile" opens a second profile in a window of its own.
//   3. In that window the button opens the menu with the first profile
//      listed, and the browser is still there (this is where it crashed).
//   4. That entry switches to the first profile: no new window, no crash.
//   5. "Manage profiles" opens the profile picker.
//   6. An Incognito window's chip opens the menu too, above the chip.
//
// With SSH remote profiles (#827) the button first opens the shell's small
// menu; its "Profiles…" item opens this one, and the test goes that way.
//
// Needs UI DevTools (native menus) and the DevTools protocol, as run.sh
// starts Koan: scripts/e2e/run.sh profile_menu. By hand, against any build:
//
//   chrome --user-data-dir=<new dir> --ozone-platform=headless \
//     --ozone-override-screen-size=1280,800 --window-size=1280,800 \
//     --enable-ui-devtools=9832 --remote-debugging-port=9833 \
//     --remote-allow-origins='*' \
//     --enable-features=ui-debug-tools-enable-synthetic-events
//   UI_PORT=9832 CDP_PORT=9833 node scripts/e2e/profile_menu.mjs
//
// (KOAN_CHROME_ARGS, the browser's command line one argument per line, as
// run.sh sets it, lets the test open the second profile from the command
// line if "Add new profile" opened nothing.)
//
// Menu items are found by position (UI DevTools can't read their labels).
import { spawn } from 'node:child_process';

import { check, connect, finish, half, openMenus, sleep, viewTree, waitFor }
  from './lib/koan.mjs';
import { rootMouse } from './lib/mac.mjs';

const CDP = `http://127.0.0.1:${process.env.CDP_PORT}`;
const UI = `ws://127.0.0.1:${process.env.UI_PORT}/0`;

async function targets() {
  return (await fetch(`${CDP}/json/list`, { signal: AbortSignal.timeout(5000) })).json();
}
async function alive() {
  try {
    await fetch(`${CDP}/json/version`, { signal: AbortSignal.timeout(3000) });
    return true;
  } catch {
    return false;
  }
}
// The windows' shells (chrome://webui-browser), oldest first as listed.
const shells = async () => (await targets()).filter(
    t => t.url.startsWith('chrome://webui-browser') && t.webSocketDebuggerUrl);

async function evalIn(target, expression) {
  const c = await connect(target.webSocketDebuggerUrl);
  try {
    const r = await c.send('Runtime.evaluate',
        { expression, returnByValue: true, awaitPromise: true, userGesture: true });
    return r.result?.result?.value;
  } finally {
    c.close();
  }
}

// Clicks the shell's Profile button (or the Incognito chip) and returns its
// box on screen. With #827's small menu, picks its "Profiles…" item.
async function clickProfileButton(shell) {
  return evalIn(shell, `(async () => {
    const root = document.querySelector('webui-browser-app').shadowRoot;
    const button = root.querySelector('#avatarButton');
    const r = button.getBoundingClientRect();
    button.click();
    await new Promise(r => setTimeout(r, 300));
    const small = root.querySelector('#profileMenu');
    if (small && small.matches(':popover-open')) {
      small.querySelector('button').click();
    }
    return { left: screenX + r.left, top: screenY + r.top, right: screenX + r.right,
             bottom: screenY + r.bottom, screenW: screen.width, screenH: screen.height };
  })()`);
}

// The open menu widgets' boxes on screen (UI DevTools Widget nodes carry
// their screen bounds), newest last.
async function menuWidgets() {
  const ui = await connect(UI);
  await ui.send('DOM.enable');
  await ui.send('CSS.enable');
  const doc = (await ui.send('DOM.getDocument', { depth: -1 })).result.root;
  const found = [];
  const walk = n => {
    const a = n.attributes ?? [];
    if (n.nodeName === 'Widget' && a[a.indexOf('name') + 1] === 'MenuHost') found.push(n);
    for (const c of n.children ?? []) walk(c);
  };
  walk(doc);
  const out = [];
  for (const n of found) {
    const r = await ui.send('CSS.getMatchedStylesForNode', { nodeId: n.nodeId });
    const p = {};
    for (const rule of r.result?.matchedCSSRules ?? []) {
      for (const prop of rule.rule.style.cssProperties) p[prop.name] = prop.value;
    }
    if (p.Visible !== 'false') out.push({ x: +p.X, y: +p.Y, w: +p.Width, h: +p.Height });
  }
  ui.close();
  return out;
}

// The newest open menu, or null (also when the browser is gone).
async function openMenu() {
  try {
    return openMenus(await viewTree()).at(-1) ?? null;
  } catch {
    return null;
  }
}

// Opens the menu from `shell` and checks it: open, on screen, above the
// button. Returns {menu, button, box} or null.
async function openAndCheck(shell, what, items) {
  const button = await clickProfileButton(shell);
  const menu = await waitFor(openMenu, 4000);
  if (!await alive()) {
    check(`${what}: the browser is still running`, false, 'it crashed');
    finish();
  }
  check(`${what}: the button opens a native menu`, !!menu,
        menu ? '' : 'no menu (Chromium\'s bubble is not a menu)');
  if (!menu) return null;
  if (items) {
    check(`${what}: the menu has ${items} items`, menu.items.length === items,
          `${menu.items.length}`);
  }
  const box = (await menuWidgets()).at(-1);
  const detail = `menu ${JSON.stringify(box)}, button ${JSON.stringify(button)}`;
  check(`${what}: the menu is wholly on screen`,
        box && box.x >= 0 && box.y >= 0 && box.x + box.w <= button.screenW &&
        box.y + box.h <= button.screenH, detail);
  check(`${what}: the menu opens above the button`,
        box && box.y + box.h <= button.top + 2, detail);
  return { menu, button, box };
}

// A press and release at (x, y) on screen, sent to the menu's root view.
async function pressAt(menu, box, x, y) {
  await rootMouse(menu.root, ['mousePressed', 'mouseReleased'], x - box.x, y - box.y);
  await sleep(1000);
}

// Picks `item` of `menu`.
async function pick(menu, item) {
  await rootMouse(menu.root, ['mouseMoved'], item.ax + 8, item.ay + half(item.h));
  await sleep(400);
  await rootMouse(menu.root, ['mousePressed', 'mouseReleased'],
                  item.ax + 8, item.ay + half(item.h));
  await sleep(1500);
}

// 1. One profile.
const [first] = await shells();
check('a window with a shell is open', !!first);
if (!first) finish();
let opened = await openAndCheck(first, 'one profile');
// Customize, Close, the "Other profiles" title, Add, (Guest), Manage.
const oneProfileItems = opened?.menu.items.length ?? 0;
check('one profile: customize, close, the title, add and manage are there',
      oneProfileItems >= 5, `${oneProfileItems} items`);
if (opened) {
  const { menu, box } = opened;
  await pressAt(menu, box, box.x + box.w + 200, Math.max(0, box.y - 50));
  check('one profile: a click outside closes the menu', !(await openMenu()));
}
opened = await openAndCheck(first, 'one profile, again');
if (opened) {
  const { menu, box, button } = opened;
  await pressAt(menu, box, Math.floor((button.left + button.right) / 2),
                Math.floor((button.top + button.bottom) / 2));
  await sleep(500);
  check('one profile: a click on the button closes the menu (and opens nothing)',
        !(await openMenu()));
}

// 2. Add a profile from the menu: items.at(-3) with Guest, else at(-2).
opened = await openAndCheck(first, 'add');
if (opened) {
  const guest = oneProfileItems >= 6;
  await pick(opened.menu, opened.menu.items.at(guest ? -3 : -2));
}
let two = await waitFor(async () => (await shells()).length >= 2 && await shells(), 15000);
check('"Add new profile" opens a second window', !!two, `${(await shells()).length} shells`);
// Without it, the second profile from the command line (the process
// singleton hands it to the running browser), so step 3 still runs.
if (!two && process.env.KOAN_CHROME_ARGS) {
  const args = process.env.KOAN_CHROME_ARGS.split('\n').filter(Boolean);
  spawn(args[0], [...args.slice(1), '--profile-directory=Profile 1'],
        { stdio: 'ignore', detached: true }).unref();
  two = await waitFor(async () => (await shells()).length >= 2 && await shells(), 25000);
  console.log(`note: second profile from the command line: ${two ? 'opened' : 'did not open'}`);
}

// 3. The second profile's window: the first profile is listed.
if (two) {
  const second = two.find(s => s.id !== first.id);
  // The new profile's customization dialog may be up; the menu opens anyway.
  await sleep(1500);
  opened = await openAndCheck(second, 'second profile', oneProfileItems + 1);
  // 4. Switch to the first profile (the entry after the title).
  if (opened) {
    const before = (await shells()).length;
    await pick(opened.menu, opened.menu.items[3]);
    check('switching to the first profile keeps the browser running', await alive());
    check('switching to the first profile opens no new window',
          (await shells()).length === before, `${(await shells()).length} shells`);
  }
}

// 5. Manage profiles: the profile picker.
opened = await openAndCheck(first, 'manage');
if (opened) {
  await pick(opened.menu, opened.menu.items.at(-1));
  const picker = await waitFor(async () => (await targets()).find(
      t => t.url.startsWith('chrome://profile-picker')), 8000);
  check('"Manage profiles" opens the profile picker', !!picker);
}

// 6. Incognito: a new Incognito window (the shell's command), then its chip.
{
  const known = new Set((await shells()).map(s => s.id));
  await evalIn(first, `chrome.send('koanRunCommand', ['new-incognito-window'])`);
  const incognito = await waitFor(
      async () => (await shells()).find(s => !known.has(s.id)), 8000);
  check('an Incognito window opens', !!incognito);
  if (incognito) {
    const chip = await waitFor(() => evalIn(incognito, `!!document
        .querySelector('webui-browser-app')?.shadowRoot
        ?.querySelector('#avatarButton.incognito-chip')`), 8000);
    check('its footer has the Incognito chip', chip === true);
    opened = await openAndCheck(incognito, 'incognito');
    if (opened) {
      const { menu, box } = opened;
      await pressAt(menu, box, box.x + box.w + 200, Math.max(0, box.y - 50));
      check('incognito: a click outside closes the menu', !(await openMenu()));
    }
  }
}

check('the browser is still running at the end', await alive());
finish();
