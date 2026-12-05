// The shortcut opens a page that names this extension: which profile's ran.
chrome.commands.onCommand.addListener(() => {
  chrome.tabs.create({
    url: 'data:text/html,<title>Default only ran</title><h1>Shortcut: Default only</h1>',
  });
});
chrome.action.setBadgeText({text: 'D'});
