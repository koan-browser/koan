// End-to-end test of Zen's URL bar against a real build: the behaviour
// setting (edit in the pill, floating for the keyboard), Ctrl+T opening
// the URL bar instead of a tab (replace-newtab), the pill's look and size,
// its copy-URL button and toast, its site icon (page info) and no page
// actions. Then: the unedited Cmd+L card and the new-tab bar through a window
// switch, a pill edit in compact mode's peeked sidebar, and the multiple-toolbars
// layout (Esc, the
// tab strip's "+" button, Alt+Enter), and last the card in a second, resized
// window (sized and placed from that window, its suggestions inside it, an
// address open in the first window's tab marked "Switch to Tab").
//
// TODO(#51): on macOS, ⌘T is a reserved command that runs before any
// accelerator (koan::MaybeOpenUrlBarForNewTab() in BrowserCommandController
// handles it); this test sends Ctrl+T through the page on Linux, so check ⌘T
// and the menu bar's File > New Tab on a Mac.
//
//   scripts/e2e/run.sh urlbar
//   PREFS='{"koan":{"urlbar":{"behavior":"float"}}}' BEHAVIOR=float \
//     scripts/e2e/run.sh urlbar
//
// BEHAVIOR (default floating-on-type) is the koan.urlbar.behavior the
// profile was started with. With SHOTS=<dir> (see run.sh) it saves
// screenshots of each state there.
import { copyFileSync, readdirSync, statSync } from 'node:fs';
import { half, whole, browserCall, setKoanPref, viewEvent, viewTree, visiblePage, waitFor, ACCEL, IS_MAC,
         sendKey } from './lib/koan.mjs';
import { menuKey } from './lib/mac.mjs';

const UI_PORT = process.env.UI_PORT;
const CDP_PORT = process.env.CDP_PORT;
const BEHAVIOR = process.env.BEHAVIOR || 'floating-on-type';
const SHOTS = process.env.SHOTS;
const sleep = ms => new Promise(r => setTimeout(r, ms));

async function connect(url) {
  const ws = new WebSocket(url);
  let id = 0;
  const pending = new Map();
  ws.onmessage = e => {
    const m = JSON.parse(e.data);
    if (m.id && pending.has(m.id)) { pending.get(m.id)(m); pending.delete(m.id); }
  };
  await new Promise(r => (ws.onopen = r));
  const send = (method, params = {}) => new Promise(resolve => {
    pending.set(++id, resolve);
    ws.send(JSON.stringify({ id, method, params }));
    setTimeout(() => resolve({ timedOut: true }), 5000);
  });
  return { send, close: () => ws.close() };
}

// Every native view as {cls, nodeId, shown, x, y, w, h, ax, ay, root, path,
// p}; `shown` includes the ancestors' visibility, ax/ay are relative to the
// widget's root view (`root`), `path` is the ancestor class names, `p` the
// view's properties.
async function views() {
  const ui = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await ui.send('DOM.enable');
  await ui.send('CSS.enable');
  const doc = (await ui.send('DOM.getDocument', { depth: -1 })).result.root;
  const out = [];
  const walk = async (n, depth, shown, path, parent) => {
    const a = n.attributes ?? [];
    const cls = a[a.indexOf('class') + 1];
    if (depth > 0 && n.nodeName === 'View' && cls) {
      const r = await ui.send('CSS.getMatchedStylesForNode', { nodeId: n.nodeId });
      const p = {};
      for (const rule of r.result?.matchedCSSRules ?? []) {
        for (const prop of rule.rule.style.cssProperties) p[prop.name] = prop.value;
      }
      shown = shown && p.Visible !== 'false';
      const v = { cls, nodeId: n.nodeId, shown, x: +p.X, y: +p.Y, w: +p.Width, h: +p.Height,
                  ax: parent ? parent.ax + +p.X : 0, ay: parent ? parent.ay + +p.Y : 0,
                  path, p };
      v.root = parent ? parent.root : v;
      out.push(v);
      path = [...path, cls];
      parent = v;
    } else if (n.nodeName !== 'View') {
      parent = null;  // A widget or window: its views start a new tree.
    }
    for (const c of n.children ?? []) await walk(c, depth + 1, shown, path, parent);
  };
  await walk(doc, 0, true, [], null);
  ui.close();
  return out;
}

const find = (vs, cls) => vs.find(v => v.cls === cls);
const shown = (vs, cls) => vs.some(v => v.cls === cls && v.shown);

async function uiEvent(view, method, event) {
  const ui = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await ui.send('DOM.enable');
  await ui.send('DOM.getDocument', { depth: -1 });
  await ui.send(method, { nodeId: view.nodeId, event });
  ui.close();
}

async function mouse(view, type) {
  await uiEvent(view, 'DOM.dispatchMouseEvent',
                { type, x: 10, y: 10, button: 'left', wheelDirection: 'none' });
}

async function click(view) {
  await mouse(view, 'mousePressed');
  await mouse(view, 'mouseReleased');
  await sleep(1000);
}

// Clicks `view` through its widget's root view, so the event is hit-tested
// like a real click (menus need that).
async function rootClick(view) {
  const x = whole(view.ax + Math.min(half(view.w), 20));
  const y = whole(view.ay + half(view.h));
  for (const type of ['mousePressed', 'mouseReleased']) {
    await uiEvent(view.root, 'DOM.dispatchMouseEvent',
                  { type, x, y, button: 'left', wheelDirection: 'none' });
  }
  await sleep(1200);
}

async function viewKey(view, keyCode) {
  for (const type of ['keyPressed', 'keyReleased']) {
    await uiEvent(view, 'DOM.dispatchKeyEvent',
                  { type, keyCode, code: 0, flags: 0, key: 0, isChar: false });
  }
  await sleep(800);
}

// Sends a key through the window holding the omnibox (its focus manager,
// then the focused view and its event handlers), like a real key press.
// flags: ui::EventFlags (Ctrl = 4).
async function windowKey(keyCode, flags = 0) {
  const ui = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await ui.send('DOM.enable');
  const doc = (await ui.send('DOM.getDocument', { depth: -1 })).result.root;
  const has = (n, cls) => {
    const a = n.attributes ?? [];
    return a[a.indexOf('class') + 1] === cls || (n.children ?? []).some(c => has(c, cls));
  };
  const findWidget = n => n.nodeName === 'Widget' && has(n, 'OmniboxViewViews') ? n
      : (n.children ?? []).map(findWidget).find(Boolean);
  const widget = findWidget(doc);
  for (const type of ['keyPressed', 'keyReleased']) {
    await ui.send('DOM.dispatchKeyEvent', { nodeId: widget.nodeId,
        event: { type, keyCode, code: 0, flags, key: 0, isChar: false } });
  }
  ui.close();
  await sleep(800);
}

