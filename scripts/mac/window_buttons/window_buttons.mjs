// The traffic lights in compact mode and fullscreen (#840), read from AppKit's
// accessibility tree: what scripts/e2e/window_buttons.mjs cannot see.
//
// AppKit drops a hidden standard window button from the accessibility tree,
// so a window's direct AXButton children are the lights that show. The rule
// (koan_shell_events.cc "koanSetWindowButtonsHidden"): all three in a normal
// window, none in compact mode while the sidebar is away, all three while it
// peeks, and AppKit's own in fullscreen. Each step also reads the shell over
// CDP and checks the two agree, for each window.
//
//   CDP_PORT=9341 PID=<test Koan pid> \
//     MAC='ssh -S /tmp/koan-cm.sock <user>@<mac-host>' \
//     node scripts/mac/window_buttons/window_buttons.mjs [step ...]
//
// MAC is the prefix that runs a command on the Mac; leave it empty when this
// runs on the Mac itself. PID is the test Koan's (never the user's Koan: the
// script opens and closes windows). Needs the Accessibility grant for
// osascript (System Events) and no real input: the pointer moves are CDP's,
// which reach the shell only. Steps: 1 normal, 2 compact, 3 peek, 4 away,
// 5 key change, 6 second window, 7 fullscreen, 8 compact off (default: all).
// The test plan's pointer steps (the lights under a real pointer, leaving the
// window from them) stay manual: the pull request of #840 lists them.
import {execSync} from 'node:child_process';

const CDP_PORT = process.env.CDP_PORT || '9341';
const PID = process.env.PID;
const MAC = process.env.MAC ?? '';
if (!PID) {
  console.error('PID (the test Koan\'s pid) is required');
  process.exit(2);
}
const sleep = ms => new Promise(r => setTimeout(r, ms));
const quote = s => `'${s.replace(/'/g, `'\\''`)}'`;

function mac(command) {
  const full = MAC ? `${MAC} ${quote(command)}` : command;
  return execSync(full, {encoding: 'utf8'}).trim();
}

// The subroles and relative geometry of the window's direct buttons (the lights
// that show), for the window whose title contains `title`. AXZoomButton is the
// green button on older macOS, AXFullScreenButton on newer.
function lights(title) {
  const script = `tell application "System Events" to tell ` +
      `(first process whose unix id is ${PID}) to tell ` +
      `(first window whose name contains "${title}")\n` +
      `  set wp to position\n` +
      `  set entries to {"win:" & (item 1 of wp) & "," & (item 2 of wp)}\n` +
      `  repeat with b in buttons\n` +
      `    set bp to position of b\n` +
      `    set bs to size of b\n` +
      `    set end of entries to (subrole of b) & ":" & (item 1 of bp) & ` +
      `"," & (item 2 of bp) & "," & (item 1 of bs) & "," & (item 2 of bs)\n` +
      `  end repeat\n` +
      `  return entries\n` +
      `end tell`;
  const out = mac(`osascript -e ${quote(script)}`);
  let wx = 0, wy = 0;
  const buttons = {};
  const subroles = [];
  // AppleScript returns a flat comma-joined string when returning list of strings:
  // "win:X, Y, AXCloseButton:X, Y, W, H, ..." -> reconstruct entries by ':' prefix.
  const entries = out.split(/(?=(?:win|AX\w+):)/).map(s => s.replace(/,\s*$/, '').trim()).filter(Boolean);
  for (const e of entries) {
    const [kind, coords] = e.split(':');
    const nums = (coords || '').split(',').map(n => parseFloat(n.trim()));
    if (kind === 'win' && nums.length >= 2) {
      [wx, wy] = nums;
    } else if (kind && nums.length >= 4) {
      const [bx, by, bw, bh] = nums;
      const relX = bx - wx;
      const relY = by - wy;
      buttons[kind] = {relX, relY, w: bw, h: bh, cy: relY + bh / 2};
      subroles.push(kind);
    }
  }
  const close = buttons.AXCloseButton || null;
  return {
    close: subroles.includes('AXCloseButton'),
    minimize: subroles.includes('AXMinimizeButton'),
    zoom: subroles.includes('AXFullScreenButton') ||
        subroles.includes('AXZoomButton'),
    buttons,
    cy: close ? close.cy : null,
    raw: out,
  };
}
function axFullscreen(title) {
  const script = `tell application "System Events" to tell ` +
      `(first process whose unix id is ${PID}) to get value of attribute ` +
      `"AXFullScreen" of (first window whose name contains "${title}")`;
  return mac(`osascript -e ${quote(script)}`) === 'true';
}

// --------------------------------------------------------------- CDP

async function connect(url) {
  const ws = new WebSocket(url);
  let id = 0;
  const pending = new Map();
  ws.onmessage = e => {
    const m = JSON.parse(e.data);
    if (m.id && pending.has(m.id)) {
      pending.get(m.id)(m);
      pending.delete(m.id);
    }
  };
  await new Promise((res, rej) => {
    ws.onopen = res;
    ws.onerror = () => rej(new Error('ws error ' + url));
    setTimeout(() => rej(new Error('ws timeout ' + url)), 4000);
  });
  const send = (method, params = {}) => new Promise(resolve => {
    pending.set(++id, resolve);
    ws.send(JSON.stringify({id, method, params}));
    setTimeout(() => resolve({timedOut: true}), 8000);
  });
  const evaluate = async expression => {
    const m = await send(
        'Runtime.evaluate',
        {expression, returnByValue: true, awaitPromise: true});
    if (m.timedOut || m.result?.exceptionDetails) {
      throw new Error(m.timedOut ? 'timed out' :
                                   m.result.exceptionDetails.text);
    }
    return m.result.result.value;
  };
  return {send, evaluate, close: () => ws.close()};
}

const base = `http://127.0.0.1:${CDP_PORT}`;
const browser =
    await connect((await (await fetch(`${base}/json/version`)).json())
                      .webSocketDebuggerUrl);
