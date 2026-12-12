// End-to-end test for the uBlock Origin start-up hold (#839): a tab restored
// at start-up must not load its ads before the built-in uBlock Origin can
// filter them (src/browser/ublock/koan_ublock_startup_hold.cc).
//
// The test serves its own ad page on 127.0.0.1. The page asks for an image
// from ad.doubleclick.net, which ublock_startup_hold.flags maps to 127.0.0.1
// too, so the server sees every ad request that gets through, and no
// internet is needed. Steps:
// - wait until uBlock Origin (installed at the first start) is ready and has
//   written its selfie (its fast-start cache, as in any profile used for a
//   while), and check it blocks the ad on a reload;
// - quit, relaunch with no URL three times (session restore brings the ad
//   page back): the ad never reaches the server, Koan's log says the hold
//   ended because uBlock Origin was ready, and the page's first paint is
//   printed (ms after launch), for the PR's before/after numbers;
// - relaunch with the kill switch off (--disable-features=
//   KoanUBlockStartupHold): no hold line, and the restored tab loads at once
//   (its ad reaches the server, or it paints before uBlock Origin is ready);
// - turn uBlock Origin off, relaunch: nothing is held (no hold line, no
//   time-limit warning, no page load held), and the ad reaches the server.
// The checks rest on the server's count of ad requests and on Koan's log, not
// on the page's LOADED or BLOCKED, which is only printed.
//
//   scripts/e2e/run.sh ublock_startup_hold
//
// UBO_NO_SELFIE=1 skips the wait for the selfie (about a minute): the
// restarts then measure uBlock Origin's slower start from its filter lists.
import fs from 'node:fs';
import http from 'node:http';
import { spawn } from 'node:child_process';
import { CDP_PORT, browserCall, check, evalIn, finish, sleep, waitFor }
    from './lib/koan.mjs';

const UBO = 'koancjiblbkecmacjenahiifpijdapjl';
const RUNS = 3;

let adHits = 0;
const server = http.createServer((req, res) => {
  if ((req.headers.host || '').startsWith('ad.doubleclick.net')) {
    adHits++;
    res.writeHead(200, { 'content-type': 'image/gif' });
    res.end(Buffer.from('R0lGODlhAQABAIAAAAAAAP///yH5BAEAAAAALAAAAAABAAEAAAIBRAA7', 'base64'));
    return;
  }
  res.writeHead(200, { 'content-type': 'text/html' });
  // Every document of the tab appends what happened to it to the tab's
  // sessionStorage (session restore brings it back), so a reload or a second
  // load shows.
  res.end(`<!doctype html><title>Ad page</title><p id=ad>loading</p><script>
    const note = what => sessionStorage.log =
        (sessionStorage.log || '') + what + '@' + Math.round(Date.now()) + ' ';
    note(performance.getEntriesByType('navigation')[0]?.type);
    const im = new Image();
    im.onload = () => { ad.textContent = 'LOADED'; note('LOADED'); };
    im.onerror = () => { ad.textContent = 'BLOCKED'; note('BLOCKED'); };
    im.src = 'http://ad.doubleclick.net:${port}/ad.gif?' + Date.now();
  </script>`);
});
await new Promise(r => server.listen(0, '127.0.0.1', r));
const port = server.address().port;
const PAGE = `http://127.0.0.1:${port}/ads.html`;
process.on('exit', () => server.close());

const targets = async () =>
  (await fetch(`http://127.0.0.1:${CDP_PORT}/json/list`).catch(() => null))?.json() ?? [];
const adPage = async () => (await targets()).find(t => t.type === 'page' && t.url === PAGE);
const uboPage = async () =>
  (await targets()).find(t => t.url.startsWith(`chrome-extension://${UBO}/background.html`));
