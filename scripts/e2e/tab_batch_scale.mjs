// A batch of tab changes costs the sidebar one rebuild of its row list, not
// one per tab (#835), and keeps frames short at 1000 and 5000 tabs.
//
//   scripts/e2e/run.sh tab_batch_scale
//   TAB_COUNTS=1000,5000 TAB_URL=http://127.0.0.1:8000/p.html scripts/e2e/run.sh tab_batch_scale
//
// Works against any build with the new base's shell, with or without
// --koan-shell-source. The probe extension (tab_batch_scale.flags) opens the
// tabs and discards them, so thousands cost little memory. For each count
// it measures, on the shell's main thread:
//   - opening the tabs one by one (time per 100; not a batch),
//   - Close other tabs (the browser command, one TabStripModel batch),
//   - closing a tab group of all but one tab (the tab strip API's
//     closeNodes on the group, as the shell would),
//   - reopening that group (Ctrl+Shift+T's command) with the shell up,
// and reports how long until the sidebar showed the result, how many row
// list rebuilds (refresh_) it took, the longest animation frame, the
// longest gap between frames and the main thread's busy time.
//
// Checks: each single-frame batch rebuilds the list at most twice (once for
// the batch, once when closed rows finish fading out), multi-frame moves and
// restores rebuild far fewer times than tabs, and no shell main-thread task
// is longer than MAX_TASK_MS (default 250; shell/AGENTS.md's budget is 50 ms,
// which this dcheck build does not meet yet: see the PR).
// Prints one JSON line per scenario, for the PR's before/after table.

const port = process.env.CDP_PORT || '9601';
const counts = (process.env.TAB_COUNTS || '1000').split(',').map(Number);
const tabUrl = process.env.TAB_URL ||
    'data:text/html,<title>Many</title><body>tab</body>';
const maxTask = Number(process.env.MAX_TASK_MS || 250);
// Browser UI-thread (CrBrowserMain) single-task stall budget for bulk closes
// (#872), measured via CDP Tracing on the browser target (shell-renderer rAF
// keeps ticking in headless Ozone even while CrBrowserMain is blocked). Default
// max(1000, 0.8 * n) ms (1000 ms at 1000 tabs, 4000 ms at 5000 tabs) fails
// unpatched Chromium at default TAB_COUNTS=1000 (1787 ms close-other-tabs,
// 4361 ms close-group on Wave-1b) while patched bulk close stays well under.
const maxBrowserCloseTaskOverride = process.env.MAX_BROWSER_CLOSE_TASK_MS
    ? Number(process.env.MAX_BROWSER_CLOSE_TASK_MS)
    : 0;
const restoreCount = Number(process.env.RESTORE_COUNT || 50);
const base = `http://127.0.0.1:${port}`;