// The first node of class `cls` in a UI DevTools document. Node ids are
// handed out in tree order on each DOM.getDocument, so views added earlier
// in the tree (the floating bar's backdrop) shift them: look a node up in
// the same session that uses it.
const nodeOf = (n, cls) => {
  const a = n.attributes ?? [];
  if (n.nodeName === 'View' && a[a.indexOf('class') + 1] === cls) return n.nodeId;
  for (const c of n.children ?? []) {
    const id = nodeOf(c, cls);
    if (id) return id;
  }
  return null;
};

// Sends `events` to the first view of class `cls`.
async function toClass(cls, method, events) {
  const ui = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await ui.send('DOM.enable');
  const doc = (await ui.send('DOM.getDocument', { depth: -1 })).result.root;
  const nodeId = nodeOf(doc, cls);
  for (const event of events) await ui.send(method, { nodeId, event });
  ui.close();
}

// The properties of the first view of each class in `classes`, quickly
// (views() reads every view's).
async function propsOf(classes) {
  const ui = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await ui.send('DOM.enable');
  await ui.send('CSS.enable');
  const doc = (await ui.send('DOM.getDocument', { depth: -1 })).result.root;
  const out = {};
  for (const cls of classes) {
    const r = await ui.send('CSS.getMatchedStylesForNode', { nodeId: nodeOf(doc, cls) });
    out[cls] = {};
    for (const rule of r.result?.matchedCSSRules ?? []) {
      for (const prop of rule.rule.style.cssProperties) out[cls][prop.name] = prop.value;
    }
  }
  ui.close();
  return out;
}

// Each widget's bounds on the screen (a Widget node's X, Y, Width and Height
// in UI DevTools: Widget::GetRestoredBounds()), numbered as viewTree()
// numbers them.
async function widgetRects() {
  const ui = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await ui.send('DOM.enable');
  await ui.send('CSS.enable');
  const doc = (await ui.send('DOM.getDocument', { depth: -1 })).result.root;
  const out = {};
  let widget = 0;
  const walk = async n => {
    if (n.nodeName === 'Widget') {
      const r = await ui.send('CSS.getMatchedStylesForNode', { nodeId: n.nodeId });
      const p = {};
      for (const rule of r.result?.matchedCSSRules ?? []) {
        for (const prop of rule.rule.style.cssProperties) p[prop.name] = +prop.value;
      }
      out[++widget] = { x: p.X, y: p.Y, w: p.Width, h: p.Height };
    }
    for (const c of n.children ?? []) await walk(c);
  };
  await walk(doc);
  ui.close();
  return out;
}

// Types into a textfield the way an input method would. The first
// keystroke may float the bar, which moves the textfield's node: each
// character finds it again.
async function type(view, text) {
  for (const ch of text) {
    await toClass(view.cls, 'DOM.dispatchKeyEvent',
                  [{ type: 'keyPressed', keyCode: 0, code: 0, flags: 0,
                     key: ch.codePointAt(0), isChar: true }]);
  }
  await sleep(1000);
}

async function pages() {
  return (await (await fetch(`http://127.0.0.1:${CDP_PORT}/json/list`)).json())
      .filter(t => t.type === 'page');
}

// The tab that is showing.
const activePage = async () => (await visiblePage()) ?? (await pages())[0];

// Sends a key press to the active page. Modifiers: Alt=1 Ctrl=2 Shift=8.
async function key(code, modifiers, keyName = '') {
  const page = await activePage();
  const c = await connect(page.webSocketDebuggerUrl);
  await sendKey(c, code, modifiers, keyName);
  c.close();
  await sleep(1200);
}

async function evalIn(page, expression) {
  const c = await connect(page.webSocketDebuggerUrl);
  const r = await c.send('Runtime.evaluate', { expression, returnByValue: true, awaitPromise: true });
  c.close();
  return r.result?.result?.value;
}

// Reads the clipboard by pasting (Ctrl+V) into a fresh textarea on the page.
async function clipboard() {
  const page = await activePage();
  await evalIn(page, `(() => {
    const t = document.createElement('textarea');
    t.id = 'koan-paste';
    document.body.append(t);
    t.focus();
  })()`);
  await key(86, ACCEL, 'v');
  return evalIn(page, `(() => { const t = document.getElementById('koan-paste');
                                const v = t.value; t.remove(); return v; })()`);
}

// Copies the window's latest off-screen frame (the largest dump file).
function shot(name) {
  if (!SHOTS) return;
  const dir = `${SHOTS}/frames`;
  const frames = readdirSync(dir).filter(f => f.endsWith('.png'))
      .map(f => `${dir}/${f}`).sort((a, b) => statSync(b).size - statSync(a).size);
  if (frames.length) copyFileSync(frames[0], `${SHOTS}/urlbar-${BEHAVIOR}-${name}.png`);
}

let failures = 0;
function check(name, ok, detail = '') {
  console.log(`${ok ? 'PASS' : 'FAIL'}  ${name}${detail ? `  (${detail})` : ''}`);
  if (!ok) failures++;
}

const CTRL = 2, ALT = 1;
// ui::EventFlags, for windowKey(); EF_ACCEL is the platform's shortcut
// modifier (Cmd on macOS: EF_COMMAND_DOWN), as ACCEL for page keys.
const EF_ALT = 8, EF_ACCEL = IS_MAC ? 16 : 4;
const VK = { T: 84, ESC: 27, ENTER: 13, S: 83 };
// The browser view's width: 1280 in run.sh's window, less on a Mac screen
// that can't fit it (the suite's 1280-wide window comes up 1249 wide there).
const WINDOW_WIDTH = find(await views(), 'BrowserView')?.w || 1280;
const WINDOW_HEIGHT = find(await views(), 'BrowserView')?.h || 800;
// Zen's look (ZenUIManager.mjs updateTabsToolbar): min(window width / 1.5,
// 750), centred. (shadcn's, the default look: 55% of the window, checked
// after Ctrl+T.)
const FLOAT_WIDTH = Math.min(Math.floor(WINDOW_WIDTH * 2 / 3), 750);
// Zen's input row in the card (--urlbar-container-height, 62pt).
const INPUT_ROW = 62;

const bar = vs => find(vs, 'TopContainerView');
const isFloating = vs => bar(vs)?.w === FLOAT_WIDTH &&
    bar(vs).x === Math.floor((WINDOW_WIDTH - FLOAT_WIDTH) / 2) && shown(vs, 'KoanUrlBarBackdrop');
const omniboxText = vs => find(vs, 'OmniboxViewViews')?.p.Text ?? '';
// The bar edits over the pill: inside it, kept clear of the window's edge by
// as much as Chromium's suggestions frame reaches past the field (its
// alignment inset and shadow, #349), so the pill's start or a little in.
const overPill = (vs, pill) => !!bar(vs) && !!pill && bar(vs).x >= pill.x &&
    bar(vs).x <= pill.x + 24 && bar(vs).x < pill.x + pill.w;

