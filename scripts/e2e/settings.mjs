// End-to-end test of Koan's panes in chrome://settings against a real build:
// the page lists Koan's settings like Zen's preferences, changes apply live (layout,
// compact mode, Space themes), incognito windows and the page agree, the
// page follows changes made elsewhere, the handler refuses what the page
// can't set, and the shortcut editor rebinds, refuses conflicts, clears and
// resets keys, each checked by what the keys then do. On macOS too
// (scripts/mac/suite/e2e.list): Zen's "accel" keys are Cmd there, the page
// shows Zen's Mac notation ("⌘ S"), and every key it sends is one of Koan's
// window shortcuts, which CDP keys reach (never a main-menu-only key).
//
//   scripts/e2e/run.sh settings
//
// scripts/e2e/prefs/settings.json seeds a custom key (Open Downloads:
// Ctrl+Alt+R) that is another action's default (Toggle Reader Mode).
// With SHOTS=<dir>, also saves screenshots of the page (light and dark).
import {
  ALT, CTRL, SHIFT, browserCall, check, countViews, evalIn, finish, createSpace, front, key,
  menuMouse, onPage, openMenus, pages, readPref, settingsCall, sleep, viewEvent, viewMouse,
  viewTree, visiblePage, waitFor, windowTints, koanMenuItems, searchSettings, showPane,
  ACCEL, IS_MAC, NATIVE_MENUS, NATIVE_MENU_WHY,
} from './lib/koan.mjs';
import { skipped } from './lib/mac.mjs';
import fs from 'node:fs';

// What the page shows for a key: Zen's notation, the Mac's on macOS.
const shown = (linux, mac) => IS_MAC ? mac : linux;

const SHOTS = process.env.SHOTS;
const VK = { B: 66, J: 74, P: 80, Q: 81, S: 83, TAB: 9, ESC: 27, BACKSPACE: 8,
             COMMA: 188, N: 78, LEFT: 37 };

async function shot(page, name, colorScheme = 'light') {
  if (!SHOTS) return;
  // Emulation lasts as long as the session, so capture in the same one.
  const r = await onPage(page, async c => {
    await c.send('Emulation.setEmulatedMedia',
        { features: [{ name: 'prefers-color-scheme', value: colorScheme }] });
    await sleep(300);
    return c.send('Page.captureScreenshot', { format: 'png' });
  });
  const fs = await import('node:fs');
  fs.writeFileSync(`${SHOTS}/${name}.png`, Buffer.from(r.result.data, 'base64'));
}

const settingsPages = async () =>
  (await pages()).filter(p => p.url.startsWith('chrome://settings'));
const hotZones = () => countViews('KoanHotZone');
const navViews = () => countViews('KoanSidebarNavView');

// Ctrl+, (Cmd+, on macOS) opens the page (Zen's "Open Preferences").
let [other] = await pages();
await front(other);
await key(other, VK.COMMA, ACCEL, ',');
let [settings] = await waitFor(settingsPages);
check('Ctrl+, opens Koan\'s settings', settings !== undefined);
check('...and Koan\'s panes draw in it',
      await waitFor(() => evalIn(settings,
          `window.koanSettingsRoot?.getElementById('pane')?.childElementCount > 0`)));

const navItems = await evalIn(settings, koanMenuItems);
check('Chromium\'s settings menu lists Zen\'s panes first', JSON.stringify(navItems) ===
      JSON.stringify(['Look and Feel', 'Tab Management', 'Keyboard Shortcuts',
                      'Agent Control']),
      JSON.stringify(navItems));
check('...in chrome://settings, on Look and Feel',
      settings.url === 'chrome://settings/koan/looks', settings.url);
const headings = await evalIn(settings,
    `[...koanSettingsRoot.querySelectorAll('#pane h1, #pane h2')].map(e => e.textContent)`);
check('...Look and Feel shows the browser layout and compact mode groups',
      headings?.includes('Browser Layout') && headings?.includes('Show in compact view'),
      JSON.stringify(headings));
await shot(settings, 'settings-look-and-feel');

// Koan's branding over Chromium's (#349). The toolbar's dark-mode logo (the
// default look is dark) is a Chromium SVG that scripts/branding.py replaces
// with Koan's logo (branding/logo.svg); the light one is
// chrome://theme/current-channel-logo.
// (As an image: Chromium's has a 24 by 24 size of its own, Koan's only a
// viewBox.)
const logo = await evalIn(settings, `new Promise(resolve => {
  const img = new Image();
  img.onload = () => resolve(img.naturalWidth + 'x' + img.naturalHeight);
  img.onerror = () => resolve('error');
  img.src = 'chrome://resources/images/chrome_logo_dark.svg';
})`);
check('The Settings header\'s dark-mode logo is Koan\'s', !!logo && logo !== 'error' &&
      logo !== '24x24', logo);
const ui = `document.querySelector('settings-ui').shadowRoot`;
const menu = `${ui}.querySelector('settings-menu').shadowRoot`;
const people = await evalIn(settings,
    `${menu}.querySelector('#people')?.textContent.trim()`);
check('...the People item is the profile\'s, not "You and Google" (no Google account)',
      people === 'Profile', JSON.stringify(people));
// The selected menu item: shadcn's sidebar item (--sidebar-accent), not
// Chromium's light blue.
const selected = await evalIn(settings, `(() => {
  const item = ${menu}.querySelector('.cr-nav-menu-item[selected]');
  const probe = document.createElement('div');
  probe.style.background = 'var(--sidebar-accent)';
  document.body.append(probe);
  const want = getComputedStyle(probe).backgroundColor;
  probe.remove();
  return item && { have: getComputedStyle(item).backgroundColor, want };
})()`);
check('...and the selected menu item has the look\'s sidebar accent',
      !!selected && selected.have === selected.want, JSON.stringify(selected));
