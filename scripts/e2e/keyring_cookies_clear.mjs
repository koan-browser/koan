// #610's known limit (docs/USAGE.md, "Saved passwords, cookies and the
// keyring"): Clear browsing data > Cookies while the keyring is locked
// deletes the cookies Koan could load, but not a row it kept, unloaded,
// for a missing key; that cookie comes back once the keyring is unlocked.
// Same setup as keyring_cookies.mjs (a throwaway GNOME Keyring on a private
// D-Bus):
//   1. keyring unlocked: a site sets a cookie, stored "v11";
//   2. keyring locked: the site sets a second cookie (stored "v10"), then
//      Settings > Delete browsing data, All time, only "Cookies and other
//      site data", through the dialog's own controls;
//   3. keyring unlocked again: what the site gets.
// If a clear ever reaches the kept rows, flip the last check and USAGE.md.
//
//   scripts/e2e/run.sh keyring_cookies_clear     (Linux only)
import {
  IS_MAC, browserCall, check, evalIn, finish, pages, sleep, waitFor,
} from './lib/koan.mjs';
import { describeRows, keyringSession, sentCookies, startSite } from './lib/keyring_session.mjs';

if (IS_MAC) {
  console.log('SKIP on macOS: tests the Linux keyring (the Mac keychain is in scripts/mac)');
  process.exit(77);
}

let step = 'starting';
setTimeout(() => {
  check(`The test finishes (stuck at: ${step})`, false);
  finish();
}, 4 * 60e3).unref();

const site = await startSite({ '/set': ['koantest=kept42'], '/setlocked': ['koannew=new7'] });
const s = await keyringSession(site);
const { keyring } = s;
const tagOf = name => describeRows(s.rows(name));

// The clear-browsing-data dialog, in chrome://settings' shadow roots.
const DIALOG = `(() => {
  const find = root => root.querySelector('settings-clear-browsing-data-dialog') ??
      [...root.querySelectorAll('*')].filter(n => n.shadowRoot)
          .map(n => find(n.shadowRoot)).find(Boolean) ?? null;
  return find(document);
})()`;
// Picks All time and only "Cookies and other site data", as clicks do;
// returns the time chip and the checked boxes' labels.
const PICK = `(async () => {
  const dlg = ${DIALOG};
  const picker = dlg.shadowRoot.querySelector('#timePicker');
  let chip = picker.shadowRoot.querySelector('cr-chip[data-time-period="4"]');
  if (chip) {
    chip.click();
  } else {
    picker.shadowRoot.querySelector('#moreButton').click();
    await new Promise(r => setTimeout(r, 300));
    picker.shadowRoot.querySelector('button[data-time-period="4"]').click();
  }
  await new Promise(r => setTimeout(r, 300));
  for (const box of dlg.shadowRoot.querySelectorAll('settings-checkbox')) {
    const cookies = /cookies/i.test(box.textContent);
    if (!box.hidden && box.checked !== cookies) box.shadowRoot.querySelector('#checkbox').click();
  }
  await new Promise(r => setTimeout(r, 300));
  const selected = picker.shadowRoot.querySelector('cr-chip[selected]')?.textContent.trim();
  const checked = [...dlg.shadowRoot.querySelectorAll('settings-checkbox')]
      .filter(b => b.checked && !b.hidden).map(b => b.textContent.trim());
  return JSON.stringify({ selected, checked });
})()`;

step = 'the first start, keyring unlocked';
await s.quit();
await s.start();
await s.visit(`${site}/set`);
await s.closeTabs(['/set']);
await s.quit();
check('the cookie is stored with the keyring\'s key (v11)', tagOf('koantest') === 'v11',
      tagOf('koantest'));

step = 'a start with the keyring locked, then Clear browsing data';
keyring.lock();
check('the login keyring is locked', keyring.locked());
await s.start();
await s.visit(`${site}/setlocked`);
await s.closeTabs(['/setlocked']);
const before = await s.visit(site);
check('before the clear the site gets only the cookie set while locked',
      sentCookies(before) === 'koannew=new7', before);

const { targetId } = (await browserCall('Target.createTarget',
    { url: 'chrome://settings/clearBrowserData' })).result;
const settings = await waitFor(async () => (await pages()).find(p => p.id === targetId), 15000);
const ready = await waitFor(() => evalIn(settings, `(() => { const d = ${DIALOG};
    return !!d?.shadowRoot?.querySelector('settings-checkbox') &&
        !!d.shadowRoot.querySelector('#timePicker')?.shadowRoot?.querySelector('cr-chip'); })()`),
    15000);
check('the Delete browsing data dialog is open', !!ready);
const picked = JSON.parse(await evalIn(settings, PICK) ?? '{}');
check('All time and only "Cookies and other site data" are picked',
      /all time/i.test(picked.selected ?? '') && picked.checked?.length === 1 &&
      /cookies/i.test(picked.checked[0]), JSON.stringify(picked));
await evalIn(settings, `${DIALOG}.shadowRoot.querySelector('#deleteButton').click()`);
const closed = await waitFor(() => evalIn(settings, `(() => { const d = ${DIALOG};
    return !d || !d.shadowRoot.querySelector('#deleteBrowsingDataDialog')?.open; })()`), 30000);
check('the dialog deletes and closes', !!closed);
await browserCall('Target.closeTarget', { targetId });
await sleep(1000);

const after = await s.visit(site);
check('after the clear the site gets no cookie', sentCookies(after) === '(none)', after);
await s.quit();
check('the cookie set while locked is gone from the database', tagOf('koannew') === 'none',
      tagOf('koannew'));
const kept = tagOf('koantest');
console.log(`RESULT  the kept cookie's row after the clear and quit: ${kept}`);

step = 'a start with the keyring unlocked again';
await keyring.unlockByRelogin();
check('the login keyring is unlocked again', !keyring.locked());
await s.start();
const back = await s.visit(site);
console.log(`RESULT  after unlock and restart the site gets: ${back}`);
check('known limit (USAGE.md): the kept cookie survives the clear and comes back after unlock',
      kept === 'v11' && sentCookies(back) === 'koantest=kept42', `row ${kept}, ${back}`);

step = 'done';
finish();
