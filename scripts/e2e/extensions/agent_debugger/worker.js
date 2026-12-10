// The test (scripts/e2e/agent_scope_lease.mjs) evaluates its calls in this
// service worker over CDP. On its own it does one thing, as OpenCode Browse
// does: when its toolbar action runs on a tab (Koan's "Let ... use this
// tab"), it attaches chrome.debugger to that tab, unless the test turned
// that off (self.attachOnAction = false).
self.koanE2eAgent = true;
self.attachOnAction = true;
// What happened, in order: {kind: 'action' | 'attached' | 'refused' |
// 'detached', tabId, detail}.
self.events = [];

chrome.action.onClicked.addListener(tab => {
  self.events.push({kind: 'action', tabId: tab.id});
  if (!self.attachOnAction) return;
  chrome.debugger.attach({tabId: tab.id}, '1.3', () => {
    const e = chrome.runtime.lastError;
    self.events.push(e ? {kind: 'refused', tabId: tab.id, detail: e.message}
                       : {kind: 'attached', tabId: tab.id});
  });
});

chrome.debugger.onDetach.addListener((source, reason) => {
  self.events.push({kind: 'detached', tabId: source.tabId, detail: reason});
});

// attach(tabId) -> 'attached' or 'refused: <message>'.
self.attach = tabId => new Promise(r => chrome.debugger.attach({tabId}, '1.3', () => {
  const e = chrome.runtime.lastError;
  r(e ? 'refused: ' + e.message : 'attached');
}));
// detach(tabId) -> 'detached' or 'error: <message>'.
self.detach = tabId => new Promise(r => chrome.debugger.detach({tabId}, () => {
  const e = chrome.runtime.lastError;
  r(e ? 'error: ' + e.message : 'detached');
}));
// A tab's URL once it has loaded.
self.loaded = (tabId, timeout = 10000) => new Promise(r => {
  const end = Date.now() + timeout;
  const poll = () => chrome.tabs.get(tabId, t => {
    if (chrome.runtime.lastError) { r(null); return; }
    if (t.status === 'complete' && t.url) { r(t.url); return; }
    if (Date.now() > end) { r(null); return; }
    setTimeout(poll, 100);
  });
  poll();
});