check(IS_MAC ? '...with the macOS-only Haptic feedback row' : '...and no macOS-only rows',
      await evalIn(settings,
          `!!koanSettingsRoot.querySelector('[data-pref="koan.haptic_feedback"]')`) === IS_MAC);

// The handler only sets prefs that have a row, with a value of their type.
check('setPref refuses a pref that has no row',
      await settingsCall(settings, 'koanSetPref', 'koan.workspaces.tint_applied', 5) === false);
check('...and a value of the wrong type',
      await settingsCall(settings, 'koanSetPref', 'koan.single_toolbar', 'x') === false);
check('...leaving the prefs unchanged',
      await readPref('koan.workspaces.tint_applied') === 0 &&
      await readPref('koan.single_toolbar') === true);

// #685: Chromium's Appearance rows that moved into Koan's panes write the
// same prefs as before, and show a change made elsewhere (here through
// chrome.settingsPrivate, as Chromium's own rows wrote them).
const chromiumSet = (pref, value) => evalIn(settings, `new Promise(r =>
    chrome.settingsPrivate.setPref(${JSON.stringify(pref)}, ${JSON.stringify(value)}, '', r))`);
const rowValue = pref => evalIn(settings, `(el => el && (el.type === 'checkbox' ?
    el.checked : el.selectedIndex))(koanSettingsRoot.querySelector(
        '[data-pref=${JSON.stringify(pref)}] input, [data-pref=${JSON.stringify(pref)}] select'))`);
for (const [pane, pref, on, off, onShown, offShown] of [
    ['looks', 'side_panel.is_right_aligned', false, true, 0, 1],
    ['looks', 'bookmark_bar.show_tab_groups', true, false, true, false],
    ['tabs', 'browser.ctrl_tab_mru', true, false, true, false],
    ['tabs', 'browser.split_view_drag_and_drop_enabled', false, true, false, true]]) {
  await evalIn(settings, showPane(pane));
  check(`Koan's ${pane} pane has a row for Chromium's ${pref}`,
        await waitFor(async () => await rowValue(pref) !== null, 5000));
  check(`...which writes ${pref}`,
        await settingsCall(settings, 'koanSetPref', pref, on) === true &&
        await waitFor(async () => await readPref(pref) === on, 4000) &&
        await waitFor(async () => await rowValue(pref) === onShown, 4000),
        JSON.stringify(await readPref(pref)));
  await chromiumSet(pref, off);
  check('...and shows a change made elsewhere',
        await waitFor(async () => await rowValue(pref) === offShown, 4000),
        JSON.stringify(await rowValue(pref)));
}
await evalIn(settings, showPane('looks'));
check('Look and Feel has Customize the toolbar (Chromium\'s Appearance had it)',
      await waitFor(() => evalIn(settings, `[...koanSettingsRoot.querySelectorAll(
          '#pane .row.action button')].some(b => b.textContent === 'Customize the toolbar')`),
          5000));

// Browser layout: the cards switch single / multiple toolbars live.
const card = label => `[...koanSettingsRoot.querySelectorAll('.layout-card')]
    .find(c => c.textContent.includes('${label}'))`;
const checked = label => evalIn(settings, `${card(label)}.getAttribute('aria-checked')`);
check('Only Sidebar is selected by default', await checked('Only Sidebar') === 'true');
await evalIn(settings, `${card('Sidebar and Top Toolbar')}.click()`);
check('Choosing "Sidebar and Top Toolbar" switches to multiple toolbars',
      await waitFor(async () => await navViews() === 0));
check('...and the card is selected', await checked('Sidebar and Top Toolbar') === 'true');
await key(settings, VK.B, CTRL | ALT, 'b');
check('The page follows a change made with a shortcut (Ctrl+Alt+B)',
      await waitFor(async () => await checked('Only Sidebar') === 'true'));
check('...back to single toolbar', await waitFor(async () => await navViews() === 1));

// Compact mode.
const compact = `koanSettingsRoot.querySelector('[data-pref="koan.compact_mode.enabled"] input')`;
await evalIn(settings, `${compact}.click()`);
check('The compact mode checkbox turns compact mode on',
      await waitFor(async () => await hotZones() === 2));
await evalIn(settings, `${compact}.click()`);
check('...and off', await waitFor(async () => await hotZones() === 1));

// What compact mode hides, its flash popup and tabs on the right.
const hide = `koanSettingsRoot.querySelector('[data-pref="koan.compact_mode.hide"] select')`;
check('The page has what compact mode hides, with Zen\'s choices',
      JSON.stringify(await evalIn(settings, `[...${hide}.options].map(o => o.text)`)) ===
      JSON.stringify(['Hide Tab bar', 'Hide Top bar', 'Hide Both']));
await evalIn(settings, `(() => { const s = ${hide}; s.selectedIndex = 2;
    s.dispatchEvent(new Event('change')); })()`);
check('...and choosing Hide Both sets it',
      await waitFor(async () => await readPref('koan.compact_mode.hide') === 'both'));
await settingsCall(settings, 'koanSetPref', 'koan.compact_mode.hide', 'sidebar');
check('The page has the flash popup setting, off by default',
      await evalIn(settings, `koanSettingsRoot.querySelector(
          '[data-pref="koan.compact_mode.toolbar_flash_popup"] input')?.checked`) === false);
const right = `koanSettingsRoot.querySelector('[data-pref="koan.tabs.on_right"] input')`;
await evalIn(settings, `${right}.click()`);
check('...and Tabs on the right, which sets it',
      await waitFor(async () => await readPref('koan.tabs.on_right') === true));
await evalIn(settings, `${right}.click()`);
await waitFor(async () => await readPref('koan.tabs.on_right') === false);

