// End-to-end test of the import from Zen, Arc and Chrome (#348), with
// fixture profiles (lib/import_fixtures.mjs, written by setup/import_sources.mjs
// before Koan starts) under the test root (import_sources.flags:
// --koan-import-test-root={profile}/import-root), never the user's own:
// - the welcome's import step lists Zen, Arc and Google Chrome, before
//   Chromium's own sources, each with its app icon (or its initial when the
//   app isn't installed);
// - a Chromium-based browser is picked for the user, and its button reads
//   "Import from <browser>"; "Choose what to bring" lists its items, all
//   ticked (#648);
// - with Google Chrome still open (its SingletonLock, and a lock held on its
//   History as SQLite's), Import says "Quit Google Chrome to continue" and
//   waits; once the lock goes the import starts by itself and ends with a
//   summary, all on the step (#648); Settings > Import opens on it after;
// - importing from Chrome brings its bookmarks, history and saved password
//   (its Safe Storage key from the test root, never the keychain), and from
//   Zen (Chromium's Firefox importer) its bookmarks and history;
// - Arc with two profiles (#481; macOS only, as Arc: skipped on Linux) is
//   listed first as "All profiles", whose
//   import makes the Work profile, puts each Space in its own, brings Arc's
//   link rules as Space routes and says on the last step to sign in again;
// - Helium with two profiles (#607, #631) is listed first as "All
//   profiles" too, whose import makes each profile a Koan profile with a
//   Space of its name, brings each profile's bookmarks on the bar in its own
//   Space (#656), every profile's passwords (one key), and says on the last
//   step to sign in again;
// - "Spaces and pinned tabs" (#363) is offered for Zen and Arc only, in the
//   welcome and in the dialog, and brings their Spaces, pinned tabs and
//   folders (kept for the next start in koan.workspaces.list and
//   koan.folders.list);
// - "Extensions and their settings" (#645) is offered for the Chromium-based
//   browsers only (its install needs the store: koan_import_browsertest.cc
//   and the hands-on test cover it).
// The C++ side is koan_import_browsertest.cc; this checks the pages.
//
//   scripts/e2e/run.sh import_sources      (scripts/mac/suite.sh on the Mac)
import { spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { CDP_PORT, IS_MAC, browserCall, check, evalIn, finish, pages, readPref, sleep, waitFor } from './lib/koan.mjs';
import { ARC_PINNED, CHROME_BOOKMARK, CHROME_DIR, HAS_ARC, HELIUM_BOOKMARK, HELIUM_LOGINS, HELIUM_SHARED, ZEN_BOOKMARK, ZEN_FOLDER_TAB, ZEN_PINNED, importRoot, statusFile }
  from './lib/import_fixtures.mjs';
import { skipped } from './lib/mac.mjs';

// The fixtures are written before Koan starts (setup/import_sources.mjs), so
// the first list Koan builds, the welcome's, has them: the welcome asks for
// its data as it loads, before this script runs.
let fixtures = null;
try {
  fixtures = JSON.parse(fs.readFileSync(statusFile(importRoot(process.env.KOAN_PROFILE ?? '')), 'utf8'));
} catch {}
check('The fixture profiles were written before Koan started (setup/import_sources.mjs)', !!fixtures,
      process.env.KOAN_PROFILE ?? 'no KOAN_PROFILE');
if (!fixtures) finish();
const { zen: zenOk, chromeHistory: chromeHistoryOk, chromeLogin: chromeLoginOk,
        heliumLogins: heliumLoginsOk } = fixtures;

// A page's text with every shadow root's (WebUI pages are custom elements).
const DEEP = `(() => {
  const deep = (root, out) => {
    for (const el of root.querySelectorAll('*')) {
      if (el.shadowRoot) deep(el.shadowRoot, out);
    }
    out.push(root.textContent ?? '');
    return out;
  };
  window.__deepText = () => deep(document, []).join(' ');
  window.__deepQuery = selector => {
    const find = root => {
      const hit = root.querySelector(selector);
      if (hit) return hit;
      for (const el of root.querySelectorAll('*')) {
        const inner = el.shadowRoot && find(el.shadowRoot);
        if (inner) return inner;
      }
      return null;
    };
    return find(document);
  };
  return true;
})()`;

async function open(url) {
  const { targetId } = (await browserCall('Target.createTarget', { url })).result;
  const page = await waitFor(async () => (await pages()).find(p => p.id === targetId), 8000);
  await sleep(1500);
  await evalIn(page, DEEP);
  return page;
}

// --- The welcome's import step.
const welcome = await waitFor(async () => (await (await fetch(`http://127.0.0.1:${CDP_PORT}/json/list`)).json())
    .find(t => t.url.startsWith('chrome://koan-welcome')), 15000);
check('A first run shows the welcome', !!welcome);
if (!welcome) finish();
const js = expression => evalIn(welcome, expression);
await sleep(1000);
const step = () => js(`document.getElementById('welcome-card')?.getAttribute('step')`);
for (let i = 0; i < 4 && await step() !== 'import'; ++i) {
  await js(`document.querySelector('#welcome-card .step-foot .button.primary')?.click()`);
  await sleep(600);
}
check('The welcome reaches its import step', await step() === 'import', await step());
const choices = await js(`[...document.querySelectorAll('input[name=import]')].map(input => {
  const label = input.closest('label');
  const img = label.querySelector('.tile img');
  return { value: input.value, title: label.querySelector('.choice-title')?.textContent,
           detail: label.querySelector('.choice-detail')?.textContent ?? null,
           icon: img ? img.src.slice(0, 22) : label.querySelector('.tile')?.textContent ?? null };
})`) ?? [];
console.log(`import step: ${JSON.stringify(choices)}`);
const titles = choices.map(c => c.title);
const indexOf = name => titles.indexOf(name);
// Arc only where it runs (the Mac): Koan never lists it on Linux (#668).
const KOAN_BROWSERS = HAS_ARC ? ['Zen', 'Arc', 'Google Chrome'] : ['Zen', 'Google Chrome'];
check(`...lists ${KOAN_BROWSERS.join(', ')}`,
      KOAN_BROWSERS.every(name => titles.includes(name)), titles.join(', '));
const upstream = ['Safari', 'Firefox', 'Bookmarks HTML File'].map(indexOf).filter(i => i >= 0);
check('...before Chromium\'s own sources',
      upstream.every(i => i > Math.max(...KOAN_BROWSERS.map(indexOf))),
      titles.join(', '));
check('...each with its app icon or initial',
      KOAN_BROWSERS.every(name => {
        const icon = choices.find(c => c.title === name)?.icon;
        return icon === 'data:image/png;base64,' || icon === name[0];
      }), JSON.stringify(choices));
if (IS_MAC && indexOf('Safari') >= 0) {
  // Safari is always installed on a Mac: its icon is the app's.
  check('...Safari with its app icon', choices[indexOf('Safari')].icon === 'data:image/png;base64,',
        choices[indexOf('Safari')].icon);
}

if (HAS_ARC) {
  check('Arc with two profiles is listed first as "All profiles", then each profile',
        choices[indexOf('Arc')]?.detail?.startsWith('All profiles') &&
        ['Work', 'Personal'].every(name => choices.some(c => c.title === 'Arc' && c.detail === name)),
        JSON.stringify(choices.filter(c => c.title === 'Arc')));
} else {
  skipped('Arc\'s checks', 'Arc runs on macOS only; Koan doesn\'t list it here');
}

check('Helium with two profiles is listed first as "All profiles", then each profile (#631)',
      choices[indexOf('Helium')]?.detail?.startsWith('All profiles') &&
      ['Helium Personal', 'Helium Work'].every(name =>
          choices.some(c => c.title === 'Helium' && c.detail === name)),
      JSON.stringify(choices.filter(c => c.title === 'Helium')));

// A Chromium-based browser is picked for the user, its button "Import from
// <browser>" (#648).
const primaryLabel = () => js(`document.querySelector('#welcome-card .step-foot .button.primary')?.textContent.trim()`);
const preselected = await js(`document.querySelector('input[name=import]:checked')?.closest('label')
    ?.querySelector('.choice-title')?.textContent`);
check('A Chromium-based browser is picked for the user',
      ['Helium', 'Arc', 'Google Chrome'].includes(preselected), String(preselected));
check('...and the button imports from it', await primaryLabel() === `Import from ${preselected}`,
      await primaryLabel());

// "Choose what to bring": the picked browser's items, all ticked; "Spaces
// and pinned tabs" for the browsers that have them.
const items = () => js(`[...document.querySelectorAll('input[name=import-item]')].map(input => ({
  label: input.closest('label').textContent.trim(), checked: input.checked }))`);
const pick = async name => {
  await js(`document.querySelector('input[name=import][value="${choices[indexOf(name)]?.value}"]')?.click()`);
  await sleep(300);
  const listed = await items() ?? [];
  return listed.length ? listed.some(item => item.label === 'Spaces and pinned tabs') : null;
};
check('..."Spaces and pinned tabs" for Zen', await pick('Zen') === true);
if (HAS_ARC) {
  check('...and for Arc', await pick('Arc') === true);
}
check('...and for Helium\'s "All profiles" (a Space per profile)', await pick('Helium') === true);
// Google Chrome last: the welcome's pick.
check('...not for Google Chrome', await pick('Google Chrome') === false);
const chromeItems = await items() ?? [];
check('...whose items are all ticked',
      ['Bookmarks', 'History', 'Saved passwords'].every(label => chromeItems.some(item => item.label === label)) &&
      chromeItems.every(item => item.checked), JSON.stringify(chromeItems));
check('...and its button reads "Import from Google Chrome"', await primaryLabel() === 'Import from Google Chrome',
      await primaryLabel());

// One click, with Google Chrome still open: its SingletonLock, and a lock on
// its History as SQLite holds one (another process's, as Chrome's would
// be). Koan waits, never touching it, and goes on by itself once it is gone.
const chromeDir = path.join(importRoot(process.env.KOAN_PROFILE ?? ''), CHROME_DIR);
const chromeHistory = path.join(chromeDir, 'Default', 'History');
let holder = null;
if (fs.existsSync(chromeHistory)) {
  fs.symlinkSync('e2e-host-1', path.join(chromeDir, 'SingletonLock'));
  holder = spawn('python3', ['-I', '-c',
      'import fcntl, sys, time\n' +
      'f = open(sys.argv[1], "rb+")\n' +
      'fcntl.lockf(f, fcntl.LOCK_EX)\n' +
      'print("locked", flush=True)\n' +
      'time.sleep(60)', chromeHistory], { stdio: ['ignore', 'pipe', 'inherit'] });
  await new Promise(resolve => holder.stdout.once('data', resolve));
}
const title = () => js(`document.getElementById('welcome-title')?.textContent`);
await js(`document.querySelector('#welcome-card .step-foot .button.primary')?.click()`);
if (holder) {
  const waiting = await waitFor(async () => await title() === 'Quit Google Chrome to continue', 8000);
  check('Import with Google Chrome open: "Quit Google Chrome to continue"', !!waiting, await title());
  check('...waiting, with its button busy', await js(
      `document.querySelector('#welcome-card .step-foot .button.primary')?.disabled`) === true);
  await sleep(2500);
  check('...still waiting while it stays open', await title() === 'Quit Google Chrome to continue', await title());
  holder.kill();
} else {
  check('Google Chrome\'s fixture has a History to hold open', false, 'no sqlite3 for the fixture: wait not tested');
}
const done = await waitFor(async () => await title() === 'Everything from Google Chrome is here', 20000);
check('...once it has quit, the import runs by itself and sums up', !!done, await title());
const progress = await js(`[...document.querySelectorAll('.import-progress li')].map(li =>
    li.textContent.trim() + ':' + li.dataset.state)`) ?? [];
check('...every item done', progress.length > 0 && progress.every(item => item.endsWith(':done')),
      JSON.stringify(progress));
if (holder) {
  fs.rmSync(path.join(chromeDir, 'SingletonLock'), { force: true });
}
check('...and Koan remembers the source (koan.import.source, #655)',
      (await readPref('koan.import.source'))?.name === 'Google Chrome',
      JSON.stringify(await readPref('koan.import.source')));

// Then finish the setup: no import dialog opens (the import is done).
const next = () => js(`document.querySelector('#welcome-card .step-foot .button.primary')?.click()`);
for (let i = 0; i < 5 && await step() !== 'done'; ++i) {
  // (The default browser offer: Not now.)
  if (await step() === 'default-browser') {
    await js(`[...document.querySelectorAll('#welcome-card .step-foot .button')]
        .find(b => b.textContent.trim() === 'Not now')?.click()`);
  } else {
    await next();
  }
  await sleep(700);
}
check('...then the last step', await step() === 'done', await step());
// "Start browsing" closes the page: nothing is asked of it after this.
await next();
await sleep(2000);
check('"Start browsing" opens no import dialog',
      !(await pages()).some(p => p.url.startsWith('chrome://settings/importData')));
const dialog = await open('chrome://settings/importData');
const selected = await waitFor(() => evalIn(dialog,
    `window.__deepQuery('#browserSelect')?.selectedOptions?.[0]?.textContent?.trim()`), 6000);
check('...on Google Chrome, the welcome\'s pick', selected === 'Google Chrome', selected);
// The dialog's "Spaces and pinned tabs" (hook in import_data_dialog.html.ts):
// hidden for Chrome, shown when Arc is picked.
const spacesBox = () => evalIn(dialog, `(() => {
  const box = window.__deepQuery('#koanImportDialogSpaces');
  return box ? { hidden: box.hidden, label: box.label } : null;
})()`);
const chromeBox = await spacesBox();
check('...its "Spaces and pinned tabs" is hidden for Chrome',
      chromeBox?.hidden === true && chromeBox?.label === 'Spaces and pinned tabs', JSON.stringify(chromeBox));
// Its "Extensions and their settings" (#645): shown for Chrome.
const extensionsBox = await evalIn(dialog, `(() => {
  const box = window.__deepQuery('#koanImportDialogExtensions');
  return box ? { hidden: box.hidden, label: box.label } : null;
})()`);
check('...its "Extensions and their settings" is shown for Chrome',
      extensionsBox?.hidden === false && extensionsBox?.label === 'Extensions and their settings',
      JSON.stringify(extensionsBox));

// --- Importing, as the dialog's Import button (ImportDataHandler).
const profiles = await evalIn(dialog, `import('chrome://resources/js/cr.js')
    .then(cr => cr.sendWithPromise('initializeImportDialog'))`) ?? [];
async function importFrom(name, { history, bookmarks, passwords, spaces = false, settings = false }) {
  const index = profiles.find(p => p.name === name)?.index;
  if (index === undefined) return 'not listed';
  await evalIn(dialog, `import('chrome://resources/js/cr.js').then(cr => {
    window.__importStatus = 'pending';
    cr.addWebUiListener('import-data-status-changed', status => {
      if (status !== 'inProgress') window.__importStatus = status;
    });
    chrome.send('importData', [${index}, {
      import_dialog_history: ${history}, import_dialog_bookmarks: ${bookmarks},
      import_dialog_saved_passwords: ${passwords}, import_dialog_search_engine: false,
      import_dialog_autofill_form_data: false, 'koan.import_dialog.spaces': ${spaces},
      'koan.import_dialog.settings': ${settings}}]);
    return true;
  })`);
  return waitFor(async () => {
    const status = await evalIn(dialog, 'window.__importStatus');
    return status !== 'pending' && status;
  }, 30000);
}
const pickInDialog = name => evalIn(dialog, `(() => {
  const select = window.__deepQuery('#browserSelect');
  // A browser's first entry (Arc's: "Arc - All profiles (...)").
  const option = [...select.options].find(o => o.textContent.trim() === ${JSON.stringify(name)} ||
                                             o.textContent.trim().startsWith(${JSON.stringify(name + ' ')}));
  if (!option) return false;
  select.selectedIndex = option.index;
  select.dispatchEvent(new Event('change'));
  return true;
})()`);
// The browser shown with its Spaces: Arc on the Mac, Helium's "All
// profiles" elsewhere.
const SPACES_BROWSER = HAS_ARC ? 'Arc' : 'Helium';
if (await pickInDialog(SPACES_BROWSER)) {
  await sleep(500);
  check(`...and shown for ${SPACES_BROWSER}`, (await spacesBox())?.hidden === false,
        JSON.stringify(await spacesBox()));
} else {
  check(`...and shown for ${SPACES_BROWSER}`, false, `${SPACES_BROWSER} not in the dialog`);
}
check(`The dialog offers Spaces for Zen and ${SPACES_BROWSER}, not for Chrome`,
      profiles.find(p => p.name === 'Zen')?.koanSpaces === true &&
      profiles.find(p => p.name === SPACES_BROWSER)?.koanSpaces === true &&
      !profiles.find(p => p.name === 'Google Chrome')?.koanSpaces,
      JSON.stringify(profiles.map(p => [p.name, p.koanSpaces])));
check(`The dialog offers cookies and site data for Chrome and ${SPACES_BROWSER}, not for Zen (#644)`,
      profiles.find(p => p.name === 'Google Chrome')?.koanCookies === true &&
      profiles.find(p => p.name === SPACES_BROWSER)?.koanCookies === true &&
      !profiles.find(p => p.name === 'Zen')?.koanCookies,
      JSON.stringify(profiles.map(p => [p.name, p.koanCookies])));
check('The dialog offers extensions for Chrome and Helium, not for Zen',
      profiles.find(p => p.name === 'Google Chrome')?.koanExtensions === true &&
      profiles.find(p => p.name === 'Helium')?.koanExtensions === true &&
      !profiles.find(p => p.name === 'Zen')?.koanExtensions,
      JSON.stringify(profiles.map(p => [p.name, p.koanExtensions])));
const chromeEntry = profiles.find(p => p.name === 'Google Chrome');
check('The dialog offers Chrome\'s history, bookmarks and passwords',
      chromeEntry?.history && chromeEntry?.favorites && chromeEntry?.passwords, JSON.stringify(chromeEntry));
check('Importing from Chrome succeeds',
      await importFrom('Google Chrome', { history: true, bookmarks: true, passwords: true }) === 'succeeded');
// Settings and site permissions (#647): the Chromium-based browsers' only.
check('The dialog offers settings for Chrome, not for Zen',
      chromeEntry?.koanSettings === true && !profiles.find(p => p.name === 'Zen')?.koanSettings,
      JSON.stringify(profiles.map(p => [p.name, p.koanSettings])));
check('Importing Chrome\'s settings alone succeeds',
      await importFrom('Google Chrome', { history: false, bookmarks: false, passwords: false,
                                          settings: true }) === 'succeeded');
if (zenOk) {
  const zenEntry = profiles.find(p => p.name === 'Zen');
  // Its passwords only where Chromium's Firefox importer can load NSS: not
  // on macOS, on Linux yes.
  check(`Zen offers history and bookmarks, ${IS_MAC ? 'no passwords (macOS)' : 'and passwords (Linux)'}`,
        zenEntry?.history && zenEntry?.favorites && !zenEntry?.passwords === IS_MAC,
        JSON.stringify(zenEntry));
  check('Importing from Zen (with its Spaces) succeeds',
        await importFrom('Zen', { history: true, bookmarks: true, passwords: false, spaces: true }) === 'succeeded');
} else {
  skipped('the Zen import', 'no node:sqlite or python3 to write its places.sqlite');
}

const heliumAll = profiles.find(p => p.name === 'Helium');
check('Helium\'s first entry in the dialog is "All profiles", with Spaces, search engines and form entries',
      heliumAll?.profileName?.startsWith('All profiles') && heliumAll?.koanSpaces === true &&
      heliumAll?.search && heliumAll?.autofillFormData,
      JSON.stringify(profiles.filter(p => p.name === 'Helium')));
check('Importing every Helium profile (Spaces, bookmarks, passwords) succeeds',
      await importFrom('Helium', { history: false, bookmarks: true, passwords: true, spaces: true }) === 'succeeded');
if (await pickInDialog('Helium')) {
  await sleep(300);
  const heliumNote = await evalIn(dialog, `window.__deepQuery('#koanSpaceProfilesNote')?.hidden ?? true`);
  check('...and its last step says its profiles stay separate', heliumNote === false, String(heliumNote));
  const cookiesNote = await evalIn(dialog, `window.__deepQuery('#koanCookiesNote')?.hidden ?? true`);
  check('...and where its cookies and site data went (#644)', cookiesNote === false, String(cookiesNote));
}
if (HAS_ARC) {
  // Arc the dialog's pick again, for its last step's note below.
  await pickInDialog('Arc');
  await sleep(300);

  check('Arc\'s first entry in the dialog is "All profiles"',
        profiles.find(p => p.name === 'Arc')?.profileName?.startsWith('All profiles'),
        JSON.stringify(profiles.filter(p => p.name === 'Arc')));
  check('Importing every Arc profile\'s Spaces and pinned tabs alone succeeds',
        await importFrom('Arc', { history: false, bookmarks: false, passwords: false, spaces: true }) === 'succeeded');
  // The last step says the Spaces keep their profiles (hook in
  // import_data_dialog.html.ts), Arc being the dialog's pick.
  const note = await evalIn(dialog, `(() => {
    const note = window.__deepQuery('#koanSpaceProfilesNote');
    return note ? { hidden: note.hidden, text: note.textContent.trim() } : null;
  })()`);
  check('...and its last step says its Spaces keep their profiles',
        note?.hidden === false && note.text.includes('separate profiles'), JSON.stringify(note));
}

// --- What landed.
// The Spaces, kept for a start that restores no session (their tabs never
// loaded). (Zen's first took the window's untouched Space; Arc's came after.)
const storedSpaces = async () => (await readPref('koan.workspaces.list')) ?? [];
// A stored title is "<emoji> <name>" for a Space with an icon.
const spaceIs = (title, name) => title === name || title?.endsWith(` ${name}`);
const ARC_SPACES = HAS_ARC ? ['Home', 'Projects', 'Clients'] : [];
const spacesLanded = await waitFor(async () => {
  const list = await storedSpaces();
  const titles = list.map(space => space.title);
  return [...ARC_SPACES, 'Helium Personal', 'Helium Work'].every(
             t => titles.some(title => spaceIs(title, t))) &&
         (!zenOk || titles.includes('Zen Work')) && list;
}, 15000);
const spaceTitles = (spacesLanded || []).map(space => space.title);
check(`${HAS_ARC ? 'Arc\'s, ' : ''}Helium's and Zen's Spaces are Koan Spaces`, !!spacesLanded,
      JSON.stringify(spaceTitles));
const spaceNamed = name => (spacesLanded || []).find(space => spaceIs(space.title, name));
const pinnedOf = name => spaceNamed(name)?.pinned?.map(tab => tab.url) ?? [];
check('...with their pinned tabs (unloaded)',
      (!HAS_ARC || pinnedOf('Projects').includes(ARC_PINNED)) &&
      (!zenOk || pinnedOf('Zen Work').includes(ZEN_PINNED)), JSON.stringify(spacesLanded));
if (zenOk) {
  const folders = (await readPref('koan.folders.list')) ?? [];
  check('...and Zen\'s folder with its tab',
        folders.some(folder => folder.name === 'Zen folder' && folder.tabs?.some(tab => tab.url === ZEN_FOLDER_TAB)),
        JSON.stringify(folders));
}
const userContainers = (await readPref('koan.containers.user')) ?? [];
const containerOf = name => spaceNamed(name)?.container ?? '';
if (HAS_ARC) {
  // Arc's profiles (#481): Work made (Personal is the Default), each Space
  // in its own; Arc's link rules as routes to the imported Spaces.
  const work = userContainers.find(c => c.name === 'Work');
  check('Arc\'s Work profile is a Koan profile (Personal is the Default)',
        !!work && !userContainers.some(c => c.name === 'Personal'), JSON.stringify(userContainers));
  check('...and its Spaces are in it, the Personal one in the Default',
        !!work && containerOf('Projects').includes(work.id) && containerOf('Clients').includes(work.id) &&
        !containerOf('Home'), JSON.stringify((spacesLanded || []).map(s => [s.title, s.container])));
}
// Helium's profiles (#607): each a Koan profile with a Space of its name.
check('Helium\'s profiles are Koan profiles, each with its Space',
      ['Helium Personal', 'Helium Work'].every(name => {
        const container = userContainers.find(c => c.name === name);
        return !!container && containerOf(name).includes(container.id);
      }), JSON.stringify([userContainers, (spacesLanded || []).map(s => [s.title, s.container])]));
if (HAS_ARC) {
  const routes = (await readPref('koan.space_routing.routes')) ?? [];
  check('Arc\'s link rules are Space routes (those Koan can take)',
        routes.some(r => r.reference === 'git.example' && r.space === 'Projects') &&
        routes.some(r => r.reference === 'mail.example/inbox' && r.space === 'Home') &&
        !routes.some(r => ['meet.example', 'docs.example', 'chat.example'].includes(r.reference)),
        JSON.stringify(routes));
  check('...and its default for links from other apps',
        await readPref('koan.space_routing.external_default') === 'Home');
}

const bookmarksPage = await open('chrome://bookmarks/');
const bookmarked = url => evalIn(bookmarksPage,
    `new Promise(r => chrome.bookmarks.search({url: ${JSON.stringify(url)}}, r)).then(found => found.length > 0)`);
check('Chrome\'s bookmark is in the bookmarks', await waitFor(() => bookmarked(CHROME_BOOKMARK), 5000));
// Helium's (#656): each profile's on the bar as it had them, in its own
// Spaces (bookmarks per Space; not visible to this API), the one in both
// profiles once for each, no folder per profile.
const heliumMarks = await evalIn(bookmarksPage, `new Promise(r => chrome.bookmarks.getTree(r)).then(tree => {
  const out = [];
  const walk = (node, path) => {
    if (node.url) out.push({ url: node.url, path: path.join('/') });
    for (const child of node.children ?? []) walk(child, node.title ? [...path, node.title] : path);
  };
  walk(tree[0], []);
  return out.filter(b => b.url.includes('helium-'));
})`) ?? [];
const onBar = url => heliumMarks.filter(b => b.url === url && b.path.split('/').length === 1).length;
check('Helium\'s bookmarks are on the bar, each profile\'s once, no folder per profile',
      onBar(HELIUM_BOOKMARK) === 1 && onBar(HELIUM_SHARED) === 2 && heliumMarks.length === 3 &&
      !heliumMarks.some(b => /Helium (Personal|Work)/.test(b.path)), JSON.stringify(heliumMarks));
if (zenOk) {
  check('Zen\'s bookmark is in the bookmarks', await waitFor(() => bookmarked(ZEN_BOOKMARK), 5000));
}
const inPage = async (url, text) => {
  const page = await open(url);
  return waitFor(async () => {
    await evalIn(page, DEEP);
    return evalIn(page, `window.__deepText().includes(${JSON.stringify(text)})`);
  }, 8000);
};
if (chromeHistoryOk) {
  check('Chrome\'s history is in the history', await inPage('chrome://history/', 'chrome-history.example'));
}
if (zenOk) {
  check('Zen\'s history is in the history', await inPage('chrome://history/', 'zen-history.example'));
}
if (chromeLoginOk) {
  check('Chrome\'s saved password is in Passwords',
        await inPage('chrome://password-manager/passwords', 'chrome-login.example'));
}
if (heliumLoginsOk) {
  for (const login of HELIUM_LOGINS) {
    check(`Helium's saved password for ${new URL(login).host} is in Passwords (one key, both profiles)`,
          await inPage('chrome://password-manager/passwords', new URL(login).host));
  }
}
if (!chromeHistoryOk || !chromeLoginOk) {
  skipped('Chrome\'s history and password', 'no node:sqlite or python3 to write its files');
}
finish();
