// End-to-end test of a real profile's proxy (#795, tracker #742), with
// kKoanRealProfiles on (real_profile_proxy.flags):
// - Settings: New Profile "Work"; its Proxy row: Proxy server, this test's
//   HTTP proxy on 127.0.0.1, Save; the row shows it after the page reloads
//   its list;
// - a Space Office with Work; a page opened there,
//   http://127.0.0.1:<site>/hello/koan, is the proxy's answer, which echoes
//   the path it was asked for: the site itself never sees a request;
// - the proxy stops: the page, reloaded, fails (ERR_PROXY_CONNECTION_FAILED)
//   and still never reaches the site;
// - a Default tab of the same page does reach the site (direct);
// - nothing fatal in the log.
// Also the recorded walk-through of the PR: with PRTEST_STEPS set (the
// pr-test prtest.sh), each step() is a caption and LOOK_MS (default 0) a
// pause after it; with RD set (prtest.sh's private desktop), the proxy is
// typed and saved, and the URL typed and the page reloaded, with real input
// (.cache/vdesk/rd.py).
//
//   scripts/e2e/run.sh real_profile_proxy
import fs from 'node:fs';
import http from 'node:http';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
import { ALT, CTRL, browserCall, check, evalIn, finish, onPage, openMenus, pages, readPref,
         sleep, typeInto, viewMouse, viewTree, waitFor } from './lib/koan.mjs';
import { fatalInLog, key, rootMouse, spaceButtons } from './lib/mac.mjs';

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
const escape = s => s.replace(/[<&]/g, c => (c === '<' ? '&lt;' : '&amp;'));

// The site: whatever reaches it went around the proxy.
const direct = [];
const site = http.createServer((req, res) => {
  direct.push(req.url);
  res.writeHead(200, { 'content-type': 'text/html; charset=utf-8', 'cache-control': 'no-store' });
  res.end('<!doctype html><title>Direct</title><h1>Direct: this computer</h1>');
});
await new Promise(r => site.listen(0, '127.0.0.1', r));
const SITE = `http://127.0.0.1:${site.address().port}`;

// The proxy: an HTTP proxy that answers every request itself with the path
// it was asked for (a proxied request names its absolute URL).
const proxied = [];
const sockets = new Set();
const proxy = http.createServer((req, res) => {
  const url = new URL(req.url, 'http://no-host');
  proxied.push(url.pathname);
  res.writeHead(200, { 'content-type': 'text/html; charset=utf-8', 'cache-control': 'no-store' });
  res.end(`<!doctype html><title>Through the proxy: ${escape(url.pathname)}</title>
<body style="font: 20px system-ui; margin: 40px; background: #e9f7ef">
<h1>Through Work's proxy</h1>
<p>The proxy was asked for <code id="asked">${escape(req.url)}</code></p>
<p>Path: <b id="path">${escape(url.pathname)}</b></p></body>`);
});
proxy.on('connection', s => {
  sockets.add(s);
  s.on('close', () => sockets.delete(s));
});
await new Promise(r => proxy.listen(0, '127.0.0.1', r));
const PROXY = `http://127.0.0.1:${proxy.address().port}`;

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

// The front page: the active tab's target.
async function frontPage() {
  const list = await pages();
  for (const p of list) {
    if (await evalIn(p, 'document.visibilityState === "visible"').catch(() => false)) return p;
  }
  return list[0];
}

// Where the window's root view is on the screen (Wayland tells a client
// nothing of it): a real pointer move over the page, read back by the page.
let origin = null;
const webview = async () => (await viewTree()).filter(
    v => v.cls === 'ContentsWebView' && v.shown && v.w > 100).sort((a, b) => b.w * b.h - a.w * a.h)[0];
async function screenOrigin(page) {
  if (origin || !process.env.RD) return origin;
  const view = await webview();
  await evalIn(page, `window.__koanMove = null;
      addEventListener('mousemove', e => { window.__koanMove = {x: e.clientX, y: e.clientY}; },
                       true); true`);
  for (const [gx, gy] of [[900, 450], [1100, 600], [700, 300]]) {
    rd(`move:${gx - 30},${gy}`, 'wait:0.4', `move:${gx},${gy}`, 'wait:0.6');
    const m = await evalIn(page, 'window.__koanMove');
    if (m && view) {
      origin = { x: gx - m.x - view.ax, y: gy - m.y - view.ay };
      return origin;
    }
  }
  return null;
}