// Incognito windows use the same settings as the page and the other windows.
const before = new Set((await pages()).map(p => p.id));
await front(other);
await key(other, VK.P, ACCEL | SHIFT, 'p');
const incognito = await waitFor(async () => (await pages()).find(p => !before.has(p.id)));
check(`${shown('Ctrl+Shift+P', '⌘⇧P')} opens a private window`, incognito !== undefined);
await key(incognito, VK.S, ACCEL, 's');
check(`${shown('Ctrl+S', '⌘S')} in the private window turns compact mode on in both windows`,
      await waitFor(async () => await hotZones() === 4), `${await hotZones()} hot zones`);
check('...and the page shows it',
      await waitFor(() => evalIn(settings, `${compact}.checked`)));
await evalIn(settings, `${compact}.click()`);
check('Switching it off in the page turns it off in the private window too',
      await waitFor(async () => await hotZones() === 2), `${await hotZones()} hot zones`);
await browserCall('Target.closeTarget', { targetId: incognito.id });
await waitFor(async () => await hotZones() === 1);

// Tab Management.
await evalIn(settings, `${showPane('tabs')}`);
const rowLabels = await evalIn(settings,
    `[...koanSettingsRoot.querySelectorAll('#pane .row')].map(r => r.textContent)`);
// The rows named here, not a count: features add rows to the pane.
check('Tab Management has the tint, Zen\'s tab and pinned tab settings and the ' +
      'freeze switch',
      rowLabels?.some(l => l.startsWith('Show the active Space\'s theme')) &&
      rowLabels.some(l => l.startsWith('Close Tab Shortcut Behavior')) &&
      rowLabels.some(l => l.startsWith('When closing a tab, switch to the most recently used')) &&
      rowLabels.some(l => l.startsWith('Freeze background tabs')),
      JSON.stringify(rowLabels));

// The freeze switch is Chromium's own (local-state) pref: on by default,
// and the page can turn it off and back on.
const freeze = `koanSettingsRoot.querySelector('[data-pref="performance_tuning.tab_freezing.enabled"] input')`;
const freezeOn = await evalIn(settings, `${freeze}?.checked`);
const turnedOff = await settingsCall(settings, 'koanSetPref',
                                     'performance_tuning.tab_freezing.enabled', false);
const showsOff = await waitFor(() => evalIn(settings, `${freeze}?.checked === false || null`));
await settingsCall(settings, 'koanSetPref', 'performance_tuning.tab_freezing.enabled', true);
check('The freeze switch is on and the page can change it (a local-state pref)',
      freezeOn === true && turnedOff === true && showsOff === true,
      `on ${freezeOn}, set ${turnedOff}, shows off ${showsOff}`);

// Keyboard shortcuts.
await evalIn(settings, `${showPane('shortcuts')}`);
const value = id => evalIn(settings, `koanSettingsRoot.querySelector('#shortcut-${id}').value`);
const note = id => evalIn(settings, `koanSettingsRoot.querySelector('#shortcut-${id}')
    .parentElement.querySelector('.shortcut-note')?.textContent ?? null`);
const groups = await evalIn(settings,
    `[...koanSettingsRoot.querySelectorAll('.shortcut-group h2')].map(e => e.textContent)`);
check('Shortcuts are grouped as in Zen',
      groups?.[0] === 'Compact Mode' && groups?.[1] === 'Workspaces' &&
      groups?.[2] === 'Split View', JSON.stringify(groups));
check('...showing Zen\'s keys',
      await value('compact-mode-toggle') === shown('Ctrl+S', '⌘ S') &&
      await value('copy-url-markdown') === shown('Ctrl+Alt+⇧+C', '⌘ ⌥ ⇧ C') &&
      await value('open-settings') === shown('Ctrl+,', '⌘ ,'),
      `${await value('compact-mode-toggle')}, ${await value('copy-url-markdown')}`);
// The page switches to Zen's macOS notation (⌘ ⇧ C) on the browser's say-so.
const platform = await settingsCall(settings, 'koanGetSettings');
check(`The browser tells the page whether it is a Mac (${IS_MAC})`,
      platform?.shortcuts?.mac === IS_MAC, JSON.stringify(platform?.shortcuts?.mac));
// prefs/settings.json seeds Open Downloads with Ctrl+Alt+R, Toggle Reader
// Mode's default off macOS (Cmd+Option+R on macOS, where the two don't meet).
if (IS_MAC) {
  check('A seeded custom key shows (⌃ ⌥ R), next to the default it doesn\'t clash with',
        await value('downloads') === '⌃ ⌥ R' && await value('reader-mode') === '⌘ ⌥ R',
        `${await value('downloads')}, ${await value('reader-mode')}`);
} else {
  check('A custom key wins over a default with the same key (seeded)',
        await value('downloads') === 'Ctrl+Alt+R' && await value('reader-mode') === 'Not set',
        `${await value('downloads')}, ${await value('reader-mode')}`);
}
await shot(settings, 'settings-shortcuts');

const focus = id => evalIn(settings, `koanSettingsRoot.querySelector('#shortcut-${id}').focus()`);
await focus('compact-mode-toggle');
await key(settings, VK.J, CTRL | ALT, 'j');
const ctrlAltJ = shown('Ctrl+Alt+J', '⌃ ⌥ J');
check('Typing a key shows it', await value('compact-mode-toggle') === ctrlAltJ);
await key(settings, VK.ESC, 0, 'Escape');
check('...Escape saves it',
      await waitFor(async () => await value('compact-mode-toggle') === ctrlAltJ));

await front(other);
await key(other, VK.J, CTRL | ALT, 'j');
check('The new key works at once (Ctrl+Alt+J: compact mode on)',
      await waitFor(async () => await hotZones() === 2));
await key(other, VK.J, CTRL | ALT, 'j');
check('...and off again', await waitFor(async () => await hotZones() === 1));

