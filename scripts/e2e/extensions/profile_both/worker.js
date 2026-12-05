// A word of this profile's own, made once.
chrome.runtime.onInstalled.addListener(async () => {
  const {word} = await chrome.storage.local.get('word');
  if (!word) {
    const letters = 'abcdefghijklmnopqrstuvwxyz';
    let made = '';
    for (let i = 0; i < 6; ++i) {
      made += letters[Math.floor(Math.random() * letters.length)];
    }
    await chrome.storage.local.set({word: made});
  }
});
