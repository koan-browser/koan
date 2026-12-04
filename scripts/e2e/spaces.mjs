// End-to-end test of Zen's Spaces on a real build: the window always shows
// one Space, the Space header (icon and name, its menu: Change Name...,
// Change Icon..., Unload, Delete with confirmation) and its keyboard path,
// the bottom bar (one button per Space, "+" with the Create menu), the
// Create-a-Space form with the emoji picker (also from a collapsed
// sidebar), switching (bottom bar, keys with wrap-around), each Space's
// last active tab, "Move To" in the tab context menu and a Space whose last
// tab closes coming back with a new tab. (The wheel, swipes and restarts:
// spaces_switching.mjs.)
//
// On macOS (#270): ⌘T and ⌘W are main-menu keys, which CDP keys never reach,
// so they are real keys there (lib/mac.mjs menuKey(), KOAN_INPUT=real);
// without real input their checks skip, and the New Tab row and a CDP close
// stand in so the steps after them run. The Create menu ("+"), the Space
// header's menu and the tab's menu are native NSMenus that UI DevTools can't
// see (and that keep it from answering while open), so their checks skip
// there (NATIVE_MENUS); the header's rename takes F2 instead of Change
// Name..., and Delete Space Chromium's Close group key (⌘⌃W), which runs
// the same Delete Space. Chromium's group keys are Cmd+Ctrl there.
//
//   scripts/e2e/run.sh spaces
import {
  centerOf, whole, ACCEL, ALT, CTRL, IS_MAC, META, NATIVE_MENUS, NATIVE_MENU_WHY, SHIFT, UI_PORT, browserCall,
  check, connect, evalIn, finish, key as pageKey, keyToView, keyToWidget, menuMouse, openMenus,
  pages as pageTargets, readPref, sleep, toastTexts, typeInto, viewEvent, viewMouse, viewTree,
  visiblePage, waitFor, windowTints,
} from './lib/koan.mjs';
import { keyWindowReport, makeKey, menuKey as macMenuKey, menuKeyWhyNot, ptr, realInput,
         realPointer, realPointerHoldsSidebar, skipped, windowOf } from './lib/mac.mjs';

const views = viewTree;
// The node of the view tagged with element identifier `id`, if one shows.
async function elementNodeId(id) {
  const ui = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await ui.send('DOM.enable');
  await ui.send('DOM.getDocument', { depth: -1 });
  const search = (await ui.send('DOM.performSearch', { query: `id:${id}` })).result;
  const [nodeId] = search?.resultCount ? (await ui.send('DOM.getSearchResults',
      { searchId: search.searchId, fromIndex: 0, toIndex: 1 })).result.nodeIds : [];
  ui.close();
  return nodeId;
}
const shown = (vs, cls) => vs.filter(v => v.cls === cls && v.shown);
const one = (vs, cls) => shown(vs, cls)[0];
const mouse = viewMouse;
const type = typeInto;
const menus = openMenus;
const chooseMenuItem = (menu, item) => menuMouse(menu, item);

async function click(view, button = 'left') {
  await mouse(view, 'mousePressed', 10, 10, button);
  await mouse(view, 'mouseReleased', 10, 10, button);
  await sleep(1200);
}

// A key press on a view (UI DevTools).
async function viewKey(view, keyCode) {
  await viewEvent(view, 'DOM.dispatchKeyEvent',
                  { type: 'keyPressed', keyCode, code: 0, flags: 0, key: 0, isChar: false });
  await sleep(1200);
}

// Sends a key to the active tab's page; keys it doesn't handle reach the
// browser's shortcuts, like real input.
async function key(code, modifiers = 0, keyName = '') {
  await pageKey(await visiblePage(), code, modifiers, keyName);
  await sleep(1200);
}
// Ctrl+T / Ctrl+W on the shown page; on macOS a real ⌘T / ⌘W, the main
// menu's. Whether it was sent.
async function menuKey(code, name) {
  const sent = await macMenuKey(await visiblePage(), name, 'c', () => key(code, CTRL, name), 1200);
  if (sent && IS_MAC) await sleep(500);
  return sent;
}
// Ctrl+T, or without real input on macOS the sidebar's New Tab row (which
// also opens a tab in the Space; the profile turns off replace-newtab), the
// check `name` skipped. Whether Ctrl+T was sent.
async function newTabKey(name) {
  if (await menuKey(VK.T, 't')) return true;
  skipped(name, menuKeyWhyNot());
  await click(one(await views(), 'KoanNewTabRow'));
  return false;
}
// Ctrl+W, or without real input on macOS a CDP close of the shown tab, the
// check `name` (if any) skipped. Whether Ctrl+W was sent.
async function closeTabKey(name) {
  if (await menuKey(VK.W, 'w')) return true;
  if (name) skipped(name, menuKeyWhyNot());
  await browserCall('Target.closeTarget', { targetId: (await visiblePage()).id });
  await sleep(1500);
  return false;
}

