// Bubbles anchored in the sidebar footer open above their button and towards
// the page (#845): an extension's popup (uBlock Origin's, built in) and the
// extensions menu (the puzzle button). Each button is clicked with a mouse
// event on the shell, the bubble's widget is read from UI DevTools, and it is
// closed again: the popup by a second click on its button, the menu by
// Escape. Then the same in a short window, and the site-info bubble, anchored
// at the top, still opens below its button.
//
// Upstream places these bubbles below their anchor (TOP_RIGHT), and on Linux
// never adjusts a bubble that doesn't fit (PlatformStyle::
// kAdjustBubbleIfOffscreen), so before the fix each opened below the window.
// Koan's hook in ui/views (docs/REBASE.md, "Bubbles anchored in the shell")
// mirrors a bubble anchored to a WebUI element to the side that overflows the
// element's window least. It is not clamped to the window: a bubble taller
// than the room above its button reaches past the window's top, which is
// allowed here; what must hold is that it is inside the window whenever it
// fits there, and that it never covers its own button.
//
// The Profile button is not tested here: #853 replaces its bubble with a
// native menu (scripts/e2e/profile_menu.mjs).
//
// Runs on the new base's Webium shell: scripts/e2e/run.sh footer_bubbles.
import { CDP_PORT, UI_PORT, browserCall, check, connect, evalIn, finish, pages, sleep }
    from './lib/koan.mjs';

// The widget's bounds include the bubble's shadow, which may reach a little
// past the window's edge or over the button.
const SLACK = 24;
// The short window: shorter than uBlock's popup can be, and away from the
// screen's top (the headless screen is 1280x800), so that the screen's clamp
// does not decide the bubble's place.
const SHORT = { left: 10, top: 300, width: 1280, height: 440 };

// Every widget as {nodeId, name, key, visible, x, y, w, h} (screen pixels),
// read in session `ui` or a new one. Node ids are handed out again on each
// DOM.getDocument, so a widget is matched across reads by its `key` (its name
// and bounds).
async function widgets(session) {
  const ui = session ?? await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await ui.send('DOM.enable');
  await ui.send('CSS.enable');
  const doc = (await ui.send('DOM.getDocument', { depth: 2 })).result.root;
  const out = [];
  const walk = async n => {
    if (n.nodeName === 'Widget') {
      const r = await ui.send('CSS.getMatchedStylesForNode', { nodeId: n.nodeId });
      const p = {};
      for (const rule of r.result?.matchedCSSRules ?? []) {
        for (const prop of rule.rule.style.cssProperties) p[prop.name] = prop.value;
      }
      const a = n.attributes ?? [];
      const w = { nodeId: n.nodeId, name: a[a.indexOf('name') + 1] ?? '',
                  visible: p.visible !== 'false', x: +p.X, y: +p.Y, w: +p.Width,
                  h: +p.Height };
      w.key = `${w.name}@${w.x},${w.y},${w.w}x${w.h}`;
      out.push(w);
    }
    for (const c of n.children ?? []) await walk(c);
  };
  await walk(doc);
  if (!session) ui.close();
  return out;
}

const browserWindow = async () =>
  (await widgets()).find(w => w.name === 'WebUIBrowserWindow');

// Escape to the widget whose key is `key`, found in the session that sends it.
async function escapeTo(key) {
  const ui = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  const widget = (await widgets(ui)).find(w => w.key === key);
  for (const type of widget ? ['keyPressed', 'keyReleased'] : []) {
    await ui.send('DOM.dispatchKeyEvent', { nodeId: widget.nodeId,
        event: { type, keyCode: 27, code: 0, flags: 0, key: 0, isChar: false } });
  }
  ui.close();
}

async function closed(key) {
  for (let i = 0; i < 8; i++) {
    await sleep(250);
    if (!(await widgets()).some(w => w.key === key && w.visible)) return true;
  }
  return false;
}

