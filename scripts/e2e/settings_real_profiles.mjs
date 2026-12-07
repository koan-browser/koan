// End-to-end test of Koan's real profiles (#749), with kKoanRealProfiles on
// (settings_real_profiles.flags): each Koan profile is a Chromium profile
// of its own, "User Data/Profile N".
// - Settings > Tab Management > Profiles has a New Profile row; a name and
//   Return make a profile, whose folder appears in the profile directory;
// - a second profile; rename one (type, Return) and recolour it (a dot);
// - a Space's menu: Set Profile lists the real profiles; picking one gives
//   the Space that profile (koan.workspaces.list's "profile"), and the row
//   says the Space uses it;
// - after a restart: one window (no Chromium profile picker), both folders
//   still there, Local State lists them, the rows keep name and colour, the
//   Space still uses its profile;
// - each row, and a Default row first, has its own search engine and
//   downloads folder (#759): changing Day job's engine leaves Default's;
// - a downloads folder set in Day job's own chrome://settings (its
//   Downloads section's Change…, on the private desktop only) shows in its
//   row at once, while Profiles stays open in another tab (#816);
// - Delete Profile… (#759, Arc's rule) opens a dialog: on Home, which no
//   Space uses, Arc's wording and Delete take it out; on Day job, which
//   Office uses, the dialog lists Office with Delete off; Move to Default
//   takes Office off it, Delete comes on and takes Day job out;
// - nothing fatal in the log.
// Also the recorded walk-through of the PR: with PRTEST_STEPS set (the
// pr-test prtest.sh), each step() is a caption and LOOK_MS (default 0) a
// pause after it; with RD set (prtest.sh's private desktop), names are typed
// and Return pressed with real keys (.cache/vdesk/rd.py).
//
//   scripts/e2e/run.sh settings_real_profiles
import fs from 'node:fs';
import path from 'node:path';
import { execFileSync, spawn } from 'node:child_process';
import { openSync } from 'node:fs';
import { CDP_PORT, CTRL, ALT, browserCall, check, connect, evalIn, finish, onPage, openMenus,
         pages, readPref, sleep, typeInto, viewMouse, viewTree, waitFor } from './lib/koan.mjs';
import { fatalInLog, key, rootMouse, spaceButtons } from './lib/mac.mjs';

const LOOK_MS = Number(process.env.LOOK_MS || 0);
function step(text) {
  console.log(`STEP  ${text}`);
  if (process.env.PRTEST_STEPS) {
    fs.appendFileSync(process.env.PRTEST_STEPS, JSON.stringify({ t: Date.now(), text }) + '\n');
  }
}
const look = (ms = LOOK_MS) => sleep(ms);
const PROFILE = process.env.KOAN_PROFILE;
const folder = dir => fs.existsSync(path.join(PROFILE, dir));

const settingsPage = async () =>
  (await pages()).find(p => p.url.startsWith('chrome://settings/koan/tabs'));

async function openProfiles() {
  const existing = await settingsPage();
  if (!existing) {
    await browserCall('Target.createTarget', { url: 'chrome://settings/koan/tabs' });
  }
  const page = await waitFor(settingsPage, 10000);
  await waitFor(() => evalIn(page, `!!koanSettingsRoot?.getElementById('group-profiles')`), 10000);
  await evalIn(page, `koanSettingsRoot.getElementById('group-profiles').scrollIntoView()`);
  return page;
}

// The rows: [{id, name, color (the checked dot's label), summary}], not
// Default's (#759).
const rows = page => evalIn(page, `(() => {
  const group = koanSettingsRoot.getElementById('group-profiles');
  return [...group.querySelectorAll(
      '.row.profile:not(.profile-new):not(.profile-default)')].map(r => {
    const summary = r.querySelector('[id^=profile-summary-]');
    return {
      id: summary?.id.slice('profile-summary-'.length),
      name: r.querySelector('input.profile-name')?.value,
      color: r.querySelector('button.profile-color[aria-checked=true]')?.title,
      summary: summary?.textContent,
      proxy: r.querySelector('select[id^=profile-proxy-kind-]')?.value,
      engine: r.querySelector('select[id^=profile-engine-]')?.value,
      engines: r.querySelector('select[id^=profile-engine-]')?.options.length,
      downloads: r.querySelector('[id^=profile-downloads-]')?.textContent,
    };
  });
})()`);