// The pages that still have a renderer (not discarded), and the visible
// one's URL.
async function pages() {
  const live = [];
  let visible = null;
  for (const page of await pageTargets()) {
    const state = await evalIn(page, 'document.visibilityState');
    if (state) live.push(page.url);
    if (state === 'visible') visible = page.url;
  }
  return { live, visible };
}

// The sidebar's state: Space buttons, header, visible tabs.
async function sidebar() {
  const vs = await views();
  // In their order on screen (UI DevTools doesn't follow reordered views).
  const buttons = shown(vs, 'KoanSpaceButton').sort((a, b) => a.ax - b.ax).map(b => ({
    label: b.props.Label ?? '', name: b.props.TooltipText ?? '',
    active: b.props.Active === 'true', view: b }));
  const header = one(vs, 'KoanSpaceHeaderView');
  return {
    vs,
    buttons,
    header: header && header.h > 0 ? { name: header.props.Name ?? '',
                                       icon: header.props.Icon ?? '',
                                       view: header } : null,
    tabs: shown(vs, 'TabView').filter(t => t.h > 1).length,
    create: shown(vs, 'ImageButton').find(b => b.props.TooltipText === 'Create New'),
  };
}

const VK = { N: 78, T: 84, W: 87, LEFT: 37, RIGHT: 39, RETURN: 13, ESCAPE: 27, F2: 113 };
const ROCKET = '\u{1F680}';

// ---- One Space from the start, like Zen.
let s = await sidebar();
check('The window starts in one Space named "Space"',
      s.header?.name === 'Space' && s.header.icon === '' && s.tabs === 2,
      JSON.stringify({ header: s.header?.name, tabs: s.tabs }));
check('The bottom bar hides the Space buttons while there is one Space',
      s.buttons.length === 0 && !!s.create, `${s.buttons.length} button(s)`);
check('No tab group header or Unfocus pill in the Space',
      shown(s.vs, 'TabGroupHeaderView').every(v => v.h === 0 || v.w === 0) &&
      shown(s.vs, 'TabGroupUnfocusButton').length === 0);

// ---- "+": Zen's Create menu (Create Space, Create Folder | New Split, New
// Tab; folders add Create Folder).
if (NATIVE_MENUS) {
  skipped('"+" opens the Create menu, whose Create Space opens the Create-a-Space form',
          NATIVE_MENU_WHY);
} else {
  await click(s.create);
  const plus = menus(await views())[0];
  check('"+" opens the Create menu', plus?.items.length === 4,
        `${plus?.items.length} item(s)`);
  if (plus) {
    await chooseMenuItem(plus, plus.items[0]);
  }
  s = await sidebar();
  const plusForm = one(s.vs, 'KoanSpaceCreationView');
  check('...whose Create Space opens the Create-a-Space form', !!plusForm);
  if (plusForm) {
    await click(shown(s.vs, 'MdTextButton')
        .find(b => b.path.includes('KoanSpaceCreationView') && b.props.Text === 'Cancel'));
  }
}

// ---- The Create-a-Space form (Ctrl+Alt+N), with the emoji picker.
await key(VK.N, CTRL | ALT, 'n');
s = await sidebar();
let form = one(s.vs, 'KoanSpaceCreationView');
let createButton = shown(s.vs, 'MdTextButton')
    .find(b => b.path.includes('KoanSpaceCreationView') && b.props.Text === 'Create Space');
check('Ctrl+Alt+N opens the Create-a-Space form in place of the Space',
      !!form && form.h > 100 && !s.header && s.tabs === 0,
      JSON.stringify({ form: form && form.h, header: !!s.header, tabs: s.tabs }));
check('...with Create Space disabled until the Space has a name',
      createButton?.props.Enabled === 'false', createButton?.props.Enabled);

await click(one(s.vs, 'KoanSpaceIconField'));
let vs = await views();
const search = shown(vs, 'Textfield').find(t => t.path.includes('KoanEmojiPicker'));
check('The icon opens the emoji picker', !!search);
await type(search, 'rocket');
vs = await views();
const cells = shown(vs, 'KoanEmojiCell');
check('Searching the picker filters the emoji',
      cells.length === 1 && cells[0].props.Label === ROCKET,
      cells.map(c => c.props.Label).join(' '));
await click(cells[0]);
vs = await views();
check('Picking an emoji sets the icon',
      one(vs, 'KoanSpaceIconField')?.props.Icon === ROCKET);
// Zen 1.24b keeps the picker open in the form (ZenSpaceCreation.mjs:
// closeOnSelect: false; koan_space_creation.cc PickIcon()): a click
// outside or Esc closes it. Esc goes to the picker's widget (its focus
// manager, so the dialog's Esc accelerator), which works on macOS too: a
// UI DevTools click elsewhere doesn't take key status from the bubble's
// NSWindow, which is what closes it there. The bubble closes
// asynchronously (Widget::Close(), on macOS after its window's fade-out),
// so give it a moment; its widget's views, if they stay, say how it was
// left.
const pickerLeft = async () => {
  const t = await views();
  const picker = t.find(v => v.cls === 'KoanEmojiPicker');
  const root = picker && t.find(v => v.widget === picker.widget && /RootView$/.test(v.cls));
  return picker ? `the picker's views are still there, shown: ${picker.shown}, widget ` +
                  `${picker.widget} (root ${root?.cls} ${root?.w}x${root?.h} visible ` +
                  `${root?.props.Visible}), ${t.filter(v => v.cls === 'KoanEmojiCell').length} cells`
                : 'gone';
};
check('...and keeps the picker open, as Zen\'s form does',
      shown(await views(), 'KoanEmojiPicker').length > 0, await pickerLeft());