let failed = 0;
function check(what, ok, detail = '') {
  console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}${detail ? ` (${detail})` : ''}`);
  if (!ok) {
    failed++;
  }
}

async function connect(url) {
  const ws = new WebSocket(url);
  await new Promise((resolve, reject) => {
    ws.onopen = resolve;
    ws.onerror = reject;
  });
  let id = 0;
  const pending = new Map();
  const listeners = new Map();
  ws.onmessage = e => {
    const m = JSON.parse(e.data);
    if (m.id && pending.has(m.id)) {
      pending.get(m.id)(m);
      pending.delete(m.id);
    } else if (m.method && listeners.has(m.method)) {
      for (const fn of [...listeners.get(m.method)]) {
        fn(m.params);
      }
    }
  };
  const on = (method, fn) => {
    if (!listeners.has(method)) {
      listeners.set(method, new Set());
    }
    listeners.get(method).add(fn);
    return () => listeners.get(method)?.delete(fn);
  };
  const send = (method, params = {}) => new Promise(resolve => {
    const i = ++id;
    pending.set(i, resolve);
    ws.send(JSON.stringify({id: i, method, params}));
  });
  const evaluate = async expression => {
    const r = await send('Runtime.evaluate',
        {expression, awaitPromise: true, returnByValue: true});
    if (r.result?.exceptionDetails) {
      throw new Error(
          r.result.exceptionDetails.exception?.description ??
          JSON.stringify(r.result.exceptionDetails));
    }
    return r.result?.result?.value;
  };
  return {send, on, evaluate, close: () => ws.close()};
}

async function target(match) {
  for (let i = 0; i < 60; i++) {
    const list = await (await fetch(`${base}/json/list`)).json();
    const t = list.find(match);
    if (t?.webSocketDebuggerUrl) {
      return t;
    }
    await new Promise(r => setTimeout(r, 500));
  }
  throw new Error('target not found');
}

const sleep = ms => new Promise(r => setTimeout(r, ms));

const STRIP = `document.querySelector('webui-browser-app')?.shadowRoot` +
    `?.querySelector('webui-browser-tab-strip')`;

// Counts rebuilds and observer calls, and records long animation frames and
// frame gaps while a scenario runs.
const PROBE = `(() => {
  const ts = ${STRIP};
  if (window.__batchProbe) return;
  const p = window.__batchProbe =
      {loaf: [], tasks: [], gaps: [], refresh: 0, calls: 0};
  new PerformanceObserver(list => {
    for (const e of list.getEntries()) {
      p.loaf.push(e.duration);
    }
  }).observe({type: 'long-animation-frame'});
  new PerformanceObserver(list => {
    for (const e of list.getEntries()) {
      p.tasks.push(e.duration);
    }
  }).observe({type: 'longtask'});
  const refresh = ts.refresh_;
  ts.refresh_ = function(...args) {
    p.refresh++;
    return refresh.apply(this, args);
  };
  for (const name of ['onTabsCreated', 'onNodesClosed', 'onDataChanged',
                      'onNodeMoved', 'onCollectionCreated']) {
    const f = ts[name];
    ts[name] = function(e) {
      p.calls++;
      return f.call(this, e);
    };
  }
  let last = 0;
  const tick = now => {
    if (!p.on) return;
    p.gaps.push(now - last);
    last = now;
    requestAnimationFrame(tick);
  };
  p.start = () => {
    p.loaf = []; p.tasks = []; p.gaps = []; p.refresh = 0; p.calls = 0;
    p.on = true;
    last = performance.now();
    requestAnimationFrame(tick);
  };
  p.stop = () => { p.on = false; };
})()`;

const shellIds = async () =>
    (await (await fetch(`${base}/json/list`)).json())
        .filter(t => t.url.startsWith('chrome://webui-browser'))
        .map(t => t.id);

// The shell of the window that opened after the shells in `known`.
async function attachShell(known = []) {
  const t = await target(t => t.url.startsWith('chrome://webui-browser') &&
                             !known.includes(t.id));
  const c = await connect(t.webSocketDebuggerUrl);
  for (let i = 0; i < 60; i++) {
    if (await c.evaluate(`!!(${STRIP})?.tabStripService_`)) {
      break;
    }
    await sleep(500);
  }
  await c.send('Performance.enable');
  await c.evaluate(PROBE);
  c.id = t.id;
  return c;
}

let shell = await attachShell();
const version = await (await fetch(`${base}/json/version`)).json();
const browser = await connect(version.webSocketDebuggerUrl);
const workerTarget = await target(
    t => t.type === 'service_worker' &&
        t.url.startsWith('chrome-extension://') &&
        t.url.endsWith('/worker.js'));
const worker = await connect(workerTarget.webSocketDebuggerUrl);

// Measures the longest single CrBrowserMain task during `fn()` via CDP Tracing
// on the browser target, isolating browser UI-thread stalls from shell-renderer
// rAF cadence.
async function traceBrowserMain(fn) {
  const events = [];
  const offData = browser.on('Tracing.dataCollected', params => {
    if (Array.isArray(params?.value)) {
      for (const ev of params.value) {
        events.push(ev);
      }
    }
  });
  let resolveDone;
  const done = new Promise(r => { resolveDone = r; });
  const offDone = browser.on('Tracing.tracingComplete', () => resolveDone());
  await browser.send('Tracing.start', {
    transferMode: 'ReportEvents',
    traceConfig: {
      recordMode: 'recordUntilFull',
      includedCategories: ['toplevel', 'browser', 'ui'],
    },
  });
  try {
    await fn();
  } finally {
    await browser.send('Tracing.end');
    await Promise.race([done, sleep(15000)]);
    offData();
    offDone();
  }
  const mainMeta = events.find(
      ev => ev.ph === 'M' && ev.name === 'thread_name' &&
          ev.args?.name === 'CrBrowserMain');
  if (!mainMeta) {
    return {browserMaxTaskMs: -1, browserMaxTaskName: 'missing CrBrowserMain'};
  }
  let maxUs = 0;
  let maxName = '';
  for (const ev of events) {
    if (ev.pid === mainMeta.pid && ev.tid === mainMeta.tid && ev.ph === 'X' &&
        typeof ev.dur === 'number' && ev.dur > maxUs) {
      maxUs = ev.dur;
      maxName = ev.name;
    }
  }
  return {
    browserMaxTaskMs: Math.round(maxUs / 1000),
    browserMaxTaskName: maxName,
  };
}

// The sidebar's tab count, and whether rows are still fading out.
const stripState = (c = shell) => c.evaluate(`(() => {
  const ts = ${STRIP};
  return {tabs: ts?.tabCount_ ?? -1, leaving: ts?.leaving_.size ?? 0};
})()`);

async function taskDuration() {
  const r = await shell.send('Performance.getMetrics');
  return r.result.metrics.find(m => m.name === 'TaskDuration').value * 1000;
}

function report(
    result, expected, shown, maxRefreshes = 2, maxBrowserTaskMs = 0) {
  console.log(JSON.stringify(result));
  const at = `${result.scenario} at ${result.tabs}`;
  check(`${at}: the sidebar shows ${expected} tabs`, shown === expected,
        `shows ${shown}`);
  if (result.refreshes !== undefined) {
    check(`${at}: at most ${maxRefreshes} rebuilds of the row list`,
          result.refreshes <= maxRefreshes, `${result.refreshes}`);
  }
  if (result.longestTaskMs !== undefined) {
    check(`${at}: no shell task over ${maxTask} ms`,
          result.longestTaskMs <= maxTask, `${result.longestTaskMs} ms`);
  }
  if (maxBrowserTaskMs > 0) {
    check(`${at}: CrBrowserMain max task at most ${maxBrowserTaskMs} ms`,
          result.browserMaxTaskMs >= 0 &&
              result.browserMaxTaskMs <= maxBrowserTaskMs,
          `${result.browserMaxTaskMs} ms (${result.browserMaxTaskName})`);
  }
}

// Waits until the sidebar shows `expected` tabs with nothing fading out.
async function waitFor(expected, t0, c = shell) {
  let shown = 0;
  let state;
  while (Date.now() - t0 < 300000) {
    state = await stripState(c);
    if (state.tabs === expected) {
      shown ||= Date.now() - t0;
      if (!state.leaving) {
        break;
      }
    }
    await sleep(50);
  }
  return {shown, tabs: state?.tabs};
}

// Runs `action` (a JS expression for the shell, or a function), waits until
// the sidebar shows `expected` tabs, and measures.
async function scenario(
    name, n, action, expected, maxRefreshes = 2, maxBrowserTaskMs = 0) {
  await sleep(1500);
  const busy0 = await taskDuration();
  await shell.evaluate('window.__batchProbe.start()');
  let shown = 0;
  let tabs = -1;
  const runAction = async () => {
    const t0 = Date.now();
    if (typeof action === 'function') {
      await action();
    } else {
      await shell.evaluate(action);
    }
    ({shown, tabs} = await waitFor(expected, t0));
  };
  let trace = null;
  if (maxBrowserTaskMs > 0) {
    trace = await traceBrowserMain(runAction);
  } else {
    await runAction();
  }
  await sleep(750);
  await shell.evaluate('window.__batchProbe.stop()');
  const busy = Math.round(await taskDuration() - busy0);
  const p = await shell.evaluate(`(() => {
    const p = window.__batchProbe;
    return {refresh: p.refresh, calls: p.calls, loaf: p.loaf, tasks: p.tasks,
            gap: Math.max(0, ...p.gaps.slice(1))};
  })()`);
  report({
    scenario: name,
    tabs: n,
    shownMs: shown,
    refreshes: p.refresh,
    observerCalls: p.calls,
    longestTaskMs: Math.round(Math.max(0, ...p.tasks)),
    tasksOver50: p.tasks.length,
    longestFrameMs: Math.round(Math.max(0, ...p.loaf)),
    framesOver50: p.loaf.filter(d => d > 50).length,
    longestGapMs: Math.round(p.gap),
    mainThreadMs: busy,
    ...(trace ?? {}),
  }, expected, tabs, maxRefreshes, maxBrowserTaskMs);
}

const url = JSON.stringify(tabUrl);
const groupId = () => shell.evaluate(
    `${STRIP}.items_.find(r => r.type === 'group')?.id ?? ''`);

for (const n of counts) {
  const [main] = await worker.evaluate('windows()');
  // Start from one tab.
  if (await worker.evaluate(`count(${main})`) > 1) {
    await shell.evaluate(`chrome.send('koanRunCommand', ['close-other-tabs'])`);
    await waitFor(1, Date.now());
  }
  const t0 = Date.now();
  const per100 = await worker.evaluate(`make(${n - 1}, ${url}, ${main})`);
  console.log(JSON.stringify({
    scenario: 'open one by one',
    tabs: n,
    totalMs: Date.now() - t0,
    first100Ms: per100[0],
    last100Ms: per100[per100.length - 1],
  }));

  const closeBrowserBudget =
      maxBrowserCloseTaskOverride || Math.max(1000, Math.round(n * 0.8));
  await scenario('close other tabs', n,
                 `chrome.send('koanRunCommand', ['close-other-tabs'])`, 1, 2,
                 closeBrowserBudget);

  await worker.evaluate(`make(${n - 1}, ${url}, ${main})`);
  await scenario('group all but one', n,
                 () => worker.evaluate(`groupAllButFirst(${main})`), n);
  const group = await groupId();
  check(`a group exists at ${n}`, !!group);
  await scenario('close group', n,
                 `${STRIP}.tabStripService_.closeNodes([${
                     JSON.stringify(group)}])`,
                 1, 2, closeBrowserBudget);

  // N tabs arriving in one batch with the shell up (as a bookmark folder's
  // "Open all" would, #829): moved in from another window in one call.
  // Moving across windows spans multiple frames in the browser, so check
  // per-frame batching (far fewer rebuilds than tabs).
  const other = await worker.evaluate(`newWindow(${url})`);
  await worker.evaluate(`make(${n - 1}, ${url}, ${other})`);
  await worker.evaluate(`focus(${main})`);
  await scenario('move in from a window', n,
                 () => worker.evaluate(`moveAll(${other}, ${main})`), n + 1,
                 Math.max(2, Math.ceil(n / 10)));

  // Restoring a closed group with the shell already up (Ctrl+Shift+T):
  // tabs must commit before discard so TabRestoreService keeps them.
  await shell.evaluate(`chrome.send('koanRunCommand', ['close-other-tabs'])`);
  await waitFor(1, Date.now());
  await worker.evaluate(
      `make(${restoreCount}, ${url}, ${main}, 200, 25, true)`);
  await worker.evaluate(`groupAllButFirst(${main})`);
  await sleep(500);
  const restoreGroup = await groupId();
  check(`a restore group exists at ${restoreCount}`, !!restoreGroup);
  await shell.evaluate(
      `${STRIP}.tabStripService_.closeNodes([${JSON.stringify(restoreGroup)}])`);
  await waitFor(1, Date.now());
  await scenario('reopen closed group', restoreCount,
                 `chrome.send('koanRunCommand', ['reopen-closed-tab'])`,
                 restoreCount + 1, Math.max(2, Math.ceil(restoreCount / 5)));
  await worker.evaluate('discardAll()');

  // Split-view regression (#835 review): closing the active pane of a split
  // (by command/key and via chrome.tabs.remove) must update splits before
  // tab-closed/tab-updated so the shell does not ask GetGuestIdForTabId for
  // the dead pane (mojo::ReportBadMessage crash).
  for (const via of ['command', 'core']) {
    await shell.evaluate(`chrome.send('koanRunCommand', ['close-other-tabs'])`);
    await waitFor(1, Date.now());
    await worker.evaluate(`openTab(${url}, ${main})`);
    await waitFor(2, Date.now());
    await shell.evaluate(`chrome.send('koanRunCommand', ['split-tabs'])`);
    let split = null;
    for (let i = 0; i < 40; i++) {
      split = await shell.evaluate(`(() => {
        const app = document.querySelector('webui-browser-app');
        const cr = app?.shadowRoot?.querySelector('content-region');
        const ts = app?.shadowRoot?.querySelector('webui-browser-tab-strip');
        return cr?.shownSplit_ ? {
          tabIds: cr.shownSplit_.tabIds,
          active: ts?.activeTab_,
        } : null;
      })()`);
      if (split) {
        break;
      }
      await sleep(100);
    }
    check(`split active before close (${via})`,
          !!split && split.tabIds.length === 2,
          split ? split.tabIds.join(',') : 'no split');
    if (split) {
      const other = split.tabIds.find(id => id !== split.active);
      if (via === 'command') {
        await shell.evaluate(`chrome.send('koanRunCommand', ['close-tab'])`);
      } else {
        await worker.evaluate(`removeActiveTab(${main})`);
      }
      await waitFor(1, Date.now());
      await sleep(300);
      const after = await shell.evaluate(`(() => {
        const app = document.querySelector('webui-browser-app');
        const cr = app?.shadowRoot?.querySelector('content-region');
        const ts = app?.shadowRoot?.querySelector('webui-browser-tab-strip');
        return {
          tabs: ts?.tabCount_,
          shownSplit: !!cr?.shownSplit_,
          activeWebview: cr?.activeWebview?.tabId ?? '',
        };
      })()`);
      check(`close active split pane (${via}): shell alive, other pane shown`,
            after.tabs === 1 && !after.shownSplit &&
                after.activeWebview === other,
            JSON.stringify(after));
    }
  }
}

shell.close();
browser.close();
worker.close();
console.log(failed ? `${failed} check(s) failed` : 'all checks passed');
process.exit(failed ? 1 : 0);