// Clicks the element `expr` (in the settings root) with trusted mouse events.
async function clickIn(page, expr) {
  const box = await evalIn(page, `(() => {
    const e = ${expr};
    e.scrollIntoView({block: 'center'});
    const r = e.getBoundingClientRect();
    return {x: r.x + r.width / 2, y: r.y + r.height / 2};
  })()`);
  await onPage(page, async c => {
    for (const type of ['mouseMoved', 'mousePressed', 'mouseReleased']) {
      await c.send('Input.dispatchMouseEvent', { type, x: box.x, y: box.y, button: 'left',
                                                 clickCount: 1 });
    }
  });
  await sleep(300);
}

// Types `text` into the field `expr` and presses Return: real keys on the
// private desktop (RD), else the DevTools protocol's.
async function typeAndEnter(page, expr, text) {
  await clickIn(page, expr);
  await evalIn(page, `(() => { const e = ${expr}; e.focus(); e.select(); })()`);
  if (process.env.RD) {
    execFileSync('python3', ['-I', process.env.RD, 'key:Shift_L', 'wait:0.5', `type:${text}`,
                             'wait:0.8', 'key:Return', 'wait:1'], { stdio: 'inherit' });
  } else {
    await onPage(page, async c => {
      await c.send('Input.insertText', { text });
      for (const type of ['rawKeyDown', 'keyUp']) {
        await c.send('Input.dispatchKeyEvent', { type, key: 'Enter', code: 'Enter',
                                                 windowsVirtualKeyCode: 13 });
      }
    });
  }
  await sleep(800);
}

const NEW_NAME = `koanSettingsRoot.getElementById('profile-new-name')`;
const nameOf = id => `koanSettingsRoot.getElementById('profile-summary-${id}')` +
                     `.closest('.row').querySelector('input.profile-name')`;

// --- New Profile in Settings.
let settings = await openProfiles();
step('Settings > Tab Management > Profiles: a New Profile row');
await look();
check('The New Profile row is there', await evalIn(settings, `!!${NEW_NAME} &&
    !!koanSettingsRoot.getElementById('profile-create')`));
check('No profiles yet', (await rows(settings)).length === 0, JSON.stringify(await rows(settings)));

step('Type "Work" and press Return');
await typeAndEnter(settings, NEW_NAME, 'Work');
let list = await waitFor(async () => {
  const r = await rows(settings);
  return r.length === 1 && r;
}, 8000) || await rows(settings);
check('A row Work, the profile "Profile 1"', list.length === 1 && list[0].name === 'Work' &&
      list[0].id === 'Profile 1', JSON.stringify(list));
// (Its search engines load in the background; the row follows.)
list = await waitFor(async () => {
  const r = await rows(settings);
  return r[0]?.engines > 1 && r;
}, 8000) || list;
check('...with its own proxy (Direct, #795), search engine and downloads folder',
      list[0] && list[0].proxy === 'direct' && list[0].engines > 1 && !!list[0].downloads,
      JSON.stringify(list));
const defaultRow = () => evalIn(settings, `(() => {
  const r = koanSettingsRoot.querySelector('.row.profile-default');
  return r && {name: r.querySelector('.profile-default-name')?.textContent,
               engine: r.querySelector('select[id^=profile-engine-]')?.value,
               downloads: r.querySelector('[id^=profile-downloads-]')?.textContent,
               remove: !!r.querySelector('button.destructive')};
})()`);
const defaults = await defaultRow();
check('A Default row first, with its own settings and no Delete',
      defaults?.name === 'Default' && !!defaults.engine && !defaults.remove,
      JSON.stringify(defaults));
check('Its folder "Profile 1" is made', await waitFor(() => folder('Profile 1'), 8000));
await look();

step('Type "Home" and press Return: a second profile');
await typeAndEnter(settings, NEW_NAME, 'Home');
list = await waitFor(async () => {
  const r = await rows(settings);
  return r.length === 2 && r;
}, 8000) || await rows(settings);
check('Rows Work and Home ("Profile 2")', JSON.stringify(list.map(r => [r.id, r.name])) ===
      JSON.stringify([['Profile 1', 'Work'], ['Profile 2', 'Home']]), JSON.stringify(list));
check('Its folder "Profile 2" is made', await waitFor(() => folder('Profile 2'), 8000));
check('The two have different colours', list[0]?.color && list[0].color !== list[1]?.color,
      JSON.stringify(list));
await look();

step('Rename Work to "Day job", and make it purple');
await typeAndEnter(settings, nameOf('Profile 1'), 'Day job');
await clickIn(settings, `koanSettingsRoot.getElementById('profile-summary-Profile 1')` +
                        `.closest('.row').querySelector('button.profile-color[title=Purple]')`);