const escSent = await keyToWidget('KoanEmojiPicker', VK.ESCAPE);
const pickerGone = await waitFor(async () => !shown(await views(), 'KoanEmojiPicker').length, 3000);
check('...until Esc closes it, uncovering the form\'s Theme button', pickerGone,
      pickerGone ? '' : `Esc ${escSent ? 'sent to the picker\'s widget' : 'not sent (no widget)'}; ` +
                        await pickerLeft());
vs = await views();

const nameField = shown(vs, 'Textfield').find(t => t.path.includes('KoanSpaceCreationView'));
await type(nameField, 'Research', VK.RETURN);
s = await sidebar();
// The new Space opens on Zen's empty tab, which has no row.
check('Enter creates the Space and shows it, on the empty tab',
      s.header?.name === 'Research' && s.header.icon === ROCKET && s.tabs === 0 &&
      !one(s.vs, 'KoanSpaceCreationView'),
      JSON.stringify({ header: s.header && [s.header.icon, s.header.name], tabs: s.tabs }));
check('The bottom bar shows both Spaces, the new one active',
      s.buttons.length === 2 && s.buttons[1].label === ROCKET &&
      s.buttons[1].active && s.buttons[0].label === '' && !s.buttons[0].active,
      JSON.stringify(s.buttons.map(b => [b.label, b.name, b.active])));

// ---- Zen's bottom bar (zen-mac-spec.md 2A): "+" (32 on macOS, 30 elsewhere)
// at the end, 6 in; the Space switcher in the middle: Zen's shrunk buttons
// (half of 34, 32 elsewhere), side by side and centred between the leading
// button and "+"; the current Space shows its icon, the others a dot until
// hovered (B18).
{
  const bar = one(s.vs, 'KoanSpaceBarView');
  const size = s.create?.h;
  const [first, second] = s.buttons.map(b => b.view);
  const half = size === 32 ? 17 : 16;
  check('"+" is at the end of the bottom bar, 6 in',
        [30, 32].includes(size) && s.create.w === size && s.create.x === bar.w - 6 - size,
        JSON.stringify({ bar: bar?.w, create: s.create && [s.create.x, s.create.w, s.create.h] }));
  check('...the Space buttons are Zen\'s shrunk ones, side by side',
        first?.w === half && second?.w === half && first.h === size &&
            second.x === first.x + first.w,
        JSON.stringify(s.buttons.map(b => [b.view.x, b.view.w, b.view.h])));
  // (A button's x is in the switcher's strip, which starts after the leading
  // button: measured from the bar, with the views' window positions.)
  const left = first.ax - bar.ax;
  const right = second.ax + second.w - bar.ax;
  check('...centred in the bar', Math.abs(left + right - bar.w) <= 1,
        `${left}..${right} in ${bar.w}`);
  check('...the current Space shows its icon, the other a dot',
        s.buttons[1].view.props.Collapsed === 'false' &&
            s.buttons[0].view.props.Collapsed === 'true',
        JSON.stringify(s.buttons.map(b => [b.name, b.active, b.view.props.Collapsed])));
  await mouse(first, 'mouseEntered', 5, 10);
  await sleep(500);
  s = await sidebar();
  check('Hovering the other Space shows its icon, and the current one a dot',
        s.buttons[0].view.props.Collapsed === 'false' &&
            s.buttons[1].view.props.Collapsed === 'true',
        JSON.stringify(s.buttons.map(b => [b.name, b.view.props.Collapsed])));
  await mouse(s.buttons[0].view, 'mouseExited', 5, 10);
  await sleep(500);
  s = await sidebar();
  check('...and back when the pointer leaves',
        s.buttons[1].view.props.Collapsed === 'false' &&
            s.buttons[0].view.props.Collapsed === 'true',
        JSON.stringify(s.buttons.map(b => [b.name, b.view.props.Collapsed])));
}

if (await newTabKey('A new tab opens in the active Space')) {
  s = await sidebar();
  check('A new tab opens in the active Space', s.tabs === 1, `${s.tabs} tab(s)`);
}
s = await sidebar();

// ---- Switching: the bottom bar, keys (wrapping around), the wheel.
await click(s.buttons[0].view);
s = await sidebar();
check('Clicking a Space in the bottom bar shows it',
      s.header?.name === 'Space' && s.tabs === 2 && s.buttons[0].active,
      JSON.stringify({ header: s.header?.name, tabs: s.tabs }));