// Closes every extension popup from its page, as its own close button would.
async function closePopupPages() {
  const list = await (await fetch(`http://127.0.0.1:${CDP_PORT}/json/list`)).json();
  for (const page of list.filter(t => t.type === 'page' &&
                                      t.url.startsWith('chrome-extension://'))) {
    const c = await connect(page.webSocketDebuggerUrl);
    await c.send('Runtime.evaluate', { expression: 'window.close()' });
    c.close();
  }
}

const list = await (await fetch(`http://127.0.0.1:${CDP_PORT}/json/list`)).json();
const target = list.find(t => t.url.startsWith('chrome://webui-browser'));
if (!target) {
  check('the window is the Webium shell', false, 'no chrome://webui-browser target');
  finish();
}
const shell = await connect(target.webSocketDebuggerUrl);

// The button's box in the shell (CSS pixels from the window's top left).
const app = 'document.body.firstElementChild.shadowRoot';
const buttons = {
  extension: `[...${app}.querySelector('#extensionsBar').shadowRoot
      .querySelectorAll('webui-browser-extension')].find(e => e.visible)`,
  extensionsMenu: `${app}.querySelector('#extensionsBar').shadowRoot
      .querySelector('#extensionsMenuButton')`,
  siteInfo: `${app}.querySelector('#locationIconButton')`,
};
async function boxOf(expr) {
  const r = await shell.send('Runtime.evaluate', { returnByValue: true,
      expression: `(() => { const e = ${expr}; if (!e) return null;
        const b = e.getBoundingClientRect();
        if (!b.width || !b.height) return null;
        return {x: b.x, y: b.y, w: b.width, h: b.height,
                zoom: window.devicePixelRatio, ih: innerHeight}; })()` });
  return r.result?.result?.value ?? null;
}
async function click(box) {
  const x = box.x + box.w / 2, y = box.y + box.h / 2;
  for (const type of ['mouseMoved', 'mousePressed', 'mouseReleased']) {
    await shell.send('Input.dispatchMouseEvent',
        { type, x, y, button: 'left', clickCount: type === 'mouseMoved' ? 0 : 1 });
  }
}

// Clicks `box` and returns the new bubble once its size is stable (the popup
// grows once its page has loaded), or null.
async function openFrom(box) {
  const before = new Set((await widgets()).filter(w => w.visible).map(w => w.key));
  await click(box);
  let last = '';
  for (let i = 0; i < 40; i++) {
    await sleep(250);
    const fresh = (await widgets()).filter(w => w.visible && w.w > 0 && w.h > 0 &&
        w.name !== 'WebUIBrowserWindow' && !before.has(w.key));
    const b = fresh.sort((a, c) => c.w * c.h - a.w * a.h)[0];
    const key = JSON.stringify(b ?? null);
    if (b && key === last) return b;
    last = key;
  }
  return null;
}