await front(settings);
await focus('compact-mode-show-sidebar');
await key(settings, VK.J, CTRL | ALT, 'j');
await sleep(800);
check('While editing, a key that is a shortcut reaches the editor',
      await hotZones() === 1 && await value('compact-mode-show-sidebar') === ctrlAltJ);
await key(settings, VK.ESC, 0, 'Escape');
check('A key taken by another shortcut is refused with Zen\'s conflict message',
      await note('compact-mode-show-sidebar') ===
          'Conflicts with Compact Mode -> Toggle Compact Mode',
      JSON.stringify(await note('compact-mode-show-sidebar')));
check('...marked invalid, and the field shows the key that is bound',
      await evalIn(settings, `koanSettingsRoot.querySelector('#shortcut-compact-mode-show-sidebar')
          .classList.contains('invalid')`) &&
      await value('compact-mode-show-sidebar') === shown('Ctrl+Alt+S', '⌘ ⌥ S'));
// Ctrl+Alt+J (modifiers: Ctrl 4 | Alt 8) is Toggle Compact Mode's now.
check('The browser refuses a conflicting key itself',
      await settingsCall(settings, 'koanSetShortcut', 'mute', { key: VK.J, modifiers: 12 }) ===
          false);
check('...and a key without Ctrl, Alt or Win',
      await settingsCall(settings, 'koanSetShortcut', 'mute', { key: VK.Q, modifiers: 0 }) ===
          false);

// Tab switching keys can't be shortcuts (Koan's Ctrl+Tab settings use them).
check('...and a tab switching key (Ctrl+Tab)',
      await settingsCall(settings, 'koanSetShortcut', 'mute', { key: VK.TAB, modifiers: 4 }) ===
          false);
await focus('mute');
await key(settings, VK.TAB, CTRL, 'Tab');
await key(settings, VK.ESC, 0, 'Escape');
const ctrlM = shown('Ctrl+M', '⌃ M');
check('The editor refuses Ctrl+Tab, which switches tabs',
      await note('mute') === shown('Ctrl+Tab and Ctrl+Page Up/Down switch tabs',
                                   '⌃ Tab and ⌃ Page Up/Down switch tabs') &&
      await value('mute') === ctrlM, JSON.stringify(await note('mute')));

// Tab leaves a field unchanged; leaving it otherwise warns, like Zen.
await focus('mute');
await key(settings, VK.Q, CTRL | ALT, 'q');
await key(settings, VK.TAB, 0, 'Tab');
check('Tab leaves a shortcut unchanged',
      await value('mute') === ctrlM && await note('mute') === null);
// Leaving a field with keys typed saves them (Zen asks for Escape and warns
// "Unsaved shortcut!"; Koan saves them, since people click away: #90).
await focus('mute');
await key(settings, VK.Q, CTRL | ALT, 'q');
await evalIn(settings, 'koanSettingsRoot.activeElement?.blur()');
check('Leaving a field with keys typed saves them',
      await waitFor(async () => await value('mute') === shown('Ctrl+Alt+Q', '⌃ ⌥ Q')) &&
      await note('mute') === null,
      `${await value('mute')}, ${JSON.stringify(await note('mute'))}`);

// Backspace clears a shortcut: its key stops working.
await focus('toggle-single-toolbar');
await key(settings, VK.BACKSPACE, 0, 'Backspace');
await evalIn(settings, 'koanSettingsRoot.activeElement?.blur()');
check('Backspace clears a shortcut',
      await waitFor(async () => await value('toggle-single-toolbar') === 'Not set'));
await front(other);
await key(other, VK.B, CTRL | ALT, 'b');
await sleep(800);
check('...and its key does nothing any more (Ctrl+Alt+B)', await navViews() === 1);

// Reset to Default (confirmed) restores the defaults.
await evalIn(settings, 'window.confirm = () => true');
await evalIn(settings, `koanSettingsRoot.querySelector('#reset-shortcuts').click()`);
check('Reset to Default restores the defaults',
      await waitFor(async () =>
          await value('compact-mode-toggle') === shown('Ctrl+S', '⌘ S') &&
          await value('toggle-single-toolbar') === shown('Ctrl+Alt+B', '⌃ ⌥ B') &&
          await value('reader-mode') === shown('Ctrl+Alt+R', '⌘ ⌥ R')));
await key(other, VK.J, CTRL | ALT, 'j');
await sleep(800);
check('...the custom key stops working (Ctrl+Alt+J)', await hotZones() === 1);
await key(other, VK.B, CTRL | ALT, 'b');
check('...and the cleared one works again (Ctrl+Alt+B)',
      await waitFor(async () => await navViews() === 0));
await key(other, VK.B, CTRL | ALT, 'b');
await waitFor(async () => await navViews() === 1);

// Search: Chromium's one search box finds Koan's settings and shortcuts and
// Chromium's own. In the showing tab, as a person searches: Chromium's
// sections search in requestIdleCallback() tasks (search_settings.ts
// TaskQueue), which a hidden page stops running 10 s after it is hidden
// (Blink's kEndIdleWhenHiddenDelay), so in the background tab (`other` is in
// front for the keys above) they finish only if the search came soon enough.
await front(settings);
await evalIn(settings, searchSettings('compact'));
const paneText = () => evalIn(settings, `koanSettingsRoot.querySelector('#pane').textContent`);
const found = await waitFor(async () => {
  const t = await paneText();
  return t?.includes('Toggle Compact Mode') && t;
}) || await paneText();
check('Search finds Koan\'s settings and shortcuts',
      found?.includes('Enable Koan\'s compact mode') && found?.includes('Toggle Compact Mode'),
      typeof found === 'string' ? found.replace(/\s+/g, ' ').slice(0, 200) : String(found));
