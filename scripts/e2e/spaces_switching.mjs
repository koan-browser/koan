// End-to-end test of switching Spaces against a real build, with pages that
// count their loads: a real mouse wheel and a swipe over the sidebar (events
// through the window, so upstream's swipe controller and Koan's wheel
// handler see them), wrapping around past the last Space, swiping past
// unloaded Spaces without loading their other tabs, switching to a tab of
// another Space (it stays the tab shown), a restart (the Spaces, their
// names, icons, theme and order come back, no extra Space appears, a
// selected Essential stays selected, and swiping through them loads only the
// tab each one lands on), and Move To into an unloaded Space loading only
// the moved tab.
//
// On macOS the Space header's and the tabs' menus are native NSMenus, which
// UI DevTools can't reach (NATIVE_MENUS in lib/koan.mjs): the test_helper
// extension (spaces_switching.flags) unloads the other Spaces' tabs and pins
// the Essential instead, and the icon, theme and Move To steps are skipped.
//
//   scripts/e2e/run.sh spaces_switching
import { spawn } from 'node:child_process';
import { openSync } from 'node:fs';
import { servePages } from '../perf/pages_server.mjs';
import {
  CDP_PORT, CTRL, ALT, UI_PORT, browserCall, check, connect, createSpace, evalIn, finish, key,
  menuMouse, onPage, openMenus, pages, sleep, tabMenuCommand, viewEvent, viewMouse, viewTree,
  visiblePage, waitFor, windowTints, ACCEL, NATIVE_MENUS, NATIVE_MENU_WHY, SHIFT,
} from './lib/koan.mjs';
import { IS_MAC, askTestHelper, skipped } from './lib/mac.mjs';

const site = await servePages();
const url = id => `${site.origin}/power.html?count=${id}`;
const byId = id => (p => p.url.endsWith(`count=${id}`));
const find = async id => (await pages()).find(byId(id));

// Each page counts its loads in localStorage["loads:<id>"]; one origin, so
// any loaded page reads them all. Scripts only run in pages known to be
// loaded, so that no check depends on what DevTools does with an unloaded
// tab.
async function loads(reader) {
  const json = await evalIn(await find(reader), 'JSON.stringify({...localStorage})');
  return Object.fromEntries(Object.entries(JSON.parse(json ?? '{}'))
      .map(([k, v]) => [k.replace('loads:', ''), Number(v)]));
}
// Whether page `id` (expected to be loaded) is the one on screen.
const isShown = async id =>
  await evalIn(await find(id), 'document.visibilityState') === 'visible';
const show = n => Object.entries(n).sort().map(([k, v]) => `${k}: ${v}x`).join(', ');
const delta = (after, before) => Object.fromEntries(
    Object.entries(after).map(([k, v]) => [k, v - (before[k] ?? 0)]));

async function navigate(page, to) {
  await onPage(page, c => c.send('Page.navigate', { url: to }));
  await waitFor(async () => (await pages()).find(p => p.id === page.id)?.url === to);
  await sleep(500);
}

// The sidebar: Space buttons (name, icon, active), the header.
async function sidebar() {
  const vs = await viewTree();
  // In their order on screen (UI DevTools doesn't follow reordered views).
  const buttons = vs.filter(v => v.cls === 'KoanSpaceButton' && v.shown)
      .sort((a, b) => a.ax - b.ax).map(b => ({
    name: b.props.TooltipText ?? '', icon: b.props.Label ?? '',
    active: b.props.Active === 'true', view: b }));
  const header = vs.find(v => v.cls === 'KoanSpaceHeaderView' && v.shown && v.h > 0);
  const root = header && vs.find(v => v.widget === header.widget && v.path.length === 0);
  return { vs, buttons, header, root, name: header?.props.Name ?? '',
           icon: header?.props.Icon ?? '' };
}

async function click(view, button = 'left') {
  await viewMouse(view, 'mousePressed', 10, 10, button);
  await viewMouse(view, 'mouseReleased', 10, 10, button);
  await sleep(1200);
}