const APP = `document.querySelector('webui-browser-app')`;

// A window of our own, titled by its page, and its shell's CDP session.
async function openWindow(title) {
  const url = `data:text/html,<title>${title}</title><body>${title}`;
  const created =
      await browser.send('Target.createTarget', {url, newWindow: true});
  const targetId = created.result?.targetId;
  const end = Date.now() + 10000;
  while (Date.now() < end) {
    const list = await (await fetch(`${base}/json/list`)).json();
    for (const t of list.filter(t => t.type === 'browser_ui')) {
      const shell = await connect(t.webSocketDebuggerUrl);
      const active = await shell.evaluate(`${APP}?.activeTab_?.title ?? ''`)
                         .catch(() => '');
      if (active === title) {
        return {title, shell, targetId};
      }
      shell.close();
    }
    await sleep(300);
  }
  throw new Error(`no shell shows "${title}"`);
}

const STATE = `(() => {
  const app = ${APP};
  const hr = app.shadowRoot.getElementById('sidebarHeader')
      .getBoundingClientRect();
  return {
    inset: app.tabStripInset_,
    tlLayout: app.hasAttribute('tl-layout'),
    lights: app.hasAttribute('traffic-lights'),
    compact: app.hasAttribute('compact'),
    peek: app.hasAttribute('peek'),
    fullscreen: app.windowFullscreen_,
    headerCy: (hr.top + hr.bottom) / 2,
    core: app.windowButtonsCore_,
  };
})()`;

let failed = 0;
function check(what, ok, detail = '') {
  console.log(`${ok ? 'PASS' : 'FAIL'} ${what}${detail ? `: ${detail}` : ''}`);
  if (!ok) {
    failed++;
  }
}

// What the lights should be for a window's shell state, and whether AppKit
// agrees. `expect` is 'all' or 'none'.
async function expectLights(win, expect, what) {
  await sleep(500);  // AppKit and the accessibility cache catch up.
  const s = await win.shell.evaluate(STATE);
  const l = lights(win.title);
  const shown = [l.close, l.minimize, l.zoom];
  const ok = expect === 'all' ? shown.every(Boolean) : !shown.some(Boolean);
  check(`${what}: ${expect === 'all' ? 'three lights' : 'no lights'}`, ok,
        `ax=[${l.raw}] shell=${JSON.stringify(s)}`);
  return {s, l};
}

async function waitFor(win, expression, timeout = 5000) {
  const end = Date.now() + timeout;
  while (Date.now() < end) {
    if (await win.shell.evaluate(expression)) {
      return true;
    }
    await sleep(100);
  }
  throw new Error(`timed out: ${expression}`);
}
const setCompact = (win, on) => win.shell.evaluate(
    `chrome.send('koanSetSidebarCollapsed', [${on}])`);
const mouse = (win, x, y) =>
    win.shell.send('Input.dispatchMouseEvent', {type: 'mouseMoved', x, y});

const one = await openWindow('kwb-one');
const s0 = await one.shell.evaluate(STATE);
if (!(s0.inset > 0) || !s0.core) {
  console.log(`FAIL the shell and core take window buttons: ${
      JSON.stringify(s0)} (not a Mac build with #840?)`);
  process.exit(1);
}
const windows = [one];

