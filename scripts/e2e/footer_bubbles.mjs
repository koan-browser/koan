// Bubbles anchored in the sidebar footer open inside the window, above their
// button (#845): an extension's popup (uBlock Origin's, built in), the
// extensions menu (the puzzle button) and the Profile menu. Each button is
// clicked with a mouse event on the shell, the bubble's widget is read from
// UI DevTools, and it is closed again.
//
// Upstream places these bubbles below their anchor (TOP_RIGHT), and on Linux
// never adjusts a bubble that doesn't fit (PlatformStyle::
// kAdjustBubbleIfOffscreen), so before the fix each opened below the window.
// Koan's hook in ui/views (docs/REBASE.md, "Bubbles anchored in the shell")
// keeps a bubble anchored to a WebUI element inside the element's window.
//
// Runs on the new base's Webium shell: scripts/e2e/run.sh footer_bubbles.
import { CDP_PORT, UI_PORT, check, connect, finish, sleep } from './lib/koan.mjs';

// The widget's bounds include the bubble's shadow, which may reach a little
// past the window's edge or over the button.
const SLACK = 24;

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

const list = await (await fetch(`http://127.0.0.1:${CDP_PORT}/json/list`)).json();
const target = list.find(t => t.url.startsWith('chrome://webui-browser'));
if (!target) {
  check('the window is the Webium shell', false, 'no chrome://webui-browser target');
  finish();
}
const shell = await connect(target.webSocketDebuggerUrl);

// The button's box in the shell (CSS pixels from the window's top left).
const buttons = {
  extension: `[...document.body.firstElementChild.shadowRoot
      .querySelector('#extensionsBar').shadowRoot
      .querySelectorAll('webui-browser-extension')].find(e => e.visible)`,
  extensionsMenu: `document.body.firstElementChild.shadowRoot
      .querySelector('#extensionsBar').shadowRoot
      .querySelector('#extensionsMenuButton')`,
  profile: `document.body.firstElementChild.shadowRoot
      .querySelector('#avatarButton')`,
};
async function boxOf(expr) {
  const r = await shell.send('Runtime.evaluate', { returnByValue: true,
      expression: `(() => { const e = ${expr}; if (!e) return null;
        const b = e.getBoundingClientRect();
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

const window_ = (await widgets()).find(w => w.name === 'WebUIBrowserWindow');
check('the browser window is found', !!window_, JSON.stringify(window_));
if (!window_) finish();

for (const [name, expr] of Object.entries(buttons)) {
  const box = await boxOf(expr);
  if (!box) {
    check(`${name}: the button is in the footer`, false, 'not found');
    continue;
  }
  // The footer: the button's bottom edge is near the window's.
  check(`${name}: the button is at the bottom of the window`,
        box.y > box.ih / 2, `button y ${Math.round(box.y)} of ${box.ih}`);
  const before = new Set((await widgets()).filter(w => w.visible).map(w => w.key));
  await click(box);
  // The popup grows once its page has loaded: wait for two equal reads.
  let bubble = null, last = '';
  for (let i = 0; i < 40; i++) {
    await sleep(250);
    const fresh = (await widgets()).filter(w => w.visible && w.w > 0 && w.h > 0 &&
        w.name !== 'WebUIBrowserWindow' && !before.has(w.key));
    const b = fresh.sort((a, c) => c.w * c.h - a.w * a.h)[0];
    const key = JSON.stringify(b ?? null);
    if (b && key === last) { bubble = b; break; }
    last = key;
  }
  check(`${name}: a bubble opens`, !!bubble, bubble ? `${bubble.name}` : 'none');
  if (!bubble) continue;
  const scale = box.zoom || 1;
  const buttonTop = window_.y + box.y * scale;
  const buttonMid = window_.y + (box.y + box.h / 2) * scale;
  const where = `bubble ${bubble.x},${bubble.y} ${bubble.w}x${bubble.h}; ` +
      `window ${window_.x},${window_.y} ${window_.w}x${window_.h}; ` +
      `button top ${Math.round(buttonTop)}`;
  check(`${name}: the bubble is inside the window`,
        bubble.x >= window_.x - SLACK && bubble.y >= window_.y - SLACK &&
        bubble.x + bubble.w <= window_.x + window_.w + SLACK &&
        bubble.y + bubble.h <= window_.y + window_.h + SLACK, where);
  check(`${name}: the bubble is above its button`,
        bubble.y + bubble.h <= buttonMid, where);
  if (name === 'extension') {
    // Its largest size is the room on the side it opens to; measured below
    // the button only, it was 62x39 (ExtensionPopup::GetMaxBounds()).
    check(`${name}: the popup is not squeezed`, bubble.w >= 150 && bubble.h >= 150,
          where);
  }
  // Escape closes a menu. An extension's popup has the focus in its page,
  // where a synthetic Escape doesn't reach, and a synthetic second click on
  // its button is skipped (the button is highlighted while the popup is
  // open), so the popup's page closes it, as its own close button would.
  await escapeTo(bubble.key);
  let gone = await closed(bubble.key);
  if (!gone) {
    const pages = await (await fetch(`http://127.0.0.1:${CDP_PORT}/json/list`)).json();
    for (const page of pages.filter(t => t.type === 'page' &&
                                         t.url.startsWith('chrome-extension://'))) {
      const c = await connect(page.webSocketDebuggerUrl);
      await c.send('Runtime.evaluate', { expression: 'window.close()' });
      c.close();
    }
    gone = await closed(bubble.key);
  }
  check(`${name}: it closes`, gone);
  await sleep(500);
}
shell.close();
finish();