list = await waitFor(async () => {
  const r = await rows(settings);
  return r[0]?.name === 'Day job' && r[0]?.color === 'Purple' && r;
}, 5000) || await rows(settings);
check('Renamed to Day job and purple', list[0]?.name === 'Day job' && list[0]?.color === 'Purple',
      JSON.stringify(list));
await look();

// --- Per-profile search engine (#759).
step('Day job\'s search engine: another one; Default\'s stays');
const engineOf = id => `koanSettingsRoot.getElementById('profile-engine-${id}')`;
const picked = await evalIn(settings, `(() => {
  const select = ${engineOf('Profile 1')};
  const other = [...select.options].find(o => o.value !== select.value);
  select.value = other.value;
  select.dispatchEvent(new Event('change'));
  return other.value;
})()`);
list = await waitFor(async () => {
  const r = await rows(settings);
  return r[0]?.engine === picked && r;
}, 5000) || await rows(settings);
check('Day job\'s default search engine changed', list[0]?.engine === picked,
      JSON.stringify(list));
const defaultsAfter = await defaultRow();
check('...and Default\'s did not', defaultsAfter?.engine === defaults?.engine,
      JSON.stringify([defaults, defaultsAfter]));
await look();

// --- A Space's Set Profile.
step('The Space\'s menu: Set Profile ▸ Day job');
const [first] = (await pages()).filter(p => !p.url.startsWith('chrome://'));
await key(first ?? settings, 'n', CTRL | ALT, 800);
const spaceName = await waitFor(async () => (await viewTree()).find(
    v => v.cls === 'Textfield' && v.shown && v.path.includes('KoanSpaceCreationView')), 5000);
check('The Create-a-Space form opens', !!spaceName);
if (spaceName) await typeInto(spaceName, 'Office', 13);
check('The Space Office is made and active',
      !!await waitFor(async () => spaceButtons(await viewTree()).find(b => b.active)?.name === 'Office',
                      5000));
const header = (await viewTree()).find(v => v.cls === 'KoanSpaceHeaderView' && v.shown);
await viewMouse(header, 'mousePressed', 20, 20, 'right');
await viewMouse(header, 'mouseReleased', 20, 20, 'right');
const menu = await waitFor(async () => openMenus(await viewTree())[0], 5000);
// Change Name…, Change Icon…, Theme…, Set Profile.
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
await look(LOOK_MS * 2);
// (MenuItemView paints its title, so the items are counted: Default, the
// two profiles in the order they were made, New Profile….)
check('Set Profile lists Default, the two profiles and New Profile…', sub?.items.length === 4,
      String(sub?.items.length));
const dayJob = sub?.items[1];
if (dayJob) {
  await rootMouse(sub.root, ['mouseMoved'], dayJob.ax + 20, dayJob.ay + dayJob.h / 2, 'none');
  await rootMouse(sub.root, ['mousePressed', 'mouseReleased'], dayJob.ax + 20,
                  dayJob.ay + dayJob.h / 2);
}
// A page Office opens now is Day job's (#750), and so is its
// chrome://prefs-internals: Koan's Spaces are in the host's prefs, which the
// first Space's pages read.
await waitFor(async () => {
  const back = spaceButtons(await viewTree()).find(b => b.name !== 'Office');
  if (back && !back.active) {
    await viewMouse(back.view, 'mousePressed', 5, 5);
    await viewMouse(back.view, 'mouseReleased', 5, 5);
  }
  return spaceButtons(await viewTree()).find(b => b.active)?.name !== 'Office';
}, 5000);
const stored = await waitFor(async () => ((await readPref('koan.workspaces.list')) ?? [])
    .find(s => s.title === 'Office' && s.profile === 'Profile 1'), 8000);
check('The Space Office stores the profile "Profile 1"', !!stored, JSON.stringify(stored));
check('...and no container', stored && !stored.container, JSON.stringify(stored));
settings = await openProfiles();
await onPage(settings, c => c.send('Page.bringToFront'));
// (The list is fetched again when the page is shown.)
list = await waitFor(async () => {
  const r = await rows(settings);
  return r[0]?.summary?.includes('Office') && r;
}, 5000) || await rows(settings);
check('Day job\'s row says Office uses it', list[0]?.summary?.includes('Used by “Office”'),
      JSON.stringify(list));
await look(LOOK_MS * 2);

