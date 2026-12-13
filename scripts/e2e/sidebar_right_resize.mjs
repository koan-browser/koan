// End-to-end CDP check for right sidebar positioning, settings control,
// compact peek on the right edge, macOS traffic-light placement, and sidebar
// drag/keyboard/reset resizing.
//
//   CDP_PORT=<port> node scripts/e2e/sidebar_right_resize.mjs
//
// against a Koan started with --remote-debugging-port=<port> on a page.

const port = process.env.CDP_PORT || '9222';
const targets =
    await (await fetch(`http://127.0.0.1:${port}/json/list`)).json();
const shell = targets.find(t => t.type === 'browser_ui');
if (!shell) {
  console.error('no browser_ui target: is this the new shell?');
  process.exit(1);
}

function connect(wsUrl) {
  const ws = new WebSocket(wsUrl);
  let nextId = 0;
  const pending = new Map();
  ws.onmessage = e => {
    const msg = JSON.parse(e.data);
    if (pending.has(msg.id)) {
      pending.get(msg.id)(msg);
      pending.delete(msg.id);
    }
  };
  const send = (method, params = {}) => {
    const id = ++nextId;
    ws.send(JSON.stringify({id, method, params}));
    return new Promise(resolve => pending.set(id, resolve));
  };
  const evaluate = async expression => {
    const {result} = await send(
        'Runtime.evaluate',
        {expression, returnByValue: true, awaitPromise: true});
    if (result.exceptionDetails) {
      throw new Error(result.exceptionDetails.exception?.description ??
                      result.exceptionDetails.text);
    }
    return result.result.value;
  };
  return {
    ready: new Promise((resolve, reject) => {
      ws.onopen = resolve;
      ws.onerror = reject;
    }),
    send,
    evaluate,
    close: () => ws.close(),
  };
}

