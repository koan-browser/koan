// End-to-end test of a window's extensions following its front tab's real
// profile (#753, tracker #742), with kKoanRealProfiles on
// (real_profile_extensions.flags, which also loads three test extensions
// into every profile: scripts/e2e/extensions/profile_default,
// profile_work, profile_both).
// - New Profile "Work" in Settings, a Space Office with it, a page there;
// - each profile's own chrome://extensions: Work turns "Default only" off,
//   Default turns "Work only" off;
// - the URL pill's extension buttons are the front Space's: Default's in
//   Default, Work's in Office, and they change back and forth;
// - "In both" stores a word of its own on install in each profile; its
//   popup, opened from the pill's button, shows Work's word in Office and
//   Default's in Default (two different words);
// - Alt+Shift+Y (both one-profile extensions have it) runs the front
//   profile's: it opens a page that names the extension;
// - no window of Work's own, nothing fatal in the log.
// Also the recorded walk-through of the PR: with PRTEST_STEPS set (the
// pr-test prtest.sh), each step() is a caption and LOOK_MS (default 0) a
// pause after it; with RD set (prtest.sh's private desktop), names, URLs and
// the shortcut are typed with real keys and the pill's buttons clicked with
// the real pointer (.cache/vdesk/rd.py).
//
//   scripts/e2e/run.sh real_profile_extensions
import fs from 'node:fs';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
import { ALT, CDP_PORT, CTRL, IS_MAC, META, SHIFT, browserCall, check, evalIn, finish, onPage, openMenus,
         pages, readPref, sleep, typeInto, viewMouse, viewTree, waitFor } from './lib/koan.mjs';
import { fatalInLog, key, rootMouse, spaceButtons, startServer } from './lib/mac.mjs';

const LOOK_MS = Number(process.env.LOOK_MS || 0);
function step(text) {
  console.log(`STEP  ${text}`);
  if (process.env.PRTEST_STEPS) {
    fs.appendFileSync(process.env.PRTEST_STEPS, JSON.stringify({ t: Date.now(), text }) + '\n');
  }
}
const look = (ms = LOOK_MS) => sleep(ms);
// Real input on the private desktop: each call starts with a warm-up (its
// first event is dropped, .cache/pr-test).
const rd = (...steps) => execFileSync('python3', ['-I', process.env.RD, 'key:Shift_L', 'wait:0.4',
                                                  ...steps], { stdio: 'inherit' });

// The fixtures' ids (their manifests' keys).
const DEFAULT_ONLY = 'kklnalaajkhemnjiciodkfidhanpidad';
const WORK_ONLY = 'oelilkjgnodcdmllbpjghhagkooldkci';
const BOTH = 'bbipmljndgjjfhklopblfjnjibleeiji';
const TITLE = { [DEFAULT_ONLY]: 'Koan e2e Default only', [WORK_ONLY]: 'Koan e2e Work only',
                [BOTH]: 'Koan e2e In both' };

const server = await startServer();
const targets = async () => (await (await fetch(`http://127.0.0.1:${CDP_PORT}/json/list`)).json());
const activeSpace = async () => spaceButtons(await viewTree()).find(b => b.active)?.name;

async function switchTo(name) {
  return waitFor(async () => {
    const button = spaceButtons(await viewTree()).find(b => b.name === name);
    if (button && !button.active) {
      await viewMouse(button.view, 'mousePressed', 5, 5);
      await viewMouse(button.view, 'mouseReleased', 5, 5);
    }
    return (await activeSpace()) === name;
  }, 6000);
}

// The pill's extension buttons, by their extension's title (also while the
// pill is faded out).
const pillButtons = vs => vs.filter(v => v.path.at(-1) === 'KoanSidebarExtensionsView' &&
                                         v.props?.TooltipText)
    .sort((a, b) => a.ax - b.ax);
const pillTitles = async () =>
    pillButtons(await viewTree()).map(v => v.props.TooltipText.split('\n')[0]);
const sameSet = (a, b) => JSON.stringify([...a].sort()) === JSON.stringify([...b].sort());

// Shows the pill's buttons as the sidebar's hover does: the real pointer
// over the pill on the private desktop, else UI DevTools' mouse move into it.
async function revealPill() {
  const pill = (await viewTree()).find(v => v.cls === 'KoanUrlPill' && v.shown);
  if (!pill) return;
  const o = await screenOrigin();
  if (o) {
    const x = Math.round(o.x + pill.ax + 30), y = Math.round(o.y + pill.ay + pill.h / 2);
    rd(`move:${x + 20},${y + 30}`, 'wait:0.3', `move:${x},${y}`, 'wait:0.8');
  } else {
    await viewMouse(pill, 'mouseMoved', 30, Math.floor(pill.h / 2), 'none');
    await sleep(500);
  }
}

