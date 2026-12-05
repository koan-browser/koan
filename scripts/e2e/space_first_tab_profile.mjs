// End-to-end test of #776: the first page opened in a Space with a profile
// right after a start is in that profile. The profile starts with the
// profiles Alpha and Beta and the Spaces Start, A (Alpha), B (Beta), A two
// (Alpha) and None, from prefs/space_first_tab_profile.json (as
// space_containers.json, with the URL bar's Ctrl+T in place of a new tab, on
// by default). Each round starts Koan again, one way after the other:
// - blank: on about:blank, the stored Spaces (no session restore). The
//   floating URL bar opens for that empty page (OpenOnStartup(); headless,
//   Ctrl+T opens it);
// - page: on a page, the stored Spaces;
// - restore: with session restore, no launch URL;
// then as the user does: a click on A's button (sent to the window's root
// view, which routes it as real input: the bar's backdrop is in the way
// unless it lets the click through), Ctrl+T, a local page typed in the URL
// bar, Enter; it sets profile=Alpha. Then Start's button, the same site's
// page, profile=Default. A's page must still read profile=Alpha: until the
// fix, a start on about:blank left the click on A's button closing the bar
// only, Start stayed shown, and "A's" page was Start's, in the default
// profile (the issue's "A now reads profile=Default").
// ROUNDS (default 2) rounds of MODES (default blank,page,restore).
// Run with scripts/e2e/run.sh space_first_tab_profile.
import { spawn } from 'node:child_process';
import { openSync, readFileSync, writeFileSync } from 'node:fs';
import { CDP_PORT, CTRL, check, connect, evalIn, finish, pages, sleep, typeInto, viewEvent,
         viewTree, waitFor } from './lib/koan.mjs';
import { clickThroughRoot, fatalInLog, key, spaceButtons, startServer } from './lib/mac.mjs';

const ROUNDS = Number(process.env.ROUNDS || 2);
const MODES = (process.env.MODES || 'blank,page,restore').split(',');

const server = await startServer({
  '/probe': `<!doctype html><title>Probe</title><script>
    window.cookie = () => document.cookie;
  </script>`,
});
const PROBE = tag => server.url(`/probe?${encodeURIComponent(tag)}`);

const args = process.env.KOAN_CHROME_ARGS.split('\n').filter(Boolean);
let koan = null;
process.on('exit', () => koan?.kill());
const up = async () => !!await fetch(`http://127.0.0.1:${CDP_PORT}/json/version`).catch(() => null);

async function quit() {
  const v = await (await fetch(`http://127.0.0.1:${CDP_PORT}/json/version`)).json();
  const browser = await connect(v.webSocketDebuggerUrl);
  await browser.send('Browser.close');
  browser.close();
  for (let i = 0; i < 60 && await up(); i++) await sleep(500);
  await sleep(2000);
}

// Chromium's startup setting, in the profile while Koan is down: 1 restores
// the last session, 5 opens the New Tab page (or the launch URLs).
function setRestore(restore) {
  const file = `${process.env.KOAN_PROFILE}/Default/Preferences`;
  const prefs = JSON.parse(readFileSync(file, 'utf8'));
  prefs.session = { ...prefs.session, restore_on_startup: restore ? 1 : 5 };
  writeFileSync(file, JSON.stringify(prefs));
}

async function start(urls) {
  const log = process.env.KOAN_LOG ? openSync(process.env.KOAN_LOG, 'a') : 'ignore';
  koan = spawn(args[0], [...args.slice(1), ...urls], { stdio: ['ignore', log, log] });
  for (let i = 0; i < 60 && !await up(); i++) await sleep(500);
}

const buttons = async () => await waitFor(async () => {
  const found = spaceButtons(await viewTree());
  return found.length > 1 ? found : null;
}, 15000) ?? [];
const active = async () => (await buttons()).find(b => b.active)?.name;
const barOpen = async () => (await viewTree()).some(v => v.cls === 'KoanUrlBarBackdrop' && v.shown);

// Clicks the Space's button as real input does; the Space shown then.
async function clickSpace(name) {
  const vs = await viewTree();
  const button = spaceButtons(vs).find(b => b.name === name);
  if (!button) return 'no button';
  await clickThroughRoot(vs, button.view, { at: { x: 6, y: 6 } });
  await waitFor(async () => await active() === name, 3000);
  return await active();
}

