// End-to-end test of HTML5 video / tab fullscreen inside both windowed and
// fullscreen browser windows, including cross-origin <iframe allowfullscreen>
// players (issue #879).
//
// Runs either under scripts/e2e/run.sh:
//   scripts/e2e/run.sh fullscreen_video
// or against a live Koan started with --remote-debugging-port=<port>:
//   CDP_PORT=<port> node scripts/e2e/fullscreen_video.mjs

import http from 'node:http';

const port = process.env.CDP_PORT || '9222';
const sleep = ms => new Promise(r => setTimeout(r, ms));

let failed = 0;
function check(what, ok, detail = '') {
  console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}${detail ? `: ${detail}` : ''}`);
  if (!ok) {
    failed++;
  }
}

async function fetchTargets() {
  return (await fetch(`http://127.0.0.1:${port}/json/list`)).json();
}

function connectWs(url) {
  return new Promise((resolve, reject) => {
    const ws = new WebSocket(url);
    let nextId = 0;
    const pending = new Map();
    ws.onopen = () => resolve({
      send(method, params = {}) {
        const id = ++nextId;
        ws.send(JSON.stringify({id, method, params}));
        return new Promise((res, rej) => pending.set(id, {res, rej}));
      },
      close() {
        ws.close();
      },
    });
    ws.onmessage = e => {
      const msg = JSON.parse(e.data);
      if (pending.has(msg.id)) {
        const {res, rej} = pending.get(msg.id);
        pending.delete(msg.id);
        if (msg.error) {
          rej(new Error(msg.error.message));
        } else {
          res(msg.result);
        }
      }
    };
    ws.onerror = reject;
  });
}

async function evalOn(client, expression) {
  const res = await client.send(
      'Runtime.evaluate', {expression, returnByValue: true, awaitPromise: true});
  if (res.exceptionDetails) {
    throw new Error(res.exceptionDetails.exception?.description ??
                    res.exceptionDetails.text);
  }
  return res.result?.value;
}

async function pollUntil(fn, timeout = 6000) {
  const end = Date.now() + timeout;
  let last = null;
  while (Date.now() < end) {
    last = await fn();
    if (last.ok) {
      return last;
    }
    await sleep(100);
  }
  return {ok: false, state: last?.state ?? last};
}

function fillsViewport(st) {
  return Math.abs(st.crLeft) <= 1 && Math.abs(st.crTop) <= 1 &&
      Math.abs(st.crW - st.winW) <= 1 && Math.abs(st.crH - st.winH) <= 1;
}

// Two distinct origins (127.0.0.1 parent + localhost cross-origin iframe) to
// reproduce cross-origin streaming players (e.g. YouTube embeds, Hotstar).
const childServer = http.createServer((req, res) => {
  res.writeHead(200, {'Content-Type': 'text/html'});
  res.end(`<!doctype html><html><body style="margin:0;background:#101820">
    <div id="iframePlayer" style="width:100vw;height:100vh;position:relative">
      <button id="iframeFsBtn" style="position:fixed;top:16px;left:16px;width:180px;height:64px">IFRAME_FS</button>
    </div>
    <script>
      const player = document.getElementById('iframePlayer');
      const report = type => parent.postMessage({
        type,
        fs: !!document.fullscreenElement,
      }, '*');
      document.addEventListener('fullscreenchange', () => report('iframe-change'));
      document.addEventListener('fullscreenerror', () => report('iframe-error'));
      document.getElementById('iframeFsBtn').addEventListener('click', async () => {
        try {
          if (!document.fullscreenElement) {
            await player.requestFullscreen();
          } else {
            await document.exitFullscreen();
          }
          report('iframe-ok');
        } catch (err) {
          parent.postMessage({type: 'iframe-catch', message: err.message}, '*');
        }
      });
      report('iframe-ready');
    </script></body></html>`);
});

let childPort = 0;
const parentServer = http.createServer((req, res) => {
  res.writeHead(200, {'Content-Type': 'text/html'});
  res.end(`<!doctype html><html><body style="margin:0;background:#000">
    <div id="selfPlayer" style="position:fixed;top:0;left:0;width:100vw;height:220px;background:#111">
      <button id="selfFsBtn" style="position:fixed;top:16px;left:16px;width:180px;height:64px">SELF_FS</button>
    </div>
    <iframe id="crossFrame" src="http://localhost:${childPort}/"
            allow="fullscreen" allowfullscreen
            style="position:fixed;top:240px;left:0;width:480px;height:240px;border:0"></iframe>
    <script>
      window.__fsReady = false;
      window.__iframeFs = false;
      window.__iframeEvents = [];
      const selfPlayer = document.getElementById('selfPlayer');
      window.addEventListener('message', e => {
        window.__iframeEvents.push(e.data);
        if (typeof e.data?.fs === 'boolean') {
          window.__iframeFs = e.data.fs;
        }
        if (e.data?.type === 'iframe-ready') {
          window.__fsReady = true;
        }
      });
      document.getElementById('selfFsBtn').addEventListener('click', async () => {
        if (!document.fullscreenElement) {
          await selfPlayer.requestFullscreen();
        } else {
          await document.exitFullscreen();
        }
      });
    </script></body></html>`);
});

