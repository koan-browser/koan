// The shortcut opens a page that names this extension: which profile's ran.
chrome.commands.onCommand.addListener(() => {
  chrome.tabs.create({
    url: 'data:text/html,<title>Work only ran</title><h1>Shortcut: Work only</h1>',
  });
});
chrome.action.setBadgeText({text: 'W'});