// Zen: one Esc closes the bar.
const closeBar = () => windowKey(VK.ESC);

// The pill, the card and the suggestions in it checked here are Zen's look:
// set it, as the default look is shadcn's (#296).
await setKoanPref('koan.look.style', 'zen');

// --- The pill ----------------------------------------------------------------
let vs = await views();
const pill = find(vs, 'KoanUrlPill');
const pillLabel = vs.find(v => v.cls === 'Label' && v.path.at(-1) === 'KoanUrlPill');
check('The pill shows the site, like Zen', pillLabel?.p.Text === 'example.com',
      JSON.stringify(pillLabel?.p.Text));
// (The site button is a KoanSiteButton, an image button.)
const pillButtons = () => vs.filter(v => v.path.at(-1) === 'KoanUrlPill' &&
    (v.cls === 'ImageButton' || v.cls === 'KoanSiteButton'));
const pillButton = name => pillButtons().find(b => b.p.TooltipText === name);
// Zen's pill (zen-mac-spec.md 2A, 4.1): the sidebar's width less 8 on either
// side, 36 high; the identity button (the favicon) first, 4 in.
const nav = find(vs, 'KoanSidebarNavView');
check('The pill is 36 high, 8 in from the sidebar\'s edges',
      pill?.h === 36 && pill.x === 8 && pill.w === nav?.w - 16,
      `${pill?.w}x${pill?.h} at ${pill?.x} in ${nav?.w}`);
const site = pillButtons()[0];
check('...with the site\'s icon at its start (Zen\'s identity box), no tune button',
      site?.p.TooltipText === 'Site information' && site.shown && site.x === 4 &&
          site.w === 26 && pillLabel && pillLabel.x > site.x + site.w,
      pillButtons().map(b => `${b.p.TooltipText}@${b.x}`).join(' '));
// Zen's copy and site data buttons (a page action and an identity-box
// button, zen-omnibox.css) are transparent until the sidebar is hovered, but
// keep their place (Tab and screen readers reach them); the site data button
// (the sliders) last (#400).
const SITE_DATA = 'Site information and extensions';
check('...and the copy and site data buttons at the end, transparent until hovered',
      pillButtons().length === 3 &&
          ['Copy URL', SITE_DATA].every(name => pillButton(name)?.shown &&
              pillButton(name).p.opacity === '0' && pillButton(name).x > pillLabel.x) &&
          pillButton(SITE_DATA).x > pillButton('Copy URL').x,
      pillButtons().map(b => `${b.p.TooltipText}:${b.shown}:${b.p.opacity}`).join(' '));
check('The pill is not hovered at rest', pill?.p.Hovered === 'false', pill?.p.Hovered);
await mouse(pill, 'mouseEntered');
await sleep(500);
vs = await views();
check('Hovering the pill lightens it (Zen\'s hover background)',
      find(vs, 'KoanUrlPill')?.p.Hovered === 'true', find(vs, 'KoanUrlPill')?.p.Hovered);
const copy = pillButton('Copy URL');
check('Hovering the pill shows the copy-URL button', copy?.shown && copy.p.opacity === '1',
      `${copy?.p.TooltipText} ${copy?.p.opacity}`);
await click(copy);
vs = await views();
const toast = find(vs, 'KoanToastView');
check('...which shows Zen\'s toast', toast?.shown, toast && `${toast.w}x${toast.h}`);
shot('toast');
const copied = await clipboard();
check('...and copies the URL', copied === 'https://example.com/', JSON.stringify(copied));
await sleep(3000);
vs = await views();
check('The toast goes away by itself', !shown(vs, 'KoanToastView'));
await mouse(find(vs, 'KoanUrlPill'), 'mouseExited');

await click(pillButton('Site information'));
vs = await views();
check('The site\'s icon opens the page info bubble', shown(vs, 'PageInfoBubbleView'));
const closeInfo = vs.find(v => v.path.includes('PageInfoBubbleView') && v.shown &&
    /close/i.test(`${v.p.TooltipText ?? ''} ${v.p.AccessibleName ?? ''}`));
if (closeInfo) await click(closeInfo);

// Zen's site data button (the sliders) toggles the same site panel, Zen's
// header row on top (#701).
vs = await views();
if (pillButton(SITE_DATA)) {
  await click(pillButton(SITE_DATA));
  vs = await views();
  check('The sliders button opens the site panel, with Zen\'s header row',
        shown(vs, 'PageInfoBubbleView') && shown(vs, 'KoanSitePanelActionsView'));
  check('...whose Extensions row is there',
        vs.some(v => v.shown && v.path.includes('PageInfoMainView') &&
            v.p.TooltipText === 'Extensions'));
  await click(pillButton(SITE_DATA));
  vs = await views();
  check('...and a second click closes it', !shown(vs, 'PageInfoBubbleView'));
} else {
  check('The pill has the sliders button', false);
}

