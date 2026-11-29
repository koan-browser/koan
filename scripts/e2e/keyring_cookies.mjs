// #610: a keyring that stays locked at startup (its unlock prompt cancelled)
// must not delete the cookies it encrypts, and cookies set meanwhile must
// still be stored. Koan restarts on the same profile with a throwaway GNOME
// Keyring on a private D-Bus (lib/private_keyring.mjs; the user's keyring
// and screen aren't touched), instead of run.sh's --password-store=basic:
//   1. keyring unlocked: a site sets two cookies; they're stored "v11"
//      (keyring key) and the keyring holds Koan's item;
//   2. keyring locked: the unlock prompt fails (no prompter on the private
//      bus, as when it is cancelled). The site gets no cookie, and the rows
//      stay in the Cookies database. The site then sets a new cookie and
//      sets one of the old ones again with a new value: both are sent at
//      once and stored with the fallback key ("v10"), one row each;
//   3. keyring still locked, another start: the two cookies set while it
//      was locked are sent, the kept v11 one isn't (and stays stored);
//   4. keyring unlocked again: the site gets the kept cookie, the new one
//      and the new value, and nothing about the cookie store errs in the log.
//
//   scripts/e2e/run.sh keyring_cookies          (Linux only)
import { IS_MAC, check, finish, sleep } from './lib/koan.mjs';
import {
  cookieStoreErrors, describeRows, keyringSession, sentCookies, startSite,
} from './lib/keyring_session.mjs';

if (IS_MAC) {
  console.log('SKIP on macOS: tests the Linux keyring (the Mac keychain is in scripts/mac)');
  process.exit(77);
}

let step = 'starting';
setTimeout(() => {
  check(`The test finishes (stuck at: ${step})`, false);
  finish();
}, 4 * 60e3).unref();

// koantest is only set while the keyring is unlocked; koanrepl is set again
// with a new value, and koannew first, while it is locked.
const site = await startSite({
  '/set': ['koantest=kept42', 'koanrepl=old1'],
  '/setlocked': ['koannew=new7', 'koanrepl=new2'],
});
const s = await keyringSession(site);
const { keyring } = s;
const tagOf = name => describeRows(s.rows(name));

step = 'the first start, keyring unlocked';
await s.quit();
await s.start();
await s.visit(`${site}/set`);
const set = await s.visit(site);
check('the site sets its cookies', sentCookies(set) === 'koanrepl=old1; koantest=kept42', set);
// A restored /set tab would set the cookies again on the next start.
await s.closeTabs(['/set']);
await s.quit();
check('the cookies are stored with the keyring\'s key (v11)',
      tagOf('koantest') === 'v11' && tagOf('koanrepl') === 'v11',
      `koantest ${tagOf('koantest')}, koanrepl ${tagOf('koanrepl')}`);
check('the keyring holds Koan\'s item', keyring.labels().includes('Koan Safe Storage'),
      keyring.labels().join(', '));

step = 'a start with the keyring locked';
keyring.lock();
check('the login keyring is locked', keyring.locked());
const logFrom = s.logText().length;
await s.start();
const locked = await s.visit(site);
check('with the keyring locked the site gets no cookie (they can\'t be decrypted)',
      sentCookies(locked) === '(none)', locked);
await sleep(3000);
check('the cookie stays in the database while Koan runs', tagOf('koantest') === 'v11',
      `tag ${tagOf('koantest')}`);
await s.visit(`${site}/setlocked`);
const setLocked = await s.visit(site);
check('a new cookie, and an old one set again, are sent at once while the keyring is locked',
      sentCookies(setLocked) === 'koannew=new7; koanrepl=new2', setLocked);
await s.closeTabs(['/setlocked']);
await s.quit();
check('the cookie stays in the database after Koan quits', tagOf('koantest') === 'v11',
      `tag ${tagOf('koantest')}`);
check('the new cookie is stored, with the fallback key (v10)',
      tagOf('koannew') === 'v10 new7', tagOf('koannew'));
check('the cookie set again has one row, the new value (v10)',
      tagOf('koanrepl') === 'v10 new2', tagOf('koanrepl'));

step = 'another start with the keyring still locked';
check('the login keyring is still locked', keyring.locked());
await s.start();
const stillLocked = await s.visit(site);
check('the cookies set while it was locked are still sent, the kept one isn\'t',
      sentCookies(stillLocked) === 'koannew=new7; koanrepl=new2', stillLocked);
await s.quit();
check('the kept cookie is still stored', tagOf('koantest') === 'v11',
      `tag ${tagOf('koantest')}`);

step = 'a start with the keyring unlocked again';
await keyring.unlockByRelogin();
check('the login keyring is unlocked again', !keyring.locked());
await s.start();
const back = await s.visit(site);
check('the site gets its kept cookie back, with the new one and the new value',
      sentCookies(back) === 'koannew=new7; koanrepl=new2; koantest=kept42', back);
await s.quit();
check('the cookie set again still has one row, the new value',
      tagOf('koanrepl') === 'v10 new2', tagOf('koanrepl'));
const log = s.logText().slice(logFrom);
const errors = cookieStoreErrors(log);
check('no cookie store or SQLite errors in the log', !errors.length, errors.join(' | '));
// For the record: the log's other errors (headless and D-Bus noise).
const others = log.split('\n').filter(l => /:(ERROR|FATAL)[:\]]/.test(l));
console.log(`(${others.length} other error line(s) in the log since the keyring was locked)`);
for (const l of [...new Set(others.map(l => l.replace(/^\[[^\]]*\]/, '')))].slice(0, 15)) {
  console.log(`  ${l}`);
}

step = 'done';
finish();
