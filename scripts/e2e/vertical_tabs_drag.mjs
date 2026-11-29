// End-to-end test that dragging (or pressing keys at) the sidebar's edge never
// leaves Chromium's icon rail (audit tests 17, 18, 19; #154):
// - a drag from expanded below the snap width turns compact mode on, once,
//   and never shows a 56 wide strip, also with the tabs on the right;
// - with compact mode on and the sidebar revealed (Ctrl+Alt+S), the same drag
//   leaves compact mode on and the strip as it was;
// - the keyboard: Left on the focused resize area many times, the same as a
//   drag; Right many times widens to the 500 maximum (#616: a click on the
//   resize area gives it the focus, on macOS as on Linux).
//
//   scripts/e2e/run.sh vertical_tabs_drag
import { ACCEL, ALT, check, finish, keyToWidget, mouseOn, readPref, setKoanPref, sleep, views }
    from './lib/koan.mjs';
import { VK, alive, checkKoanSidebar, leakLogged, press, railShown, region }
    from './lib/vertical_tabs.mjs';

const resizeArea = vs => vs.find(v => v.cls === 'ResizeArea' && v.shown &&
                                      v.path.includes('VerticalTabStripRegionView'));

// Drags the edge `dx` (negative: toward the window's outer edge on the left)
// with `widths` sampled on the way; releases at the end.
async function drag(dx, { release = true } = {}) {
  const resize = resizeArea(await views());
  await mouseOn(resize, 'mousePressed', 2, 300);
  const seen = [];
  for (const step of [0.25, 0.5, 0.75, 1]) {
    await mouseOn(resize, 'mouseDragged', 2 + dx * step, 300);
    await sleep(150);
    seen.push(region(await views())?.w);
  }
  if (release) {
    await mouseOn(resize, 'mouseReleased', 2 + dx, 300);
    await sleep(1500);
  }
  return seen;
}

// 17: expanded -> dragged below the snap width -> compact mode, no rail.
let vs = await views();
checkKoanSidebar('Start', {}, vs);
let seen = await drag(-260);
check('Mid-drag the strip never becomes the 56 wide rail',
      seen.every(w => w >= 100), seen.join(', '));
vs = await views();
checkKoanSidebar('After the drag', { hidden: true }, vs);
check('...compact mode is on', await readPref('koan.compact_mode.enabled') === true);

// 18: compact on, sidebar revealed (peeked): the same drag snaps back.
await press(VK.S, ACCEL | ALT, 's', 900);
vs = await views();
check('The peeked sidebar is out', region(vs)?.w >= 200, `${region(vs)?.w}`);
seen = await drag(-260);
vs = await views();
check('Dragging the revealed sidebar leaves no rail', !railShown(vs) &&
      seen.every(w => w === 0 || w >= 100), seen.join(', '));
check('...and compact mode stays on', await readPref('koan.compact_mode.enabled') === true);
await press(VK.S, ACCEL, 's', 1500);
checkKoanSidebar('Compact off', {}, await views());

// 17 with the tabs on the right: the edge is on the other side.
await setKoanPref('koan.tabs.on_right', true);
await sleep(1500);
seen = await drag(260);
check('Tabs on the right: the drag never shows the rail', seen.every(w => w >= 100), seen.join(', '));
checkKoanSidebar('Tabs on the right, after the drag', { hidden: true }, await views());
await press(VK.S, ACCEL, 's', 1500);
await setKoanPref('koan.tabs.on_right', false);
await sleep(1500);

// 19: the keyboard. A click on the resize area gives it the focus (upstream
// makes it focusable for accessibility only, ACCESSIBLE_ONLY, #616), and the
// arrow keys resize while it has it. The keys go to the window like real
// ones (its focus manager, then the focused view), not to the page.
// The click goes through the window's root view, so it is routed like a
// real one (Koan's handler on the sidebar sees it); sent to the resize area
// itself it would skip that.
const focus = async () => {
  const vs = await views();
  const resize = resizeArea(vs);
  const root = vs.find(v => v.cls === 'BrowserRootView' && v.shown);
  await mouseOn(root, 'mousePressed', resize.x + 2, 300);
  await mouseOn(root, 'mouseReleased', resize.x + 2, 300);
};
const arrow = async code => {
  for (let i = 0; i < 8; i++) {
    await keyToWidget('BrowserView', code);
    await sleep(300);
  }
};
// Left: 50 px a press down to the narrowest width, then the sidebar hides.
await focus();
await arrow(37);
await sleep(1500);
vs = await views();
check('Left on the clicked resize area many times hides the sidebar with compact mode, no rail',
      !railShown(vs) && region(vs)?.w === 0, `${region(vs)?.w}`);
// (The focus goes back to the page, not on to the URL pill.)
check('...and the URL bar stays closed',
      !vs.some(v => v.cls === 'KoanUrlBarBackdrop' && v.shown));
await press(VK.S, ACCEL, 's', 1500);
await focus();
await arrow(39);
await sleep(1000);
vs = await views();
check('Right many times widens the sidebar to at most 500',
      region(vs)?.w > 230 && region(vs)?.w <= 500, `${region(vs)?.w}`);
check('Koan still answers', await alive());
check('The leak detector is silent', !leakLogged());
finish();
