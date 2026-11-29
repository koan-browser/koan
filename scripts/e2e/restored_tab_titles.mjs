// End-to-end test of restored tabs' titles (#613): Koan leaves the restored
// tabs it doesn't show unloaded, and their rows showed the URL until they
// loaded, as the session had only the title the page had when it committed
// (none). Here every unloaded tab keeps its page's title:
// - two Spaces, "Space" (shown) and "Two", each with a tab that isn't
//   selected, and a page that sets its title only after it has loaded;
// - a quit and a start ("continue where you left off"): the shown Space's
//   unselected tab, and Two's tabs, have their titles, still unloaded; Two's
//   rows show them;
// - Koan killed (a crash) and started again, without those tabs having
//   loaded: still their titles (the session keeps what it restored);
// - then a page that changes its title once it has been restored is saved
//   with the new title.
// The starts reuse KOAN_CHROME_ARGS (the profile, without the URLs).
import { spawn } from 'node:child_process';
import { openSync } from 'node:fs';
import { CDP_PORT, browserCall, check, connect, finish, pages, sleep, viewMouse, viewTree,
         waitFor } from './lib/koan.mjs';
import { createSpace, fatalInLog, startServer } from './lib/mac.mjs';

const args = process.env.KOAN_CHROME_ARGS.split('\n').filter(Boolean);
let relaunched = null;
// Never leave a started Koan running (it would hold the test ports).
process.on('exit', () => relaunched?.kill('SIGKILL'));

const up = async () => !!await fetch(`http://127.0.0.1:${CDP_PORT}/json/version`).catch(() => null);

async function quit() {
  const v = await (await fetch(`http://127.0.0.1:${CDP_PORT}/json/version`)).json();
  const browser = await connect(v.webSocketDebuggerUrl);
  await browser.send('Browser.close');
  browser.close();
  for (let i = 0; i < 60 && await up(); i++) await sleep(500);
  await sleep(2000);
}

async function crash() {
  relaunched.kill('SIGKILL');
  for (let i = 0; i < 60 && await up(); i++) await sleep(500);
  await sleep(1000);
}

async function start() {
  // Its log goes after the first Koan's, for fatalInLog().
  const log = process.env.KOAN_LOG ? openSync(process.env.KOAN_LOG, 'a') : 'ignore';
  relaunched = spawn(args[0], args.slice(1), { stdio: ['ignore', log, log] });
  for (let i = 0; i < 60 && !await up(); i++) await sleep(500);
  // The restore and the window sync join.
  await sleep(6000);
}

// /p?t=<title> is a page with that title; /late?t=<title> sets its title a
// moment after it has loaded (the session has long written its navigation by
// then). Each request is counted: a tab that didn't load asked for nothing.
const hits = {};
const titled = late => req => {
  hits[req.url] = (hits[req.url] ?? 0) + 1;
  const title = new URL(req.url, 'http://x').searchParams.get('t').replace(/[^\w ]/g, '');
  return late ? `<!doctype html><body><h1>${title}</h1><script>
      setTimeout(() => document.title = ${JSON.stringify(title)}, 800);</script></body>`
              : `<!doctype html><title>${title}</title><body><h1>${title}</h1></body>`;
};
const server = await startServer({ '/p': titled(false), '/late': titled(true) });
process.on('exit', () => server.close());

// The page tabs' titles (what their rows show), by URL.
async function titles() {
  const { result } = await browserCall('Target.getTargets');
  const map = {};
  for (const t of result?.targetInfos ?? []) {
    if (t.type === 'page') map[t.url] = t.title;
  }
  return map;
}
// The rows' titles of the shown Space, in the sidebar.
async function rowTitles() {
  return (await viewTree()).filter(v => v.cls === 'TabTitle' && v.shown).map(v => v.props.Text);
}
// The bottom bar's Space buttons.
async function spaceButton(name) {
  return (await viewTree()).find(v => v.cls === 'KoanSpaceButton' && v.props.TooltipText === name);
}
async function showSpace(name) {
  const button = await spaceButton(name);
  if (!button) return false;
  await viewMouse(button, 'mousePressed', 10, 10);
  await viewMouse(button, 'mouseReleased', 10, 10);
  return !!await waitFor(async () => (await spaceButton(name))?.props.Active === 'true', 5000);
}
async function open(url) {
  await browserCall('Target.createTarget', { url });
  await sleep(1500);
}
// Whether `url` was requested since `since` (a copy of `hits`).
const requested = (url, since) => (hits[new URL(url).pathname + new URL(url).search] ?? 0) >
                                  (since[new URL(url).pathname + new URL(url).search] ?? 0);

