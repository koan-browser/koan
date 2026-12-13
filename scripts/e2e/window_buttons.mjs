// The window buttons and the room the sidebar's header keeps for them (#840).
//
// macOS: AppKit's traffic lights belong to the window, at its top left. The
// header pads to clear them and centers vertically with them; compact mode
// hides them with the sidebar and the peeking sidebar brings them back shifted
// (+5, +5) inside its floating card corner ("koanSetWindowButtonsLayout"); in
// fullscreen they are AppKit's (hidden until the menu bar shows) and the
// header keeps no room. Linux: the header never pads and the shell never asks
// to hide anything (its caption buttons are its own).
//
// Reads the shell over CDP and records what it sends to the core; it can't
// see AppKit's buttons, so on a Mac it is paired with
// scripts/mac/window_buttons/window_buttons.mjs (the accessibility tree) and
// the pull request's test plan.
//
//   CDP_PORT=<port> node scripts/e2e/window_buttons.mjs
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

const ws = new WebSocket(shell.webSocketDebuggerUrl);
await new Promise((resolve, reject) => {
  ws.onopen = resolve;
  ws.onerror = reject;
});
let nextId = 0;
const pending = new Map();
ws.onmessage = e => {
  const msg = JSON.parse(e.data);
  if (pending.has(msg.id)) {
    pending.get(msg.id)(msg);
    pending.delete(msg.id);
  }
};
function send(method, params = {}) {
  const id = ++nextId;
  ws.send(JSON.stringify({id, method, params}));
  return new Promise(resolve => pending.set(id, resolve));
}
async function evaluate(expression) {
  const {result} = await send(
      'Runtime.evaluate', {expression, returnByValue: true, awaitPromise: true});
  if (result.exceptionDetails) {
    throw new Error(result.exceptionDetails.exception?.description ??
                    result.exceptionDetails.text);
  }
  return result.result.value;
}
const sleep = ms => new Promise(r => setTimeout(r, ms));
async function waitFor(what, expression, timeout = 5000) {
  const end = Date.now() + timeout;
  while (Date.now() < end) {
    if (await evaluate(expression)) {
      return true;
    }
    await sleep(100);
  }
  check(`${what} (timed out)`, false);
  return false;
}
let failed = 0;
function check(what, ok, detail = '') {
  console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}${detail ? `: ${detail}` : ''}`);
  if (!ok) {
    failed++;
  }
}
async function mouse(x, y) {
  await send('Input.dispatchMouseEvent', {type: 'mouseMoved', x, y});
}

// The shell's state, read in one go.
const STATE = `(() => {
  const app = document.querySelector('webui-browser-app');
  const r = app.shadowRoot;
  const sb = r.getElementById('sidebar');
  const header = r.getElementById('sidebarHeader');
  const compactBtn = r.getElementById('compactButton');
  const backBtn = r.getElementById('backButton');
  return {
    mac: /Mac/.test(navigator.platform),
    inset: app.tabStripInset_,
    tlLayout: app.hasAttribute('tl-layout'),
    padding: parseFloat(getComputedStyle(header).paddingLeft),
    headerTop: header.getBoundingClientRect().top,
    sbLeft: sb.getBoundingClientRect().left,
    compactRight: compactBtn.getBoundingClientRect().right,
    backLeft: backBtn.getBoundingClientRect().left,
    lights: app.hasAttribute('traffic-lights'),
    compact: app.hasAttribute('compact'),
    peek: app.hasAttribute('peek'),
    fullscreenMode: app.getAttribute('fullscreen-mode') || '',
    windowFullscreen: app.windowFullscreen_,
    sends: window.__koanButtonSends,
  };
})()`;
const state = () => evaluate(STATE);
const APP = `document.querySelector('webui-browser-app')`;

// Record what the shell asks of the core, and still send it.
await evaluate(`(() => {
  if (!window.__koanButtonSends) {
    window.__koanButtonSends = [];
    const send = chrome.send.bind(chrome);
    chrome.send = (name, args) => {
      if (name === 'koanSetWindowButtonsHidden') {
        window.__koanButtonSends.push({hidden: args[0], dx: 0, centerY: 0});
      } else if (name === 'koanSetWindowButtonsLayout') {
        window.__koanButtonSends.push(
            {hidden: args[0], dx: args[1], centerY: args[2]});
      }
      send(name, args);
    };
  }
})()`);
await waitFor('the inset is known', `${APP}.tabStripInset_ !== undefined`);

// 1. Normal window.
let s = await state();
if (s.compact) {  // A profile that starts in compact mode: leave it first.
  await evaluate(`${APP}.shadowRoot.getElementById('compactButton').click()`);
  await waitFor('compact mode off', `!${APP}.hasAttribute('compact')`);
  s = await state();
}
const normalTop = s.headerTop;
if (s.mac) {
  check('macOS: the header keeps room for the lights and splits nav right',
        s.inset > 0 && s.padding === s.inset - 4 && s.lights &&
            s.backLeft - s.compactRight > 16,
        JSON.stringify(s));
} else {
  check('Linux: the header keeps no room', s.inset === 0 && s.padding === 0 &&
        !s.lights, JSON.stringify(s));
}
await evaluate(`window.__koanButtonSends.length = 0`);

// 2. Compact mode: the sidebar goes, and the lights with it.
await evaluate(`${APP}.shadowRoot.getElementById('compactButton').click()`);
await waitFor('compact mode on', `${APP}.hasAttribute('compact')`);
await sleep(600);
s = await state();
check('compact mode hides the lights (macOS) or asks nothing (Linux)',
      s.mac ? s.sends.at(-1)?.hidden === true : s.sends.length === 0,
      JSON.stringify(s.sends));

// 3. The pointer at the left edge: the sidebar peeks, with the lights.
await mouse(300, 400);
await mouse(3, 400);
await waitFor('the sidebar peeks', `${APP}.hasAttribute('peek')`);
await sleep(600);
await mouse(40, 400);  // Into the sidebar, which slid in under the pointer.
s = await state();
check('the peeking sidebar shows the lights (macOS) or asks nothing (Linux)',
      s.mac ? s.sends.at(-1)?.hidden === false &&
              (!s.tlLayout ||
               (s.sends.at(-1).dx === 5 && s.sends.at(-1).centerY === 29))
            : s.sends.length === 0,
      JSON.stringify(s.sends));
if (s.mac) {
  const expectedPad = s.tlLayout ? s.inset - 4 : Math.max(0, s.inset - 9);
  const expectedTop = s.tlLayout ? normalTop + 5 : 13;
  check('macOS: the peeking header aligns with shifted peek lights',
        Math.abs(s.headerTop - expectedTop) < 1 &&
            s.padding === expectedPad && s.backLeft - s.compactRight > 16,
        `${s.headerTop} vs ${expectedTop}, padding ${s.padding} vs ${expectedPad}`);
}

// 3b. Moving from sidebar back to left edge keeps peek open.
await mouse(2, 400);
await sleep(550);
s = await state();
check('moving back to left edge keeps peek open', s.peek, JSON.stringify(s));

// 4. The pointer away from the sidebar: it goes, and the lights with it.
// (On the shell's bottom gutter: a CDP move onto the page itself goes to the
// page, and the shell never hears the pointer left; a real pointer does.)
const {innerWidth: w, innerHeight: h} =
    await evaluate(`({innerWidth, innerHeight})`);
await mouse(Math.round(w / 2), h - 3);
await waitFor('the sidebar goes', `!${APP}.hasAttribute('peek')`, 3000);
await sleep(200);
s = await state();
check('leaving the sidebar hides the lights again (macOS)',
      s.mac ? s.sends.at(-1)?.hidden === true : s.sends.length === 0,
      JSON.stringify(s.sends));

// 4b. Grazing #hotZone and jumping directly off edge does not stick peek open.
await mouse(2, 400);
await waitFor('the sidebar peeks on graze', `${APP}.hasAttribute('peek')`);
await mouse(Math.round(w / 2), h - 3);
await waitFor('graze jump dismisses peek cleanly',
              `!${APP}.hasAttribute('peek')`, 3000);

// 5. Compact mode off: the lights are back in the header.
await evaluate(`${APP}.shadowRoot.getElementById('compactButton').click()`);
await waitFor('compact mode off', `!${APP}.hasAttribute('compact')`);
await sleep(600);
s = await state();
check('compact mode off shows the lights (macOS)',
      s.mac ? s.sends.at(-1)?.hidden === false && s.lights : s.sends.length === 0,
      JSON.stringify(s));

// 6. Fullscreen: sidebar stays open by default, header keeps no room for
// OS lights and splits nav right like Arc, and compact toggle still works.
await evaluate(`chrome.send('koanRunCommand', ['fullscreen'])`);
await waitFor('the window is fullscreen', `${APP}.windowFullscreen_`, 8000);
await sleep(300);
s = await state();
check('fullscreen: sidebar stays open, no light inset, nav split right',
      s.padding === 0 && !s.lights && !s.compact && s.sbLeft >= 0 &&
          s.backLeft - s.compactRight > 16,
      JSON.stringify(s));

await evaluate(`${APP}.shadowRoot.getElementById('compactButton').click()`);
await waitFor('fullscreen compact on', `${APP}.hasAttribute('compact')`);
await mouse(600, 400);
await mouse(2, 400);
await waitFor('fullscreen compact peek', `${APP}.hasAttribute('peek')`);
await evaluate(`${APP}.shadowRoot.getElementById('compactButton').click()`);
await waitFor('fullscreen peek toggle pins sidebar open',
              `!${APP}.hasAttribute('compact') && !${APP}.hasAttribute('peek')`);

await evaluate(`chrome.send('koanRunCommand', ['fullscreen'])`);
await waitFor('the window is back', `!${APP}.windowFullscreen_`, 8000);
await sleep(300);
s = await state();
check('out of fullscreen the room is back (macOS) or still none (Linux)',
      s.mac ? s.padding === s.inset - 4 && s.lights : s.padding === 0,
      JSON.stringify(s));

ws.close();
console.log(failed ? `${failed} failed` : 'all passed');
process.exit(failed ? 1 : 0);