const sleep = ms => new Promise(r => setTimeout(r, ms));
let failed = 0;
function check(what, ok, detail = '') {
  console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}${detail ? `: ${detail}` : ''}`);
  if (!ok) {
    failed++;
  }
}

const cdp = connect(shell.webSocketDebuggerUrl);
await cdp.ready;

async function waitFor(what, expression, timeout = 5000) {
  const end = Date.now() + timeout;
  while (Date.now() < end) {
    if (await cdp.evaluate(expression)) {
      return true;
    }
    await sleep(100);
  }
  check(`${what} (timed out)`, false);
  return false;
}

const APP = `document.querySelector('webui-browser-app')`;
const STATE = `(() => {
  const app = ${APP};
  const r = app.shadowRoot;
  const sb = r.getElementById('sidebar');
  const main = r.getElementById('main');
  const hz = r.getElementById('hotZone');
  const resizer = r.getElementById('sidebarResizer');
  const compactBtn = r.getElementById('compactButton');
  const nav = r.getElementById('navButtons');
  return {
    mac: /Mac/.test(navigator.platform),
    inset: app.tabStripInset_,
    sidebarRight: app.hasAttribute('sidebar-right'),
    compact: app.hasAttribute('compact'),
    peek: app.hasAttribute('peek'),
    winW: window.innerWidth,
    sbRect: sb.getBoundingClientRect().toJSON(),
    mainRect: main.getBoundingClientRect().toJSON(),
    mainPadTop: parseFloat(getComputedStyle(main).paddingTop),
    hzRect: hz.getBoundingClientRect().toJSON(),
    resizerRect: resizer.getBoundingClientRect().toJSON(),
    compactIcon: compactBtn.getAttribute('iron-icon'),
    compactLeft: compactBtn.getBoundingClientRect().left,
    navLeft: nav.getBoundingClientRect().left,
    sends: window.__koanSidebarSends,
  };
})()`;

await cdp.evaluate(`(() => {
  if (!window.__koanSidebarSends) {
    window.__koanSidebarSends = [];
    const send = chrome.send.bind(chrome);
    chrome.send = (name, args) => {
      if (name === 'koanSetWindowButtonsLayout' ||
          name === 'koanSetSidebarWidth') {
        window.__koanSidebarSends.push({name, args});
      }
      send(name, args);
    };
  }
})()`);

// Ensure starting left and non-compact.
let s = await cdp.evaluate(STATE);
if (s.compact) {
  await cdp.evaluate(`${APP}.shadowRoot.getElementById('compactButton').click()`);
  await waitFor('compact off', `!${APP}.hasAttribute('compact')`);
}
if (s.sidebarRight) {
  await cdp.evaluate(`chrome.send('koanRunCommand', ['toggle-sidebar-position'])`);
  await waitFor('sidebar back on left', `!${APP}.hasAttribute('sidebar-right')`);
}

// 1. Resize left sidebar by pointer drag, verify min/max clamp & double-click reset.
s = await cdp.evaluate(STATE);
const dragX = Math.round(s.resizerRect.left + s.resizerRect.width / 2);
const dragY = Math.round(s.resizerRect.top + s.resizerRect.height / 2);
await cdp.send('Input.dispatchMouseEvent',
               {type: 'mousePressed', x: dragX, y: dragY, button: 'left', clickCount: 1});
await cdp.send('Input.dispatchMouseEvent',
               {type: 'mouseMoved', x: dragX + 100, y: dragY, button: 'left'});
await cdp.send('Input.dispatchMouseEvent',
               {type: 'mouseReleased', x: dragX + 100, y: dragY, button: 'left', clickCount: 1});
await sleep(200);
const widened = await cdp.evaluate(STATE);
check('left sidebar drag widens sidebar',
      Math.round(widened.sbRect.width) > Math.round(s.sbRect.width) + 70,
      `${s.sbRect.width} -> ${widened.sbRect.width}`);
check('...and commits clamped koanSetSidebarWidth',
      widened.sends.some(e => e.name === 'koanSetSidebarWidth' && e.args[0] >= 300),
      JSON.stringify(widened.sends.slice(-3)));

await cdp.send('Input.dispatchMouseEvent',
               {type: 'mousePressed', x: dragX + 100, y: dragY, button: 'left', clickCount: 2});
await cdp.send('Input.dispatchMouseEvent',
               {type: 'mouseReleased', x: dragX + 100, y: dragY, button: 'left', clickCount: 2});
await sleep(200);
const reset = await cdp.evaluate(STATE);
check('double-click on resizer resets width to 0 (responsive default)',
      reset.sends.at(-1)?.name === 'koanSetSidebarWidth' &&
          reset.sends.at(-1)?.args[0] === 0 &&
          Math.abs(reset.sbRect.width - s.sbRect.width) < 2,
      JSON.stringify(reset.sends.slice(-2)));

// 2. Toggle sidebar to the right via command.
await cdp.evaluate(`window.__koanSidebarSends.length = 0`);
await cdp.evaluate(`chrome.send('koanRunCommand', ['toggle-sidebar-position'])`);
await waitFor('sidebar moves to right', `${APP}.hasAttribute('sidebar-right')`);
await sleep(300);
s = await cdp.evaluate(STATE);
check('right sidebar sits on window right edge',
      Math.abs(s.sbRect.right - s.winW) < 2 && s.mainRect.right <= s.sbRect.left + 1,
      `sb=${JSON.stringify(s.sbRect)} main=${JSON.stringify(s.mainRect)} w=${s.winW}`);
check('...top row is mirrored (nav left of compact button, sidebar-right icon)',
      s.navLeft < s.compactLeft && s.compactIcon === 'webui-browser:sidebar-right',
      `navLeft=${s.navLeft} compactLeft=${s.compactLeft} icon=${s.compactIcon}`);
check('...resizer sits on left edge of right sidebar',
      Math.abs(s.resizerRect.left + s.resizerRect.width / 2 - s.sbRect.left) < 2,
      `resizer=${JSON.stringify(s.resizerRect)} sbLeft=${s.sbRect.left}`);
if (s.mac) {
  const hiddenLayout =
      s.sends.filter(e => e.name === 'koanSetWindowButtonsLayout').at(-1);
  check('macOS: traffic lights hidden at rest with full-height page',
        s.mainPadTop < 12 &&
            !(await cdp.evaluate(`${APP}.hasAttribute('top-lights')`)) &&
            hiddenLayout && hiddenLayout.args[0] === true &&
            hiddenLayout.args[1] === 0 && hiddenLayout.args[2] === 17,
        `mainPadTop=${s.mainPadTop} layout=${JSON.stringify(hiddenLayout)}`);

  await cdp.send('Input.dispatchMouseEvent',
                 {type: 'mouseMoved', x: 100, y: 2});
  await waitFor('top-lights active on top hover',
                `${APP}.hasAttribute('top-lights')`);
  await waitFor('macOS top lights revealed',
                `window.__koanSidebarSends` +
                    `.filter(e => e.name === 'koanSetWindowButtonsLayout')` +
                    `.at(-1)?.args[0] === false`);
  const topState = await cdp.evaluate(STATE);
  const shownLayout =
      topState.sends.filter(e => e.name === 'koanSetWindowButtonsLayout')
          .at(-1);
  check('macOS: top-edge hover reveals traffic lights at cy=17 without reflow',
        topState.mainPadTop < 12 && shownLayout &&
            shownLayout.args[0] === false && shownLayout.args[1] === 0 &&
            shownLayout.args[2] === 17,
        `mainPadTop=${topState.mainPadTop} layout=${JSON.stringify(shownLayout)}`);

  await cdp.send('Input.dispatchMouseEvent',
                 {type: 'mouseMoved', x: 200,
                  y: Math.floor(topState.mainRect.bottom) - 3});
  await waitFor('top-lights dismissed', `!${APP}.hasAttribute('top-lights')`);
  await waitFor('macOS top lights hidden again',
                `window.__koanSidebarSends` +
                    `.filter(e => e.name === 'koanSetWindowButtonsLayout')` +
                    `.at(-1)?.args[0] === true`);
  const awayLayout =
      (await cdp.evaluate(STATE))
          .sends.filter(e => e.name === 'koanSetWindowButtonsLayout')
          .at(-1);
  check('macOS: traffic lights hide again when pointer leaves top bar',
        awayLayout && awayLayout.args[0] === true &&
            awayLayout.args[1] === 0 && awayLayout.args[2] === 17,
        `layout=${JSON.stringify(awayLayout)}`);
}

// 3. Resize right sidebar leftward to widen and verify bounds.
const rDragX = Math.round(s.resizerRect.left + s.resizerRect.width / 2);
const rDragY = Math.round(s.resizerRect.top + s.resizerRect.height / 2);
await cdp.send('Input.dispatchMouseEvent',
               {type: 'mousePressed', x: rDragX, y: rDragY, button: 'left', clickCount: 1});
await cdp.send('Input.dispatchMouseEvent',
               {type: 'mouseMoved', x: rDragX - 80, y: rDragY, button: 'left'});
await cdp.send('Input.dispatchMouseEvent',
               {type: 'mouseReleased', x: rDragX - 80, y: rDragY, button: 'left', clickCount: 1});
await sleep(200);
const rWidened = await cdp.evaluate(STATE);
check('right sidebar drag leftward widens sidebar',
      Math.round(rWidened.sbRect.width) > Math.round(s.sbRect.width) + 50,
      `${s.sbRect.width} -> ${rWidened.sbRect.width}`);

// Reset width via keyboard Home/End then double click.
await cdp.evaluate(`${APP}.shadowRoot.getElementById('sidebarResizer').focus()`);
await cdp.send('Input.dispatchKeyEvent', {type: 'keyDown', key: 'End', code: 'End'});
await sleep(100);
const keyMax = await cdp.evaluate(STATE);
check('keyboard End widens sidebar to viewport-clamped max',
      Math.round(keyMax.sbRect.width) <= 480 && Math.round(keyMax.sbRect.width) >= 212,
      `width=${keyMax.sbRect.width}`);
await cdp.evaluate(`chrome.send('koanSetSidebarWidth', [0])`);
await sleep(150);

// 4. Compact mode and hot-zone peek on right edge.
await cdp.evaluate(`${APP}.shadowRoot.getElementById('compactButton').click()`);
await waitFor('right compact mode on', `${APP}.hasAttribute('compact')`);
await sleep(600);
s = await cdp.evaluate(STATE);
check('compact hot zone sits on right edge',
      Math.abs(s.hzRect.right - s.winW) < 2 && s.hzRect.width >= 6,
      JSON.stringify(s.hzRect));
await cdp.send('Input.dispatchMouseEvent',
               {type: 'mouseMoved', x: s.winW - 2, y: 300});
await waitFor('right sidebar peeks on right edge hover', `${APP}.hasAttribute('peek')`);
await cdp.send('Input.dispatchMouseEvent',
               {type: 'mouseMoved', x: Math.round(s.winW / 2), y: 600});
await waitFor('right peek dismisses when pointer leaves', `!${APP}.hasAttribute('peek')`, 3000);

// Restore non-compact left sidebar.
await cdp.evaluate(`${APP}.shadowRoot.getElementById('compactButton').click()`);
await waitFor('compact off again', `!${APP}.hasAttribute('compact')`);
await cdp.evaluate(`chrome.send('koanRunCommand', ['toggle-sidebar-position'])`);
await waitFor('sidebar restored to left', `!${APP}.hasAttribute('sidebar-right')`);

// 5. Verify chrome://settings/appearance dropdown updates koan.sidebar.on_right.
await cdp.send('Target.createTarget', {url: 'chrome://settings/appearance'});
await sleep(800);
const afterOpen = await (await fetch(`http://127.0.0.1:${port}/json/list`)).json();
const settingsTarget =
    afterOpen.find(t => t.url.startsWith('chrome://settings'));