// Mouse wheel notches over the sidebar, sent to the window's root view so
// they go through the event pipeline (pre-target handlers included), in one
// burst: one gesture for upstream's swipe controller.
// On macOS the sidebar takes only native wheel events (scroll events with
// wheel ticks), which UI DevTools can't send: there the switch goes through
// Cmd+Alt+Right / Left, the same Navigate() as the wheel's, one Space a call.
async function wheel(direction, notches = 1) {
  if (IS_MAC) {
    const right = direction === 'right';
    await key(await visiblePage(), right ? 39 : 37, ACCEL | ALT, right ? 'ArrowRight' : 'ArrowLeft');
    await sleep(1500);
    return;
  }
  const { root, header } = await sidebar();
  const ui = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await ui.send('DOM.enable');
  await ui.send('DOM.getDocument', { depth: -1 });
  for (let i = 0; i < notches; i++) {
    await ui.send('DOM.dispatchMouseEvent', { nodeId: root.nodeId, event: {
      type: 'mouseWheel', x: header.ax + 30, y: header.ay + 10, button: 'none',
      wheelDirection: direction } });
  }
  ui.close();
  // Past upstream's gesture timeout (300 ms) and Zen's slide.
  await sleep(1500);
}

// The theme picker's dots ("r,g,b@x,y;…"), empty without a picker or
// colours; Esc on one of its views closes it.
async function pickerDots() {
  const view = (await viewTree()).find(v => v.cls === 'KoanThemePickerView' && v.shown);
  return view?.props.Dots?.replace(/^"(.*)"$/, '$1') ?? '';
}
async function closePicker(view) {
  if (view) {
    await viewEvent(view, 'DOM.dispatchKeyEvent', { type: 'keyPressed', keyCode: 27,
      code: 0, flags: 0, key: 0, isChar: false });
  }
  await sleep(1000);
}

// Unload All Other Spaces: the header menu's item, or on macOS the
// test_helper extension unloading the tabs of the other Spaces (`others`:
// page ids), asked from page `from`.
async function unloadOthers(from, others) {
  if (NATIVE_MENUS) {
    await askTestHelper(await find(from), { discard: others.map(url) }, 2000);
    return;
  }
  const menu = await headerMenu();
  // ... Unload Space, Unload All Other Spaces, Create Space, Delete Space,
  // Space Routing Settings.
  await menuMouse(menu, menu.items.at(-4));
  await sleep(2000);
}

async function headerMenu() {
  const { header } = await sidebar();
  await viewMouse(header, 'mousePressed', 20, 20, 'right');
  await viewMouse(header, 'mouseReleased', 20, 20, 'right');
  await sleep(1500);
  return openMenus(await viewTree())[0];
}

// ---- Three Spaces: "Space" (a1, a2), B (b1, b2) and C (c1, c2), each on
// its second tab.
await navigate(await visiblePage(), url('a1'));
await browserCall('Target.createTarget', { url: url('a2'), background: true });
await sleep(1500);
for (const name of ['B', 'C']) {
  await createSpace(await visiblePage(), name);
  const id = name.toLowerCase();
  await navigate(await visiblePage(), url(`${id}1`));
  await browserCall('Target.createTarget', { url: url(`${id}2`) });
  await sleep(1500);
}
let s = await sidebar();
check('Three Spaces, each on its second tab',
      s.buttons.map(b => b.name).join() === 'Space,B,C' && s.name === 'C' &&
      await isShown('c2'),
      `${s.buttons.map(b => b.name).join()} / ${s.name}`);

// ---- Back to the first Space; unload the others.
await click(s.buttons[0].view);
s = await sidebar();
check('The first Space shows its last active tab', s.name === 'Space' &&
      await isShown('a1'));
await unloadOthers('a1', ['b1', 'b2', 'c1', 'c2']);
let before = await loads('a1');

// ---- A real wheel over the sidebar switches Space (upstream's swipe on
// Linux), landing on each Space's last active tab without loading its
// first one.
await wheel('right');
s = await sidebar();
check('A wheel notch over the sidebar goes to the next Space', s.name === 'B', s.name);
check('...on its last active tab', await isShown('b2'));
await wheel('right', 3);
s = await sidebar();
if (IS_MAC) {
  skipped('A swipe (a burst of wheel events) moves one Space',
          'needs native wheel events, which UI DevTools can\'t send on macOS');
} else {
  check('A swipe (a burst of wheel events) moves one Space', s.name === 'C', s.name);
}
let n = delta(await loads('a1'), before);
check('Swiping past an unloaded Space loads only the tab it lands on',
      n.b2 === 1 && n.c2 === 1 && !n.b1 && !n.c1 && !n.a1 && !n.a2, show(n));