const page = url => server.url(url);
const SPACE = { alpha: page('/p?t=Alpha%20Page'), late: page('/late?t=Late%20Page'),
                beta: page('/p?t=Beta%20Page') };
const TWO = { gamma: page('/p?t=Gamma%20Page'), delta: page('/late?t=Delta%20Page'),
              epsilon: page('/p?t=Epsilon%20Page') };
const EXPECTED = {
  [SPACE.alpha]: 'Alpha Page', [SPACE.late]: 'Late Page',
  [TWO.gamma]: 'Gamma Page', [TWO.delta]: 'Delta Page',
};

// ---- Space: Alpha, Late, Beta (shown). Two: Gamma, Delta, Epsilon (shown).
for (const url of Object.values(SPACE)) await open(url);
const first = (await pages()).find(p => p.type === 'page');
check('Create a Space named Two', await createSpace(first, 'Two'));
for (const url of Object.values(TWO)) await open(url);
check('Before the quit, every page has its title (a late one too)',
      !!await waitFor(async () => {
        const t = await titles();
        return Object.entries(EXPECTED).every(([url, title]) => t[url] === title) ? t : null;
      }, 5000), JSON.stringify(await titles()));
check('Show the first Space', await showSpace('Space'));
// The session's writes (every 2.5 s).
await sleep(4000);

async function expectTitles(when, since) {
  const t = await titles();
  for (const [url, title] of Object.entries(EXPECTED)) {
    const where = Object.values(TWO).includes(url) ? 'in Two' : 'in the shown Space';
    check(`${when}: the unloaded tab ${where} is titled "${title}"`, t[url] === title,
          `${t[url]} (${url})`);
  }
  check(`${when}: Alpha (shown Space, not selected) hasn't loaded`, !requested(SPACE.alpha, since));
  check(`${when}: the shown Space's rows show the titles`,
        (await rowTitles()).includes('Alpha Page') && (await rowTitles()).includes('Late Page'),
        (await rowTitles()).join('|'));
}

// ---- A quit and a start.
const beforeQuit = { ...hits };
await quit();
await start();
check('After a quit and a start, the first Space is shown', (await spaceButton('Space'))?.props.Active === 'true');
await expectTitles('After a quit and a start', beforeQuit);

// ---- A crash and a start, the tabs still unloaded.
await crash();
await start();
await expectTitles('After a crash and a start', beforeQuit);
check('After the crash, Two shows', await showSpace('Two'));
const rows = await rowTitles();
check('Two\'s rows show Gamma Page and Delta Page',
      rows.includes('Gamma Page') && rows.includes('Delta Page'), rows.join('|'));
check('...and Gamma (not selected) hasn\'t loaded since the quit', !requested(TWO.gamma, beforeQuit));

// ---- A restored page that changes its title: the new title is saved.
const epsilon = (await pages()).find(p => p.url === TWO.epsilon);
if (epsilon) {
  const c = await connect(epsilon.webSocketDebuggerUrl);
  await c.send('Runtime.evaluate', { expression: 'document.title = "Epsilon Renamed"' });
  c.close();
}
// Epsilon unloaded at the next start: its row shows the saved title.
check('Show the first Space again', await showSpace('Space'));
await sleep(4000);
await crash();
await start();
check('A title changed after the restore is saved too',
      (await titles())[TWO.epsilon] === 'Epsilon Renamed', (await titles())[TWO.epsilon]);

check('Nothing fatal in the log', !fatalInLog(), fatalInLog());
await quit();
finish();