// --- A downloads folder changed in the profile's own settings (#816).
// Its Downloads section's Change… opens the folder picker, a real window: on
// the private desktop (RD) only, where the portal's picker runs; off-screen
// runs skip the step (the browser test covers the pref).
if (process.env.RD) {
  step('Day job\'s own chrome://settings: Downloads, Change…, another folder');
  const ownFolder = '/tmp/koan-e2e-816-downloads';
  fs.mkdirSync(ownFolder, { recursive: true });
  const defaultsBefore = await defaultRow();
  // Its row's Manage… > Addresses: a settings page of Day job, in Office.
  await evalIn(settings, `import('chrome://resources/js/cr.js').then(
      cr => cr.sendWithPromise('koanShowProfilePage', 'Profile 1', 'autofill'))`);
  const own = await waitFor(async () => (await pages()).find(
      p => p.url.startsWith('chrome://settings/autofill')), 8000);
  check('Day job\'s settings page opens', !!own);
  // Chromium's Downloads section, in that page.
  const CHANGE = `(function find(root) {
    const hit = root.querySelector('#changeDownloadsPath');
    if (hit) return hit;
    for (const e of root.querySelectorAll('*')) {
      const inner = e.shadowRoot && find(e.shadowRoot);
      if (inner) return inner;
    }
    return null;
  })(document)`;
  if (own) {
    await evalIn(own, `import('chrome://settings/settings.js').then(
        m => m.Router.getInstance().navigateTo(m.routes.DOWNLOADS))`);
    await waitFor(() => evalIn(own, `!!${CHANGE}`), 5000);
    await clickIn(own, CHANGE);
    execFileSync('python3', ['-I', process.env.RD, 'wait:1.5', 'key:Shift_L', 'wait:0.5',
                             'key:Control_L+l', 'wait:0.6', `type:${ownFolder}/`, 'wait:0.8',
                             'key:Return', 'wait:1.5'], { stdio: 'inherit' });
  }
  const shown = r => r[0]?.downloads === ownFolder;
  if (!shown(await rows(settings))) {
    // (The picker may need a second Return: the folder, then Select.)
    execFileSync('python3', ['-I', process.env.RD, 'key:Return', 'wait:1.5'], { stdio: 'inherit' });
  }
  list = await waitFor(async () => {
    const r = await rows(settings);
    return shown(r) && r;
  }, 5000) || await rows(settings);
  check('Profiles, open in another tab, shows Day job\'s new folder at once', shown(list),
        JSON.stringify(list));
  const defaultsNow = await defaultRow();
  check('...and Default\'s did not change', !!defaultsBefore?.downloads &&
        defaultsNow?.downloads === defaultsBefore.downloads,
        JSON.stringify([defaultsBefore, defaultsNow]));
  await look(LOOK_MS * 2);
  if (own) await browserCall('Target.closeTarget', { targetId: own.id });
  // Back to Profiles (its Space), as the restart below expects.
  await onPage(settings, c => c.send('Page.bringToFront'));
  await sleep(800);
} else {
  console.log('SKIP  Day job\'s own Downloads Change…: needs the private desktop\'s folder ' +
              'picker (RD)');
}

// --- Restart.
const args = process.env.KOAN_CHROME_ARGS.split('\n').filter(Boolean);
let relaunched = null;
process.on('exit', () => relaunched?.kill());
const up = async () => !!await fetch(`http://127.0.0.1:${CDP_PORT}/json/version`).catch(() => null);
step('Quit Koan and start it again');
{
  const v = await (await fetch(`http://127.0.0.1:${CDP_PORT}/json/version`)).json();
  const browser = await connect(v.webSocketDebuggerUrl);
  await browser.send('Browser.close');
  browser.close();
  for (let i = 0; i < 60 && await up(); i++) await sleep(500);
  await sleep(2000);
  const localState = JSON.parse(fs.readFileSync(path.join(PROFILE, 'Local State'), 'utf8'));
  const real = localState.koan?.profiles?.real ?? [];
  check('Local State lists both: Profile 1 Day job, Profile 2 Home',
        JSON.stringify(real.map(p => [p.dir, p.name])) ===
            JSON.stringify([['Profile 1', 'Day job'], ['Profile 2', 'Home']]), JSON.stringify(real));
  const cache = localState.profile?.info_cache ?? {};
  check('Chromium has the two profiles too', !!cache['Profile 1'] && !!cache['Profile 2'],
        JSON.stringify(Object.keys(cache)));
  const log = process.env.KOAN_LOG ? openSync(process.env.KOAN_LOG, 'a') : 'ignore';
  relaunched = spawn(args[0], args.slice(1), { stdio: ['ignore', log, log] });
  for (let i = 0; i < 60 && !await up(); i++) await sleep(500);
  await sleep(5000);
}
const targets = (await browserCall('Target.getTargets')).result.targetInfos;
check('A normal window, not Chromium\'s profile picker',
      !targets.some(t => t.url.startsWith('chrome://profile-picker')) &&
      !!spaceButtons(await viewTree()).length, JSON.stringify(targets.map(t => t.url)));