await wheel('right', 3);
s = await sidebar();
check('Swiping past the last Space wraps around to the first', s.name === 'Space', s.name);
await wheel('left');
s = await sidebar();
check('...and back past the first to the last', s.name === 'C', s.name);

// ---- Switching to a tab of another Space (as the omnibox's "Switch to this
// tab", tab search or an extension do) shows that tab, not the Space's
// last active one.
await browserCall('Target.activateTarget', { targetId: (await find('a2')).id });
await sleep(1500);
s = await sidebar();
check('Activating a tab of another Space shows that Space',
      s.name === 'Space' && s.buttons[0].active, s.name);
check('...on that tab, not the Space\'s last active one', await isShown('a2'));

// ---- B gets an icon and a colour, then the browser restarts in "Space".
await click(s.buttons[1].view);
let icon = '', theme = '', seed = 0;
if (NATIVE_MENUS) {
  skipped('B\'s icon and theme, and the windows\' colours (the Space header\'s menu)',
          NATIVE_MENU_WHY);
} else {
  let menu = await headerMenu();
  await menuMouse(menu, menu.items[1]);  // Change Icon...
  const emoji = (await viewTree()).find(v => v.cls === 'KoanEmojiCell' && v.shown);
  await click(emoji);
  await key(await find('b2'), 27, 0, 'Escape');  // close the picker
  await sleep(1000);
  menu = await headerMenu();
  await menuMouse(menu, menu.items[2]);  // Theme...: the theme picker
  const swatch = await waitFor(async () => (await viewTree()).find(
      v => v.cls === 'KoanThemeSwatch' && v.shown && v.props.Index === '3'));
  if (swatch) await click(swatch);
  theme = await pickerDots();
  await closePicker(swatch);
  s = await sidebar();
  icon = s.icon;
  check('B has an icon and a theme', icon === emoji?.props.Label && !!theme,
        `${icon} / ${theme}`);
  // G1 (Spaces lockdown): the colour is the window's. A new window, in its
  // default-theme Space, has none while this one keeps B's.
  seed = await waitFor(async () => (await windowTints())[0]);
  const second = (await browserCall('Target.createTarget',
                                    { url: 'about:blank', newWindow: true })).result.targetId;
  await sleep(2000);
  const tints = await windowTints();
  check('Two windows on different Spaces show different colours',
        !!seed && tints.includes(seed) && tints.includes(0), JSON.stringify(tints));
  // Closed with its window (Close Window): with Spaces it has the first
  // window's synced tabs too, and a window left open would come back
  // after the restart.
  const secondPage = await waitFor(async () => (await pages()).find(p => p.id === second));
  await key(secondPage, 87, ACCEL | SHIFT, 'w');
  await waitFor(async () => (await windowTints()).length === 1);
  await sleep(1500);
}
// Back with Ctrl+Alt+Left. (Right after the theme menu, with the emoji
// picker still open, a synthetic click on the bar can be dropped.)
await key(await find('b2'), 37, ACCEL | ALT, 'ArrowLeft');
await sleep(1500);
s = await sidebar();
check('Back in the first Space, on its last active tab',
      s.name === 'Space' && await isShown('a2'), s.name);

// An Essential, selected when the browser closes: e1, through the tab's
// "Add to Essentials" (found by a title of its own).
await browserCall('Target.createTarget', { url: url('e1') });
await sleep(1500);
await evalIn(await find('e1'), 'document.title = "Essential e1"');
await sleep(500);
if (NATIVE_MENUS) {
  await askTestHelper(await find('e1'), 'pin-tab', 1000);
} else {
  await tabMenuCommand({ title: 'Essential e1' }, 'kKoanAddToEssentialsMenuItem');
  await sleep(1000);
}
check('An Essential is selected', await isShown('e1') &&
      (await viewTree()).some(v => v.cls === 'TabView' && v.shown &&
                                   v.path.includes('PinnedTabContainerView')));