// --- Editing (the behaviour setting) ------------------------------------------
vs = await views();
await click(find(vs, 'KoanUrlPill'));
vs = await views();
const pillNow = find(vs, 'KoanUrlPill');
if (BEHAVIOR === 'float') {
  check('Clicking the pill floats the URL bar ("float")', isFloating(vs),
        `${bar(vs)?.w}x${bar(vs)?.h} at ${bar(vs)?.x},${bar(vs)?.y}`);
} else {
  check('Clicking the pill edits the address in the pill',
        overPill(vs, pillNow) && bar(vs).x + bar(vs).w === pillNow.x + pillNow.w &&
            !isFloating(vs),
        `bar ${bar(vs)?.x}+${bar(vs)?.w}, pill ${pillNow.x}+${pillNow.w}`);
  check('...with the address to edit', omniboxText(vs).includes('example.com'),
        JSON.stringify(omniboxText(vs)));
  // Zen (browser.urlbar.clickSelectsAll): all of it selected, so typing
  // replaces it.
  const pillSel = (find(vs, 'OmniboxViewViews')?.p.SelectedRange ?? '').match(/\d+/g)?.map(Number) ?? [];
  check('...all of it selected, so typing replaces it',
        Math.min(...pillSel) === 0 && Math.max(...pillSel) === omniboxText(vs).length,
        `${find(vs, 'OmniboxViewViews')?.p.SelectedRange} of ${omniboxText(vs).length}`);
  const toolbarChildren = vs.filter(v => v.path.at(-1) === 'ToolbarView' && v.shown);
  check('...showing just the location bar',
        toolbarChildren.length === 1 && toolbarChildren[0].cls === 'LocationBarView',
        toolbarChildren.map(v => v.cls).join(' '));
  // Zen's URL bar has no page actions (Chromium's site settings, install,
  // bookmark star, content settings).
  const pageActions = vs.filter(v => v.shown && v.w > 0 && v.path.includes('LocationBarView') &&
      /^(PageActionView|PageActionIconView|ContentSettingImageView|StarView|PwaInstallView)$/.test(v.cls));
  check('...with none of Chromium\'s page actions', pageActions.length === 0,
        pageActions.map(v => `${v.cls}:${v.p.TooltipText ?? ''}`).join(' '));
  // ...nor its AI Mode button or hint, and Zen's "Search..." placeholder.
  const aiMode = vs.filter(v => v.shown && v.w > 0 && v.path.includes('LocationBarView') &&
      (/^AiMode/.test(v.cls) ||
       /AI Mode/.test(`${v.p.TooltipText ?? ''} ${v.p.AccessibleName ?? ''} ${v.p.Text ?? ''}`)));
  check('...and no AI Mode button or hint', aiMode.length === 0,
        aiMode.map(v => `${v.cls}:${v.p.TooltipText ?? v.p.Text ?? ''}`).join(' '));
  const placeholder = find(vs, 'OmniboxViewViews')?.p.PlaceholderText;
  check('...with Zen\'s placeholder', placeholder === undefined || placeholder === 'Search...',
        JSON.stringify(placeholder));
  shot('in-pill');
}
await type(find(vs, 'OmniboxViewViews'), 'wiki');
vs = await views();
if (BEHAVIOR === 'float') {
  check('Typing keeps the floating URL bar, centred and Zen-sized', isFloating(vs),
        `${bar(vs)?.w}x${bar(vs)?.h} at ${bar(vs)?.x},${bar(vs)?.y}`);
} else {
  // Zen's test_Click_Shoudnt_FLoat_Urlbar: a mouse press never floats the
  // bar, not even once you type (#openPopover decides once, when it opens).
  check('Typing keeps the bar in place, widened over the page (a click never floats it)',
        overPill(vs, pillNow) && bar(vs).x + bar(vs).w > pillNow.x + pillNow.w &&
            !isFloating(vs),
        `${bar(vs)?.w}x${bar(vs)?.h} at ${bar(vs)?.x},${bar(vs)?.y}`);
  // #349: the suggestions (Chromium's frame, a child window on macOS) started
  // 14pt left of the window: the frame reaches past the field by its
  // alignment inset and shadow, and the field was 8pt from the edge.
  const tree = await waitFor(async () => {
    const t = await viewTree();
    return t.some(v => v.cls === 'RoundedOmniboxResultsFrame' && v.shown && v.h > 0) && t;
  });
  const rects = await widgetRects();
  const frame = tree && tree.find(v => v.cls === 'RoundedOmniboxResultsFrame' && v.shown && v.h > 0);
  const browserWidget = tree && tree.find(v => v.cls === 'BrowserView')?.widget;
  const popup = frame && rects[frame.widget];
  const win = browserWidget && rects[browserWidget];
  check('...and its suggestions stay inside the window',
        !!popup && !!win && popup.x >= win.x && popup.x + popup.w <= win.x + win.w,
        `popup ${JSON.stringify(popup)}, window ${JSON.stringify(win)}`);
}
shot('typing');
await closeBar();
vs = await views();
check('Esc closes it, and the toolbar is back to normal',
      bar(vs)?.w === WINDOW_WIDTH && !shown(vs, 'KoanUrlBarBackdrop') &&
      vs.filter(v => v.path.at(-1) === 'ToolbarView' && v.shown).length > 1,
      `width ${bar(vs)?.w}`);
check('...and the pill shows the site again',
      vs.find(v => v.cls === 'Label' && v.path.at(-1) === 'KoanUrlPill')?.p.Text === 'example.com');

// --- Ctrl+T: the URL bar in place of a new tab ---------------------------------
const tabsBefore = (await pages()).length;
await key(VK.T, ACCEL, 't');
vs = await views();
const newTabPlaced = BEHAVIOR === 'normal' ? overPill(vs, pillNow) : isFloating(vs);
check('Ctrl+T opens the URL bar' + (BEHAVIOR === 'normal' ? ' in the pill' : ', floating'),
      newTabPlaced, `${bar(vs)?.w}x${bar(vs)?.h} at ${bar(vs)?.x},${bar(vs)?.y}`);
check('...empty', omniboxText(vs) === '', JSON.stringify(omniboxText(vs)));
check('...without creating a tab', (await pages()).length === tabsBefore);
// The card (Zen's look) shows "Search..." in the empty input even while it is
// focused, a flat surface without the location bar's focus ring (a native
// view property, not checked here).
if (BEHAVIOR !== 'normal') {
  check('...with the "Search..." placeholder',
        find(vs, 'OmniboxViewViews')?.p.PlaceholderText === 'Search...',
        JSON.stringify(find(vs, 'OmniboxViewViews')?.p.PlaceholderText));
}
shot('new-tab');
// Open items from the #58 review, reported, not checked: the caption
// buttons under the floating bar's backdrop (a later sibling, so above them).
if (BEHAVIOR !== 'normal') {
  const backdrop = find(vs, 'KoanUrlBarBackdrop');
  const caption = vs.filter(v => v.shown && v.w > 0 &&
      (v.cls === 'FrameCaptionButton' ||
       (v.cls === 'ImageButton' && /FrameView$/.test(v.path.at(-1) ?? ''))));
  console.log(`INFO  caption buttons while floating: ${caption.length}, ` +
      caption.map(c => `${c.cls}@${c.ax},${c.ay}`).join(' ') +
      `; backdrop ${backdrop?.ax},${backdrop?.ay} ${backdrop?.w}x${backdrop?.h}`);
}
// Holding Ctrl+T: like Chrome's New Tab, a repeated key does nothing.
const EF_IS_REPEAT = 1 << 17;
await windowKey(VK.T, EF_ACCEL | EF_IS_REPEAT);
vs = await views();
check('A repeated Ctrl+T (key held) leaves it open', bar(vs)?.w < WINDOW_WIDTH,
      `width ${bar(vs)?.w}`);
// Only a plain Esc closes it.
await windowKey(VK.ESC, EF_ACCEL);
vs = await views();
check('...and so does Ctrl+Esc', bar(vs)?.w < WINDOW_WIDTH, `width ${bar(vs)?.w}`);
await key(VK.T, ACCEL, 't');
vs = await views();
check('Ctrl+T again closes it', bar(vs)?.w === WINDOW_WIDTH &&
      (await pages()).length === tabsBefore, `width ${bar(vs)?.w}`);