// The front page: the active tab's target.
async function frontPage() {
  const list = await pages();
  for (const p of list) {
    if (await evalIn(p, 'document.visibilityState === "visible"').catch(() => false)) return p;
  }
  return list[0];
}

// Opens `url` in the front Space: typed into the front tab's URL bar on the
// private desktop (a page tab navigates in place, in its profile), else a new
// tab through the browser's navigator (Target.createTarget), which opens in
// the front Space's profile too (#750).
async function openInSpace(url) {
  const before = new Set((await pages()).map(p => p.id));
  if (process.env.RD) {
    rd('key:Control_L+l', 'wait:0.6', `type:${url}`, 'wait:0.6', 'key:Return', 'wait:1.5');
  } else {
    await browserCall('Target.createTarget', { url });
  }
  return waitFor(async () => (await pages()).find(
      p => p.url.startsWith(url) && (process.env.RD || !before.has(p.id))), 8000);
}

// Where the window's root view is on the screen (Wayland tells a client
// nothing of it): a real pointer move over the page, read back by the page.
let origin = null;
async function screenOrigin() {
  if (origin || !process.env.RD) return origin;
  const page = await frontPage();
  const webview = (await viewTree()).filter(v => v.cls === 'ContentsWebView' && v.shown &&
                                                 v.w > 100).sort((a, b) => b.w * b.h - a.w * a.h)[0];
  await evalIn(page, `window.__koanMove = null;
      addEventListener('mousemove', e => { window.__koanMove = {x: e.clientX, y: e.clientY}; },
                       true); true`);
  for (const [gx, gy] of [[900, 450], [1100, 600], [700, 300]]) {
    rd(`move:${gx - 30},${gy}`, 'wait:0.4', `move:${gx},${gy}`, 'wait:0.6');
    const m = await evalIn(page, 'window.__koanMove');
    if (m && webview) {
      origin = { x: gx - m.x - webview.ax, y: gy - m.y - webview.ay };
      return origin;
    }
  }
  return null;
}

// --- A profile Work and a Space Office with it.
step('Settings: New Profile "Work"');
await browserCall('Target.createTarget', { url: 'chrome://settings/koan/tabs' });
const settings = await waitFor(async () => (await pages()).find(
    p => p.url.startsWith('chrome://settings/koan/tabs')), 10000);
await waitFor(() => evalIn(settings, `!!koanSettingsRoot?.getElementById('profile-new-name')`),
              10000);
await evalIn(settings, `(() => {
  const name = koanSettingsRoot.getElementById('profile-new-name');
  name.scrollIntoView({block: 'center'});
  name.value = 'Work';
  name.dispatchEvent(new Event('input', {bubbles: true}));
  koanSettingsRoot.getElementById('profile-create').click();
})()`);
check('The profile Work is made ("Profile 1")', !!await waitFor(
    () => fs.existsSync(path.join(process.env.KOAN_PROFILE, 'Profile 1')), 10000));
await look();

step('A Space "Office" with the profile Work');
await key(settings, 'n', CTRL | ALT, 800);
const spaceName = await waitFor(async () => (await viewTree()).find(
    v => v.cls === 'Textfield' && v.shown && v.path.includes('KoanSpaceCreationView')), 5000);
if (spaceName) await typeInto(spaceName, 'Office', 13);
check('The Space Office is made and in front', !!await waitFor(
    async () => (await activeSpace()) === 'Office', 5000));
const header = (await viewTree()).find(v => v.cls === 'KoanSpaceHeaderView' && v.shown);
await viewMouse(header, 'mousePressed', 20, 20, 'right');
await viewMouse(header, 'mouseReleased', 20, 20, 'right');
const menu = await waitFor(async () => openMenus(await viewTree())[0], 5000);
const setProfile = menu?.items[3];
if (setProfile) {
  await rootMouse(menu.root, ['mouseMoved'], setProfile.ax + 8, setProfile.ay + setProfile.h / 2,
                  'none');
  if (!await waitFor(async () => openMenus(await viewTree()).length > 1, 3000)) {
    await rootMouse(menu.root, ['mousePressed', 'mouseReleased'], setProfile.ax + 8,
                    setProfile.ay + setProfile.h / 2);
  }
}
const sub = await waitFor(async () => openMenus(await viewTree()).find(
    m => m.root?.widget !== menu?.root?.widget), 3000);