await new Promise(r => childServer.listen(0, '127.0.0.1', r));
childPort = childServer.address().port;
await new Promise(r => parentServer.listen(0, '127.0.0.1', r));
const parentPort = parentServer.address().port;

let shell;
let page;
try {
  const targets = await fetchTargets();
  const shellTarget = targets.find(t => t.type === 'browser_ui');
  const pageTarget = targets.find(
      t => t.type === 'page' && !t.url.startsWith('chrome-extension://'));
  if (!shellTarget || !pageTarget) {
    console.error('missing browser_ui or page target', targets);
    process.exit(1);
  }
  shell = await connectWs(shellTarget.webSocketDebuggerUrl);
  page = await connectWs(pageTarget.webSocketDebuggerUrl);

  await page.send('Page.bringToFront');
  await page.send('Page.navigate', {url: `http://127.0.0.1:${parentPort}/`});
  const ready = await pollUntil(async () => {
    const v = await evalOn(page, 'window.__fsReady === true');
    return {ok: v === true, state: v};
  }, 8000);
  check('0. fixture page + cross-origin iframe ready', ready.ok,
        JSON.stringify(ready.state));
  await sleep(300);

  const SHELL_STATE = `(() => {
    const app = document.querySelector('webui-browser-app');
    const r = app.shadowRoot;
    const sb = r.getElementById('sidebar');
    const cr = r.getElementById('contentRegion');
    const hz = r.getElementById('hotZone');
    const re = r.getElementById('remoteEdge');
    const crRect = cr.getBoundingClientRect();
    return {
      fsMode: app.getAttribute('fullscreen-mode') || '',
      winFs: !!app.windowFullscreen_,
      compact: app.hasAttribute('compact'),
      sbDisplay: getComputedStyle(sb).display,
      sbW: Math.round(sb.getBoundingClientRect().width),
      hzDisplay: getComputedStyle(hz).display,
      reDisplay: re ? getComputedStyle(re).display : 'none',
      crLeft: Math.round(crRect.left),
      crTop: Math.round(crRect.top),
      crW: Math.round(crRect.width),
      crH: Math.round(crRect.height),
      winW: window.innerWidth,
      winH: window.innerHeight,
    };
  })()`;

  const shellState = () => evalOn(shell, SHELL_STATE);
  const pageState = () => evalOn(page, `(() => {
    const fr = document.getElementById('crossFrame');
    const r = fr ? fr.getBoundingClientRect() : null;
    return {
      selfFs: !!document.fullscreenElement,
      iframeFs: !!window.__iframeFs,
      frameTop: r ? Math.round(r.top) : -1,
    };
  })()`);

  const waitShell = (pred, timeout = 6000) =>
      pollUntil(async () => {
        const s = await shellState();
        return {ok: !!(await pred(s)), state: s};
      }, timeout);

  const waitBoth = (pred, timeout = 6000) =>
      pollUntil(async () => {
        const [s, p] = await Promise.all([shellState(), pageState()]);
        return {ok: !!(await pred(s, p)), state: {shell: s, page: p}};
      }, timeout);

  const clickAt = async (x, y) => {
    await page.send('Page.bringToFront');
    await page.send('Input.dispatchMouseEvent',
                    {type: 'mouseMoved', x, y});
    await page.send('Input.dispatchMouseEvent',
                    {type: 'mousePressed', x, y, button: 'left', clickCount: 1});
    await page.send('Input.dispatchMouseEvent',
                    {type: 'mouseReleased', x, y, button: 'left', clickCount: 1});
  };

  const clickSelfToggle = async () => {
    const pt = await evalOn(page, `(() => {
      const r = document.getElementById('selfFsBtn').getBoundingClientRect();
      return {x: Math.round(r.left + r.width / 2), y: Math.round(r.top + r.height / 2)};
    })()`);
    await clickAt(pt.x, pt.y);
  };

  const clickIframeToggle = async () => {
    const pt = await evalOn(page, `(() => {
      const r = document.getElementById('crossFrame').getBoundingClientRect();
      return {x: Math.round(r.left + 80), y: Math.round(r.top + 48)};
    })()`);
    await clickAt(pt.x, pt.y);
  };

  // Start clean (non-compact, windowed).
  let s = await shellState();
  if (s.compact) {
    await evalOn(shell,
                 `document.querySelector('webui-browser-app').shadowRoot.getElementById('compactButton').click()`);
    await waitShell(st => !st.compact);
    s = await shellState();
  }
  check('1. initial windowed state',
        s.fsMode === '' && !s.winFs && s.sbW > 0, JSON.stringify(s));

  // 2. Windowed -> same-origin tab fullscreen -> exit.
  await clickSelfToggle();
  const winTabEnter = await waitBoth(
      (st, ps) => ps.selfFs && st.fsMode === 'tab' &&
          st.sbDisplay === 'none' && fillsViewport(st));
  check('2a. windowed -> tab fullscreen', winTabEnter.ok,
        JSON.stringify(winTabEnter.state));

  await clickSelfToggle();
  const winTabExit = await waitBoth(
      (st, ps) => !ps.selfFs && !ps.iframeFs && st.fsMode === '' &&
          !st.winFs && st.sbDisplay === 'flex' && st.sbW > 0);
  check('2b. exit tab fullscreen restores windowed UI', winTabExit.ok,
        JSON.stringify(winTabExit.state));

  // 3. Compact mode + tab fullscreen hides #hotZone and restores it on exit.
  await evalOn(shell,
               `document.querySelector('webui-browser-app').shadowRoot.getElementById('compactButton').click()`);
  const compactOn = await waitShell(st => st.compact && st.hzDisplay === 'block');
  check('3a. enter compact mode', compactOn.ok, JSON.stringify(compactOn.state));

  await clickSelfToggle();
  const compactTab = await waitBoth(
      (st, ps) => ps.selfFs && st.fsMode === 'tab' &&
          st.hzDisplay === 'none' && st.sbDisplay === 'none');
  check('3b. compact + tab fullscreen hides #hotZone', compactTab.ok,
        JSON.stringify(compactTab.state));

  await clickSelfToggle();
  const compactRestored = await waitBoth(
      (st, ps) => !ps.selfFs && st.fsMode === '' && st.compact &&
          st.hzDisplay === 'block');
  check('3c. exit restores compact #hotZone', compactRestored.ok,
        JSON.stringify(compactRestored.state));

  await evalOn(shell,
               `document.querySelector('webui-browser-app').shadowRoot.getElementById('compactButton').click()`);
  const compactOff = await waitShell(st => !st.compact);
  check('3d. leave compact mode', compactOff.ok, JSON.stringify(compactOff.state));

  // 4. Browser fullscreen -> same-origin tab fullscreen -> exit back to browser fullscreen.
  // Browser fullscreen keeps Koan's sidebar and page card frame (Arc parity).
  await evalOn(shell, `chrome.send('koanRunCommand', ['fullscreen'])`);
  const browserFs = await waitShell(
      st => st.fsMode === 'browser' && st.winFs && st.sbDisplay === 'flex' &&
          !st.compact && st.crLeft >= 200 && st.crLeft + st.crW < st.winW,
      8000);
  check('4a. enter browser fullscreen keeps sidebar & page card frame',
        browserFs.ok, JSON.stringify(browserFs.state));

  await clickSelfToggle();
  const bfsSelfEnter = await waitBoth(
      (st, ps) => ps.selfFs && st.fsMode === 'tab' &&
          st.sbDisplay === 'none' && st.hzDisplay === 'none' && fillsViewport(st));
  check('4b. browser fs -> same-origin tab fs', bfsSelfEnter.ok,
        JSON.stringify(bfsSelfEnter.state));

  await clickSelfToggle();
  const bfsSelfExit = await waitBoth(
      (st, ps) => !ps.selfFs && !ps.iframeFs && st.fsMode === 'browser' &&
          st.winFs && st.sbDisplay === 'flex' && st.crLeft >= 200);
  check('4c. browser fs -> exit same-origin tab fs', bfsSelfExit.ok,
        JSON.stringify(bfsSelfExit.state));
  // Let OOPIF visual/hit-test bounds settle after exiting fullscreen.
  await evalOn(page, 'new Promise(r => requestAnimationFrame(() => requestAnimationFrame(r)))');
  await sleep(400);

  // 5. Browser fullscreen -> cross-origin iframe fullscreen -> exit -> Escape.
  await clickIframeToggle();
  const bfsIframeEnter = await waitBoth(
      (st, ps) => ps.iframeFs && st.fsMode === 'tab' &&
          st.sbDisplay === 'none' && st.hzDisplay === 'none' && fillsViewport(st));
  check('5a. browser fs -> cross-origin iframe tab fs', bfsIframeEnter.ok,
        JSON.stringify(bfsIframeEnter.state));

  await clickIframeToggle();
  const bfsIframeExit = await waitBoth(
      (st, ps) => !ps.selfFs && !ps.iframeFs && ps.frameTop >= 200 &&
          st.fsMode === 'browser' && st.winFs && st.sbDisplay === 'flex');
  check('5b. browser fs -> exit cross-origin iframe tab fs', bfsIframeExit.ok,
        JSON.stringify(bfsIframeExit.state));
  // Let OOPIF visual/hit-test bounds settle after exiting fullscreen.
  await evalOn(page, 'new Promise(r => requestAnimationFrame(() => requestAnimationFrame(r)))');
  await sleep(400);

  // 5c. Escape (from page and shell) exits tab fullscreen back to browser fullscreen.
  const escEvent = type => ({
    type,
    key: 'Escape',
    code: 'Escape',
    windowsVirtualKeyCode: 27,
    nativeVirtualKeyCode: 27,
  });

  await clickSelfToggle();
  const bfsSelfEscEnter = await waitBoth(
      (st, ps) => ps.selfFs && st.fsMode === 'tab');
  check('5c. re-enter same-origin tab fs before page Escape', bfsSelfEscEnter.ok,
        JSON.stringify(bfsSelfEscEnter.state));
  await page.send('Page.bringToFront');
  await page.send('Input.dispatchKeyEvent', escEvent('rawKeyDown'));
  await page.send('Input.dispatchKeyEvent', escEvent('keyUp'));
  const afterPageEsc = await waitBoth(
      (st, ps) => st.fsMode === 'browser' && st.winFs &&
          !ps.iframeFs && !ps.selfFs);
  check('5d. page Escape exits tab fs back to browser fs', afterPageEsc.ok,
        JSON.stringify(afterPageEsc.state));
  // Let OOPIF visual/hit-test bounds settle after exiting fullscreen.
  await evalOn(page, 'new Promise(r => requestAnimationFrame(() => requestAnimationFrame(r)))');
  await sleep(400);

  await clickIframeToggle();
  const bfsReenter = await waitBoth(
      (st, ps) => ps.iframeFs && st.fsMode === 'tab');
  check('5e. re-enter cross-origin tab fs before shell Escape', bfsReenter.ok,
        JSON.stringify(bfsReenter.state));

  // Test Escape even when focus is on the shell WebContents.
  await shell.send('Page.bringToFront');
  await evalOn(shell, `window.focus()`);
  await shell.send('Input.dispatchKeyEvent', escEvent('rawKeyDown'));
  await shell.send('Input.dispatchKeyEvent', escEvent('keyUp'));
  const afterEsc = await waitBoth(
      (st, ps) => st.fsMode === 'browser' && st.winFs &&
          !ps.iframeFs && !ps.selfFs);
  check('5f. shell Escape exits cross-origin tab fs back to browser fs',
        afterEsc.ok, JSON.stringify(afterEsc.state));

  // Compact inside browser fullscreen + video fullscreen roundtrip.
  await evalOn(shell,
               `document.querySelector('webui-browser-app').shadowRoot.getElementById('compactButton').click()`);
  const bfsCompactOn = await waitShell(
      st => st.fsMode === 'browser' && st.compact && st.hzDisplay === 'block');
  check('5g. browser fs -> compact mode on keeps hot zone',
        bfsCompactOn.ok, JSON.stringify(bfsCompactOn.state));
  await clickSelfToggle();
  const bfsCompactTab = await waitBoth(
      (st, ps) => ps.selfFs && st.fsMode === 'tab' && st.hzDisplay === 'none');
  check('5h. browser fs compact + tab fs hides #hotZone',
        bfsCompactTab.ok, JSON.stringify(bfsCompactTab.state));
  await clickSelfToggle();
  const bfsCompactExit = await waitBoth(
      (st, ps) => !ps.selfFs && st.fsMode === 'browser' && st.compact &&
          st.hzDisplay === 'block');
  check('5i. exit tab fs restores compact browser fs',
        bfsCompactExit.ok, JSON.stringify(bfsCompactExit.state));
  await evalOn(shell,
               `document.querySelector('webui-browser-app').shadowRoot.getElementById('compactButton').click()`);
  await waitShell(st => !st.compact);

  // Leave browser fullscreen cleanly.
  await evalOn(shell, `chrome.send('koanRunCommand', ['fullscreen'])`);
  const endState = await waitShell(
      st => st.fsMode === '' && !st.winFs, 8000);
  check('6. leave browser fullscreen', endState.ok,
        JSON.stringify(endState.state));
} finally {
  shell?.close();
  page?.close();
  childServer.close();
  parentServer.close();
}

console.log(failed ? `${failed} failed` : 'all passed');
process.exit(failed ? 1 : 0);
