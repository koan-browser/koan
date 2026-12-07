// End-to-end test of the floating URL bar with nothing to suggest (#680):
// on a fresh profile, Ctrl+T's empty bar has no suggestions, and it must be
// the same card as with them, minus the rows. Before #680 the shadcn look
// (whose card is Chromium's suggestions frame while it has suggestions)
// showed Chromium's thin, fully rounded input with its focus ring instead.
//
// For each look: Ctrl+T with nothing to suggest (a fresh profile, its
// history cleared: the open page becomes a top site), typing (the
// suggestions), deleting back to empty, and Ctrl+L. In every state the card
// has the same bounds, the location bar shows no focus ring, and the input's
// text stays where it is.
//
// Then a start on about:blank (#779): the bar that opens for the launch's
// empty tab is empty, with its placeholder, as Ctrl+T's is, not
// "about:blank" selected. (On Wayland the window activates after the first
// try to open it, which couldn't take the focus; the omnibox then floated
// for the page. Headless Ozone's window has the focus at once, so this fails
// before the fix only on a real Wayland desktop: run it there with prtest.)
//
//   scripts/e2e/run.sh urlbar_empty
import { spawn } from 'node:child_process';
import { openSync, readFileSync, writeFileSync } from 'node:fs';
import { ACCEL, CDP_PORT, browserCall, check, connect, evalIn, finish, key, keyToView, keyToWidget,
         pages, setKoanPref, sleep, typeInto, viewTree, waitFor } from './lib/koan.mjs';

const VK = { T: 84, L: 76, ESC: 27, BACKSPACE: 8 };
const [page] = await pages();
const find = (vs, cls) => vs.find(v => v.cls === cls && v.shown);
const popupShown = vs => vs.some(v => v.cls === 'RoundedOmniboxResultsFrame' && v.shown &&
                                      v.h > 0);
const ringShown = vs => vs.some(v => v.cls === 'FocusRing' && v.shown &&
                                     v.path.at(-1) === 'LocationBarView');
const rect = v => v && `${v.ax},${v.ay} ${v.w}x${v.h}`;

// The card now: its bounds (the top container), the location bar's and the
// input text's.
async function card(popup) {
  const vs = await waitFor(async () => {
    const now = await viewTree();
    return find(now, 'KoanUrlBarBackdrop') && popupShown(now) === popup ? now : null;
  }, 5000) ?? await viewTree();
  return { vs, card: find(vs, 'TopContainerView'), bar: find(vs, 'LocationBarView'),
           text: find(vs, 'OmniboxViewViews'), popup: popupShown(vs), ring: ringShown(vs) };
}

// Clears the history (Settings > Delete browsing data, all time): a page
// visited for a few seconds becomes a top site, which the empty bar lists.
// (The handler must be initialized first: it calls back into the page.)
async function clearHistory() {
  const { result } = await browserCall('Target.createTarget',
      { url: 'chrome://settings/clearBrowserData', background: true });
  const settings = await waitFor(async () => (await pages()).find(p => p.id === result.targetId));
  await waitFor(() => evalIn(settings, `import('chrome://resources/js/cr.js').then(m =>
      m.sendWithPromise('initializeClearBrowsingData').then(() => m.sendWithPromise(
          'clearBrowsingData', ['browser.clear_data.browsing_history'], 4))).then(() => true)`),
      10000);
  await browserCall('Target.closeTarget', { targetId: result.targetId });
  await sleep(1000);
}

const same = (a, b) => !!a && !!b && a.ax === b.ax && a.ay === b.ay && a.w === b.w && a.h === b.h;

