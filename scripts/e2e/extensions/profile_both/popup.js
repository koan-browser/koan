chrome.storage.local.get('word').then(({word}) => {
  document.getElementById('word').textContent = word ?? '(none)';
});