// The shadcn look's card (KoanUrlBarController::CardBounds()): shadcn's
// command dialog, 55% of the window wide, centred, a little above the middle.
// Its suggestions stay in Chromium's popup frame (ZEN_PARITY, "Floating URL
// bar look"), so the card checks below are Zen's only.
if (BEHAVIOR !== 'normal') {
  await setKoanPref('koan.look.style', 'shadcn');
  await key(VK.T, ACCEL, 't');
  vs = await views();
  const width = Math.floor(WINDOW_WIDTH * 55 / 100);
  check('In the shadcn look, Ctrl+T opens its command card: 55% of the window, centred, ' +
            'above the middle',
        bar(vs)?.w === width && bar(vs).x === Math.floor((WINDOW_WIDTH - width) / 2) &&
            bar(vs).y > 0 && bar(vs).y + bar(vs).h / 2 < WINDOW_HEIGHT / 2 &&
            omniboxText(vs) === '',
        `${bar(vs)?.w}x${bar(vs)?.h} at ${bar(vs)?.x},${bar(vs)?.y}`);
  await closeBar();
  await setKoanPref('koan.look.style', 'zen');
  vs = await views();
  check('...and Esc closes it, without a tab', bar(vs)?.w === WINDOW_WIDTH &&
        (await pages()).length === tabsBefore, `width ${bar(vs)?.w}`);
}

// The sidebar's "+ New Tab" row does the same as Ctrl+T.
await click(find(await views(), 'KoanNewTabRow'));
vs = await views();
check('The New Tab row opens the URL bar too, without a tab',
      (BEHAVIOR === 'normal' ? overPill(vs, pillNow) : isFloating(vs)) &&
          omniboxText(vs) === '' && (await pages()).length === tabsBefore,
      `${bar(vs)?.w} at ${bar(vs)?.x}, ${(await pages()).length} tab(s)`);
await closeBar();

await key(VK.T, ACCEL, 't');
vs = await views();
await type(find(vs, 'OmniboxViewViews'), 'koan');
if (BEHAVIOR !== 'normal') {
  // Zen's card is one panel (#urlbar[breakout-extend]): the input row with
  // the suggestions under it, one surface, one shadow. Chromium's popup frame
  // has no surface, shadow or location bar cutout of its own there; it is
  // exactly the card's part under the 62pt input row, and the card grows to
  // hold it. (A second, darker card showed above and around the suggestions
  // when the popup kept its own frame around the location bar.)
  const withPopup = await waitFor(async () => {
    const now = await views();
    const frame = find(now, 'RoundedOmniboxResultsFrame');
    return frame?.shown && frame.h > 0 && bar(now)?.h > INPUT_ROW ? now : null;
  });
  vs = withPopup ?? await views();
  const frame = find(vs, 'RoundedOmniboxResultsFrame');
  const decoration = find(vs, 'KoanUrlBarCardDecoration');
  check('The suggestions are in the card: as wide as it, under its input row',
        !!withPopup && frame.w === bar(vs).w && bar(vs).h === INPUT_ROW + frame.h,
        `card ${bar(vs)?.w}x${bar(vs)?.h}, popup ${frame?.w}x${frame?.h}`);
  check('...and the card\'s surface covers all of it, the input row\'s top too',
        decoration?.shown && decoration.x === 0 && decoration.y === 0 &&
            decoration.w === bar(vs)?.w && decoration.h === bar(vs)?.h,
        `${decoration?.x},${decoration?.y} ${decoration?.w}x${decoration?.h}`);
  shot('suggestions');

  // Deleted back to empty (the open tabs and top sites come back: Koan asks
  // for them in the next task) and typed again at once: the suggestions are
  // back, and stay. On macOS a popup opened while the previous one was still
  // fading out was torn down with it, and none showed again until the bar
  // closed (omnibox_popup_view_views.cc.patch): the card's list, the typed
  // suggestions, an open tab's "Switch to Tab".
  const backspace = { type: 'keyPressed', keyCode: 8, code: 0, flags: 0, key: 8, isChar: false };
  await toClass('OmniboxViewViews', 'DOM.dispatchKeyEvent', Array(4).fill(backspace));
  await type(find(await views(), 'OmniboxViewViews'), 'koan');
  const popupShown = now => now.find(
      v => v.cls === 'RoundedOmniboxResultsFrame' && v.shown && v.h > 0);
  vs = await views();
  check('...deleted back to empty and typed again at once, the suggestions are back',
        omniboxText(vs) === 'koan' && !!popupShown(vs) &&
            vs.some(v => v.cls === 'OmniboxResultView' && v.shown),
        `${JSON.stringify(omniboxText(vs))}, popup ` +
            `${popupShown(vs) ? `${popupShown(vs).w}x${popupShown(vs).h}` : 'none'}`);
}
if (BEHAVIOR === 'normal') {
  await closeBar();
} else {
  await click(find(vs, 'KoanUrlBarBackdrop'));
}
vs = await views();
check('A click outside (or Esc) closes it without creating a tab',
      bar(vs)?.w === WINDOW_WIDTH && (await pages()).length === tabsBefore,
      `width ${bar(vs)?.w}, ${(await pages()).length} tab(s)`);
check('...and the pill shows the page again',
      vs.find(v => v.cls === 'Label' && v.path.at(-1) === 'KoanUrlPill')?.p.Text === 'example.com');
if (BEHAVIOR !== 'normal') {
  await key(VK.T, ACCEL, 't');
  vs = await views();
  check('Ctrl+T within 45 s brings the unfinished search back', omniboxText(vs) === 'koan',
        JSON.stringify(omniboxText(vs)));
  await closeBar();
}

const firstUrl = (await pages())[0].url;
await key(VK.T, ACCEL, 't');
vs = await views();
const omnibox = find(vs, 'OmniboxViewViews');
// Ctrl+A: replace any unfinished search.
await windowKey(65, EF_ACCEL);
await type(omnibox, 'example.com/?typed');
await viewKey(omnibox, VK.ENTER);
await sleep(1000);
const after = await pages();
check('Opening a result opens it in a new tab', after.length === tabsBefore + 1 &&
      after.some(p => p.url.endsWith('?typed')), after.map(p => p.url).join(' '));
check('...and leaves the page it was opened from alone',
      after.some(p => p.url === firstUrl), firstUrl);
vs = await views();
check('...and the URL bar is closed', bar(vs)?.w === WINDOW_WIDTH, `width ${bar(vs)?.w}`);

// --- Compact mode: the pill of a peeked sidebar floats the bar --------------
// Chromium collapses an expanded-on-hover sidebar while the omnibox's
// suggestions are open, which would take the pill away mid-edit: with the
// sidebar hidden, the bar floats from the start, in every behaviour.
await key(VK.S, ACCEL, 's');
await key(VK.S, ACCEL | ALT, 's');
// Not views(): reading every view's properties takes long enough for the
// peek to end.
const peeked = (await propsOf(['VerticalTabStripRegionView'])).VerticalTabStripRegionView.Width;
await toClass('KoanUrlPill', 'DOM.dispatchMouseEvent',
              ['mousePressed', 'mouseReleased'].map(type =>
                  ({ type, x: 10, y: 10, button: 'left', wheelDirection: 'none' })));
