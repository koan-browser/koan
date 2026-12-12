// Found by e2e tests among the service workers; they call chrome.tabs and
// chrome.tabGroups from here over the DevTools protocol.
self.koanTabsProbe = true;