// A section of the page in search results: shown, not hidden by the search.
const sectionFound = id => evalIn(settings, `(() => {
    const main = document.querySelector('settings-ui').shadowRoot
        .querySelector('#main').shadowRoot;
    const plugin = main.querySelector('[slot=view]#${id} > *');
    return !!plugin && !plugin.hasAttribute('hidden-by-search') &&
        plugin.checkVisibility();
  })()`);
const koanShown = () => evalIn(settings,
    `!koanSettingsRoot.host.hasAttribute('hidden-by-search')`);
// "cookies" is in Koan's agent settings and in Chromium's Privacy section.
// (Chromium searches every section, which can take a while on the Mac.)
await evalIn(settings, searchSettings('cookies'));
const koanCookies = async () =>
    (await evalIn(settings, `koanSettingsRoot.getElementById('pane').textContent`))
        ?.includes('cookies');
check('A search for both lists Koan\'s matches and Chromium\'s ("cookies")',
      await waitFor(async () => await koanShown() && await sectionFound('privacy') &&
          await koanCookies(), 10000),
      `Koan shown ${await koanShown()}, its rows say cookies ${await koanCookies()}, ` +
      `Privacy found ${await sectionFound('privacy')}; the page is ` +
      `${await evalIn(settings, 'document.visibilityState')}`);
// "proxy" is only in Chromium's System section.
await evalIn(settings, searchSettings('proxy'));
check('...a Chromium-only search ("proxy") shows Chromium\'s and no Koan block',
      await waitFor(async () => !await koanShown() && await sectionFound('system')),
      `Koan shown ${await koanShown()}, System found ${await sectionFound('system')}`);
await evalIn(settings, searchSettings(''));

if (SHOTS) {
  await evalIn(settings, `${showPane('looks')}`);
  await shot(settings, 'settings-look-and-feel-dark', 'dark');
}

// Ctrl+, with the page open (on any pane) goes back to it.
await evalIn(settings, `${showPane('tabs')}`);
await front(other);
await key(other, VK.COMMA, ACCEL, ',');
await sleep(800);
check('Ctrl+, with the page open on another pane switches to it, no second tab',
      (await settingsPages()).length === 1 && (await visiblePage())?.id === settings.id,
      `${(await settingsPages()).length} settings tab(s)`);

// Space themes (the "tint" row): per window, so a Space's theme tints only
// its window and leaves the profile's colour alone; the switch applies live
// (scripts/e2e/theme.mjs checks the themes themselves).
// On macOS the Space header's menu is a native NSMenu that UI DevTools can't
// reach (NATIVE_MENUS); there the picker and themes are theme.mjs's.
if (NATIVE_MENUS) {
  skipped('Space themes and the tint row (Theme... in the Space header\'s menu)',
          NATIVE_MENU_WHY);
} else {
  const tint = `koanSettingsRoot.querySelector('[data-pref="koan.workspaces.tint"] input')`;
  // Space themes are the Zen look's (KoanThemeController::IsEnabled(), #62),
  // and the default look has been shadcn's since #296, where Theme... is
  // greyed out: the Zen look for these checks, as theme.mjs has
  // (local_state/theme.json), and the default back after them.
  await settingsCall(settings, 'koanSetPref', 'koan.look.style', 'zen');
  await evalIn(settings, `${showPane('tabs')}`);
  const userColor = await readPref('browser.theme.user_color2');
  await front(other);
  // A new Space gets a theme with Theme... (the theme picker): Space
  // themes are per window, so the profile's colour stays.
  await createSpace(other, 'Themed');
  const header = (await viewTree()).find(v => v.cls === 'KoanSpaceHeaderView' && v.shown);
  for (const type of ['mousePressed', 'mouseReleased']) {
    await viewMouse(header, type, 20, 20, 'right');
  }
  await sleep(1000);
  const [menu] = openMenus(await viewTree());
  if (menu) await menuMouse(menu, menu.items[2]);  // Theme...
  const swatch = await waitFor(async () => (await viewTree()).find(
      v => v.cls === 'KoanThemeSwatch' && v.shown));
  check('Theme... opens the theme picker', !!swatch,
        swatch ? '' : `header ${header ? 'found' : 'not found'}, ` +
                      (menu ? `the menu had ${menu.items.length} item(s); the third: ` +
                              JSON.stringify(Object.fromEntries(Object.entries(menu.items[2].props)
                                  .filter(([k]) => /Title|Enabled|Visible|Text|Name/.test(k))))
                            : 'no menu opened'));
  if (swatch) {
    for (const type of ['mousePressed', 'mouseReleased']) {
      await viewMouse(swatch, type, 13, 13);
    }
    await sleep(800);
    // Esc, in the picker, closes (and saves) it.
    await viewEvent(swatch, 'DOM.dispatchKeyEvent', { type: 'keyPressed', keyCode: 27,
      code: 0, flags: 0, key: 0, isChar: false });
    await sleep(800);
  }
  const seed = await waitFor(async () => (await windowTints()).find(t => t));
  check("A Space's theme tints its window and leaves the browser's colour alone",
        !!seed &&
        await readPref('browser.theme.user_color2') === userColor &&
        await readPref('koan.workspaces.tint_applied') === 0);
  await evalIn(settings, `${tint}.click()`);
  check('Switching Space themes off gives the window the user\'s colour at once',
        await waitFor(async () => await readPref('koan.workspaces.tint') === false &&
                                  (await windowTints()).every(t => !t)));
  await evalIn(settings, `${tint}.click()`);
  check('...and switching them on tints it again',
        await waitFor(async () => await readPref('koan.workspaces.tint') === true &&
                                  (await windowTints()).includes(seed)));
  await settingsCall(settings, 'koanSetPref', 'koan.look.style', 'shadcn');
}