await sleep(1000);
vs = await views();
check('Compact mode: the pill of a peeked sidebar opens the URL bar floating',
      +peeked >= 200 && isFloating(vs),
      `peeked ${peeked}, bar ${bar(vs)?.x}+${bar(vs)?.w}`);
await type(find(vs, 'OmniboxViewViews'), 'wiki');
vs = await views();
check('...and typing keeps it there', isFloating(vs) && omniboxText(vs) === 'wiki',
      `${JSON.stringify(omniboxText(vs))}, bar ${bar(vs)?.x}+${bar(vs)?.w}`);
await closeBar();
// Open item from the #58 review, reported, not checked: the site panel
// opened from a peeked sidebar, and whether the sidebar stays under it.
await key(VK.S, ACCEL | ALT, 's');
{
  const ui = await connect(`ws://127.0.0.1:${UI_PORT}/0`);
  await ui.send('DOM.enable');
  const doc = (await ui.send('DOM.getDocument', { depth: -1 })).result.root;
  const pillNode = (function findPill(n) {
    const a = n.attributes ?? [];
    if (n.nodeName === 'View' && a[a.indexOf('class') + 1] === 'KoanUrlPill') return n;
    for (const c of n.children ?? []) { const f = findPill(c); if (f) return f; }
    return null;
  })(doc);
  // The site's icon (a KoanSiteButton, first): not the last button, the site
  // data button (#400), whose panel would stay open and keep the next steps'
  // Cmd+L from the omnibox.
  const siteButton = (pillNode?.children ?? []).find(c =>
      (c.attributes ?? []).includes('KoanSiteButton'));
  for (const type of ['mousePressed', 'mouseReleased']) {
    await ui.send('DOM.dispatchMouseEvent', { nodeId: siteButton?.nodeId,
        event: { type, x: 10, y: 10, button: 'left', wheelDirection: 'none' } });
  }
  ui.close();
}
await sleep(4500);
vs = await views();
console.log(`INFO  site panel from a peeked sidebar, 4.5 s later: bubble ` +
    `${shown(vs, 'PageInfoBubbleView')}, sidebar ${find(vs, 'VerticalTabStripRegionView')?.w}`);
const closeInfoPeeked = vs.find(v => v.path.includes('PageInfoBubbleView') && v.shown &&
    /close/i.test(`${v.p.TooltipText ?? ''} ${v.p.AccessibleName ?? ''}`));
if (closeInfoPeeked) await click(closeInfoPeeked);
await key(VK.S, ACCEL, 's');

// --- Cmd+L keeps the same card after switching away and back (#427) -------------
// No typing: this opens on-focus suggestions rather than ordinary
// autocomplete. A closed popup exposes Chromium's pill-shaped input/focus
// ring, so check the card's surface and geometry too, not just its text.
if (BEHAVIOR !== 'normal') {
  const page = await visiblePage();
  const { windowId: focusWindow } = (await browserCall('Browser.getWindowForTarget',
      { targetId: page.id })).result ?? {};
  const popup = now => now.find(v =>
      v.cls === 'RoundedOmniboxResultsFrame' && v.shown && v.h > 0);
  for (const style of ['zen', 'shadcn']) {
    await setKoanPref('koan.look.style', style);
    // A real Cmd+L on the Mac (the main menu's key equivalent: a CDP key
    // doesn't always reach it, lib/mac.mjs menuKey()).
    if (!IS_MAC || !(await menuKey(await visiblePage(), 'l', 'c', async () => {}, 1200))) {
      await key(76, ACCEL, 'l');
    }
    {
      const now = await views();
      console.log(`INFO  after Cmd+L (${style}): backdrop ${shown(now, 'KoanUrlBarBackdrop')}, card ` +
                  `${shown(now, 'KoanUrlBarCardDecoration')}, popup ${!!popup(now)}, bar ` +
                  `${bar(now)?.w}x${bar(now)?.h}`);
    }
    const before = await waitFor(async () => {
      const now = await views();
      return popup(now) && now;
    });
    check(`Cmd+L before switching (${style}): the card and on-focus popup are visible`,
          !!before && !!omniboxText(before) && shown(before, 'KoanUrlBarCardDecoration') &&
              shown(before, 'KoanUrlBarBackdrop'));
    shot(`cmd-l-${style}-before-switch`);
    await browserCall('Browser.setWindowBounds',
        { windowId: focusWindow, bounds: { windowState: 'minimized' } });
    await sleep(1000);
    await browserCall('Browser.setWindowBounds',
        { windowId: focusWindow, bounds: { windowState: 'normal' } });
    await browserCall('Target.activateTarget', { targetId: page.id });
    const after = await waitFor(async () => {
      const now = await views();
      return popup(now) && now;
    });
    const restored = after ?? await views();
    const card = bar(restored);
    const surface = find(restored, 'KoanUrlBarCardDecoration');
    check(`Cmd+L after switching (${style}): the same card returns, not a rounded input`,
          !!before && !!after && omniboxText(restored) === omniboxText(before) &&
              card?.x === bar(before)?.x && card?.y === bar(before)?.y &&
              card?.w === bar(before)?.w &&
              shown(restored, 'KoanUrlBarBackdrop') && surface?.shown &&
              surface.x === 0 && surface.y === 0 &&
              surface.w === card.w && surface.h === card.h &&
              (style !== 'zen' || card.h === INPUT_ROW + popup(restored).h),
          `card ${card?.w}x${card?.h} at ${card?.x},${card?.y}, popup ${!!after}, ` +
              `${JSON.stringify(before && omniboxText(before))} -> ` +
              `${JSON.stringify(omniboxText(restored))}`);
    shot(`cmd-l-${style}-after-switch`);
    await closeBar();
  }
  await setKoanPref('koan.look.style', 'zen');
}

// --- Switching away from the window keeps the new-tab bar ----------------------
// Like Zen: Alt-Tab and back, and what was typed is still there, for a new
// tab. Minimizing deactivates the window here (headless Ozone).
let tabsNow = (await pages()).length;
let current = await visiblePage();
await key(VK.T, ACCEL, 't');
await type(find(await views(), 'OmniboxViewViews'), 'example.com/?away');
const { windowId } = (await browserCall('Browser.getWindowForTarget',
    { targetId: current.id })).result ?? {};
