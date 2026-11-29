// End-to-end test of the welcome's search step icons (#632): on a fresh
// profile every engine's row shows its logo (a bundled welcome_icons/
// engine-*.svg), offline, not its initial. India's list (Google, Brave, Bing,
// Yahoo India, DuckDuckGo) had Bing and Yahoo without one.
// welcome_engine_icons.flags: --force-first-run, the region India.
//
//   scripts/e2e/run.sh welcome_engine_icons
import { writeFileSync } from 'node:fs';
import { CDP_PORT, IS_MAC, check, evalIn, finish, onPage, sleep } from './lib/koan.mjs';

async function welcomePage() {
  for (let i = 0; i < 20; ++i) {
    const targets = await (await fetch(`http://127.0.0.1:${CDP_PORT}/json/list`)).json();
    const page = targets.find(t => t.url.startsWith('chrome://koan-welcome'));
    if (page) {
      return page;
    }
    await sleep(500);
  }
  return null;
}

const page = await welcomePage();
check('A first run shows chrome://koan-welcome', !!page);
if (!page) {
  finish();
}
const js = expression => evalIn(page, expression);
const step = () => js(`document.getElementById('welcome-card')?.getAttribute('step')`);
const next = async () => {
  await js(`document.querySelector('#welcome-card .step-foot .button.primary')?.click()`);
  await sleep(500);
};

await sleep(1500);
// Welcome, (shortcuts on macOS,) import, search.
for (let i = 0; i < (IS_MAC ? 3 : 2) && await step() !== 'search'; ++i) {
  await next();
}
check('On the search step', await step() === 'search', await step());

// Each row: its name, its tile's mark and whether that mark's image (the
// mask's url) decodes with a non-zero size. (fetch() refuses chrome://, so
// the mask's file is loaded as an image.)
const rows = await js(`(async () => Promise.all(
  [...document.querySelectorAll('input[name=engine]')].map(async input => {
    const label = input.closest('label');
    const mark = label.querySelector('.tile .icon.mark');
    const row = { name: label.querySelector('.choice-title')?.textContent.trim(),
                  mark: mark?.dataset.icon ?? null };
    const url = mark && getComputedStyle(mark).maskImage.match(/url\\("?([^")]+)"?\\)/)?.[1];
    if (!url) {
      return { ...row, size: null };
    }
    const img = new Image();
    img.src = url;
    try {
      await img.decode();
    } catch (e) {
      return { ...row, size: 'not an image: ' + e.message };
    }
    return { ...row, size: img.naturalWidth + 'x' + img.naturalHeight,
             loaded: img.naturalWidth > 0 && img.naturalHeight > 0 };
  })))()`);
check('...listing engines', Array.isArray(rows) && rows.length >= 4, JSON.stringify(rows));
for (const row of rows ?? []) {
  check(`...${row.name}: its logo (${row.mark}) loaded`, row.loaded === true, JSON.stringify(row));
}
for (const name of ['Bing', 'Yahoo']) {
  check(`...${name} listed (India's list)`, !!rows?.find(row => row.name?.includes(name)),
        JSON.stringify(rows?.map(row => row.name)));
}
// SHOT=<file.png>: a screenshot of the step (for the PR).
if (process.env.SHOT) {
  const shot = await onPage(page, c => c.send('Page.captureScreenshot', { format: 'png' }));
  writeFileSync(process.env.SHOT, Buffer.from(shot.result.data, 'base64'));
}
finish();