// Each Space remembers its last active tab: make the first tab active,
// leave and come back.
await click(shown(s.vs, 'TabView')[0]);
const remembered = (await pages()).visible;
// (Accel+Alt: Cmd+Option on macOS.)
await key(VK.RIGHT, ACCEL | ALT);
s = await sidebar();
check('Ctrl+Alt+Right goes to the next Space', s.header?.name === 'Research');
await key(VK.RIGHT, ACCEL | ALT);
s = await sidebar();
check('...and wraps around to the first', s.header?.name === 'Space');
check('Coming back lands on the Space\'s last active tab',
      (await pages()).visible === remembered, remembered);

// ---- The Space menu (right-click the header).
async function headerMenu() {
  const header = (await sidebar()).header.view;
  await mouse(header, 'mousePressed', 20, 20, 'right');
  await mouse(header, 'mouseReleased', 20, 20, 'right');
  await sleep(1500);
  return menus(await views())[0];
}
let menu;
// Change Name..., Change Icon..., Theme..., Set Profile (#322's
// containers), Extensions... (#473, with koan-space-extensions on, its
// default), Connect over SSH... (#470), the Spaces, Unload Space, Unload All
// Other Spaces, Create Space, Delete Space, Space Routing Settings (#233's
// routing): 13 with two Spaces (koan_space_menu.cc).
const HEADER_MENU_ITEMS = 13;
// Unload Space's place: after the six entries and the two Spaces.
const UNLOAD_ITEM = 8;
if (NATIVE_MENUS) {
  skipped('The header menu has Zen\'s entries and the Spaces', NATIVE_MENU_WHY);
} else {
  menu = await headerMenu();
  check('The header menu has Zen\'s entries and the Spaces',
        menu?.items.length === HEADER_MENU_ITEMS, `${menu?.items.length} item(s)`);
}

// Change Name...: rename in place. (On macOS F2 on the header, as below.)
const VIA_F2 = NATIVE_MENUS ? ' (macOS: F2, the menu is native)' : '';
if (NATIVE_MENUS) {
  await keyToView('KoanSpaceHeaderView', VK.F2);
  await sleep(1200);
} else {
  await chooseMenuItem(menu, menu.items[0]);
}
vs = await views();
const rename = shown(vs, 'Textfield').find(t => t.path.includes('KoanSpaceHeaderView'));
check(`Change Name... edits the name in the header${VIA_F2}`, !!rename);
if (rename) {
  await type(rename, 'Home', VK.RETURN);
}
// The toast first: it stays 2.4 s (koan_toast.h), and a whole view tree
// can take longer than that on a busy Linux machine (3.5 to 10 s seen), so
// by the time sidebar() reached the toast's widget it was gone.
const renamedToast = (await waitFor(async () => (await toastTexts()).join(' '), 2000)) ?? '';
s = await sidebar();
check('...and Enter renames the Space', s.header?.name === 'Home', s.header?.name);
check('...with Zen\'s toast', renamedToast === 'Workspace has been successfully renamed!',
      renamedToast);
// The next steps once the toast has gone, as they always ran when this
// check read the whole view tree: on Linux the toast is a child window of
// the browser's, and its closing renumbers the views after it, so a click
// on a view read before (the picker's emoji) could reach another one.
await waitFor(async () => !(await toastTexts()).length, 4000);

// Change Icon...: Zen's picker, applied right away.
if (NATIVE_MENUS) {
  skipped('Change Icon... opens the emoji picker, and picking sets the Space\'s icon',
          NATIVE_MENU_WHY);
} else {
  menu = await headerMenu();
  await chooseMenuItem(menu, menu.items[1]);
  vs = await views();
  const picked = shown(vs, 'KoanEmojiCell')[0];
  check('Change Icon... opens the emoji picker', !!picked);
  if (picked) {
    await click(picked);
  }
  s = await sidebar();
  check('...and picking sets the Space\'s icon',
        s.header?.icon === picked?.props.Label && s.buttons[0].label === s.header?.icon,
        JSON.stringify([s.header?.icon, picked?.props.Label]));
  // The picker stays open after a pick (close_on_pick false, as in Zen), and
  // it is the active widget, so Esc goes to it, not to the page: a key on the
  // page never reached it, and the picker was still open (and active) when
  // F2 came, which then went nowhere now and then (#600). A real Esc closes
  // it (checked by hand on Wayland, picker search field focused, after a
  // pick and with the pointer over the page).
  const escSent = await keyToWidget('KoanEmojiPicker', VK.ESCAPE);
  const closed = await waitFor(async () => !shown(await views(), 'KoanEmojiPicker').length, 3000);
  check('...and Esc closes the picker', closed,
        closed ? '' : `Esc ${escSent ? 'sent to the picker\'s widget' : 'not sent (no widget)'}; ` +
                      await pickerLeft());
}

// The keyboard path: the header takes focus; F2 renames, Enter opens the
// menu. Only once the picker's widget has gone: F2 would go to the picker,
// and the keys below are looked up by class in the session that sends them
// (keyToView()), as a widget going away renumbers the views.
await waitFor(async () => !(await views()).some(v => v.cls === 'KoanEmojiPicker'), 3000);
s = await sidebar();
check('The header is a focusable button with a menu',
      s.header?.view.props.FocusBehavior === 'ALWAYS',
      s.header?.view.props.FocusBehavior);
