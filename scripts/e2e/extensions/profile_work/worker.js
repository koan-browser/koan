// The shortcut marks this extension's action ("Work only: shortcut ran", the
// button's tooltip) and opens a page that names it (a Space of Work's has no
// window an extension of Work's can find yet, #754: the mark is the check).
chrome.commands.onCommand.addListener(() => {
  chrome.action.setTitle({title: 'Koan e2e Work only: shortcut ran'});
  chrome.action.setBadgeText({text: 'ran'});
  chrome.tabs.create({
    url: 'data:text/html,<title>Work only ran</title><h1>Shortcut: Work only</h1>',
  }).catch(() => {});
});