await browserCall('Browser.setWindowBounds', { windowId, bounds: { windowState: 'minimized' } });
await sleep(1000);
await browserCall('Browser.setWindowBounds', { windowId, bounds: { windowState: 'normal' } });
await browserCall('Target.activateTarget', { targetId: current.id });
await sleep(1500);
vs = await views();
check('Switching away and back keeps the new-tab bar and what was typed',
      omniboxText(vs) === 'example.com/?away' &&
          (BEHAVIOR === 'normal' ? bar(vs)?.w < WINDOW_WIDTH : isFloating(vs)),
      `${JSON.stringify(omniboxText(vs))}, ${bar(vs)?.w} at ${bar(vs)?.x}`);
await viewKey(find(vs, 'OmniboxViewViews'), VK.ENTER);
let now = await waitFor(async () => {
  const p = await pages();
  return p.length === tabsNow + 1 && p;
});
check('...and Enter still opens it in a new tab, leaving the page alone',
      now && now.some(p => p.url.endsWith('?away')) && now.some(p => p.id === current.id &&
                                                              p.url === current.url),
      (now || await pages()).map(p => p.url).join(' '));

// --- Multiple toolbars ----------------------------------------------------------
// The omnibox stays in the toolbar; Ctrl+T and the app menu's New tab (the
// New Tab command, or Chromium's kActionNewTab with the action-based menu)
// still open it for a new tab.
check('Multiple toolbars', await setKoanPref('koan.single_toolbar', false) === true);
tabsNow = (await pages()).length;
current = await visiblePage();
vs = await views();
// The toolbar's width in this layout (the sidebar takes the rest).
const toolbarWidth = bar(vs)?.w;
const menuButton = vs.find(v => /AppMenuButton$/.test(v.cls) && v.shown);
if (menuButton) await rootClick(menuButton);
const items = (await views()).filter(v => v.cls === 'MenuItemView' && v.shown && v.h > 0)
    .sort((a, b) => a.ay - b.ay);
// UI DevTools can't read a menu item's label; New tab is the first item
// unless Chrome put a notice (update, default browser) above it.
const newTabItem = items.find(v => /^new tab$/i.test(v.p.AccessibleName ?? '')) ?? items[0];
if (newTabItem) await rootClick(newTabItem);
vs = await views();
check('...the app menu\'s New tab opens the URL bar in the toolbar, empty, without a tab',
      omniboxText(vs) === '' && bar(vs)?.w === toolbarWidth &&
          !shown(vs, 'KoanUrlBarBackdrop') && (await pages()).length === tabsNow,
      `menu ${!!menuButton}, ${items.length} item(s), ${JSON.stringify(omniboxText(vs))}, ` +
          `width ${bar(vs)?.w}, ${(await pages()).length} tab(s)`);
if (omniboxText(vs) !== '') await key(VK.T, ACCEL, 't');
vs = await views();
await type(find(vs, 'OmniboxViewViews'), 'foo');
await closeBar();
vs = await views();
check('Esc ends it in one press: the page\'s address is back, no tab',
      omniboxText(vs).includes('example.com') && !omniboxText(vs).includes('foo') &&
          (await pages()).length === tabsNow,
      `${JSON.stringify(omniboxText(vs))}, ${(await pages()).length} tab(s)`);
await key(VK.ENTER, 0, 'Enter');
await sleep(1000);
check('...and a later Enter opens nothing', (await pages()).length === tabsNow,
      `${(await pages()).length} tab(s)`);

await key(VK.T, ACCEL, 't');
vs = await views();
check('Ctrl+T opens the toolbar\'s URL bar for a new tab, with the unfinished search',
      omniboxText(vs) === 'foo', JSON.stringify(omniboxText(vs)));
// Ctrl+A: replace it.
await windowKey(65, EF_ACCEL);
await type(find(vs, 'OmniboxViewViews'), 'example.com/?alt');
await windowKey(VK.ENTER, EF_ALT);
now = await waitFor(async () => {
  const p = await pages();
  return p.length === tabsNow + 1 && p;
});
// Chromium upgrades a typed http:// address to https:// (HTTPS Upgrades), so
// the page's URL is compared without its scheme.
const noScheme = url => url.replace(/^https?:/, '');
check('Alt+Enter opens one new tab, leaving the page alone',
      now && now.some(p => p.url.endsWith('?alt')) &&
          now.some(p => p.id === current.id &&
                        noScheme(p.url) === noScheme(current.url)),
      (now || await pages()).map(p => p.url).join(' '));

