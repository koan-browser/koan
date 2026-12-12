// #832: Koan keeps the key that encrypts cookies and saved passwords in its
// own Secret Service item, "Koan Safe Storage" with `application` = `koan`
// (the old build's, so its profiles keep their data), and never reads or
// writes Chromium's. Koan restarts on run.sh's profile with a throwaway GNOME
// Keyring on a private D-Bus (lib/private_keyring.mjs; the user's keyring and
// screen aren't touched) that already holds a "Chromium Safe Storage" item,
// as when a real Chromium runs on the same computer:
//   1. first start with the keyring: a site sets a cookie. The keyring gains
//      exactly one Koan item; Chromium's item is still the only one of its
//      kind, with the same secret. The cookie is stored "v11" and decrypts
//      with Koan's secret, not with Chromium's;
//   2. second start: the site gets its cookie back (Koan found its item by
//      its name), and there is still one Koan item.
// The Mac's keychain item is checked by hand (see the PR's test plan).
//
//   scripts/e2e/run.sh safe_storage_names          (Linux only)
import { execFileSync } from 'node:child_process';
import crypto from 'node:crypto';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { DatabaseSync } from 'node:sqlite';
import { IS_MAC, check, finish, sleep } from './lib/koan.mjs';
import { keyringSession, sentCookies, startSite } from './lib/keyring_session.mjs';

if (IS_MAC) {
  console.log('SKIP on macOS: tests the Linux keyring (the Mac keychain is checked by hand)');
  process.exit(77);
}

let step = 'starting';
setTimeout(() => {
  check(`The test finishes (stuck at: ${step})`, false);
  finish();
}, 3 * 60e3).unref();

const SCHEMA = 'chrome_libsecret_os_crypt_password_v2';
const CHROMIUM_SECRET = 'chromium-e2e-secret-not-koans';

const site = await startSite({ '/set': ['koankey=k832'] });
const s = await keyringSession(site);
const { keyring } = s;
const tool = (args, input) => execFileSync('secret-tool', args, {
  env: keyring.env, encoding: 'utf8', input, timeout: 15000,
  stdio: ['pipe', 'pipe', 'pipe'],
});
// The items whose attribute `application` is `app`: [{label, secret}].
const items = app => {
  let out = '';
  try {
    out = tool(['search', '--all', '--unlock', 'application', app]);
  } catch {}
  return out.split(/^\[/m).slice(1).map(block => ({
    label: block.match(/^label = (.*)$/m)?.[1],
    secret: block.match(/^secret = (.*)$/m)?.[1],
  }));
};
const describe = list => list.map(i => i.label).join(', ') || 'none';

// A real Chromium's item, made before Koan ever runs.
tool(['store', '--label=Chromium Safe Storage', 'application', 'chromium',
      'xdg:schema', SCHEMA], CHROMIUM_SECRET);
check('the throwaway keyring holds a Chromium item to start with',
      items('chromium').length === 1, describe(items('chromium')));

// The v11 key: PBKDF2-HMAC-SHA1(secret, "saltysalt", 1 round), AES-128-CBC
// with 16 spaces as IV; the value is behind a SHA-256 of the host (cookie
// database version 24). Returns the value, or null if `secret` isn't the key.
function decryptV11(encrypted, host, secret) {
  const key = crypto.pbkdf2Sync(secret, 'saltysalt', 1, 16, 'sha1');
  try {
    const d = crypto.createDecipheriv('aes-128-cbc', key, Buffer.alloc(16, ' '));
    const plain = Buffer.concat([d.update(encrypted.subarray(3)), d.final()]);
    const hash = crypto.createHash('sha256').update(host).digest();
    return plain.subarray(0, 32).equals(hash) ? plain.subarray(32).toString() : null;
  } catch {
    return null;
  }
}
// The cookie's row, read from a copy of the database once the quit browser
// is gone (a copy: the database may still hold a hot journal).
async function cookieRow(name) {
  for (let i = 0; i < 30; i++) {
    try {
      execFileSync('pgrep', ['-f', '--', `--user-data-dir=${s.profile}`]);
    } catch {
      break;  // No process left.
    }
    await sleep(500);
  }
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'koan-832-'));
  try {
    for (const f of ['Cookies', 'Cookies-journal']) {
      const from = `${s.profile}/Default/${f}`;
      if (fs.existsSync(from)) fs.copyFileSync(from, path.join(dir, f));
    }
    const db = new DatabaseSync(path.join(dir, 'Cookies'));
    try {
      const r = db.prepare('SELECT host_key, encrypted_value FROM cookies WHERE name = ?')
          .get(name);
      return r && { host: r.host_key, enc: Buffer.from(r.encrypted_value) };
    } finally {
      db.close();
    }
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
}

step = 'the first start with the keyring';
await s.quit();
await s.start();
await s.visit(`${site}/set`);
const set = await s.visit(site);
check('the site sets its cookie', sentCookies(set) === 'koankey=k832', set);
await s.closeTabs(['/set']);
await s.quit();

const koan = items('koan');
check('the keyring holds one Koan item, "Koan Safe Storage"',
      koan.length === 1 && koan[0].label === 'Koan Safe Storage', describe(koan));
const chromium = items('chromium');
check('Chromium\'s item is untouched: still one, with its own secret',
      chromium.length === 1 && chromium[0].secret === CHROMIUM_SECRET,
      `${chromium.length} item(s): ${describe(chromium)}`);
const labels = keyring.labels();
check('no new "Chromium Safe Storage" item anywhere in the keyring',
      labels.filter(l => l === 'Chromium Safe Storage').length === 1, labels.join(', '));
const row = await cookieRow('koankey');
check('the cookie is stored with the keyring\'s key (v11)',
      row?.enc.subarray(0, 3).toString() === 'v11', row ? row.enc.subarray(0, 3).toString() : 'no row');
if (row) {
  check('the cookie decrypts with Koan\'s secret',
        koan.length === 1 && decryptV11(row.enc, row.host, koan[0].secret) === 'k832');
  check('the cookie does not decrypt with Chromium\'s secret',
        decryptV11(row.enc, row.host, CHROMIUM_SECRET) === null);
}

step = 'the second start';
await s.start();
const back = await s.visit(site);
check('after a restart the site gets its cookie back', sentCookies(back) === 'koankey=k832', back);
await s.quit();
check('still one Koan item after the restart', items('koan').length === 1,
      describe(items('koan')));

step = 'done';
finish();