let normalClose = null;
const steps = {
  async 1() {
    await setCompact(one, false);
    await waitFor(one, `!${APP}.hasAttribute('compact')`);
    const {s, l} = await expectLights(one, 'all', '1 normal window');
    normalClose = l.buttons.AXCloseButton || null;
    if (s.tlLayout && normalClose) {
      check('1 normal window: lights centered with header buttons',
            Math.abs(l.cy - s.headerCy) <= 1.5,
            `ax_cy=${l.cy} headerCy=${s.headerCy}`);
    }
  },
  async 2() {
    await mouse(one, 600, 400);
    await setCompact(one, true);
    await waitFor(one, `${APP}.hasAttribute('compact')`);
    await expectLights(one, 'none', '2 compact, sidebar away');
  },
  async 3() {
    await mouse(one, 600, 400);
    await mouse(one, 3, 400);
    await waitFor(one, `${APP}.hasAttribute('peek')`);
    await mouse(one, 40, 400);
    const {s, l} = await expectLights(one, 'all', '3 compact, sidebar peeks');
    const peekClose = l.buttons.AXCloseButton || null;
    if (s.tlLayout && normalClose && peekClose) {
      const dx = peekClose.relX - normalClose.relX;
      const dy = peekClose.relY - normalClose.relY;
      check('3 compact peek: lights shift +5,+5 inside card and align with header',
            Math.abs(dx - 5) <= 1.5 && Math.abs(dy - 5) <= 1.5 &&
                Math.abs(l.cy - s.headerCy) <= 1.5,
            `dx=${dx} dy=${dy} ax_cy=${l.cy} headerCy=${s.headerCy}`);
    }
  },
  async 4() {
    const h = await one.shell.evaluate('innerHeight');
    await mouse(one, 600, h - 3);  // The shell's bottom gutter, off the page.
    await waitFor(one, `!${APP}.hasAttribute('peek')`, 3000);
    await expectLights(one, 'none', '4 compact, the sidebar went again');
  },
  async 5() {
    // Another window becomes key, then this one again: AppKit must not
    // bring the lights back.
    const other = await openWindow('kwb-key');
    windows.push(other);
    await sleep(500);
    await one.shell.send('Page.bringToFront');
    mac(`osascript -e ${quote(`tell application "System Events" to tell ` +
        `(first process whose unix id is ${PID}) to perform action ` +
        `"AXRaise" of (first window whose name contains "kwb-one")`)}`);
    await expectLights(one, 'none', '5 compact, after a key window change');
  },
  async 6() {
    // A second window opened while this one is compact: whatever its own
    // mode, its lights match it from the start (#851 review, finding 3).
    const two = await openWindow('kwb-two');
    windows.push(two);
    const s = await two.shell.evaluate(STATE);
    await expectLights(two, s.compact && !s.peek ? 'none' : 'all',
                       `6 second window (compact=${s.compact})`);
    if (!s.compact) {
      await mouse(two, 600, 400);
      await setCompact(two, true);
      await waitFor(two, `${APP}.hasAttribute('compact')`);
      await expectLights(two, 'none', '6 second window made compact');
    }
  },
  async 7() {
    await one.shell.evaluate(`chrome.send('koanRunCommand', ['fullscreen'])`);
    await waitFor(one, `${APP}.windowFullscreen_`, 10000);
    await sleep(1500);  // The transition.
    // In fullscreen AppKit keeps the lights in its title strip, and compact
    // toggle still works inside fullscreen.
    check('7 fullscreen: AXFullScreen', axFullscreen('kwb-one'));
    {
      await sleep(400);
      const s = await one.shell.evaluate(STATE);
      const l = lights('kwb-one');
      const count = [l.close, l.minimize, l.zoom].filter(Boolean).length;
      check('7 compact and fullscreen: AppKit owns lights (0 or 3) and shell clears inset',
            (count === 0 || count === 3) && s.fullscreen && !s.lights,
            `ax=[${l.raw}] shell=${JSON.stringify(s)}`);
    }
    await one.shell.evaluate(
        `${APP}.shadowRoot.getElementById('compactButton').click()`);
    await waitFor(one, `!${APP}.hasAttribute('compact')`);
    await setCompact(one, true);
    await waitFor(one, `${APP}.hasAttribute('compact')`);
    await one.shell.evaluate(`chrome.send('koanRunCommand', ['fullscreen'])`);
    await waitFor(one, `!${APP}.windowFullscreen_`, 10000);
    await sleep(1500);
    await mouse(one, 600, 400);
    await expectLights(one, 'none', '7 out of fullscreen, still compact');
  },
  async 8() {
    await setCompact(one, false);
    await waitFor(one, `!${APP}.hasAttribute('compact')`);
    await expectLights(one, 'all', '8 compact off');
  },
};

const wanted = process.argv.slice(2).length ? process.argv.slice(2) :
                                              Object.keys(steps);
for (const s of wanted) {
  try {
    await steps[s]();
  } catch (e) {
    check(`step ${s} ran`, false, e.message);
  }
}
// Close the windows this script opened.
for (const w of windows) {
  w.shell.close();
  if (w.targetId) {  // Its only tab: the window goes with it.
    await browser.send('Target.closeTarget', {targetId: w.targetId});
  }
}
browser.close();
console.log(failed ? `TOTAL ${failed} failed` : 'TOTAL all passed');
process.exit(failed ? 1 : 0);