await keyToView('KoanSpaceHeaderView', VK.F2);
// The rename field, once it shows (a slow frame can come between the key and
// the view tree; #600).
const renameField = () => waitFor(async () =>
    shown(await views(), 'Textfield').find(t => t.path.includes('KoanSpaceHeaderView')), 3000);
let field = await renameField();
check('F2 on the header renames the Space', !!field,
      field ? '' : `the picker ${shown(await views(), 'KoanEmojiPicker').length ? 'is open' : 'is closed'}`);
if (field) {
  await keyToView('Textfield', VK.ESCAPE, { inside: 'KoanSpaceHeaderView' });
}
// Until the field has gone.
s = await waitFor(async () => {
  const now = await sidebar();
  return !shown(now.vs, 'Textfield').some(t => t.path.includes('KoanSpaceHeaderView')) && now;
}, 3000) || await sidebar();
check('...and Escape keeps the name', s.header?.name === 'Home' &&
      !shown(s.vs, 'Textfield').some(t => t.path.includes('KoanSpaceHeaderView')),
      `${s.header?.name}, field ${shown(s.vs, 'Textfield')
          .some(t => t.path.includes('KoanSpaceHeaderView')) ? 'still open' : 'gone'}`);
if (NATIVE_MENUS) {
  // (Not pressed: the open native menu would keep UI DevTools from answering.)
  skipped('Enter on the header opens the Space menu', NATIVE_MENU_WHY);
  menu = null;
} else {
  await keyToView('KoanSpaceHeaderView', VK.RETURN);
  menu = await waitFor(async () => menus(await views())[0], 3000);
  check('Enter on the header opens the Space menu', menu?.items.length === HEADER_MENU_ITEMS,
        `${menu?.items.length} item(s)`);
}
if (menu) {
  await chooseMenuItem(menu, menu.items[0]);  // Change Name..., to close it
  field = await renameField();
  if (field) {
    await keyToView('Textfield', VK.ESCAPE, { inside: 'KoanSpaceHeaderView' });
    await waitFor(async () => !shown(await views(), 'Textfield')
        .some(t => t.path.includes('KoanSpaceHeaderView')), 3000);
  }
}

// Unload Space frees the Space's other tabs; the active one stays.
if (NATIVE_MENUS) {
  skipped('Unload Space discards the Space\'s background tabs', NATIVE_MENU_WHY);
} else {
  const before = await pages();
  menu = await headerMenu();
  await chooseMenuItem(menu, menu.items[UNLOAD_ITEM]);
  await sleep(1500);
  const after = await pages();
  check('Unload Space discards the Space\'s background tabs',
        after.live.length === before.live.length - 1 && after.visible === before.visible,
        `${before.live.length} -> ${after.live.length} live page(s)`);
}

// ---- A Space whose last tab closes comes back with a new tab. (Zen puts a
// new Space after the active one: Home, Scratch, Research.)
await key(VK.N, CTRL | ALT, 'n');
vs = await views();
await type(shown(vs, 'Textfield').find(t => t.path.includes('KoanSpaceCreationView')),
           'Scratch', VK.RETURN);
s = await sidebar();
check('A third Space, after the active one',
      s.buttons.map(b => b.name).join() === 'Home,Scratch,Research' &&
      s.header?.name === 'Scratch', s.buttons.map(b => b.name).join());
// (A tab of its own first: Cmd+W on the empty tab would close the window.)
const CLOSE_LAST = 'Closing its last tab keeps the Space, with the empty tab (no row)';
const opened = await newTabKey(CLOSE_LAST);
if (await closeTabKey(opened ? CLOSE_LAST : null) && opened) {
  await sleep(1000);
  s = await sidebar();
  check(CLOSE_LAST,
        s.buttons.length === 3 && s.header?.name === 'Scratch' && s.tabs === 0,
        JSON.stringify({ spaces: s.buttons.length, header: s.header?.name, tabs: s.tabs }));
}

// ---- The Create form from a collapsed sidebar: the sidebar expands over
// the page while the form is open. (The sidebar button is Zen's: it toggles
// compact mode, KoanVerticalTabsPolicy::OnSidebarButtonAction(), whose
// hidden sidebar leaves the strip region no width. Upstream's icon rail,
// which this once checked for, is gone.)
// From Home, which has tabs: Scratch shows only its empty tab now, and on
// the empty tab compact mode keeps the sidebar out (Zen's
// [zen-has-empty-tab], sidebar.inc.css; Koan's empty-tab lock,
// koan_compact_mode_controller.cc), so it would never collapse there (the
// Mac cycles 16 to 18: 230 wide collapsed and after Cancel).
await click(s.buttons[0].view);
s = await sidebar();
const collapseSpace = s.header?.name;
const collapseTabs = s.tabs;
// The sidebar toggle, found again each time: collapsing moves the toolbar.
const toggle = async () => (await views()).find(v => v.shown && v.w > 0 &&
    v.path.at(-1) === 'VerticalTabStripTopContainer' && v.cls !== 'KoanSidebarNavButtons');
