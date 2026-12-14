// End-to-end CDP check for split-view unfocused pane rendering and visibility.
//
// In Webium + Surface Embed, clicking between two panes of a split view must
// keep both panes visibilityState === 'visible' and actively ticking
// requestAnimationFrame frames, while switching away to a 3rd tab hides both
// panes and returning to the split resumes both.
//
// Usage:
//   CDP_PORT=<port> [RECORD_DIR=/tmp/frames] node scripts/e2e/split_visibility.mjs

import {mkdirSync, writeFileSync} from 'node:fs';
import path from 'node:path';

const port = process.env.CDP_PORT || '9222';
const baseUrl = `http://127.0.0.1:${port}`;
const recordDir = process.env.RECORD_DIR || '';
const mac = process.platform === 'darwin';
const sleep = ms => new Promise(r => setTimeout(r, ms));

let failed = 0;
function check(what, ok, detail = '') {
  console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}${detail ? `: ${detail}` : ''}`);
  if (!ok) {
    failed++;
  }
}

function connect(wsUrl) {
  const ws = new WebSocket(wsUrl);
  let nextId = 0;
  const pending = new Map();
  ws.onmessage = e => {
    const msg = JSON.parse(e.data);
    if (msg.id && pending.has(msg.id)) {
      pending.get(msg.id)(msg);
      pending.delete(msg.id);
    }
  };
  ws.onclose = () => {
    for (const resolve of pending.values()) {
      resolve({error: {message: 'socket closed'}});
    }
    pending.clear();
  };
  const send = (method, params = {}) => {
    const id = ++nextId;
    ws.send(JSON.stringify({id, method, params}));
    return new Promise(resolve => pending.set(id, resolve));
  };
  const evaluate = async expression => {
    const resp = await send('Runtime.evaluate', {
      expression,
      returnByValue: true,
      awaitPromise: true,
      userGesture: true,
    });
    if (resp.error) {
      throw new Error(resp.error.message);
    }
    if (resp.result?.exceptionDetails) {
      throw new Error(
          resp.result.exceptionDetails.exception?.description ??
          resp.result.exceptionDetails.text);
    }
    return resp.result?.result?.value;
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

function paneHtml(label, accent) {
  const html = `<!doctype html>