// One Settings page: a link to one of Chromium's sections opens it in the
// same page (Koan's panes hidden), Ctrl+, goes back to Koan's first pane in
// that tab, and the old chrome://koan-settings/<pane> opens the pane.
const sectionShown = id => evalIn(settings, `(() => {
    const main = document.querySelector('settings-ui').shadowRoot
        .querySelector('#main').shadowRoot;
    const view = main.querySelector('#${id}');
    return !!view && view.checkVisibility();
  })()`);
await browserCall('Target.activateTarget', { targetId: settings.id });
await onPage(settings, c => c.send('Page.navigate',
    { url: 'chrome://settings/appearance' }));
check('chrome://settings/appearance shows Chromium\'s Fonts and zoom in the page',
      await waitFor(() => sectionShown('appearance')) && !await sectionShown('koan'));
await front(other);
await key(other, VK.COMMA, ACCEL, ',');
check('...and Ctrl+, from there shows Koan\'s Look and Feel, in the same tab',
      await waitFor(() => sectionShown('koan')) &&
      (await settingsPages()).length === 1);
const legacy = (await browserCall('Target.createTarget',
    { url: 'chrome://koan-settings/shortcuts' })).result.targetId;
const legacyPage = await waitFor(async () => (await pages()).find(
    p => p.id === legacy && p.url.startsWith('chrome://settings')));
check('chrome://koan-settings/shortcuts opens chrome://settings/koan/shortcuts',
      legacyPage?.url === 'chrome://settings/koan/shortcuts', legacyPage?.url);
await browserCall('Target.closeTarget', { targetId: legacy });

// ---- Chromium's rows that Zen hides (#300, Z28; docs/SETTINGS_AUDIT.md).
// Through every shadow root of the page (Koan's panes' excluded).
const DEEP = `const find = (root, s) => root.querySelector(s) ??
    [...root.querySelectorAll('*')].filter(el => el.shadowRoot !== window.koanSettingsRoot)
        .map(el => el.shadowRoot && find(el.shadowRoot, s)).find(Boolean) ?? null;
  const findAll = (root, s) => [...root.querySelectorAll(s),
    ...[...root.querySelectorAll('*')].filter(el => el.shadowRoot &&
        el.shadowRoot !== window.koanSettingsRoot).flatMap(el => findAll(el.shadowRoot, s))];`;
// 'shown' if any match shows (a subpage that isn't open may hold another).
const rowState = selector => evalIn(settings, `(() => { ${DEEP}
  const els = findAll(document, ${JSON.stringify(selector)});
  return !els.length ? 'absent' : els.some(el => el.checkVisibility()) ? 'shown' : 'hidden';
})()`);
const goTo = async path => {
  await onPage(settings, c => c.send('Page.navigate', { url: `chrome://settings${path}` }));
  await waitFor(() => evalIn(settings,
      `!!document.querySelector('settings-ui')?.shadowRoot?.querySelector('#main')`), 8000);
};
await goTo('/appearance');
check('Chromium\'s Appearance draws, as Fonts and zoom (for the rows below)',
      await waitFor(async () => await rowState('#zoomLevel') === 'shown', 8000));
for (const [selector, what] of [
    ['#openTheme', 'Theme (Chrome themes, Customize Chrome)'],
    ['#useDefault', 'Reset to default theme'],
    ['settings-toggle-button[pref-key="browser.show_home_button"]',
     'Show home button (the URL bar replaces the new tab page)'],
    // #685: in Koan's panes, or Look and Feel's Mode.
    ['#colorSchemeModeSelect', 'Mode (Look and Feel > Mode)'],
    ['#customizeToolbar', 'Customize toolbar (Look and Feel)'],
    ['#showSavedTabGroups', 'Show tab groups in bookmarks bar (Look and Feel)'],
    ['#ctrlTabMru', 'Ctrl+Tab recently used (Tab Management)'],
    ['#sidePanelPosition', 'Side panel position (Look and Feel)'],
    ['#splitViewDragAndDrop', 'Split view drag and drop (Tab Management)'],
    ['settings-toggle-button[pref-key="browser.confirm_to_quit"]',
     'Warn before quitting (Tab Management)'],
    ['settings-toggle-button[pref-key="browser.custom_chrome_frame"]',
     'System title bar (Look and Feel)']]) {
  const s = await rowState(selector);
  check(`Chromium's Appearance: "${what}" is not shown`, s !== 'shown', s);
}
for (const [selector, what] of [
    ['#defaultFontSize', 'Font size'],
    ['#customize-fonts-subpage-trigger', 'Customize fonts'],
    ['#zoomLevel', 'Page zoom']]) {
  const s = await rowState(selector);
  check(`..."${what}" stays there`, s === 'shown', s);
}
const appearanceItem = await evalIn(settings,
    `${menu}.querySelector('a[href="/appearance"]')?.textContent.trim()`);
check('...whose menu item says Fonts and zoom, not Appearance',
      /^(Home button, f|F)onts and zoom$/.test(appearanceItem ?? ''),
      JSON.stringify(appearanceItem));
const menuLabels = await evalIn(settings, `[...${menu}.querySelectorAll('a')]
    .filter(a => a.checkVisibility()).map(a => a.textContent.trim())`);
check('...and no menu item says Appearance', Array.isArray(menuLabels) &&
      !menuLabels.includes('Appearance'), JSON.stringify(menuLabels));
await goTo('/fonts');
check('chrome://settings/fonts opens the Customize fonts subpage',
      await waitFor(async () =>
          await rowState('settings-appearance-fonts-page') === 'shown', 8000));
const aiItem = await evalIn(settings, `(() => {
  const item = ${menu}.querySelector('a[href="/ai"]');
  return !item ? 'absent' : item.checkVisibility() ? 'shown' : 'hidden';
})()`);
check('The menu has no AI item (Zen turns AI controls off)', aiItem !== 'shown', aiItem);
await goTo('/ai');
check('...and chrome://settings/ai shows no AI section',
      await rowState('settings-ai-page-index') !== 'shown' &&
      await rowState('settings-ai-page') !== 'shown');