await click(await toggle());
await sleep(1000);
// The strip region's width (0 while compact mode hides the sidebar), shown
// or not; once collapsed, for the details below: the check after Cancel
// wants it hidden again.
const regionWidth = vs => vs.find(v => v.cls === 'VerticalTabStripRegionView')?.w;
const collapsedSidebar = await sidebar();
const collapsedRegion = regionWidth(collapsedSidebar.vs);
const collapsedTabs = collapsedSidebar.tabs;
await key(VK.N, CTRL | ALT, 'n');
s = await sidebar();
form = one(s.vs, 'KoanSpaceCreationView');
{
  const hidden = s.vs.find(v => v.cls === 'KoanSpaceCreationView');
  check('Collapsed, Ctrl+Alt+N shows the Create form (the sidebar expands)',
        !!form && form.h > 100 && form.w >= 200,
        form ? JSON.stringify([form.w, form.h])
             : hidden ? `the form is there but hidden (${hidden.w}x${hidden.h}; the strip ` +
                        `region ${regionWidth(s.vs)} wide)` : 'no form');
}
const cancel = shown(s.vs, 'MdTextButton')
    .find(b => b.path.includes('KoanSpaceCreationView') && b.props.Text === 'Cancel');
// On macOS upstream's expand-on-hover reads the real pointer
// (View::IsMouseHovered()), whatever the synthetic events say: one left over
// the sidebar (space_drag.mjs's drags end there, or someone at the Mac) holds
// it out. With real input it moves over the page first; else the check
// skips while the pointer is there (lib/mac.mjs realPointerHoldsSidebar()).
if (IS_MAC && realInput()) {
  const page = await visiblePage();
  const b = page && (await windowOf(page.id))?.bounds;
  if (b) {
    await ptr('move', whole(b.left + b.width * 3 / 4), whole(b.top + b.height / 2), 100);
  }
}
if (cancel) {
  await click(cancel);
} else {
  // (A hidden form: Esc in its name field cancels it, as Cancel would, so the
  // steps after this one still run.)
  const name = s.vs.find(t => t.cls === 'Textfield' && t.path.includes('KoanSpaceCreationView'));
  if (name) await viewKey(name, VK.ESCAPE);
}
await sleep(1000);
s = await sidebar();
{
  const CANCEL_COLLAPSED = '...and Cancel goes back to the collapsed sidebar with the tabs';
  // (Collapsed, the region has no width; its tab rows stay as they were
  // before the form, which hid them.)
  const ok = !one(s.vs, 'KoanSpaceCreationView') && s.tabs === collapsedTabs &&
             regionWidth(s.vs) === 0;
  const held = !ok && await realPointerHoldsSidebar(230);
  if (held) {
    skipped(CANCEL_COLLAPSED, held);
  } else {
    const p = IS_MAC ? realPointer() : null;
    check(CANCEL_COLLAPSED, ok,
          JSON.stringify({ space: collapseSpace, spaceTabs: collapseTabs, tabs: s.tabs,
                           tabsCollapsed: collapsedTabs, region: regionWidth(s.vs),
                           form: !!one(s.vs, 'KoanSpaceCreationView'),
                           regionCollapsed: collapsedRegion,
                           pointer: p && [Math.round(p.x), Math.round(p.y)] }));
  }
}
await click(await toggle());
await sleep(1000);
s = await sidebar();
check('...and the sidebar expands again', !!s.header, JSON.stringify(s.header?.name));

// ---- Move To (tab context menu) moves the tab and shows its Space.
if (NATIVE_MENUS) {
  skipped('Move To (the tab\'s menu) moves the tab and shows its new Space', NATIVE_MENU_WHY);
} else {
  await click(s.buttons[0].view);
  s = await sidebar();
  // The Space's first tab, made active (Ctrl+1, Cmd+1 on macOS) so that it
  // is the one the Space remembers. (A synthetic click on a tab would leave
  // its drag handling pressed, and the context menu wouldn't open.)
  await key(49, ACCEL, '1');
  s = await sidebar();
  const tab = shown(s.vs, 'TabView')[0];
  // (Not waited for: the press opens the menu inside its own dispatch. On
  // Linux the release's UI DevTools connection then never opens while the
  // menu is up, and its rejection, 15 s later with nothing waiting for it,
  // used to stop the script; the menu has opened on the press by then.)
  for (const type of ['mousePressed', 'mouseReleased']) {
    viewEvent(tab, 'DOM.dispatchMouseEvent',
              { type, x: 10, y: 10, button: 'right', wheelDirection: 'none' }, false)
        .catch(e => console.log(`  (the tab's right-button ${type} was not sent: ${e.message})`));
  }
  await sleep(1500);
  const tabMenu = menus(await views())[0];
  let moveTo = null;
  // Hovering an item opens its submenu: Move To is the one listing the two
  // other Spaces. Folders' "Move to Folder" (just above it) is skipped: once
  // its submenu is open, it covers the next item here, so hovers can't reach
  // Move To.
  const moveToFolder = await elementNodeId('kKoanMoveToFolderItem');
  for (const item of tabMenu?.items ?? []) {
    if (item.nodeId === moveToFolder) continue;
    await menuMouse(tabMenu, item, ['mouseMoved']);
    await sleep(700);
    moveTo = menus(await views()).find(m => m.items.length === 2);
    if (moveTo) break;
  }
  check('The tab context menu has Move To with the other Spaces', !!moveTo);
  if (moveTo) {
    await chooseMenuItem(moveTo, moveTo.items[1]);  // Research
  }
  s = await sidebar();
  check('Move To moves the tab and shows its new Space',
        s.header?.name === 'Research' && s.tabs === 2,
        JSON.stringify({ header: s.header?.name, tabs: s.tabs }));
  // The Space it left no longer has the tab it remembered.
  await click(s.buttons[0].view);
  s = await sidebar();
  check('...and the Space it left still shows, on one of its own tabs',
        s.header?.name === 'Home' && s.tabs >= 1,
        JSON.stringify({ header: s.header?.name, tabs: s.tabs }));
}
await click((await sidebar()).buttons[2].view);

