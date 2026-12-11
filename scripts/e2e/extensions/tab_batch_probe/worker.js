// Driven over CDP by scripts/e2e/tab_batch_scale.mjs (Runtime.evaluate on
// this service worker). Tabs are discarded as soon as they exist, so
// thousands of them cost little memory, as after a restore.

globalThis.count = async windowId =>
    (await chrome.tabs.query(windowId ? {windowId} : {})).length;

// Opens `n` background tabs of `url` (with ?i=<k> appended) in `windowId`
// (default: the last focused window), `par` at a time, discarding each
// step. Returns the time each 100 took, in ms. When `commit` is true, waits
// for each batch to finish loading before discarding so Ctrl+Shift+T keeps
// them in TabRestoreService.
globalThis.make = async (n, url, windowId, settle = 200, par = 50, commit = false) => {
  const per100 = [];
  let t = performance.now();
  for (let i = 0; i < n; i += par) {
    const made = await Promise.all(
        Array.from({length: Math.min(par, n - i)},
                   (_, k) => chrome.tabs.create({
                     url: `${url}${url.includes('?') ? '&' : '?'}i=${i + k}`,
                     active: false,
                     ...(windowId ? {windowId} : {}),
                   })));
    if (commit) {
      const ids = new Set(made.map(tab => tab.id));
      const deadline = Date.now() + 15000;
      while (ids.size && Date.now() < deadline) {
        for (const id of [...ids]) {
          const tab = await chrome.tabs.get(id).catch(() => null);
          if (!tab || tab.status === 'complete') {
            ids.delete(id);
          }
        }
        if (ids.size) {
          await new Promise(r => setTimeout(r, 100));
        }
      }
    } else {
      await new Promise(r => setTimeout(r, settle));
    }
    await Promise.all(
        made.map(tab => chrome.tabs.discard(tab.id).catch(() => {})));
    if ((i + par) % 100 === 0 || i + par >= n) {
      const now = performance.now();
      per100.push(Math.round(now - t));
      t = now;
    }
  }
  return per100;
};

// Discards every loaded background tab (restored tabs, for example).
globalThis.discardAll = async () => {
  const tabs = await chrome.tabs.query({active: false, discarded: false});
  await Promise.all(tabs.map(tab => chrome.tabs.discard(tab.id).catch(() => {})));
  return tabs.length;
};

// Puts every tab of the window but the first in one group.
globalThis.groupAllButFirst = async windowId => {
  const tabs = await chrome.tabs.query({windowId});
  return chrome.tabs.group({tabIds: tabs.slice(1).map(tab => tab.id)});
};

globalThis.windows = async () =>
    (await chrome.windows.getAll({windowTypes: ['normal']})).map(w => w.id);

// A small window that leaves the first one in view.
globalThis.newWindow = async url =>
    (await chrome.windows.create({url, focused: false, width: 480, height: 360}))
        .id;

globalThis.focus = id => chrome.windows.update(id, {focused: true});

// Moves every tab of window `from` to the end of window `to`, in one call
// (one browser task, so the shell of `to` gets them as one batch). `from`
// closes once empty. Background (discarded) tabs move before the active tab
// so detaching the active tab first doesn't activate and reload every
// discarded tab in `from` on platforms without window occlusion (headless).
globalThis.moveAll = async (from, to) => {
  const tabs = await chrome.tabs.query({windowId: from});
  const ordered = [
    ...tabs.filter(tab => !tab.active),
    ...tabs.filter(tab => tab.active),
  ];
  await chrome.tabs.move(ordered.map(tab => tab.id), {windowId: to, index: -1});
  return tabs.length;
};

// Closes window `id` and waits until it is gone and Ctrl+Shift+T would
// bring it back as a window; returns its tab count there.
globalThis.closeWindow = async id => {
  await chrome.windows.remove(id);
  for (let i = 0; i < 100; i++) {
    const open = (await chrome.windows.getAll()).some(w => w.id === id);
    const [last] = await chrome.sessions.getRecentlyClosed({maxResults: 1});
    if (!open && last?.window) {
      return last.window.tabs.length;
    }
    await new Promise(r => setTimeout(r, 200));
  }
  return 0;
};

// Ctrl+Shift+T's newest entry.
globalThis.restoreLast = async () => {
  const [last] = await chrome.sessions.getRecentlyClosed({maxResults: 1});
  await chrome.sessions.restore();
  return last?.window ? `window:${last.window.tabs.length}` : 'tab';
};

// Opens one background tab without discarding it (for split-pane close tests).
globalThis.openTab = async (url, windowId) =>
    (await chrome.tabs.create({url, active: false, windowId})).id;

// Closes the active tab of `windowId` via the extension API (core-driven).
globalThis.removeActiveTab = async windowId => {
  const [active] = await chrome.tabs.query({windowId, active: true});
  if (!active) {
    return false;
  }
  await chrome.tabs.remove(active.id);
  return true;
};

// A window opening starts this worker again after it went idle (for driving
// it by hand between runs).
chrome.windows.onCreated.addListener(() => {});