// --- A second window, resized: the card is sized and placed from its window ---
// Zen's card is min(window width / 1.5, 750) wide, centred in the window it
// opens in, and its suggestions are part of it, whatever window that is and
// however it was sized just before (#285: the Mac capture of a second
// window measured and typed into the first one). Last: the window stays.
if (BEHAVIOR !== 'normal') {
  check('Back to the single toolbar', await setKoanPref('koan.single_toolbar', true) === true);
  const SECOND = { left: 40, top: 60, width: 900, height: 640 };
  const secondId = (await browserCall('Target.createTarget',
      { url: 'https://example.com/?second', newWindow: true })).result?.targetId;
  await waitFor(async () => (await pages()).some(p => p.id === secondId), 8000);
  await sleep(2500);
  const { windowId: secondWindow } = (await browserCall('Browser.getWindowForTarget',
      { targetId: secondId })).result ?? {};
  await browserCall('Browser.setWindowBounds',
                    { windowId: secondWindow, bounds: { windowState: 'normal' } });
  await browserCall('Browser.setWindowBounds', { windowId: secondWindow, bounds: SECOND });
  await browserCall('Target.activateTarget', { targetId: secondId });
  await sleep(1500);
  // Each browser window's views and its widget's place on the screen.
  const windowsNow = async () => {
    const tree = await viewTree();
    const rects = await widgetRects();
    const ids = [...new Set(tree.filter(v => v.cls === 'BrowserView').map(v => v.widget))];
    return { tree, rects, wins: ids.map(widget => ({
      widget, rect: rects[widget], views: tree.filter(v => v.widget === widget) })) };
  };
  const ofSecond = now => now.wins.find(w => {
    const root = w.views[0];
    return root && root.w === SECOND.width && root.h === SECOND.height;
  });
  let now = await windowsNow();
  let win = ofSecond(now);
  check('Second window: resized (its root view is the size it was given)', !!win,
        now.wins.map(w => `${w.views[0]?.w}x${w.views[0]?.h}`).join(' '));
  const secondPage = (await pages()).find(p => p.id === secondId);
  if (win && secondPage) {
    const c = await connect(secondPage.webSocketDebuggerUrl);
    await sendKey(c, VK.T, ACCEL, 't');
    c.close();
    await sleep(1200);
    // A character at a time, finding the omnibox again: the suggestions'
    // widget opens with the first one and moves the nodes after it. It opens
    // a moment later (when the results come): wait for it after the first
    // one, or a lookup made just before it opened sends the next key to
    // another node (the Mac cycle 19 typed "kan").
    for (const ch of 'koan') {
      const field = ofSecond(await windowsNow())?.views.find(
          v => v.cls === 'OmniboxViewViews' && v.shown);
      if (!field) break;
      await viewEvent(field, 'DOM.dispatchKeyEvent', { type: 'keyPressed',
          keyCode: ch.codePointAt(0), code: 0, flags: 0, key: ch.codePointAt(0), isChar: true });
      if (ch === 'k') {
        await waitFor(async () => find(ofSecond(await windowsNow())?.views ?? [],
                                       'TopContainerView')?.h > INPUT_ROW, 3000);
      }
    }
    await waitFor(async () => {
      const w = ofSecond(await windowsNow());
      return w && find(w.views, 'TopContainerView')?.h > INPUT_ROW;
    });
    now = await windowsNow();
    win = ofSecond(now);
    const root = win.views[0];
    const browserView = find(win.views, 'BrowserView');
    const card = find(win.views, 'TopContainerView');
    const width = Math.min(Math.floor(browserView.w * 2 / 3), 750);
    check('...Cmd+T opens the card in that window, Zen-sized from its width, centred',
          card?.w === width &&
              card.ax - browserView.ax === Math.floor((browserView.w - width) / 2) &&
              shown(win.views, 'KoanUrlBarBackdrop'),
          `card ${card?.w} at ${card?.ax}, window ${browserView.w}, expected ${width}`);
    check('...inside the window',
          card && card.ax >= 0 && card.ay >= 0 && card.ax + card.w <= root.w &&
              card.ay + card.h <= root.h,
          `${card?.ax},${card?.ay} ${card?.w}x${card?.h} in ${root.w}x${root.h}`);
    const typed = find(win.views, 'OmniboxViewViews')?.props.Text;
    check('...with everything typed in its omnibox', typed === 'koan', JSON.stringify(typed));
    // The other window's bar stays closed.
    const first = now.wins.find(w => w !== win);
    const firstBar = first && find(first.views, 'TopContainerView');
    const firstWidth = first && find(first.views, 'BrowserView')?.w;
    check('...and the first window\'s bar is not open',
          !first || (firstBar?.w === firstWidth && !shown(first.views, 'KoanUrlBarBackdrop')),
          `${firstBar?.w} in ${firstWidth}`);
    // The suggestions: their widget is the card's part under its input row,
    // on the screen too (a child window on macOS), inside the window.
    const frame = now.tree.find(v => v.cls === 'RoundedOmniboxResultsFrame' && v.shown && v.h > 0);
    const popup = frame && now.rects[frame.widget];
    const at = card && win.rect &&
        { x: win.rect.x + card.ax, y: win.rect.y + card.ay + INPUT_ROW };
    check('...the suggestions are in the card: as wide as it, under its input row',
          frame && card.h === INPUT_ROW + frame.h && popup?.w === card.w &&
              Math.abs(popup.x - at.x) <= 1 && Math.abs(popup.y - at.y) <= 1,
          `card ${card?.w}x${card?.h} at ${at?.x},${at?.y}; popup ` +
              `${popup?.w}x${popup?.h} at ${popup?.x},${popup?.y}`);
    check('...and inside the window on the screen',
          popup && win.rect && popup.x >= win.rect.x && popup.y >= win.rect.y &&
              popup.x + popup.w <= win.rect.x + win.rect.w &&
              popup.y + popup.h <= win.rect.y + win.rect.h,
          `popup ${JSON.stringify(popup)}, window ${JSON.stringify(win.rect)}`);
    shot('second-window');

    // An address that is open in a tab of another window (the "?typed" tab,
    // in the first window) says Zen's "Switch to Tab" beside it: Chromium's
    // tab switch button, relabelled (koan_omnibox_rows.h). Upstream's
    // TabMatcherDesktop leaves out the active tab of the last active window
    // (the current page). That is the window being typed in, unless macOS
    // didn't activate it (Koan not frontmost, e.g. while someone uses the
    // Mac), and then it's the first window: so the address of a background
    // tab there, not Alt+Enter's tab, which the first window shows.
    console.log('INFO  second window focused when typing: ' +
                await evalIn(secondPage, 'document.hasFocus()'));
    const typeInSecond = async (keyCode, key, isChar, flags = 0) => {
      const field = ofSecond(await windowsNow())?.views.find(
          v => v.cls === 'OmniboxViewViews' && v.shown);
      if (field) {
        await viewEvent(field, 'DOM.dispatchKeyEvent',
                        { type: 'keyPressed', keyCode, code: 0, flags, key, isChar });
      }
    };
    const typedInSecond = async () => ofSecond(await windowsNow())?.views.find(
        v => v.cls === 'OmniboxViewViews' && v.shown)?.props.Text;
    // The suggestions' widget opens, closes and changes as the text does,
    // which numbers the nodes again: a key sent to a node found just before
    // went elsewhere and was lost ("exampe.com", "kexample.com"). So: select
    // all and delete, let the popup settle, type a key at a time, and read
    // what was typed back, trying again if a key was lost.
    const TYPED = 'example.com/?typed';
    for (let attempt = 0; attempt < 3; attempt++) {
      await typeInSecond(65, 0, false, EF_ACCEL);
      await typeInSecond(8, 8, false);
      await sleep(1000);
      for (const ch of TYPED) {
        await typeInSecond(ch.codePointAt(0), ch.codePointAt(0), true);
        await sleep(ch === TYPED[0] ? 1000 : 100);
      }
      const typed = await waitFor(async () => (await typedInSecond()) === TYPED, 2000);
      if (typed) break;
      console.log(`INFO  typed ${JSON.stringify(await typedInSecond())} in the second ` +
                  'window: a key was lost, typing again');
    }
    const label = await waitFor(async () => (await viewTree()).find(
        v => v.shown && v.props.Text === 'Switch to Tab'), 8000);
    const chromiums = (await viewTree()).filter(
        v => v.shown && v.props.Text === 'Switch to this tab');
    if (!label) {
      console.log(`INFO  no "Switch to Tab": the popup shows ${JSON.stringify((await viewTree())
          .filter(v => v.shown && v.props.Text && v.path.includes('OmniboxResultView'))
          .map(v => v.props.Text))}, typed ${JSON.stringify(await typedInSecond())}`);
    }
    check('...an address open in another window\'s tab says "Switch to Tab" beside it',
          !!label && label.cls === 'OmniboxSuggestionRowButton' && !chromiums.length,
          `${label ? `${label.cls} ${label.w}x${label.h}` : 'no label'}, ` +
              `${chromiums.length} "Switch to this tab"`);
    shot('second-window-switch-to-tab');
  }
}

console.log(failures ? `${failures} check(s) failed` : 'all checks passed');
process.exit(failures ? 1 : 0);