// One button in the current window: open its bubble, check where it is, close
// it. `round` names the window in the check names.
async function tryButton(round, name, win) {
  const label = `${round}, ${name}`;
  const box = await boxOf(buttons[name]);
  if (!box) {
    check(`${label}: the button is shown`, false, 'not found');
    return;
  }
  const top = name === 'siteInfo';
  check(`${label}: the button is at the ${top ? 'top' : 'bottom'} of the window`,
        top ? box.y < box.ih / 2 : box.y > box.ih / 2,
        `button y ${Math.round(box.y)} of ${box.ih}`);
  const bubble = await openFrom(box);
  check(`${label}: a bubble opens`, !!bubble, bubble ? `${bubble.name}` : 'none');
  if (!bubble) return;

  const scale = box.zoom || 1;
  const button = { x: win.x + box.x * scale, y: win.y + box.y * scale,
                   w: box.w * scale, h: box.h * scale };
  const midX = button.x + button.w / 2, midY = button.y + button.h / 2;
  const inside = bubble.x >= win.x - SLACK && bubble.y >= win.y - SLACK &&
      bubble.x + bubble.w <= win.x + win.w + SLACK &&
      bubble.y + bubble.h <= win.y + win.h + SLACK;
  // The room on the side the bubble should open to, inside the window.
  const room = top ? win.y + win.h - (button.y + button.h) : button.y - win.y;
  const where = `bubble ${bubble.x},${bubble.y} ${bubble.w}x${bubble.h}; ` +
      `window ${win.x},${win.y} ${win.w}x${win.h}; button ` +
      `${Math.round(button.x)},${Math.round(button.y)} ` +
      `${Math.round(button.w)}x${Math.round(button.h)}; room ${Math.round(room)}`;
  if (top) {
    check(`${label}: the bubble opens below its button`, bubble.y >= midY, where);
  } else {
    check(`${label}: the bubble is above its button`,
          bubble.y + bubble.h <= midY, where);
  }
  check(`${label}: the bubble is inside the window when it fits there`,
        bubble.h > room + SLACK || inside, where);
  // A bubble over its button's centre would take the second click itself.
  // (The click below is a CDP event on the shell's page, which reaches the
  // button whatever covers it, so this check is the one that sees that.)
  check(`${label}: the bubble does not cover its button`,
        !(bubble.x < midX && midX < bubble.x + bubble.w &&
          bubble.y < midY && midY < bubble.y + bubble.h), where);
  if (name === 'extension') {
    // Its largest size is the room on the side it opens to; measured below
    // the button only, it was 62x39 (ExtensionPopup::GetMaxBounds()).
    check(`${label}: the popup is not squeezed`, bubble.w >= 150 && bubble.h >= 150,
          where);
    // A second click on the button closes its popup and doesn't reopen it.
    // With a real pointer the press activates the browser window, which
    // closes the popup, and the shell skips the click because its button was
    // highlighted at pointerdown (HighlightTracker). Headless Ozone never
    // changes activation on a press, so the press goes to the shell, the
    // window is activated as the press would, and then the release follows.
    const x = box.x + box.w / 2, y = box.y + box.h / 2;
    await shell.send('Input.dispatchMouseEvent',
        { type: 'mousePressed', x, y, button: 'left', clickCount: 1 });
    await browserCall('Target.activateTarget', { targetId: page?.id });
    await sleep(100);
    await shell.send('Input.dispatchMouseEvent',
        { type: 'mouseReleased', x, y, button: 'left', clickCount: 1 });
    const gone = await closed(bubble.key);
    await sleep(750);
    const again = (await widgets()).some(w => w.visible && w.name === bubble.name);
    check(`${label}: a second click on the button closes the popup`,
          gone && !again, `closed ${gone}, open again ${again}`);
    if (!gone || again) {
      await closePopupPages();
      await closed(bubble.key);
    }
  } else {
    await escapeTo(bubble.key);
    check(`${label}: Escape closes it`, await closed(bubble.key));
  }
  await sleep(500);
}

// The window's active tab, to activate the window and to find it by.
let page = null;
for (const p of await pages()) {
  if (!p.url.startsWith('chrome://webui-browser') &&
      await evalIn(p, 'document.visibilityState') === 'visible') {
    page = p;
    break;
  }
}
check('the active tab is found', !!page, page?.url ?? 'none');
let win = await browserWindow();
check('the browser window is found', !!win, JSON.stringify(win));
if (!win) finish();

for (const name of ['extension', 'extensionsMenu', 'siteInfo']) {
  await tryButton('default window', name, win);
}

// A short window, away from the screen's edges.
const { result } = await browserCall('Browser.getWindowForTarget',
                                     { targetId: page?.id });
await browserCall('Browser.setWindowBounds',
                  { windowId: result?.windowId, bounds: SHORT });
for (let i = 0; i < 20; i++) {
  await sleep(250);
  win = await browserWindow();
  const box = await boxOf(buttons.extension);
  if (win?.h === SHORT.height && box && box.ih === SHORT.height) break;
}
check('the window is short', win?.h === SHORT.height && win?.y === SHORT.top,
      JSON.stringify(win));
for (const name of ['extension', 'extensionsMenu']) {
  await tryButton('short window', name, win);
}
shell.close();
finish();