// ---- Delete Space asks first, then shows the Space before it. (On macOS
// the menu is native: Chromium's Close group key, ⌘⌃W, which Koan runs as
// Delete Space, KoanWorkspaceController's IDC_CLOSE_TAB_GROUP.)
const VIA_KEY = NATIVE_MENUS ? ' (macOS: ⌘⌃W, the menu is native)' : '';
if (NATIVE_MENUS) {
  await key(87, META | CTRL, 'W');
} else {
  menu = await headerMenu();
  // Delete Space: the one before Space Routing Settings (#233), the last.
  await chooseMenuItem(menu, menu.items.at(-2));
}
vs = await views();
const yes = shown(vs, 'MdTextButton').find(b => b.props.Text === 'Yes') ??
            shown(vs, 'LabelButton').find(b => b.props.Text === 'Yes');
check(`Delete Space asks for confirmation${VIA_KEY}`, !!yes);
if (yes) {
  await click(yes);
}
s = await sidebar();
check('...and deletes the Space, showing another',
      s.buttons.map(b => b.name).join() === 'Home,Scratch' && s.header?.name === 'Scratch',
      JSON.stringify({ spaces: s.buttons.map(b => b.name), header: s.header?.name }));

// ---- The form's buttons take real clicks. The events above go straight to
// a view; these are sent to the window's root view, which routes them by
// position like the pointer does, so a view over the buttons (or a caption
// region) would swallow them.
async function rootClick(view) {
  const vs = await views();
  const root = vs.find(v => v.cls === 'BrowserRootView' && v.widget === view.widget);
  const { x, y } = centerOf(view);
  await mouse(root, 'mouseMoved', x, y);
  await mouse(root, 'mousePressed', x, y);
  await mouse(root, 'mouseReleased', x, y);
  await sleep(1200);
}
await key(VK.N, CTRL | ALT, 'n');
s = await sidebar();
await type(shown(s.vs, 'Textfield').find(t => t.path.includes('KoanSpaceCreationView')), 'Clicked');
s = await sidebar();
const formButton = text => shown(s.vs, 'MdTextButton')
    .find(b => b.path.includes('KoanSpaceCreationView') && b.props.Text === text);
check('The form is open with Create Space enabled once it has a name',
      formButton('Create Space')?.props.Enabled === 'true');
await rootClick(formButton('Create Space'));
s = await sidebar();
check('Clicking Create Space creates the Space and shows it',
      s.header?.name === 'Clicked' && !one(s.vs, 'KoanSpaceCreationView'),
      JSON.stringify({ header: s.header?.name, form: !!one(s.vs, 'KoanSpaceCreationView') }));
await key(VK.N, CTRL | ALT, 'n');
s = await sidebar();
await rootClick(formButton('Cancel'));
s = await sidebar();
check('Clicking Cancel closes the form', !one(s.vs, 'KoanSpaceCreationView'));
// ---- Spaces lockdown (.agents/notes/upstream/tab-groups-omnibox-fullscreen.md
// section 1.3): upstream's tab group side effects and entry points stay out
// of a Spaces window. The Spaces here: Home, Scratch, Clicked (shown).
// Chrome's group keys are Shift+Alt+P/W/X/Z/C here
// (Cmd+Ctrl on a Mac). A DCHECK build also runs Koan's leak detector (G14)
// after every update of the steps below.
const KEY = { C: 67, P: 80, W: 87, X: 88, Z: 90 };
const GROUP = IS_MAC ? META | CTRL : SHIFT | ALT;
const noEditor = vs => shown(vs, 'TabGroupEditorBubbleView').length === 0;
const userColor = await readPref('browser.theme.user_color2');

// G1: a Space with the default theme leaves the window its user colour; the
// profile's colour is never the Space's.
check('G1: a default-theme Space gives the window no colour of its own',
      (await windowTints()).every(t => !t), JSON.stringify(await windowTints()));