// On desktop the People section links to the Google services subpage
// (/googleServices), not to sync's (/syncSetup): Chromium 158 always replaces
// the sync promos there (syncer::IsReplaceSyncPromosWithSignInPromosEnabled(),
// people_page.ts shouldHideSyncSetupLinkRow_()). Its rows are
// settings-personalization-options, as sync's were.
await goTo('/googleServices');
await waitFor(async () => await rowState('settings-personalization-options') === 'shown', 8000);
const signinRow = await rowState('#signinAllowedToggle');
check('People > Google services: no "Allow sign-in" switch (sign-in is off)',
      signinRow !== 'shown', signinRow);
const metricsRow = await rowState('#metricsReportingControl');
check('...nor a "Help improve" metrics row (Google Chrome only)', metricsRow !== 'shown',
      metricsRow);
const urlCollection = await rowState('#urlCollectionToggle');
check('...where "Make searches and browsing better" stays', urlCollection === 'shown',
      urlCollection);
await goTo('/people');
const peopleRows = await waitFor(() => evalIn(settings, `(() => { ${DEEP}
  const label = id => (row => row?.checkVisibility() ? row.label : null)(find(document, id));
  const r = { googleServices: label('#google-services'), sync: label('#sync-setup') };
  return r.googleServices || r.sync ? r : null;
})()`), 8000);
check('...and the People row to it says Google services, not sync',
      peopleRows?.googleServices === 'Google services' && !peopleRows.sync,
      JSON.stringify(peopleRows));
// Chromium's search finds none of them. (Koan's own rows, such as its theme
// ones, may match "theme": only Chromium's highlights count.)
for (const text of ['Gemini', 'ad privacy', 'Show home button']) {
  await evalIn(settings, searchSettings(text));
  await sleep(1500);
  const hits = await evalIn(settings, `(() => { ${DEEP}
    return findAll(document, '.search-highlight-wrapper')
        .filter(el => el.checkVisibility()).map(el => el.textContent.trim());
  })()`);
  check(`A search for "${text}" finds none of Chromium's rows`, hits?.length === 0,
        hits ? JSON.stringify(hits) : `no answer from the page (it is ` +
            `${await evalIn(settings, 'document.visibilityState') ?? 'not answering'})`);
}

// #685: what Chromium's Appearance had is found where it went: Koan's rows,
// or the Fonts and zoom section for fonts and zoom, and nothing in the rows
// that section hides.
const koanRowFound = pref => evalIn(settings,
    `!!koanSettingsRoot.querySelector('#pane [data-pref=${JSON.stringify(pref)}]')`);
for (const [text, pref, fontsSection] of [
    ['dark', 'koan.look.mode', false],
    ['font', null, true],
    ['zoom', null, true],
    ['side panel', 'side_panel.is_right_aligned', false],
    ['quit', IS_MAC ? 'browser.confirm_to_quit' : null, false],
    ['ctrl+tab', 'browser.ctrl_tab_mru', false],
    ['split', 'browser.split_view_drag_and_drop_enabled', false]]) {
  await evalIn(settings, searchSettings(text));
  await sleep(1500);
  if (pref) {
    check(`A search for "${text}" finds Koan's row (${pref})`,
          await waitFor(() => koanRowFound(pref), 5000));
  }
  if (text === 'quit') {
    // Off macOS the Browsing group has only the split view row, and its
    // description doesn't mention quitting.
    const browsing = await evalIn(settings,
        `!!koanSettingsRoot.querySelector('#group-browsing')?.checkVisibility()`);
    check(IS_MAC ? '..."quit" shows Tab Management > Browsing' :
                   '..."quit" shows no Browsing group off macOS',
          browsing === IS_MAC, String(browsing));
  }
  const fonts = await waitFor(async () => await sectionFound('appearance') === fontsSection,
                              5000);
  check(fontsSection ?
            `...and "${text}" finds Chromium's Fonts and zoom section` :
            `...and "${text}" nothing in Chromium's Fonts and zoom section`,
        fonts, String(await sectionFound('appearance')));
}

// ---- Chromium's sections in the shadcn look (#301; koan_chromium.css).
// The default look is shadcn's. Each check reads the computed style of one
// of Chromium's controls and compares it with the look's token, so it fails
// if upstream renames what koan_chromium.css relies on.
await goTo('/');
const selectedItem = await waitFor(() => evalIn(settings,
    `${menu}.querySelector('.cr-nav-menu-item[selected]')?.id`), 5000);
check('At chrome://settings/ (Look and Feel), its menu item is the selected one',
      selectedItem === 'koanLooks', selectedItem);
