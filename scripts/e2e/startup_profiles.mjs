// A start with two profiles (#864): Koan reopens the windows of every profile
// that was open at quit, each with its tabs, and shows Chromium's profile
// picker only when the user ticked its "Show on startup"; the picker is then
// wholly on screen and carries Koan's logo and name.
//
// Before: with two profiles the start showed only the picker ("Show on
// startup" is on by default upstream), with Chromium's logo, and on a Mac it
// was placed wholly off the only screen (x = -1302 on a 1470 pt screen).
//
// Steps, each checked:
//   1. The first profile's window is up (run.sh started it); a second
//      profile ("Profile 1") opens in a window of its own, each on a page of
//      its own.
//   2. Quit (Browser.close, as the app menu's Exit). Local State lists both
//      profiles as open at quit, and "Show on startup" is not set (Koan's
//      default: off).
//   3. Start again (no URLs): no profile picker; both profiles' windows are
//      back, with their pages.
//   4. Quit, tick "Show on startup" in Local State (what the picker's
//      checkbox writes), start again: the picker opens, its checkbox is
//      ticked, its window is wholly inside the screen's work area, its logo
//      is Koan's (branding/logo.svg) and it says Koan, not Chromium.
//
// The off-screen placement itself (a display AppKit still lists, or none
// left where the picker was centred) cannot be staged here: on the Mac, test
// it by hand (the PR's test plan). Run: scripts/e2e/run.sh startup_profiles.
// The starts reuse KOAN_CHROME_ARGS (the profile, without the URLs).
import { spawn } from 'node:child_process';
import { openSync, readFileSync, writeFileSync } from 'node:fs';
import { createServer } from 'node:net';
import { join } from 'node:path';

import { CDP_PORT, UI_PORT, check, connect, finish, sleep } from './lib/koan.mjs';

const args = process.env.KOAN_CHROME_ARGS.split('\n').filter(Boolean);
const LOCAL_STATE = join(process.env.KOAN_PROFILE, 'Local State');
const CDP = `http://127.0.0.1:${CDP_PORT}`;
const PAGE_DEFAULT = 'data:text/html,<title>Koan 864 first</title>first';
const PAGE_SECOND = 'data:text/html,<title>Koan 864 second</title>second';

const started = [];
const ownedPids = new Set();
if (process.env.KOAN_PID) {
  const initialPid = Number(process.env.KOAN_PID);
  if (Number.isInteger(initialPid) && initialPid > 0) ownedPids.add(initialPid);
}

// Never leave a Koan this script started running (it would hold the test ports).
process.on('exit', () => {
  for (const p of started) {
    if (p.exitCode === null && p.signalCode === null) p.kill('SIGKILL');
  }
});

// Verifies that `port` is unbound on 127.0.0.1 before starting a new Koan.
function assertPortFree(port, label) {
  if (!port) return Promise.resolve();
  return new Promise((resolve, reject) => {
    const s = createServer();
    s.once('error', e => reject(new Error(`${label} (${port}) is already in use: ${e.message}`)));
    s.listen(Number(port), '127.0.0.1', () => s.close(resolve));
  });
}

async function assertPortsFree() {
  await assertPortFree(CDP_PORT, 'CDP_PORT');
  await assertPortFree(UI_PORT, 'UI_PORT');
}

function pidAlive(pid) {
  try {
    process.kill(pid, 0);
    return true;
  } catch {
    return false;
  }
}

// Connects to the browser on CDP_PORT and verifies via SystemInfo.getProcessInfo
// that its browser PID belongs to this test (KOAN_PID from run.sh/suite.sh or a
// child spawned by launch()). Refuses to talk to a foreign browser.
async function connectOwnedBrowser() {
  const r = await fetch(`${CDP}/json/version`, { signal: AbortSignal.timeout(3000) }).catch(() => null);
  if (!r?.ok) return null;
  const v = await r.json().catch(() => null);
  if (!v?.webSocketDebuggerUrl) return null;
  const browser = await connect(v.webSocketDebuggerUrl).catch(() => null);
  if (!browser) return null;
  const info = await browser.send('SystemInfo.getProcessInfo');
  const pid = info.result?.processInfo?.find(p => p.type === 'browser')?.id;
  if (!ownedPids.has(pid)) {
    browser.close();
    throw new Error(
        `refusing to control foreign browser on CDP port ${CDP_PORT} ` +
        `(browser pid ${pid}, owned pids: [${[...ownedPids].join(', ')}])`);
  }
  return { browser, pid };
}

const up = async () => {
  const owned = await connectOwnedBrowser();
  if (!owned) return false;
  owned.browser.close();
  return true;
};
const targets = async () =>
  (await fetch(`${CDP}/json/list`, { signal: AbortSignal.timeout(5000) })).json();
const shells = async () => (await targets()).filter(t => t.url.startsWith('chrome://webui-browser'));
const picker = async () => (await targets()).find(t => t.url.startsWith('chrome://profile-picker'));
const pageTitles = async () =>
  (await targets()).filter(t => t.type === 'page').map(t => t.title);
const localState = () => JSON.parse(readFileSync(LOCAL_STATE, 'utf8'));

async function waitFor(fn, timeout = 15000) {
  const end = Date.now() + timeout;
  let value;
  while (Date.now() < end) {
    if ((value = await fn().catch(() => null))) return value;
    await sleep(300);
  }
  return value;
}