// G4: "New tab group" opens Zen's Create-a-Space form, with no group or
// editor.
await key(KEY.P, GROUP, 'P');
s = await sidebar();
check('G4: New tab group opens the Create-a-Space form, not a group',
      !!one(s.vs, 'KoanSpaceCreationView') && noEditor(s.vs) &&
      shown(s.vs, 'KoanSpaceButton').length === 3,
      JSON.stringify({ form: !!one(s.vs, 'KoanSpaceCreationView'),
                       spaces: s.buttons.length }));
const formCancel = shown(s.vs, 'MdTextButton')
    .find(b => b.path.includes('KoanSpaceCreationView') && b.props.Text === 'Cancel');
if (formCancel) {
  await click(formCancel);
}
// G4: next / previous group are the next / previous Space, wrapping.
await key(KEY.X, GROUP, 'X');
s = await sidebar();
check('G4: Focus next group goes to the next Space (wrapping around)',
      s.header?.name === 'Home', s.header?.name);
await key(KEY.Z, GROUP, 'Z');
s = await sidebar();
check('G4: Focus previous group goes back', s.header?.name === 'Clicked',
      s.header?.name);
// G4: "Close group" asks to delete the Space (Zen's question); No keeps it.
// (Zen asks with Services.prompt.confirm(), OK and Cancel; Koan's question
// box says Yes and, since Chromium 158, Cancel for No: IDS_CANCEL in
// message_box_dialog.cc.)
// ("Clicked" was made by the form, on its empty tab: no rows since #292.)
const clickedTabs = s.tabs;
const wPage = await visiblePage();
await key(KEY.W, GROUP, 'W');
// The question can take a moment (a sheet on macOS).
const isNo = b => ['No', 'Cancel'].includes(b.props.Text) &&
                  b.path.includes('DialogClientView');
const findNo = vs => shown(vs, 'MdTextButton').find(isNo) ?? shown(vs, 'LabelButton').find(isNo);
let no = null;
await waitFor(async () => (no = findNo(await views())), 3000);
vs = await views();
check('G4: Close group asks before deleting the Space', !!no,
      no ? '' : JSON.stringify({ keyTo: wPage?.url, header: (await sidebar()).header?.name,
                                 dialogs: shown(vs, 'DialogClientView').length,
                                 buttons: shown(vs, 'MdTextButton').map(b => b.props.Text) }));
if (no) {
  await click(no);
}
s = await sidebar();
check('...and No keeps it, with its tabs', s.buttons.length === 3 &&
      s.header?.name === 'Clicked' && s.tabs === clickedTabs,
      JSON.stringify({ spaces: s.buttons.map(b => b.name), tabs: `${clickedTabs} -> ${s.tabs}` }));
// G4: "New tab in group" is Koan's new tab, as Cmd+T (RunGroupCommand()
// runs IDC_NEW_TAB), never upstream's group editor. This profile turns
// replace-newtab off (prefs/spaces.json), so that is one ordinary tab in the
// Space, as "A new tab opens in the active Space" above; the URL bar's path
// (the pref on) is settings_effects_visual's and urlbar's. On macOS a CDP key
// reaches the shortcuts in the key window only, and the window may not be
// key after the question's sheet: made key first.
const tabsBefore = s.tabs;
const keyed = IS_MAC ? await makeKey(await visiblePage()) : true;
await key(KEY.C, GROUP, 'C');
await sleep(500);
s = await sidebar();
{
  const ok = s.tabs === tabsBefore + 1 && s.header?.name === 'Clicked' &&
             s.buttons.length === 3 && noEditor(s.vs);
  check('G4: New tab in group opens one tab in the Space, not the group editor', ok,
        `${tabsBefore} -> ${s.tabs}, Space ${s.header?.name}${ok ? '' :
            `; the window ${keyed ? 'was' : 'was not'} key` +
            (IS_MAC ? ` (${await keyWindowReport()})` : '')}`);
}

// G2: a tab in another Space keeps running (no focus-mode freezing vote;
// Koan's background-tab policy keeps the 5 most recently used running).
await click(s.buttons[0].view);  // Home
const ticker = (await browserCall('Target.createTarget', {
  url: 'data:text/html,<title>ticker</title><script>n=0;setInterval(()=>n++,100)</script>',
})).result.targetId;
const tickerPage = await waitFor(async () => (await pageTargets()).find(p => p.id === ticker));
await sleep(1500);
s = await sidebar();
await click(s.buttons[1].view);  // Scratch, away from Home
await sleep(3000);
const n1 = await evalIn(tickerPage, 'n');
await sleep(1500);
const n2 = await evalIn(tickerPage, 'n');
check('G2: a tab in another Space isn\'t frozen by switching Space',
      typeof n1 === 'number' && n2 > n1, `${n1} -> ${n2}`);

// G1: the profile's colour stays the user's (two windows on differently
// coloured Spaces: spaces_switching.mjs).
check('G1: no Space colour reached the profile',
      await readPref('browser.theme.user_color2') === userColor);

finish();