await goTo('/appearance');
await waitFor(async () => await rowState('#zoomLevel') === 'shown', 8000);
const restyle = () => evalIn(settings, `(() => { ${DEEP}
  // A token's value as the page resolves it.
  const token = (property, value) => {
    const probe = document.createElement('div');
    probe.style.setProperty(property, value);
    document.body.append(probe);
    const v = getComputedStyle(probe).getPropertyValue(property);
    probe.remove();
    return v;
  };
  const style = el => el && getComputedStyle(el);
  // Fresh controls, so the check doesn't depend on which rows show.
  const make = (tag, cls) => {
    const el = document.createElement(tag);
    if (cls) el.className = cls;
    document.body.append(el);
    return el;
  };
  const toggle = make('cr-toggle');
  const button = make('cr-button');
  const action = make('cr-button', 'action-button');
  const input = make('cr-input');
  const bar = style(toggle.shadowRoot?.querySelector('#bar'));
  const knob = style(toggle.shadowRoot?.querySelector('#knob'));
  const inputBox = style(input.shadowRoot?.querySelector('#input-container'));
  const r = {
    switchTrack: bar && [bar.width, bar.backgroundColor],
    switchThumb: knob?.width,
    button: [style(button).height, style(button).borderTopLeftRadius,
             style(button).backgroundColor],
    actionButton: style(action).backgroundColor,
    input: inputBox && [inputBox.borderTopWidth, inputBox.borderTopLeftRadius],
    select: (s => s && [s.height, s.borderTopLeftRadius,
                        s.backgroundImage.startsWith('url("data:image/svg+xml')])(
        style(find(document, '#zoomLevel'))),
    card: (s => s && [s.boxShadow, s.backgroundColor])(
        style(find(document, 'settings-section')?.shadowRoot?.querySelector('#card'))),
    menuItem: (s => s && [s.minHeight, s.borderTopLeftRadius])(
        style(${menu}.querySelector('.cr-nav-menu-item'))),
    search: (s => s && s.borderTopLeftRadius)(
        style(find(document, 'cr-toolbar-search-field'))),
    want: {
      track: token('background-color', 'var(--koan-switch-track)'),
      outline: token('background-color', 'var(--koan-outline-background)'),
      primary: token('background-color', 'var(--primary)'),
      card: token('background-color', 'var(--card)'),
      ring: token('box-shadow', '0 0 0 1px var(--border)'),
      field: token('border-top-left-radius', 'var(--r-field)'),
      item: token('border-top-left-radius', 'var(--r-item)'),
    },
  };
  for (const el of [toggle, button, action, input]) el.remove();
  return r;
})()`);
const s = await restyle();
check('shadcn look: cr-toggle is shadcn\'s Switch (32 px track, 16 px thumb, --input)',
      s?.switchTrack?.[0] === '32px' && s.switchTrack[1] === s.want.track &&
      s.switchThumb === '16px', JSON.stringify([s?.switchTrack, s?.switchThumb, s?.want?.track]));
check('...cr-button its outline Button (36 px, rounded-md), .action-button the primary one',
      s?.button?.[0] === '36px' && s.button[1] === s.want.field &&
      s.button[2] === s.want.outline && s.actionButton === s.want.primary,
      JSON.stringify([s?.button, s?.actionButton, s?.want]));
check('...cr-input its Input (a 1 px border, rounded-md, no underline)',
      s?.input?.[0] === '1px' && s.input[1] === s.want.field, JSON.stringify(s?.input));
check('...the drop-downs its Select (36 px, rounded-md, Lucide\'s chevron)',
      s?.select?.[0] === '36px' && s.select[1] === s.want.field && s.select[2] === true,
      JSON.stringify(s?.select));
check('...the section cards its Card (bg-card, a 1 px border, no elevation)',
      s?.card?.[0] === s.want.ring && s.card[1] === s.want.card,
      JSON.stringify([s?.card, s?.want?.ring]));
check('...the menu items its sidebar menu buttons (32 px, rounded)',
      s?.menuItem?.[0] === '32px' && s.menuItem[1] === s.want.item, JSON.stringify(s?.menuItem));
check('...and the toolbar\'s search box an Input', s?.search === s?.want?.field,
      JSON.stringify(s?.search));
// The colours Chromium takes from chrome://theme/colors.css are Koan's
// mixers' (the shadcn colour mixer maps the tokens onto kColorSys*), in dark
// and light mode.
const sysColors = () => evalIn(settings, `(() => {
  const probe = document.createElement('div');
  document.body.append(probe);
  const get = v => (probe.style.color = v, getComputedStyle(probe).color);
  const r = [['--color-sys-primary', '--primary'], ['--color-sys-on-surface', '--foreground'],
             ['--color-sys-error', '--destructive']]
      .map(([sys, token]) => [sys, get('var(' + sys + ')'), get('var(' + token + ')')]);
  probe.remove();
  return r;
})()`);
const sameColors = r => r?.length && r.every(([, have, want]) => have === want);
const lookMode = (await settingsCall(settings, 'koanGetSettings'))?.prefs?.['koan.look.mode'];
for (const mode of ['dark', 'light']) {
  await settingsCall(settings, 'koanSetPref', 'koan.look.mode', mode);
  const r = await waitFor(async () => { const c = await sysColors(); return sameColors(c) && c; },
                          5000) || await sysColors();
  check(`shadcn ${mode}: colors.css's sys colours are the look's tokens`, sameColors(r),
        JSON.stringify(r));
}
await settingsCall(settings, 'koanSetPref', 'koan.look.mode', lookMode ?? 'dark');
// The Zen look keeps Chromium's own controls (#297), and shadcn's come back.
await settingsCall(settings, 'koanSetPref', 'koan.look.style', 'zen');
check('Zen look: Chromium\'s controls keep their own look (a 26 px cr-toggle)',
      await waitFor(async () => (await restyle())?.switchTrack?.[0] === '26px', 5000),
      JSON.stringify((await restyle())?.switchTrack));
await settingsCall(settings, 'koanSetPref', 'koan.look.style', 'shadcn');
check('...and back in the shadcn look, shadcn\'s Switch again',
      await waitFor(async () => (await restyle())?.switchTrack?.[0] === '32px', 5000));
await shot(settings, 'settings-chromium-fonts-zoom', 'dark');

// Koan's module runs inside Chromium's settings app: an error there stops the
// whole page (2026-11-12: a second copy of cr-iconset).
const log = process.env.KOAN_LOG ? fs.readFileSync(process.env.KOAN_LOG, 'utf8') : '';
const pageErrors = log.split('\n').filter(
    l => /Uncaught/.test(l) && /chrome:\/\/settings\//.test(l));
check('The browser\'s log has no uncaught error from chrome://settings',
      process.env.KOAN_LOG && pageErrors.length === 0, pageErrors.slice(0, 2).join(' | '));

finish();