<html>
<head>
<meta charset="utf-8">
<title>${label}</title>
<style>
  * { box-sizing: border-box; margin: 0; padding: 0; }
  body {
    font-family: system-ui, -apple-system, sans-serif;
    background: #14161a;
    color: #eef1f6;
    height: 100vh;
    display: flex;
    flex-direction: column;
    justify-content: space-between;
    padding: 28px;
  }
  .header {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 12px;
  }
  .title { font-size: 28px; font-weight: 700; letter-spacing: -0.02em; }
  .badges { display: flex; gap: 8px; }
  .pill {
    padding: 6px 12px;
    border-radius: 999px;
    font-size: 13px;
    font-weight: 600;
    background: #232832;
    color: #b7c0cf;
  }
  .pill.visible { background: #163a28; color: #67e89d; }
  .pill.hidden { background: #4a1920; color: #ff8a98; }
  .pill.focused { background: ${accent}; color: #fff; }
  .stage {
    display: flex;
    flex-direction: column;
    align-items: center;
    justify-content: center;
    gap: 20px;
  }
  .ring {
    width: 132px;
    height: 132px;
    border-radius: 50%;
    border: 10px solid #262c36;
    border-top-color: ${accent};
    border-right-color: ${accent};
  }
  .ticks {
    font-size: 46px;
    font-weight: 700;
    font-variant-numeric: tabular-nums;
  }
  .sub {
    font-size: 15px;
    color: #9ba5b5;
    font-variant-numeric: tabular-nums;
  }
  .footer {
    font-size: 13px;
    color: #8b95a5;
    font-family: ui-monospace, monospace;
    white-space: nowrap;
    overflow: hidden;
    text-overflow: ellipsis;
  }
</style>
</head>
<body>
  <div class="header">
    <div class="title">${label}</div>
    <div class="badges">
      <div id="visPill" class="pill">VIS</div>
    </div>
  </div>
  <div class="stage">
    <div id="ring" class="ring"></div>
    <div id="ticks" class="ticks">0</div>
    <div id="sub" class="sub">rAF running · hidden events: 0</div>
  </div>
  <div id="footer" class="footer">log: []</div>
<script>
  window.ticks = 0;
  window.hiddenEvents = 0;
  window.visLog = [document.visibilityState];
  let angle = 0;
  const ring = document.getElementById('ring');
  const ticksEl = document.getElementById('ticks');
  const subEl = document.getElementById('sub');
  const visPill = document.getElementById('visPill');
  const footer = document.getElementById('footer');

  function syncUi() {
    const vis = document.visibilityState;
    visPill.textContent =
        vis === 'visible' ?
        (window.hiddenEvents ? 'VISIBLE (' + window.hiddenEvents + ' hidden!)' : 'VISIBLE') :
        'HIDDEN';
    visPill.className = 'pill ' +
        (vis === 'visible' && window.hiddenEvents === 0 ? 'visible' : 'hidden');
    subEl.textContent =
        (vis === 'visible' ? 'rAF running' : 'rAF PAUSED') +
        ' · hidden events: ' + window.hiddenEvents;
    footer.textContent = 'visibility log: ' + window.visLog.slice(-6).join(' -> ');
  }

  document.addEventListener('visibilitychange', () => {
    window.visLog.push(document.visibilityState);
    if (document.visibilityState === 'hidden') {
      window.hiddenEvents++;
    }
    syncUi();
  });

  function frame() {
    window.ticks++;
    angle = (angle + 4) % 360;
    ring.style.transform = 'rotate(' + angle + 'deg)';
    ticksEl.textContent = String(window.ticks);
    syncUi();
    requestAnimationFrame(frame);
  }
  syncUi();
  requestAnimationFrame(frame);
</script>
</body>
</html>`;
  return `data:text/html;charset=utf-8,${encodeURIComponent(html)}`;
}

async function listTargets() {
  return await (await fetch(`${baseUrl}/json/list`)).json();
}

const initialTargets = await listTargets();
const shellTarget = initialTargets.find(t => t.type === 'browser_ui');
if (!shellTarget) {
  console.error('FAIL no browser_ui target');
  process.exit(1);
}

const shell = connect(shellTarget.webSocketDebuggerUrl);
await shell.ready;

let frameIndex = 0;
let recording = false;
let recorderPromise = null;
if (recordDir) {
  mkdirSync(recordDir, {recursive: true});
}

function startRecorder() {
  if (!recordDir || recording) {
    return;
  }
  recording = true;
  recorderPromise = (async () => {
    while (recording) {
      const started = Date.now();
      try {
        const shot = await shell.send(
            'Page.captureScreenshot', {format: 'png', fromSurface: true});
        if (shot?.result?.data) {
          const name = `frame_${String(frameIndex++).padStart(4, '0')}.png`;
          writeFileSync(
              path.join(recordDir, name), Buffer.from(shot.result.data, 'base64'));
        }
      } catch {
        break;
      }
      const elapsed = Date.now() - started;
      await sleep(Math.max(10, 66 - elapsed));
    }
  })();
}

async function stopRecorder() {
  recording = false;
  if (recorderPromise) {
    await recorderPromise;
    recorderPromise = null;
  }
}

async function openTab(label, accent) {
  const url = paneHtml(label, accent);
  const {result} = await shell.send('Target.createTarget', {url});
  const targetId = result?.targetId;
  for (let i = 0; i < 40; i++) {
    const t = (await listTargets()).find(x => x.id === targetId);
    if (t) {
      const client = connect(t.webSocketDebuggerUrl);
      await client.ready;
      for (let j = 0; j < 20; j++) {
        if (await client.evaluate('typeof window.ticks === "number"')) {
          return {id: targetId, client};
        }
        await sleep(50);
      }
      return {id: targetId, client};
    }
    await sleep(100);
  }
  throw new Error(`tab ${label} did not appear`);
}

async function samplePage(page, windowMs = 450) {
  const before = await page.client.evaluate(
      '({vis: document.visibilityState, focus: document.hasFocus(), ticks: window.ticks, log: window.visLog})');
  await sleep(windowMs);
  const after = await page.client.evaluate(
      '({vis: document.visibilityState, focus: document.hasFocus(), ticks: window.ticks, log: window.visLog})');
  return {
    vis: after.vis,
    focus: after.focus,
    deltaTicks: after.ticks - before.ticks,
    log: after.log,
  };
}

async function sampleBoth(paneA, paneB, windowMs = 450) {
  const [a1, b1] = await Promise.all([
    paneA.client.evaluate('({ticks: window.ticks})'),
    paneB.client.evaluate('({ticks: window.ticks})'),
  ]);
  await sleep(windowMs);
  const [a2, b2] = await Promise.all([
    paneA.client.evaluate(
        '({vis: document.visibilityState, focus: document.hasFocus(), ticks: window.ticks, log: window.visLog})'),
    paneB.client.evaluate(
        '({vis: document.visibilityState, focus: document.hasFocus(), ticks: window.ticks, log: window.visLog})'),
  ]);
  return {
    a: {vis: a2.vis, focus: a2.focus, deltaTicks: a2.ticks - a1.ticks, log: a2.log},
    b: {vis: b2.vis, focus: b2.focus, deltaTicks: b2.ticks - b1.ticks, log: b2.log},
  };
}

async function clickShellSelector(selector) {
  const rect = await shell.evaluate(`(() => {
    const cr = document.querySelector('webui-browser-app')
        ?.shadowRoot?.querySelector('#contentRegion');
    const el = cr?.shadowRoot?.querySelector(${JSON.stringify(selector)});
    if (!el) return null;
    const r = el.getBoundingClientRect();
    return {x: Math.round(r.x + r.width / 2), y: Math.round(r.y + r.height / 2)};
  })()`);
  if (!rect) {
    throw new Error(`missing selector ${selector}`);
  }
  await shell.send('Input.dispatchMouseEvent', {type: 'mouseMoved', x: rect.x, y: rect.y});
  await shell.send('Input.dispatchMouseEvent', {
    type: 'mousePressed',
    x: rect.x,
    y: rect.y,
    button: 'left',
    buttons: 1,
    clickCount: 1,
  });
  await shell.send('Input.dispatchMouseEvent', {
    type: 'mouseReleased',
    x: rect.x,
    y: rect.y,
    button: 'left',
    buttons: 0,
    clickCount: 1,
  });
}

async function clickSidebarTab(title) {
  const rect = await shell.evaluate(`(() => {
    const app = document.querySelector('webui-browser-app');
    const ts = app?.shadowRoot?.querySelector('#tabstrip');
    const rows = [...(ts?.shadowRoot?.querySelectorAll('webui-browser-tab') || [])];
    const row = rows.find(r => (r.tabData?.title || r.shadowRoot?.textContent || '').includes(${JSON.stringify(title)}));
    if (!row) return null;
    const r = row.getBoundingClientRect();
    return {x: Math.round(r.x + r.width / 2), y: Math.round(r.y + r.height / 2)};
  })()`);
  if (!rect) {
    throw new Error(`missing sidebar tab ${title}`);
  }
  await shell.send('Input.dispatchMouseEvent', {type: 'mouseMoved', x: rect.x, y: rect.y});
  await shell.send('Input.dispatchMouseEvent', {
    type: 'mousePressed',
    x: rect.x,
    y: rect.y,
    button: 'left',
    buttons: 1,
    clickCount: 1,
  });
  await shell.send('Input.dispatchMouseEvent', {
    type: 'mouseReleased',
    x: rect.x,
    y: rect.y,
    button: 'left',
    buttons: 0,
    clickCount: 1,
  });
}

async function getRegionState() {
  return await shell.evaluate(`(() => {
    const cr = document.querySelector('webui-browser-app')
        ?.shadowRoot?.querySelector('#contentRegion');
    return {
      split: cr?.hasAttribute('split') ?? false,
      panes: [...(cr?.shadowRoot?.querySelectorAll('cr-tab-webview') || [])].map(w => ({
        tabId: w.tabId,
        classes: [...w.classList],
        cssVis: getComputedStyle(w).visibility,
      })),
    };
  })()`);
}

let paneA;
let paneB;
let paneC;

try {
  // Ensure clean expanded non-compact shell state.
  await shell.evaluate(`(() => {
    const app = document.querySelector('webui-browser-app');
    if (app?.hasAttribute('compact')) {
      app.shadowRoot.getElementById('compactButton')?.click();
    }
  })()`);
  await sleep(200);

  paneA = await openTab('PANE A', '#3b82f6');
  paneB = await openTab('PANE B', '#8b5cf6');
  for (const t of await listTargets()) {
    if (t.type === 'page' && t.id !== paneA.id && t.id !== paneB.id) {
      await shell.send('Target.closeTarget', {targetId: t.id});
    }
  }
  await sleep(400);

  // Trigger side-by-side split from active Pane B with Pane A via real key.
  const splitKey = mac ?
      {modifiers: 12, code: 'Backslash', key: '\\', vk: 220} :
      {modifiers: 3, code: 'KeyV', key: 'v', vk: 86};
  await paneB.client.send('Input.dispatchKeyEvent', {
    type: 'rawKeyDown',
    modifiers: splitKey.modifiers,
    code: splitKey.code,
    key: splitKey.key,
    windowsVirtualKeyCode: splitKey.vk,
    nativeVirtualKeyCode: splitKey.vk,
  });
  await paneB.client.send('Input.dispatchKeyEvent', {
    type: 'keyUp',
    modifiers: splitKey.modifiers,
    code: splitKey.code,
    key: splitKey.key,
    windowsVirtualKeyCode: splitKey.vk,
    nativeVirtualKeyCode: splitKey.vk,
  });

  // Wait for split attribute.
  for (let i = 0; i < 30; i++) {
    if ((await getRegionState()).split) {
      break;
    }
    await sleep(100);
  }
  await sleep(400);

  startRecorder();
  if (recordDir) {
    await sleep(1100);
  }

  // 1. Initial split (Pane B active, Pane A partner).
  const s1 = await sampleBoth(paneA, paneB);
  check(
      '1. initial split: Pane B (active) visible & ticking',
      s1.b.vis === 'visible' && s1.b.deltaTicks > 0,
      JSON.stringify(s1.b));
  check(
      '1. initial split: Pane A (partner) visible & ticking',
      s1.a.vis === 'visible' && s1.a.deltaTicks > 0,
      JSON.stringify(s1.a));

  const logLenABeforeFocus = s1.a.log.length;
  const logLenBBeforeFocus = s1.b.log.length;

  // 2. Click left pane (Pane A) to focus it.
  await clickShellSelector('cr-tab-webview.pane-start');
  if (recordDir) {
    await sleep(1300);
  } else {
    await sleep(350);
  }
  const s2 = await sampleBoth(paneA, paneB);
  check(
      '2. click Pane A: Pane A visible, focused, ticking',
      s2.a.vis === 'visible' && s2.a.focus && s2.a.deltaTicks > 0,
      JSON.stringify(s2.a));
  check(
      '2. click Pane A: unfocused Pane B stays visible & ticking',
      s2.b.vis === 'visible' && s2.b.deltaTicks > 0,
      JSON.stringify(s2.b));
  check(
      '2. click Pane A: no hidden transition fired on Pane B',
      !s2.b.log.slice(logLenBBeforeFocus).includes('hidden'),
      JSON.stringify(s2.b.log));

  // 3. Click right pane (Pane B) to focus it.
  await clickShellSelector('cr-tab-webview.pane-end');
  if (recordDir) {
    await sleep(1300);
  } else {
    await sleep(350);
  }
  const s3 = await sampleBoth(paneA, paneB);
  check(
      '3. click Pane B: Pane B visible, focused, ticking',
      s3.b.vis === 'visible' && s3.b.focus && s3.b.deltaTicks > 0,
      JSON.stringify(s3.b));
  check(
      '3. click Pane B: unfocused Pane A stays visible & ticking',
      s3.a.vis === 'visible' && s3.a.deltaTicks > 0,
      JSON.stringify(s3.a));
  check(
      '3. click Pane B: no hidden transition fired on Pane A',
      !s3.a.log.slice(logLenABeforeFocus).includes('hidden'),
      JSON.stringify(s3.a.log));

  // 4. Click Pane A once more for recording clarity, then stop recorder.
  if (recordDir) {
    await clickShellSelector('cr-tab-webview.pane-start');
    await sleep(1300);
  }
  await stopRecorder();

  // 5. Switch out to a 3rd tab: both split panes should hide.
  paneC = await openTab('PANE C', '#10b981');
  await sleep(500);
  const s4 = await sampleBoth(paneA, paneB);
  check(
      '4. switch to Tab C: Pane A hides cleanly',
      s4.a.vis === 'hidden' && s4.a.deltaTicks === 0,
      JSON.stringify(s4.a));
  check(
      '4. switch to Tab C: Pane B hides cleanly',
      s4.b.vis === 'hidden' && s4.b.deltaTicks === 0,
      JSON.stringify(s4.b));

  // 6. Switch back to split via sidebar tab: both panes resume visible & ticking.
  await clickSidebarTab('PANE A');
  await sleep(500);
  const s5 = await sampleBoth(paneA, paneB);
  check(
      '5. return to split: Pane A resumes visible & ticking',
      s5.a.vis === 'visible' && s5.a.deltaTicks > 0,
      JSON.stringify(s5.a));
  check(
      '5. return to split: Pane B resumes visible & ticking',
      s5.b.vis === 'visible' && s5.b.deltaTicks > 0,
      JSON.stringify(s5.b));

  await samplePage(paneC, 50);
} finally {
  await stopRecorder();
  paneA?.client.close();
  paneB?.client.close();
  paneC?.client.close();
  shell.close();
}

console.log(failed ? `${failed} failed` : 'all passed');
process.exit(failed ? 1 : 0);