// Runs Koan's command line plus `extra`: a second process hands its
// arguments to the running Koan and exits; with none running it is Koan.
function launch(extra = []) {
  const log = process.env.KOAN_LOG ? openSync(process.env.KOAN_LOG, 'a') : 'ignore';
  const p = spawn(args[0], [...args.slice(1), ...extra], { stdio: ['ignore', log, log] });
  started.push(p);
  if (p.pid) ownedPids.add(p.pid);
  return p;
}

async function quit() {
  const owned = await connectOwnedBrowser();
  if (!owned) {
    throw new Error(`no owned Koan answering on CDP port ${CDP_PORT} to close`);
  }
  await owned.browser.send('Browser.close');
  owned.browser.close();
  for (let i = 0; i < 60 && pidAlive(owned.pid); i++) await sleep(500);
  await sleep(2000);
}

async function startFresh() {
  await assertPortsFree();
  launch();
  if (!await waitFor(up, 30000)) {
    throw new Error(`owned Koan did not come up on CDP port ${CDP_PORT}`);
  }
}

async function start() {
  await startFresh();
  // The profiles load and their sessions restore.
  await sleep(6000);
}

// A resource the page loaded, as text.
async function resourceText(target, url) {
  const c = await connect(target.webSocketDebuggerUrl);
  try {
    await c.send('Page.enable');
    const frameId = (await c.send('Page.getResourceTree')).result?.frameTree?.frame?.id;
    const r = (await c.send('Page.getResourceContent', { frameId, url })).result;
    if (!r) return null;
    return r.base64Encoded ? Buffer.from(r.content, 'base64').toString() : r.content;
  } finally {
    c.close();
  }
}

async function evalIn(target, expression) {
  const c = await connect(target.webSocketDebuggerUrl);
  try {
    const r = await c.send('Runtime.evaluate',
        { expression, returnByValue: true, awaitPromise: true });
    return r.result?.result?.value;
  } finally {
    c.close();
  }
}

// 1. Two profiles, a window each.
await waitFor(async () => (await shells()).length >= 1);
const first = (await targets()).find(t => t.type === 'page');
if (first) {
  const c = await connect(first.webSocketDebuggerUrl);
  await c.send('Page.navigate', { url: PAGE_DEFAULT });
  c.close();
}
launch(['--profile-directory=Profile 1', PAGE_SECOND]);
const two = await waitFor(async () => (await shells()).length >= 2 &&
    (await pageTitles()).includes('Koan 864 second'));
check('1. a second profile opens in a window of its own', !!two,
      `shells: ${(await shells()).length}, pages: ${JSON.stringify(await pageTitles())}`);
await waitFor(async () => (await pageTitles()).includes('Koan 864 first'), 5000);

// 2. Quit with both open.
await quit();
const atQuit = localState().profile ?? {};
check('2. Local State lists both profiles as open at quit',
      ['Default', 'Profile 1'].every(p => (atQuit.last_active_profiles ?? []).includes(p)),
      JSON.stringify(atQuit.last_active_profiles));
check('2. "Show on startup" is left at Koan\'s default (not set)',
      atQuit.show_picker_on_startup === undefined, String(atQuit.show_picker_on_startup));

// 3. Start: both windows, no picker.
await start();
const back = await waitFor(async () => (await shells()).length >= 2);
check('3. the start opens no profile picker', !await picker(),
      (await picker())?.url ?? '');
check('3. both profiles\' windows are back', !!back, `shells: ${(await shells()).length}`);
const titles = await pageTitles();
check('3. each with its page', titles.includes('Koan 864 first') && titles.includes('Koan 864 second'),
      JSON.stringify(titles));

// 4. "Show on startup" ticked: the picker, on screen, Koan's.
await quit();
const state = localState();
state.profile = { ...state.profile, show_picker_on_startup: true };
writeFileSync(LOCAL_STATE, JSON.stringify(state));
await startFresh();
const shown = await waitFor(picker, 20000);
check('4. with "Show on startup" ticked the picker opens', !!shown,
      JSON.stringify((await targets()).map(t => t.url)));
if (shown) {
  // The page fills the window, so its screen position is the window's.
  const info = await waitFor(() => evalIn(shown, `(() => {
    const app = document.querySelector('profile-picker-app');
    const root = app?.shadowRoot?.querySelector('profile-picker-main-view')?.shadowRoot;
    if (!root?.querySelector('#pickerLogo')) return null;
    return {
      x: screenX, y: screenY, w: outerWidth, h: outerHeight,
      ax: screen.availLeft, ay: screen.availTop, aw: screen.availWidth, ah: screen.availHeight,
      checked: root.querySelector('cr-checkbox')?.checked ?? null,
      text: root.textContent + ' ' + document.title,
    };
  })()`));
  // The logo as the page loaded it (its CSP blocks a fetch() from the page).
  const logo = await resourceText(shown, 'chrome://profile-picker/picker_logo.svg');
  check('4. its window is wholly on the screen', !!info &&
        info.x >= info.ax && info.y >= info.ay &&
        info.x + info.w <= info.ax + info.aw && info.y + info.h <= info.ay + info.ah,
        JSON.stringify(info && { x: info.x, y: info.y, w: info.w, h: info.h,
                                 screen: [info.ax, info.ay, info.aw, info.ah] }));
  check('4. its "Show on startup" is ticked', info?.checked === true, String(info?.checked));
  check('4. its logo is Koan\'s (branding/logo.svg)', /Koan/.test(logo ?? ''),
        (logo ?? 'not loaded').slice(0, 80));
  check('4. it says Koan, not Chromium',
        !!info && /Koan/.test(info.text) && !/Chromium/.test(info.text),
        (info?.text ?? '').replace(/\s+/g, ' ').slice(0, 160));
}
finish();
