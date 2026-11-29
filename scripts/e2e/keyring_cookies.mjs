// #610: a keyring that stays locked at startup (its unlock prompt cancelled)
// must not delete the cookies it encrypts. Koan restarts on the same profile
// with a throwaway GNOME Keyring on a private D-Bus (lib/private_keyring.mjs;
// the user's keyring and screen aren't touched), instead of run.sh's
// --password-store=basic:
//   1. keyring unlocked: a site sets a cookie; it's stored "v11" (keyring
//      key) and the keyring holds Koan's item;
//   2. keyring locked: the unlock prompt fails (no prompter on the private
//      bus, as when it is cancelled). The site gets no cookie, and the row
//      stays in the Cookies database, while Koan runs and after it quits;
//   3. keyring unlocked again: the site gets its cookie back.
//
//   scripts/e2e/run.sh keyring_cookies          (Linux only)
import { spawn } from 'node:child_process';
import http from 'node:http';
import { openSync, readFileSync } from 'node:fs';
import { DatabaseSync } from 'node:sqlite';
import {
  CDP_PORT, IS_MAC, browserCall, check, connect, evalIn, finish, pages, sleep, waitFor,
} from './lib/koan.mjs';
import { startPrivateKeyring } from './lib/private_keyring.mjs';

if (IS_MAC) {
  console.log('SKIP on macOS: tests the Linux keyring (the Mac keychain is in scripts/mac)');
  process.exit(77);
}

let step = 'starting';
setTimeout(() => {
  check(`The test finishes (stuck at: ${step})`, false);
  finish();
}, 4 * 60e3).unref();

// A site that sets a persistent cookie on /set and shows the Cookie header
// it gets on /.
const server = http.createServer((req, res) => {
  if (req.url === '/set') {
    res.setHeader('Set-Cookie', 'koantest=kept42; Max-Age=86400; Path=/');
  }
  res.setHeader('Content-Type', 'text/plain');
  res.end(`Cookie sent: ${req.headers.cookie ?? '(none)'}`);
});
await new Promise(r => server.listen(0, '127.0.0.1', r));
server.unref();
const site = `http://127.0.0.1:${server.address().port}`;

const keyring = await startPrivateKeyring();

const args = process.env.KOAN_CHROME_ARGS.split('\n').filter(Boolean)
    .map(a => (a === '--password-store=basic' ? '--password-store=gnome-libsecret' : a));
const profile = args.find(a => a.startsWith('--user-data-dir=')).split('=')[1];
const relaunchLog = `${profile}/relaunch.log`;
let koan = null;
process.on('exit', code => {
  koan?.kill();
  if (code) {
    try {
      console.log(`--- last lines of the restarted Koan's log\n${
        readFileSync(relaunchLog, 'utf8').split('\n').slice(-40).join('\n')}`);
    } catch {}
  }
});
const up = () => fetch(`http://127.0.0.1:${CDP_PORT}/json/version`).then(() => true, () => false);
async function quit() {
  const v = await (await fetch(`http://127.0.0.1:${CDP_PORT}/json/version`)).json();
  const b = await connect(v.webSocketDebuggerUrl);
  await b.send('Browser.close');
  b.close();
  await waitFor(async () => !(await up()), 20000);
  await sleep(2000);
}
async function start() {
  const out = openSync(relaunchLog, 'a');
  koan = spawn(args[0], [...args.slice(1), 'about:blank'],
               { env: keyring.env, stdio: ['ignore', out, out] });
  await waitFor(up, 30000);
  await waitFor(async () => (await pages()).length, 15000);
}
// Opens `url` in a new tab and returns the page's text.
async function visit(url) {
  const { targetId } = (await browserCall('Target.createTarget', { url })).result;
  const page = await waitFor(async () => (await pages()).find(p => p.id === targetId), 15000);
  return waitFor(() => evalIn(page, `document.readyState === 'complete' &&
      location.href.startsWith(${JSON.stringify(site)}) && document.body.innerText`), 20000);
}
async function closeSetTabs() {
  for (const p of (await pages()).filter(p => p.url.endsWith('/set'))) {
    await browserCall('Target.closeTarget', { targetId: p.id });
  }
  await sleep(500);
}
// The cookie's row in Default/Cookies: its encryption tag, or null if gone.
function storedTag() {
  const db = new DatabaseSync(`${profile}/Default/Cookies`, { readOnly: true });
  try {
    const row = db.prepare(`SELECT hex(substr(encrypted_value, 1, 3)) AS tag FROM cookies
                            WHERE name = 'koantest'`).get();
    return row ? Buffer.from(row.tag, 'hex').toString() : null;
  } finally {
    db.close();
  }
}

step = 'the first start, keyring unlocked';
await quit();
await start();
const set = await visit(`${site}/set`);
check('the site sets its cookie', !!set, set);
// A restored /set tab would set the cookie again on the next start.
await closeSetTabs();
await quit();
check('the cookie is stored with the keyring\'s key (v11)', storedTag() === 'v11',
      `tag ${storedTag()}`);
check('the keyring holds Koan\'s item', keyring.labels().includes('Koan Safe Storage'),
      keyring.labels().join(', '));

step = 'a start with the keyring locked';
keyring.lock();
check('the login keyring is locked', keyring.locked());
await start();
const locked = await visit(site);
check('with the keyring locked the site gets no cookie (it can\'t be decrypted)',
      locked === 'Cookie sent: (none)', locked);
await sleep(3000);
check('the cookie stays in the database while Koan runs', storedTag() === 'v11',
      `tag ${storedTag()}`);
await quit();
check('the cookie stays in the database after Koan quits', storedTag() === 'v11',
      `tag ${storedTag()}`);

step = 'a start with the keyring unlocked again';
await keyring.unlockByRelogin();
check('the login keyring is unlocked again', !keyring.locked());
await start();
const back = await visit(site);
check('the site gets its cookie back', back === 'Cookie sent: koantest=kept42', back);

step = 'done';
finish();