const uboReady = async () => {
  const bg = await uboPage();
  return bg && await evalIn(bg, 'self.µBlock?.readyToFilter === true').catch(() => false);
};
// The ad image's outcome once the page has one, and its first paint (epoch ms).
const outcome = async () => {
  const page = await adPage();
  if (!page) return null;
  const r = await evalIn(page, `({ ad: document.getElementById('ad')?.textContent,
      fcp: (performance.getEntriesByName('first-contentful-paint')[0]?.startTime ?? NaN)
           + performance.timeOrigin, log: sessionStorage.log })`).catch(() => null);
  return r && r.ad !== 'loading' && Number.isFinite(r.fcp) ? r : null;
};
// When uBlock Origin itself said it was ready, in ms after launch `t0`.
const uboReadyAt = async t0 => {
  const bg = await waitFor(uboPage, 20000);
  const at = bg && await waitFor(() => evalIn(bg, `(() => {
      const a = self.µBlock?.supportStats?.allReadyAfter;
      return a && a !== '?' ? vAPI.T0 + parseInt(a, 10) : 0; })()`).catch(() => 0), 30000);
  return at ? Math.round(at - t0) : NaN;
};
// Any line of the start-up hold in a run's log.
const HOLD_LINE = /uBlock Origin: (start-up hold over|not ready after|ready \d+ ms after)/;
const quit = async () => {
  await browserCall('Browser.close').catch(() => {});
  for (let i = 0; i < 60; i++) {
    await sleep(500);
    if (!await fetch(`http://127.0.0.1:${CDP_PORT}/json/version`).catch(() => null)) return;
  }
};
const args = process.env.KOAN_CHROME_ARGS.split('\n').filter(Boolean);
let child;
process.on('exit', () => child?.kill());
// Starts Koan on the same profile with no URL; returns the launch time and
// the log file of this run. `holdOff`: with the start-up hold's kill switch
// off (disabled features win over enabled ones).
const relaunch = async (n, { holdOff = false } = {}) => {
  const log = `${process.env.KOAN_PROFILE}.run${n}.log`;
  const out = fs.openSync(log, 'w');
  let flags = args.slice(1);
  if (holdOff) {
    flags = flags.some(a => a.startsWith('--disable-features=')) ?
        flags.map(a => a.startsWith('--disable-features=') ? `${a},KoanUBlockStartupHold` : a) :
        [...flags, '--disable-features=KoanUBlockStartupHold'];
  }
  const t0 = Date.now();
  child = spawn(args[0], [...flags, '--enable-logging=stderr',
                          '--vmodule=koan_ublock_startup_hold=1'],
                { stdio: ['ignore', out, out] });
  await waitFor(() => fetch(`http://127.0.0.1:${CDP_PORT}/json/version`).catch(() => null),
                30000);
  return { t0, log };
};

// The first start: uBlock Origin installs, loads its lists, then blocks.
// The ad page alone (closing the last tab first would quit).
const firstTabs = (await targets()).filter(t => t.type === 'page');
await browserCall('Target.createTarget', { url: PAGE });
for (const t of firstTabs) await browserCall('Target.closeTarget', { targetId: t.id });
const ready = await waitFor(uboReady, 120000);
check('uBlock Origin is installed and ready at the first start', ready);
if (process.env.UBO_NO_SELFIE !== '1') {
  const bg = await uboPage();
  const selfie = await waitFor(() => evalIn(bg, `vAPI.storage.get(null).then(s =>
      Object.keys(s).some(k => k.startsWith('cache/selfie/')))`).catch(() => false), 150000);
  console.log(`uBlock Origin's selfie ${selfie ? 'written' : 'not written in 150 s'}`);
}
adHits = 0;
await evalIn(await adPage(), 'location.reload()').catch(() => {});
await sleep(500);
const reloaded = await waitFor(outcome, 15000);
check('Once ready, uBlock Origin blocks the ad on a reload',
      reloaded?.ad === 'BLOCKED' && adHits === 0, `${reloaded?.ad}, ${adHits} ad request(s)`);
