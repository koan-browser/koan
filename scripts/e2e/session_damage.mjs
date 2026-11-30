// End-to-end test of a damaged session file (#676): Koan restores what it
// can read instead of starting empty, never crashes on a bad file, and
// brings back the Space that was shown at a kill -9.
// - 25 tabs in two Spaces ("Space" and "Work", Work shown) with a folder,
//   then a quit; each case below starts from a copy of that profile's
//   session files and Preferences;
// - undamaged: all 25 come back;
// - every session file cut in half (the Mac crash test's case): tabs come
//   back, more than Chromium's own pick restored (the older file's first
//   half, or nothing), all of them pages of this test;
// - the newest file overwritten with random bytes: the tabs of the older
//   file come back, the same as with the newest file gone;
// - every file garbled (every 97th byte) or random: Koan starts, twice (no
//   crash loop), with a window;
// - Work's tabs, then a switch to Space and a kill -9: Space is shown again.
// Run by scripts/e2e/run.sh session_damage. The starts reuse
// KOAN_CHROME_ARGS (the profile, without the URLs).
import { spawn } from 'node:child_process';
import { cpSync, openSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { CDP_PORT, browserCall, check, connect, finish, onPage, pages, sleep, viewTree,
         waitFor } from './lib/koan.mjs';
import { createSpace, fatalInLog, spaceButtons, startServer } from './lib/mac.mjs';
import { moveToFolder, pressKey, rows, switcher } from './lib/folders.mjs';

const args = process.env.KOAN_CHROME_ARGS.split('\n').filter(Boolean);
const profile = process.env.KOAN_PROFILE;
const sessions = join(profile, 'Default', 'Sessions');
const prefsFile = join(profile, 'Default', 'Preferences');
let relaunched = null;
// Never leave a started Koan running (it would hold the test ports).
process.on('exit', () => relaunched?.kill('SIGKILL'));

const up = async () => !!await fetch(`http://127.0.0.1:${CDP_PORT}/json/version`).catch(() => null);
const alive = async () => !!(await browserCall('Browser.getVersion').catch(() => null))?.result?.product;

async function quit() {
  const v = await (await fetch(`http://127.0.0.1:${CDP_PORT}/json/version`)).json();
  const browser = await connect(v.webSocketDebuggerUrl);
  await browser.send('Browser.close');
  browser.close();
  for (let i = 0; i < 60 && await up(); i++) await sleep(500);
  await sleep(2000);
}

async function start() {
  relaunched?.kill('SIGKILL');
  // Its log goes after the first Koan's, for fatalInLog().
  const log = process.env.KOAN_LOG ? openSync(process.env.KOAN_LOG, 'a') : 'ignore';
  relaunched = spawn(args[0], args.slice(1), { stdio: ['ignore', log, log] });
  for (let i = 0; i < 60 && !await up(); i++) await sleep(500);
  // The restore and its updates.
  await sleep(6000);
}

// The browser process, by its profile (run.sh started the first Koan).
function browserPid() {
  if (relaunched) return relaunched.pid;
  const flag = `--user-data-dir=${profile}`;
  for (const pid of readdirSync('/proc').filter(p => /^\d+$/.test(p))) {
    try {
      const cmd = readFileSync(`/proc/${pid}/cmdline`, 'utf8').split('\0');
      if (cmd.includes(flag) && !cmd.some(a => a.startsWith('--type='))) return Number(pid);
    } catch {}
  }
  return 0;
}

const server = await startServer();
const ours = async () => (await pages()).filter(p => p.url.startsWith(server.url('/')));

// The bottom bar's Spaces, once the window shows some.
async function spaces() {
  const b = await waitFor(async () => {
    const found = spaceButtons(await viewTree());
    return found.length ? found : null;
  }, 10000) ?? [];
  return { names: b.map(x => x.name).join(), active: b.find(x => x.active)?.name };
}

// The session files, newest first (their names hold their timestamps).
const files = dir => readdirSync(dir).filter(f => f.startsWith('Session_')).sort().reverse();

// ---- 25 tabs in two Spaces, with a folder in Work.
const first = (await pages()).filter(p => p.type === 'page');
for (const [i, p] of first.entries()) {
  await onPage(p, c => c.send('Page.navigate', { url: server.url(`/p?t=S${i + 1}`) }));
}
for (let i = first.length + 1; i <= 13; i++) {
  await browserCall('Target.createTarget', { url: server.url(`/p?t=S${i}`), background: true });
}
await sleep(1500);
check('Create a Space', await createSpace((await ours())[0], 'Work'));
for (let i = 1; i <= 12; i++) {
  await browserCall('Target.createTarget', { url: server.url(`/p?t=W${i}`), background: true });
}
await sleep(2000);
await moveToFolder(ts => ts[0], 'kKoanTabNewFolderItem');
await sleep(800);
await pressKey(/^KoanFolderNameField$/, 13);
await sleep(1500);
check('A folder in Work', (await rows()).length === 1,
      JSON.stringify((await rows()).map(r => [r.name, r.count])));
check('25 tabs in two Spaces', (await ours()).length === 25 &&
      (await spaces()).names === 'Space,Work', `${(await ours()).length}`);
// Session writes are batched (every few seconds).
await sleep(4000);
await quit();

const backup = `${profile}.backup`;
cpSync(sessions, join(backup, 'Sessions'), { recursive: true });
cpSync(prefsFile, join(backup, 'Preferences'));
const sessionFiles = files(sessions);
check('Two session files, an older and a newer one', sessionFiles.length === 2,
      readdirSync(sessions).join());

// Puts back the quit profile's session files and Preferences, then lets
// `damage` change each session file (newest first: `i` 0 is the newest).
function reset(damage = () => {}) {
  rmSync(sessions, { recursive: true, force: true });
  cpSync(join(backup, 'Sessions'), sessions, { recursive: true });
  cpSync(join(backup, 'Preferences'), prefsFile);
  for (const [i, f] of files(sessions).entries()) {
    const path = join(sessions, f);
    const bytes = damage(readFileSync(path), i);
    if (bytes === null) rmSync(path);
    else if (bytes) writeFileSync(path, bytes);
  }
}
const half = b => b.subarray(0, Math.floor(b.length / 2));
// Every 97th byte, from the first command on (the 8-byte header stays).
const garble = b => {
  const c = Buffer.from(b);
  for (let i = 97; i < c.length; i += 97) c[i] ^= 0x5a;
  return c;
};
// A fixed noise, so a failure repeats.
const random = b => {
  const c = Buffer.alloc(b.length);
  let s = 676;
  for (let i = 0; i < c.length; i++) {
    s = (Math.imul(s, 1664525) + 1013904223) >>> 0;
    c[i] = s >>> 24;
  }
  return c;
};

// Starts on the damaged profile: the tabs back, and that Koan is up with a
// window.
async function startWith(what, damage) {
  reset(damage);
  await start();
  const tabs = (await ours()).length;
  const targets = (await pages()).length;
  const s = await spaces();
  console.log(`  (${what}: ${tabs} of the 25 tabs, ${targets} page(s), Spaces ${s.names}` +
              `${s.active ? `, ${s.active} shown` : ''})`);
  check(`${what}: Koan starts with a window`, await alive() && targets > 0, `${targets} page(s)`);
  return tabs;
}

// ---- Undamaged.
check('Undamaged: all 25 tabs come back', await startWith('Undamaged') === 25);
await quit();

// ---- Every session file cut in half.
const halves = await startWith('Every session file cut in half', half);
check('Cut in half: the tabs before the cut come back (at least a third)', halves >= 9,
      `${halves}`);
await quit();

// ---- The newest file unreadable: the older one's tabs.
const olderOnly = await startWith('Only the older session file', (b, i) => (i === 0 ? null : undefined));
await quit();
const olderBack = await startWith('Newest session file random', (b, i) => (i === 0 ? random(b) : undefined));
check('Newest file random: the older file\'s tabs come back', olderBack > 0 && olderBack === olderOnly,
      `${olderBack} (the older file alone: ${olderOnly})`);
await quit();

// ---- Garbled and random files: no crash, no crash loop.
await startWith('Every session file garbled', garble);
await quit();
await startWith('Every session file random', random);
await quit();
await start();
check('Random files: the next start too', await alive() && (await pages()).length > 0);
await quit();

// ---- A kill -9: the Space shown at the kill is shown again.
reset();
await start();
check('Undamaged again: all 25 tabs', (await ours()).length === 25, `${(await ours()).length}`);
check('Show the Space "Space"', await switcher('Space') &&
      (await spaces()).active === 'Space', JSON.stringify(await spaces()));
// Session writes are batched (every few seconds).
await sleep(4000);
const pid = browserPid();
check('Kill Koan with SIGKILL', pid > 0 && process.kill(pid, 'SIGKILL'), `${pid}`);
for (let i = 0; i < 40 && await up(); i++) await sleep(250);
await sleep(1500);
relaunched = null;
await start();
const after = await spaces();
check('After the kill -9: the tabs and both Spaces are back',
      (await ours()).length === 25 && after.names === 'Space,Work',
      `${(await ours()).length} tabs, ${after.names}`);
check('After the kill -9: the Space shown at the kill is shown', after.active === 'Space',
      after.active);

check('Nothing fatal in the log', !fatalInLog(), fatalInLog());
rmSync(backup, { recursive: true, force: true });
await quit();
finish();