// Clicks the element `expr` (in the settings root): the real pointer on the
// private desktop, else the DevTools protocol's trusted mouse events.
async function clickIn(page, expr) {
  const box = await evalIn(page, `(() => {
    const e = ${expr};
    e.scrollIntoView({block: 'center'});
    const r = e.getBoundingClientRect();
    return {x: r.x + r.width / 2, y: r.y + r.height / 2};
  })()`);
  const o = await screenOrigin(page);
  const view = o && await webview();
  if (o && view) {
    const x = Math.round(o.x + view.ax + box.x), y = Math.round(o.y + view.ay + box.y);
    rd(`move:${x - 15},${y + 10}`, 'wait:0.3', `move:${x},${y}`, 'wait:0.3', `click:${x},${y}`,
       'wait:0.6');
    return;
  }
  await onPage(page, async c => {
    for (const type of ['mouseMoved', 'mousePressed', 'mouseReleased']) {
      await c.send('Input.dispatchMouseEvent', { type, x: box.x, y: box.y, button: 'left',
                                                 clickCount: 1 });
    }
  });
  await sleep(300);
}

// Types `text` into the focused field: real keys on the private desktop,
// else the DevTools protocol's.
async function typeText(page, text) {
  if (process.env.RD) {
    rd(`type:${text}`, 'wait:0.6');
  } else {
    await onPage(page, c => c.send('Input.insertText', { text }));
  }
}

const row = id => `koanSettingsRoot.getElementById('profile-summary-${id}').closest('.row')`;
const proxyRow = (page, id) => evalIn(page, `(() => {
  const r = ${row(id)};
  return r && {kind: r.querySelector('select[id^=profile-proxy-kind-]')?.value,
               text: r.querySelector('input[id^=profile-proxy-text-]')?.value,
               state: r.querySelector('[id^=profile-proxy-state-]')?.textContent ?? ''};
})()`);

// --- A profile Work with a proxy.
step('Settings › Tab Management › Profiles: New Profile "Work"');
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
if (process.env.PRTEST_STEPS) {
  // A published video: the downloads folders' paths name the home folder.
  await evalIn(settings, `(() => {
    const style = document.createElement('style');
    style.textContent = '.profile-folder { filter: blur(6px); }';
    koanSettingsRoot.appendChild(style);
  })()`);
}
check('The profile Work is made ("Profile 1")', !!await waitFor(
    () => fs.existsSync(path.join(process.env.KOAN_PROFILE, 'Profile 1')), 10000));
// (The row is drawn again once its search engines load: act after that.)
await waitFor(() => evalIn(settings, `(${row('Profile 1')})
    .querySelector('select[id^=profile-engine-]')?.options.length > 1`), 10000);
await sleep(500);
let shown = await proxyRow(settings, 'Profile 1').catch(() => null);
check('Work\'s row has a Proxy row, Direct', shown?.kind === 'direct', JSON.stringify(shown));
await look();