const work = sub?.items[1];
if (work) {
  await rootMouse(sub.root, ['mouseMoved'], work.ax + 20, work.ay + work.h / 2, 'none');
  await rootMouse(sub.root, ['mousePressed', 'mouseReleased'], work.ax + 20, work.ay + work.h / 2);
}
// (Spaces are in Default's prefs; a page opened in Office would be Work's.)
const defaultName = spaceButtons(await viewTree()).find(b => b.name !== 'Office')?.name;
await switchTo(defaultName);
check('Office uses Work', !!await waitFor(async () => ((await readPref('koan.workspaces.list'))
    ?? []).find(s => s.title === 'Office' && s.profile === 'Profile 1'), 8000));
await switchTo('Office');
await look();

// --- Each profile's own chrome://extensions.
step('In Office: Work\'s chrome://extensions turns "Default only" off');
await browserCall('Target.createTarget', { url: server.url('/p?t=Office%20page&b=%23eef') });
await sleep(1500);
const workExtensions = await openInSpace('chrome://extensions');
check('Work\'s extensions page opens in the Office tab', !!workExtensions);
const setEnabled = (page, id, on) => evalIn(page,
    `chrome.management.setEnabled('${id}', ${on}).then(() => true, () => false)`);
const enabledHere = (page, id) => evalIn(page,
    `chrome.management.get('${id}').then(e => e.enabled, () => null)`);
// The details page's "Pin to toolbar" switch, and the Keyboard shortcuts
// page's field (developerPrivate, as the page's own UI calls it).
const pin = (page, id) => evalIn(page, `chrome.developerPrivate.updateExtensionConfiguration(
    {extensionId: '${id}', pinnedToToolbar: true}).then(() => true, () => false)`);
const setShortcut = (page, id, keys) => evalIn(page, `chrome.developerPrivate
    .updateExtensionCommand({extensionId: '${id}', commandName: 'ping', keybinding: '${keys}'})
    .then(() => true, (e) => String(e))`);
const PING_KEYS = IS_MAC ? 'Command+Shift+Y' : 'Alt+Shift+Y';
if (workExtensions) {
  check('...where all three are on at first', await enabledHere(workExtensions, DEFAULT_ONLY) &&
        await enabledHere(workExtensions, WORK_ONLY) && await enabledHere(workExtensions, BOTH));
  check('"Default only" off in Work', await setEnabled(workExtensions, DEFAULT_ONLY, false) &&
        (await enabledHere(workExtensions, DEFAULT_ONLY)) === false);
  // ("Default only" loaded first, so it got the shortcut in Work too.)
  check(`Work: ${PING_KEYS} for "Work only"`,
        (await setShortcut(workExtensions, WORK_ONLY, PING_KEYS)) === true);
  check('Work: "Work only" and "In both" pinned', await pin(workExtensions, WORK_ONLY) &&
        await pin(workExtensions, BOTH));
}
await look(LOOK_MS * 2);

step('In Default: Default\'s chrome://extensions turns "Work only" off');
check('Default is in front', !!await switchTo(defaultName));
await browserCall('Target.createTarget', { url: server.url('/p?t=Default%20page') });
await sleep(1500);
const defaultExtensions = await openInSpace('chrome://extensions');
if (defaultExtensions) {
  check('...where "Default only" is still on (Work\'s switch was Work\'s)',
        (await enabledHere(defaultExtensions, DEFAULT_ONLY)) === true);
  check('"Work only" off in Default', await setEnabled(defaultExtensions, WORK_ONLY, false) &&
        (await enabledHere(defaultExtensions, WORK_ONLY)) === false);
  check('Default: "Default only" and "In both" pinned',
        await pin(defaultExtensions, DEFAULT_ONLY) && await pin(defaultExtensions, BOTH));
}
await look(LOOK_MS * 2);
// A page again in front, for the pill.
await openInSpace(server.url('/p?t=Default%20page'));

// --- The pill follows the Space.
const want = { Default: [TITLE[DEFAULT_ONLY], TITLE[BOTH]], Office: [TITLE[WORK_ONLY], TITLE[BOTH]] };
async function pillIs(space) {
  const titles = await waitFor(async () => {
    const t = (await pillTitles()).filter(x => x.startsWith('Koan e2e'));
    return sameSet(t, want[space]) && t;
  }, 6000) || (await pillTitles());
  check(`${space}: the pill has ${want[space].join(' and ')}`,
        sameSet(titles.filter(x => x.startsWith('Koan e2e')), want[space]), JSON.stringify(titles));
}
step('Default in front: the pill shows Default\'s extensions');
await revealPill();
await pillIs('Default');
await look();
step('Office in front: the pill shows Work\'s');
await switchTo('Office');
await revealPill();
await pillIs('Office');
await look();
step('And back to Default');
await switchTo(defaultName);
await revealPill();
await pillIs('Default');
await look();