if (settingsTarget) {
  const scdp = connect(settingsTarget.webSocketDebuggerUrl);
  await scdp.ready;
  const selectChanged = await scdp.evaluate(`(() => {
    const root = document.querySelector('settings-ui')?.shadowRoot
        ?.querySelector('settings-main')?.shadowRoot
        ?.querySelector('settings-appearance-page')?.shadowRoot;
    const dd = root?.getElementById('koanSidebarPosition');
    const sel = dd?.shadowRoot?.getElementById('dropdownMenu');
    if (!sel) return false;
    sel.value = 'true';
    sel.dispatchEvent(new Event('change'));
    return true;
  })()`);
  check('chrome://settings/appearance exposes Sidebar position dropdown', selectChanged);
  await waitFor('settings dropdown moves sidebar right',
                `${APP}.hasAttribute('sidebar-right')`);
  await scdp.evaluate(`(() => {
    const root = document.querySelector('settings-ui')?.shadowRoot
        ?.querySelector('settings-main')?.shadowRoot
        ?.querySelector('settings-appearance-page')?.shadowRoot;
    const sel = root?.getElementById('koanSidebarPosition')?.shadowRoot
        ?.getElementById('dropdownMenu');
    if (sel) {
      sel.value = 'false';
      sel.dispatchEvent(new Event('change'));
    }
  })()`);
  await waitFor('settings dropdown restores sidebar left',
                `!${APP}.hasAttribute('sidebar-right')`);
  scdp.close();
  await cdp.send('Target.closeTarget', {targetId: settingsTarget.id});
} else {
  check('chrome://settings/appearance target opened', false);
}

cdp.close();
console.log(failed ? `${failed} failed` : 'all passed');
process.exit(failed ? 1 : 0);
