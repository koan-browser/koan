// End-to-end test that Zen's mono window controls leave no ghost behind
// native fullscreen on macOS (#609). The dots view (KoanMonoTrafficLightsView)
// sits in AppKit's title bar under the traffic lights; AppKit moves that title
// bar into the strip that slides in with the menu bar in fullscreen and lays
// the buttons out there at its own height. A dots view left there kept its old
// frame and drew a grey dot a few points above each light, until a hover laid
// it out again. Now Koan removes it in fullscreen and the view follows the
// buttons whenever AppKit moves them. The view logs where it is and when it
// goes (its .flags turn on that VLOG). Each round: into fullscreen, the view
// is gone; back out, it is where it was before. No real input (CDP's window
// state). Mac only. Run by scripts/mac/suite.sh.
import { check, finish, sleep } from './lib/koan.mjs';
import { alive, goFullscreen } from './lib/fullscreen.mjs';
import { IS_MAC, fatalInLog, log, skip } from './lib/mac.mjs';

if (!IS_MAC) skip('macOS only (AppKit traffic lights)');

// The view's last logged state: `at {{x, y}, {w, h}}`, `removed`, or null.
const last = () => {
  const lines = log().match(/KoanMonoTrafficLights: (at .*|removed)$/gm) ?? [];
  return lines.at(-1)?.replace(/^KoanMonoTrafficLights: /, '') ?? null;
};
const count = () => (log().match(/KoanMonoTrafficLights: (at .*|removed)$/gm) ?? []).length;

await sleep(1500);
const start = last();
check('The dots are laid out over the lights at launch', /^at /.test(start ?? ''), start);
for (let round = 1; round <= 3; round++) {
  await goFullscreen(true);
  check(`Round ${round}: no dots in fullscreen`, last() === 'removed', last());
  const before = count();
  await goFullscreen(false);
  // Out of fullscreen AppKit lays the title bar out again (Koan's row height)
  // once its animation ends; the dots follow.
  await sleep(1000);
  check(`Round ${round}: the dots are back where they were`,
        count() > before && last() === start, `${last()} (launch: ${start})`);
}
check('Koan alive', await alive());
check('Nothing fatal in the log', !fatalInLog(), fatalInLog());
finish();