// The session is written 2.5 s after a change.
await sleep(4000);
await quit();

const paints = [];
for (let n = 1; n <= RUNS; n++) {
  adHits = 0;
  const { t0, log } = await relaunch(n);
  const r = await waitFor(outcome, 40000);
  const fcp = r ? Math.round(r.fcp - t0) : NaN;
  paints.push(fcp);
  const ubo = await uboReadyAt(t0);
  const held = fs.readFileSync(log, 'utf8').match(/start-up hold over \(ready\) after (\d+) ms, (\d+)/);
  check(`Restart ${n}: the restored tab's ad never reaches the network`,
        !!r && adHits === 0,
        `${r?.ad ?? 'no restored ad page'}, ${adHits} ad request(s), first paint ${fcp} ms, ` +
        `uBlock Origin ready at ${ubo} ms; tab: ${r?.log}`);
  check(`Restart ${n}: Koan held the page until uBlock Origin was ready`, !!held,
        held ? `${held[1]} ms, ${held[2]} page load(s) held` : `no hold line in ${log}`);
  await quit();
}
console.log(`restored tab's first paint, ms after launch: ${paints.join(', ')}`);

// The kill switch off: no hold, the restored tab loads at once, before
// uBlock Origin is ready (so its ad gets through, as before the hold).
{
  adHits = 0;
  const { t0, log } = await relaunch('hold-off', { holdOff: true });
  const r = await waitFor(outcome, 40000);
  const fcp = r ? Math.round(r.fcp - t0) : NaN;
  const ubo = await uboReadyAt(t0);
  const text = fs.readFileSync(log, 'utf8');
  check('With the hold turned off (--disable-features=KoanUBlockStartupHold), nothing waits',
        !HOLD_LINE.test(text), text.match(HOLD_LINE)?.[0] ?? 'no hold line');
  check('With the hold turned off, the restored tab loads at once',
        !!r && (adHits > 0 || fcp < ubo),
        `${adHits} ad request(s), first paint ${fcp} ms, uBlock Origin ready at ${ubo} ms; ` +
        `tab: ${r?.log}`);
  await quit();
}

// uBlock Origin off: nothing waits for it.
{
  await relaunch('off-setup');
  await browserCall('Target.createTarget', { url: 'chrome://extensions/' });
  const ext = await waitFor(async () =>
      (await targets()).find(t => t.type === 'page' && t.url.startsWith('chrome://extensions')), 10000);
  await waitFor(() => evalIn(ext, `new Promise(r => chrome.management.setEnabled('${UBO}', false,
      () => r(!chrome.runtime.lastError)))`).catch(() => false), 10000);
  check('uBlock Origin is off', await evalIn(ext, `new Promise(r =>
      chrome.management.get('${UBO}', e => r(e && !e.enabled)))`).catch(() => false));
  await browserCall('Target.closeTarget', { targetId: ext.id });
  await sleep(4000);
  await quit();
}
adHits = 0;
{
  // The server's count says whether the ad was fetched; the page's own
  // outcome is only printed. With uBlock Origin off there is normally no
  // hold at all; one made before the extensions loaded ends when they do,
  // within a second.
  const { t0, log } = await relaunch('off');
  const r = await waitFor(outcome, 40000);
  const text = fs.readFileSync(log, 'utf8');
  const over = text.match(/start-up hold over \(not installed or off\) after (\d+) ms, (\d+)/);
  check('With uBlock Origin off, the restored tab loads with nothing held',
        !!r && adHits > 0 && (!over || Number(over[1]) < 1000) &&
        !/start-up hold over \(ready\)|not ready after/.test(text),
        `${adHits} ad request(s), first paint ${r ? Math.round(r.fcp - t0) : NaN} ms, ` +
        `${over ? over[0] : 'no hold line'}; tab: ${r?.log}`);
  await quit();
}

finish();