step(`Work's Proxy: Proxy server ${PROXY}, then Save`);
const KIND = `${row('Profile 1')}.querySelector('select[id^=profile-proxy-kind-]')`;
const TEXT = `${row('Profile 1')}.querySelector('input[id^=profile-proxy-text-]')`;
const SAVE = `${row('Profile 1')}.querySelector('button[id^=profile-proxy-save-]')`;
const fields = () => evalIn(settings, `[${KIND}.value, ${TEXT}.value]`);
for (let attempt = 0; attempt < 3; attempt++) {
  if (process.env.RD && attempt === 0) {
    // The select's list, then the next option (Proxy server) with the keys.
    await clickIn(settings, KIND);
    rd('wait:0.5', 'key:Down', 'wait:0.4', 'key:Return', 'wait:0.6');
  }
  if (await evalIn(settings, `${KIND}.value`) !== 'server') {
    await evalIn(settings, `(() => {
      const k = ${KIND};
      k.value = 'server';
      k.dispatchEvent(new Event('change'));
    })()`);
  }
  await clickIn(settings, TEXT);
  await evalIn(settings, `(() => { const t = ${TEXT}; t.focus(); t.select(); })()`);
  await typeText(settings, PROXY);
  const [kind, text] = await fields();
  if (kind === 'server' && text === PROXY) break;
  console.log(`retrying the proxy fields: ${JSON.stringify([kind, text])}`);
}
await look();
await clickIn(settings, SAVE);
shown = await waitFor(async () => {
  const r = await proxyRow(settings, 'Profile 1').catch(() => null);
  return r?.kind === 'server' && r.text === PROXY && r;
}, 8000);
check('Saved: the row shows Proxy server and the server', !!shown,
      JSON.stringify(await proxyRow(settings, 'Profile 1')));
check('Settings says it saved', (await evalIn(settings,
    `koanSettingsRoot.getElementById('profiles-status')?.textContent ?? ''`)).includes('Saved'));
await look(LOOK_MS * 2);

// --- A Space Office with Work.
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
// (Spaces are in Default's prefs.)
const defaultName = spaceButtons(await viewTree()).find(b => b.name !== 'Office')?.name;
await switchTo(defaultName);
check('Office uses Work', !!await waitFor(async () => ((await readPref('koan.workspaces.list'))
    ?? []).find(s => s.title === 'Office' && s.profile === 'Profile 1'), 8000));
await switchTo('Office');
await look();

// --- A page in Office goes through the proxy.
const PAGE = `${SITE}/hello/koan`;
step(`In Office: open ${PAGE}`);
const before = new Set((await pages()).map(p => p.id));
if (process.env.RD) {
  rd('key:Control_L+t', 'wait:1', `type:${PAGE}`, 'wait:0.6', 'key:Return', 'wait:2');
} else {
  await browserCall('Target.createTarget', { url: PAGE });
}
const tab = await waitFor(async () => (await pages()).find(
    p => p.url.startsWith(PAGE) && !before.has(p.id)), 10000);
check('The page opens in a new tab', !!tab);
const title = tab && await waitFor(async () => {
  const t = await evalIn(tab, 'document.title').catch(() => '');
  return t.startsWith('Through the proxy') && t;
}, 8000);
check('It is the proxy\'s answer, with the path it was asked for',
      title === 'Through the proxy: /hello/koan', String(title));
check('The proxy saw /hello/koan', proxied.includes('/hello/koan'), JSON.stringify(proxied));
check('The site saw nothing (nothing went direct)', direct.length === 0, JSON.stringify(direct));
await look(LOOK_MS * 2);

// --- The proxy stops: the page fails, never direct.
step('Stop the proxy, then reload the page');
await new Promise(r => {
  proxy.close(r);
  for (const s of sockets) s.destroy();
});
await sleep(500);
if (process.env.RD) {
  rd('key:Control_L+r', 'wait:2');
} else {
  await onPage(tab, c => c.send('Page.reload'));
}
const failed = await waitFor(async () => {
  const list = await pages();
  const t = list.find(p => p.id === tab.id);
  const text = t && await evalIn(t, 'document.body?.innerText ?? ""').catch(() => '');
  return text?.includes('ERR_PROXY_CONNECTION_FAILED') && text;
}, 10000);
check('The page fails: ERR_PROXY_CONNECTION_FAILED', !!failed);
check('...and still nothing went direct', direct.length === 0, JSON.stringify(direct));
await look(LOOK_MS * 2);

// --- Default is direct.
step(`In the Default Space: the same page goes direct`);
await switchTo(defaultName);
await browserCall('Target.createTarget', { url: PAGE });
check('Default\'s tab reaches the site itself', !!await waitFor(
    () => direct.includes('/hello/koan'), 8000), JSON.stringify(direct));
await look();

check('Nothing fatal in the log', !fatalInLog(), fatalInLog());
site.close();
finish();
