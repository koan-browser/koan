// End-to-end test of the shell's crash recovery (#836): a dead shell
// renderer comes back every time, also after more than three crashes in a
// row (until #836 recovery stopped for good after three in 30 s and left the
// window blank), and the shell never asks the core for a tab its tree no
// longer has (that request is a bad Mojo message, which kills the shell).
//
//   scripts/e2e/run.sh shell_crash_recovery
//
// The shell's renderer is killed by loading chrome://kill into the shell over
// the DevTools protocol, which the renderer answers by exiting at once (as
// kill -9 or the OOM killer would end it). The first three crashes in a row
// reload at once, later ones after 2 s, 4 s, ...: six kills take about 20 s.
// No real input, so it runs off-screen on Linux and on the Mac.
import fs from 'node:fs';
import { CDP_PORT, check, evalIn, finish, onPage, sleep, waitFor } from './lib/koan.mjs';

const KILLS = 6;

// The window's shell: a "browser_ui" target, not a page.
const shellPage = async () =>
  (await (await fetch(`http://127.0.0.1:${CDP_PORT}/json/list`,
                      { signal: AbortSignal.timeout(10000) })).json())
      .find(t => t.type === 'browser_ui' &&
                 t.url.startsWith('chrome://webui-browser'));

// The shell's tab ids, or null while it isn't up (dead, or still loading).
const SHELL_TABS = `(() => {
  const app = document.querySelector('webui-browser-app');
  const region = app?.shadowRoot?.querySelector('#contentRegion');
  if (!region?.shadowRoot?.querySelector('cr-tab-webview.active')) {
    return null;
  }
  return [...region.shadowRoot.querySelectorAll('cr-tab-webview')]
      .map(w => w.tabId);
})()`;

async function shellTabs() {
  const shell = await shellPage();
  if (!shell) {
    return null;
  }
  try {
    return await evalIn(shell, SHELL_TABS) ?? null;
  } catch {
    return null;
  }
}

// The mark this script left in the shell's document, or null: a new
// document (the shell reloaded) or a dead renderer has none.
async function shellMark() {
  const shell = await shellPage();
  if (!shell) {
    return null;
  }
  try {
    const r = await onPage(shell, c => c.send('Runtime.evaluate',
        { expression: 'window.koanE2eMark ?? null', returnByValue: true }));
    return r.timedOut ? null : r.result?.result?.value ?? null;
  } catch {
    return null;
  }
}

// Kills the shell's renderer; returns whether the document marked `mark`
// went (the renderer died: the shell is reloaded into a new document).
async function killShell(mark) {
  const shell = await shellPage();
  await evalIn(shell, `window.koanE2eMark = ${mark}`);
  if (await shellMark() !== mark) {
    return false;
  }
  await onPage(shell, c => c.send('Page.navigate', { url: 'chrome://kill' }));
  return waitFor(async () => await shellMark() !== mark, 5000);
}

const before = await waitFor(shellTabs, 15000);
check('the shell is up and shows a tab', !!before?.length, JSON.stringify(before));

// 1. A tab the tree doesn't have: the shell makes no webview for it, so it
// never asks the core for its page, and its renderer stays alive.
const shell = await shellPage();
const stale = await evalIn(shell, `(() => {
  window.koanE2eMark = 'stale';
  const app = document.querySelector('webui-browser-app');
  const region = app.shadowRoot.querySelector('#contentRegion');
  const real = region.shadowRoot.querySelector('cr-tab-webview.active').tabId;
  const id = '2147480001:' + real.split(':')[1];
  region.activateTab(id);
  return id;
})()`);
await sleep(2000);
check('activating a tab the tree does not have leaves the shell alive',
      await shellMark() === 'stale', stale);
const after = await shellTabs();
check('...with no webview made for it, and the active tab still shown',
      !!after && !after.includes(stale) && after.length === before?.length,
      JSON.stringify(after));

// A shell that died there was reloaded (crash 1 of the run below).
const extra = await shellMark() === 'stale' ? 0 : 1;
if (extra) {
  await waitFor(shellTabs, 15000);
}

// 2. Repeated crashes: each one is recovered, including the fourth and later.
for (let i = 1; i <= KILLS; i++) {
  const died = await killShell(i);
  check(`kill ${i}: the shell's renderer died`, !!died);
  // Immediate for the first three, then 2 s, 4 s, 8 s: allow that plus 15 s.
  const n = i + extra;
  const backoff = n <= 3 ? 0 : 2000 * 2 ** (n - 4);
  const start = Date.now();
  const tabs = await waitFor(shellTabs, backoff + 15000);
  check(`kill ${i}: the shell came back with its tabs`,
        tabs?.length === before?.length,
        `${JSON.stringify(tabs)} after ${Date.now() - start} ms`);
  if (!tabs) {
    finish();  // Nothing left to test in a dead window.
  }
}

if (process.env.KOAN_LOG && fs.existsSync(process.env.KOAN_LOG)) {
  const log = fs.readFileSync(process.env.KOAN_LOG, 'utf8');
  check('the log never says recovery gave up',
        !/not reloading it again/.test(log));
  check('the log names the waits of the later reloads',
        /crash [4-9] in a row\); reloading it in [1-9]/.test(log));
}

finish();