for (const look of ['shadcn', 'zen']) {
  await setKoanPref('koan.look.style', look);
  await clearHistory();
  await key(page, VK.T, ACCEL, 't');
  const empty = await card(false);
  check(`${look}: Ctrl+T on a fresh profile opens the card with no suggestions`,
        !!empty.card && !empty.popup && empty.text?.props.Text === '',
        `card ${rect(empty.card)}, popup ${empty.popup}, text ${JSON.stringify(empty.text?.props.Text)}`);
  check(`${look}: ...without the location bar's focus ring`, !empty.ring);
  if (look === 'shadcn') {
    // The suggestions frame's input row: the location bar inset by its
    // alignment insets (RoundedOmniboxResultsFrame::GetLocationBarAlignmentInsets(),
    // 5 and 6), not a pill as tall as the location bar.
    check('shadcn: ...as tall and wide as the suggestions frame\'s input row',
          empty.bar?.ay - empty.card?.ay === 5 && empty.bar?.ax - empty.card?.ax === 6 &&
              empty.card.h === empty.bar.h + 10 && empty.card.w === empty.bar.w + 12,
          `card ${rect(empty.card)}, location bar ${rect(empty.bar)}`);
  } else {
    // Zen's 62pt input row.
    check('zen: ...with Zen\'s 62pt input row', empty.card?.h === 62, rect(empty.card));
  }

  await typeInto(empty.text, 'a');
  const typed = await card(true);
  check(`${look}: typing shows the suggestions`, typed.popup);
  check(`${look}: ...and the input keeps its place in the card`,
        typed.text?.ax === empty.text?.ax && typed.card?.ax === empty.card?.ax &&
            typed.card?.ay === empty.card?.ay && typed.card?.w === empty.card?.w,
        `text x ${empty.text?.ax} -> ${typed.text?.ax}, card ${rect(empty.card)} -> ` +
            rect(typed.card));
  if (look === 'shadcn') {
    // Chromium's frame is over the card, exactly: same width as it with the
    // frame's shadow on both sides.
    const frame = find(typed.vs, 'RoundedOmniboxResultsFrame');
    check('shadcn: ...the suggestions frame is as wide as the card (plus its shadow)',
          !!frame && (frame.w - typed.card.w) % 2 === 0 && frame.w > typed.card.w &&
              typed.card.h === empty.card.h,
          `frame ${frame?.w}, card ${rect(typed.card)}`);
  }

  await keyToView('OmniboxViewViews', VK.BACKSPACE);
  const deleted = await card(false);
  check(`${look}: deleting back to empty: the same card, no ring, the input in its place`,
        !deleted.popup && same(deleted.card, empty.card) && !deleted.ring &&
            deleted.text?.ax === empty.text?.ax,
        `card ${rect(deleted.card)}, popup ${deleted.popup}, ring ${deleted.ring}, ` +
            `text x ${deleted.text?.ax}`);

  await keyToWidget('BrowserView', VK.ESC);
  await sleep(800);
  check(`${look}: Esc closes it`, !find(await viewTree(), 'KoanUrlBarBackdrop'));

  // Ctrl+L: the page's address, selected, with its (here empty) list.
  await key(page, VK.L, ACCEL, 'l');
  const address = await card(false);
  // (The page may be a top site again by now: then Zen's card has its rows.)
  check(`${look}: Ctrl+L opens the same card, with no ring`,
        !!address.card && !address.ring && address.card.ax === empty.card?.ax &&
            address.card.ay === empty.card?.ay && address.card.w === empty.card?.w &&
            (address.popup || address.card.h === empty.card?.h) &&
            address.text?.ax === empty.text?.ax,
        `card ${rect(address.card)}, popup ${address.popup}, ring ${address.ring}`);
  await keyToWidget('BrowserView', VK.ESC);
  await sleep(800);
}

// ---- A start on about:blank (#779), on the same profile.
const up = async () => !!await fetch(`http://127.0.0.1:${CDP_PORT}/json/version`).catch(() => null);
const version = await (await fetch(`http://127.0.0.1:${CDP_PORT}/json/version`)).json();
const browser = await connect(version.webSocketDebuggerUrl);
await browser.send('Browser.close');
browser.close();
for (let i = 0; i < 60 && await up(); i++) await sleep(500);
await sleep(2000);
// The launch URL only, not the last session (5: the New Tab page or the
// launch URLs).
const prefsFile = `${process.env.KOAN_PROFILE}/Default/Preferences`;
const prefs = JSON.parse(readFileSync(prefsFile, 'utf8'));
prefs.session = { ...prefs.session, restore_on_startup: 5 };
writeFileSync(prefsFile, JSON.stringify(prefs));
const args = process.env.KOAN_CHROME_ARGS.split('\n').filter(Boolean);
const log = process.env.KOAN_LOG ? openSync(process.env.KOAN_LOG, 'a') : 'ignore';
const koan = spawn(args[0], [...args.slice(1), 'about:blank'], { stdio: ['ignore', log, log] });
process.on('exit', () => koan.kill());
for (let i = 0; i < 60 && !await up(); i++) await sleep(500);
const blank = await waitFor(async () => (await pages()).find(p => p.url === 'about:blank'), 10000);
// Its page loaded, and a moment for the window to settle (the revert came
// with its activation).
if (blank) await waitFor(() => evalIn(blank, 'document.readyState === "complete"'), 10000);
await sleep(2000);
const startup = await card(false);
check('A start on about:blank opens the URL bar', !!startup.card,
      JSON.stringify((await pages()).map(p => p.url)));
check('...empty, with its placeholder (not "about:blank")',
      startup.text?.props.Text === '' && !!startup.text?.props.PlaceholderText,
      `text ${JSON.stringify(startup.text?.props.Text)}, selected ` +
          `${JSON.stringify(startup.text?.props.SelectedText)}, placeholder ` +
          JSON.stringify(startup.text?.props.PlaceholderText));
finish();