check('Both folders are still there', folder('Profile 1') && folder('Profile 2'));
settings = await openProfiles();
step('After the restart: Day job (purple) and Home, Office still uses Day job');
list = await waitFor(async () => {
  const r = await rows(settings);
  return r.length === 2 && r;
}, 8000) || await rows(settings);
check('Rows Day job (purple) and Home', list[0]?.name === 'Day job' &&
      list[0]?.color === 'Purple' && list[1]?.name === 'Home', JSON.stringify(list));
const after = ((await readPref('koan.workspaces.list')) ?? []).find(s => s.title === 'Office');
check('The Space Office still stores "Profile 1"', after?.profile === 'Profile 1',
      JSON.stringify(after));
await look(LOOK_MS * 2);

// --- Delete (#759): Arc's rule and dialog.
const DIALOG = `koanSettingsRoot.getElementById('profile-delete-dialog')`;
const deleteOf = id => `koanSettingsRoot.getElementById('profile-summary-${id}')` +
                       `.closest('.row').querySelector('button.destructive')`;
const dialogState = () => evalIn(settings, `(() => {
  const d = ${DIALOG};
  return d && {open: d.open, text: d.textContent,
               spaces: [...d.querySelectorAll('.dialog-space-name')].map(e => e.textContent),
               remove: !d.querySelector('#profile-delete-confirm')?.disabled};
})()`);

step('Delete Profile… on Home, which no Space uses: Arc\'s question');
await clickIn(settings, deleteOf('Profile 2'));
let dialog = await waitFor(async () => (await dialogState())?.open && await dialogState(), 3000);
check('The dialog asks, in Arc\'s words', dialog?.open &&
      dialog.text.includes('will permanently remove any cookies, history, preferences, and ' +
                           'logins that belong to this Profile') && dialog.remove,
      JSON.stringify(dialog));
await look(LOOK_MS * 2);
await clickIn(settings, `koanSettingsRoot.getElementById('profile-delete-confirm')`);
list = await waitFor(async () => {
  const r = await rows(settings).catch(() => null);
  return r?.length === 1 && r;
}, 8000) || await rows(settings).catch(() => []);
check('Only Day job is left', list?.length === 1 && list[0].name === 'Day job',
      JSON.stringify(list));
await look();

step('Delete Profile… on Day job, which Office uses: the dialog lists Office');
await clickIn(settings, deleteOf('Profile 1'));
dialog = await waitFor(async () => (await dialogState())?.open && await dialogState(), 3000);
check('The dialog lists Office, and Delete is off', dialog?.open &&
      JSON.stringify(dialog.spaces) === JSON.stringify(['Office']) && !dialog.remove,
      JSON.stringify(dialog));
await look(LOOK_MS * 2);

step('Move Office to Default');
await evalIn(settings, `${DIALOG}.querySelector('.dialog-space-target').value = 'Default'`);
await clickIn(settings, `${DIALOG}.querySelector('.dialog-space-move')`);
dialog = await waitFor(async () => {
  const d = await dialogState();
  return d?.open && d.remove && d;
}, 8000) || await dialogState();
check('Office moved: no Space left in the dialog, Delete is on',
      dialog?.open && !dialog.spaces.length && dialog.remove, JSON.stringify(dialog));
const moved = await waitFor(async () => ((await readPref('koan.workspaces.list')) ?? [])
    .find(s => s.title === 'Office' && !s.profile), 8000);
check('The Space Office stores no profile now (Default)', !!moved, JSON.stringify(moved));
settings = await openProfiles();
await look(LOOK_MS * 2);

step('Delete');
await clickIn(settings, `koanSettingsRoot.getElementById('profile-delete-confirm')`);
list = await waitFor(async () => {
  const r = await rows(settings).catch(() => null);
  return r?.length === 0 && r;
}, 8000) || await rows(settings).catch(() => null);
check('No profile is left but Default', list?.length === 0, JSON.stringify(list));
check('Profile 1\'s folder is deleted', !!await waitFor(() => !folder('Profile 1'), 15000));
await look();

check('Nothing fatal in the log', !fatalInLog(), fatalInLog());
relaunched?.kill();
finish();