// --- "In both": each profile's own storage, in its popup.
async function popupWord(space) {
  // The pill's button (the real pointer on the private desktop), else the
  // DevTools protocol's action trigger on the front tab (which goes to the
  // window's extensions container, the front profile's).
  const before = new Set((await targets()).map(t => t.id));
  await revealPill();
  const button = pillButtons(await viewTree()).find(v => v.shown &&
                                                         v.props.TooltipText.startsWith(TITLE[BOTH]));
  const o = await screenOrigin();
  if (o && button) {
    const x = Math.round(o.x + button.ax + button.w / 2);
    const y = Math.round(o.y + button.ay + button.h / 2);
    rd(`move:${x - 20},${y}`, 'wait:0.4', `move:${x},${y}`, 'wait:0.4', `click:${x},${y}`,
       'wait:1.5');
  } else {
    // (The front tab's "tab" target, not its page's.)
    const front = await frontPage();
    const tabs = (await browserCall('Target.getTargets', { filter: [{ type: 'tab' }] }))
        .result?.targetInfos ?? [];
    const tab = tabs.find(t => t.url === front.url) ?? front;
    const r = await browserCall('Extensions.triggerAction', { id: BOTH, targetId: tab.targetId ?? tab.id });
    if (r.error) console.log(`  (Extensions.triggerAction: ${JSON.stringify(r.error)})`);
  }
  const popup = await waitFor(async () => (await targets()).find(
      t => !before.has(t.id) && t.url === `chrome-extension://${BOTH}/popup.html`), 6000);
  check(`${space}: "In both"'s popup opens`, !!popup);
  if (!popup) return null;
  const word = await waitFor(() => evalIn(popup, `(() => {
    const w = document.getElementById('word')?.textContent;
    return w && w !== '…' && w;
  })()`), 5000);
  check(`${space}: it shows a stored word`, /^[a-z]{6}$/.test(word ?? ''), JSON.stringify(word));
  await look(LOOK_MS * 2);
  if (process.env.RD) rd('key:Escape', 'wait:0.8');
  if ((await targets()).some(t => t.id === popup.id)) {
    await onPage(popup, c => c.send('Runtime.evaluate', { expression: 'window.close()' }));
  }
  await sleep(800);
  return word;
}
step('Default: "In both"\'s popup shows Default\'s word');
const defaultWord = await popupWord('Default');
step('Office: the same extension\'s popup shows Work\'s word, its own storage');
await switchTo('Office');
await pillIs('Office');
const workWord = await popupWord('Office');
check('The two profiles\' words differ', defaultWord && workWord && defaultWord !== workWord,
      `${defaultWord} / ${workWord}`);

// --- The shortcut both one-profile extensions have: it marks the action
// of the extension that ran (its tooltip).
const ran = label => `Koan e2e ${label}: shortcut ran`;
async function shortcutRuns(space, label, other) {
  if (process.env.RD) {
    rd('key:Alt_L+Shift_L+y', 'wait:1.5');
  } else {
    // (Command+Shift+Y on the Mac, the manifests' "mac" key.)
    await key(await frontPage(), 'y', (IS_MAC ? META : ALT) | SHIFT, 1500);
  }
  await revealPill();
  const titles = await waitFor(async () => {
    const t = await pillTitles();
    return t.includes(ran(label)) && t;
  }, 6000) || await pillTitles();
  check(`${space}: ${PING_KEYS} runs ${label}'s command`, titles.includes(ran(label)),
        JSON.stringify(titles));
  await look(LOOK_MS * 2);
  const page = (await targets()).find(t => t.title === `${label} ran`);
  if (page) await browserCall('Target.closeTarget', { targetId: page.id });
  await sleep(800);
}
step(`Office: ${PING_KEYS} runs Work's extension's command`);
await shortcutRuns('Office', 'Work only', 'Default only');
step('Default: Default\'s didn\'t run; the same keys run it now');
await switchTo(defaultName);
await revealPill();
check('Default: "Default only" had not run', !(await pillTitles()).includes(ran('Default only')),
      JSON.stringify(await pillTitles()));
await shortcutRuns('Default', 'Default only', 'Work only');
step('Office: Work\'s ran once, Default\'s press didn\'t reach it');
await switchTo('Office');
await revealPill();
check('Office: "Work only" is marked, from its own press only',
      (await pillTitles()).includes(ran('Work only')), JSON.stringify(await pillTitles()));

const windowIds = new Set();
for (const p of await pages()) {
  const w = await browserCall('Browser.getWindowForTarget', { targetId: p.id }).catch(() => null);
  if (w?.result?.windowId) windowIds.add(w.result.windowId);
}
check('One window (none of Work\'s own)', windowIds.size === 1, JSON.stringify([...windowIds]));
check('Nothing fatal in the log', !fatalInLog(), fatalInLog());
finish();