const v = await (await fetch(`http://127.0.0.1:${CDP_PORT}/json/version`)).json();
const browser = await connect(v.webSocketDebuggerUrl);
await browser.send('Browser.close');
browser.close();
for (let i = 0; i < 40; i++) {
  await sleep(500);
  if (!await fetch(`http://127.0.0.1:${CDP_PORT}/json/version`).catch(() => null)) break;
}
await sleep(2000);
const args = process.env.KOAN_CHROME_ARGS.split('\n').filter(Boolean);
// Its output goes on in the browser's log (shown when the suite fails).
const log = process.env.KOAN_LOG ? openSync(process.env.KOAN_LOG, 'a') : 'ignore';
const relaunched = spawn(args[0], args.slice(1), { stdio: ['ignore', log, log] });
// Never leave it running (it would hold the test ports), even on a crash.
process.on('exit', () => relaunched.kill());
for (let i = 0; i < 60; i++) {
  await sleep(500);
  if (await fetch(`http://127.0.0.1:${CDP_PORT}/json/version`).catch(() => null)) break;
}
await sleep(5000);

// ---- After the restart.
before = await loads('e1');
s = await sidebar();
check('After a restart the Spaces are back, in order, and no other',
      s.buttons.map(b => b.name).join() === 'Space,B,C',
      s.buttons.map(b => b.name).join());
if (!NATIVE_MENUS) {
  check('...with their icons', s.buttons[1]?.icon === icon,
        s.buttons.map(b => b.icon).join(' '));
}
check('...in the Space that was shown, with the Essential still selected',
      s.name === 'Space' && await isShown('e1'), s.name);
await wheel('right');
s = await sidebar();
check('Swiping after a restart lands on the Space\'s last active tab',
      s.name === 'B' && await isShown('b2'), s.name);
if (!NATIVE_MENUS) {
  const menu = await headerMenu();
  await menuMouse(menu, menu.items[2]);  // Theme...
  const restored = await waitFor(pickerDots);
  await closePicker((await viewTree()).find(v => v.cls === 'KoanThemeSwatch' && v.shown));
  check('...and B keeps its theme', !!theme && restored === theme, `${restored} vs ${theme}`);
  check('...and its colour',
        await waitFor(async () => (await windowTints())[0] === seed),
        `${(await windowTints())[0]} vs ${seed}`);
}
await wheel('right');
s = await sidebar();
n = delta(await loads('e1'), before);
check('Swiping through restored Spaces loads only the tabs they land on',
      s.name === 'C' && n.b2 === 1 && n.c2 === 1 && !n.a1 && !n.a2 && !n.b1 && !n.c1,
      `${s.name}; ${show(n)}`);

// ---- Move To into an unloaded Space loads only the moved tab: in C, unload
// the others, then move c2 to B.
await unloadOthers('c2', ['a1', 'a2', 'b1', 'b2']);
before = await loads('c2');
if (NATIVE_MENUS) {
  skipped('Move To into an unloaded Space (the tab\'s menu)', NATIVE_MENU_WHY);
} else {
  const spaceTabs = (await viewTree())
      .filter(v => v.cls === 'TabView' && v.shown && v.h > 1 &&
                   !v.path.includes('PinnedTabContainerView'))
      .sort((a, b) => a.ay - b.ay);
  const moved = spaceTabs.at(-1);  // c2, the newest
  // One after the other: UI DevTools takes one connection at a time and
  // leaves a second one waiting. (Not waiting for the release's answer:
  // the menu it opens can hold it.)
  for (const type of ['mousePressed', 'mouseReleased']) {
    await viewEvent(moved, 'DOM.dispatchMouseEvent',
              { type, x: 10, y: 10, button: 'right', wheelDirection: 'none' }, false);
  }
  await sleep(1500);
  const tabMenu = openMenus(await viewTree())[0];
  let moveTo = null;
  // Move To's submenu lists the two other Spaces.
  for (const item of tabMenu?.items ?? []) {
    await menuMouse(tabMenu, item, ['mouseMoved']);
    await sleep(700);
    moveTo = openMenus(await viewTree())
        .find(m => m.root !== tabMenu.root && m.items.length === 2);
    if (moveTo) break;
  }
  if (moveTo) {
    await menuMouse(moveTo, moveTo.items[1]);  // B
  }
  await sleep(1500);
  s = await sidebar();
  n = delta(await loads('c2'), before);
  check('Move To into an unloaded Space shows it on the moved tab',
        !!moveTo && s.name === 'B' && await isShown('c2'), s.name);
  check('...and loads none of its other tabs', !n.b1 && !n.b2 && !n.c2, show(n));
}

relaunched.kill();
site.close();
finish();