async function shownPage() {
  for (const page of await pages()) {
    if (await evalIn(page, 'document.visibilityState').catch(() => '') === 'visible') return page;
  }
  return (await pages())[0];
}

// Ctrl+T (unless the bar is open already), `url` typed, Enter: its page.
async function openTyped(url) {
  if (!await barOpen()) await key(await shownPage(), 't', CTRL);
  const omnibox = await waitFor(async () => (await viewTree()).find(
      v => v.cls === 'OmniboxViewViews' && v.shown), 5000);
  if (!omnibox) return null;
  // Over the launch's about:blank tab the bar shows "about:blank": typing
  // replaces it, as with the user's selection (Ctrl+A, ui::EF_CONTROL_DOWN).
  await viewEvent(omnibox, 'DOM.dispatchKeyEvent', { type: 'keyPressed', keyCode: 65,
    code: 0, flags: 4, key: 0, isChar: false });
  await typeInto(omnibox, url, 13);
  const page = await waitFor(async () => (await pages()).find(p => p.url === url), 8000);
  if (!page) {
    console.log(`  (no tab at ${url}: omnibox ${JSON.stringify((await viewTree()).find(
        v => v.cls === 'OmniboxViewViews')?.props.Text)}, pages ` +
        `${JSON.stringify((await pages()).map(p => p.url))})`);
  }
  if (page) await waitFor(() => evalIn(page, 'typeof window.cookie === "function"'), 8000);
  return page;
}
const setCookie = (page, value) =>
  evalIn(page, `document.cookie = '${value}; max-age=86400; path=/'; true`);

await quit();
const failures = [];
let runs = 0;
for (let round = 1; round <= ROUNDS; round++) {
  for (const mode of MODES) {
    const tag = `${mode}-${round}`;
    setRestore(mode === 'restore');
    await start(mode === 'blank' ? ['about:blank'] : mode === 'page' ? [PROBE(`launch-${tag}`)] : []);
    runs++;
    const names = (await buttons()).map(b => b.name).join();
    const why = [];
    if (names !== 'Start,A,B,A two,None') why.push(`Spaces ${names}`);
    let bar = await barOpen();
    // A start on about:blank opens the floating bar on Wayland and macOS;
    // headless Ozone's window isn't active, and doesn't: Ctrl+T opens it.
    if (mode === 'blank' && !bar) {
      await key(await shownPage(), 't', CTRL);
      bar = await waitFor(barOpen, 5000) ? 'after Ctrl+T' : false;
    }
    // A's button, at once.
    const shownA = await clickSpace('A');
    if (shownA !== 'A') why.push(`the click on A's button left ${shownA} shown (URL bar open: ${bar})`);
    const a = await openTyped(PROBE(`alpha-${tag}`));
    if (a) await setCookie(a, 'profile=Alpha');
    const shownStart = await clickSpace('Start');
    if (shownStart !== 'Start') why.push(`the click on Start's button left ${shownStart} shown`);
    const s = await openTyped(PROBE(`default-${tag}`));
    if (s) await setCookie(s, 'profile=Default');
    if (!a || !s) {
      why.push(`no page (A ${!!a}, Start ${!!s})`);
    } else {
      const ca = await evalIn(a, 'cookie()'), cs = await evalIn(s, 'cookie()');
      if (ca !== 'profile=Alpha' || cs !== 'profile=Default') {
        why.push(`A reads ${JSON.stringify(ca)}, Start ${JSON.stringify(cs)}`);
      }
    }
    console.log(`${tag}: URL bar open at the start: ${bar}; ${why.length ? why.join('; ') : 'ok'}`);
    if (why.length) failures.push(`${tag}: ${why.join('; ')}`);
    await quit();
  }
}
check(`${runs} starts (${MODES.join(', ')}): the first page in A is in Alpha, Start's in Default`,
      failures.length === 0 && runs === ROUNDS * MODES.length, failures.join(' | '));
// Back up for run.sh's cleanup.
await start([]);
check('Nothing fatal in the log', !fatalInLog(), fatalInLog());
server.close();
finish();
