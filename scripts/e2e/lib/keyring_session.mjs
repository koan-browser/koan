// Shared by the keyring cookie suites (#610): a site on 127.0.0.1 and Koan
// restarted on run.sh's profile with a throwaway GNOME Keyring on a private
// D-Bus (private_keyring.mjs), instead of run.sh's --password-store=basic.
import { spawn } from 'node:child_process';
import crypto from 'node:crypto';
import http from 'node:http';
import { openSync, readFileSync } from 'node:fs';
import { DatabaseSync } from 'node:sqlite';
import {
  CDP_PORT, browserCall, connect, evalIn, pages, sleep, waitFor,
} from './koan.mjs';
import { startPrivateKeyring } from './private_keyring.mjs';

// The site: GET <path> sets the cookies `cookies[path]` (Set-Cookie values,
// persistent) and every page shows the Cookie header it got.
export async function startSite(cookies) {
  const server = http.createServer((req, res) => {
    const set = cookies[req.url];
    if (set) {
      res.setHeader('Set-Cookie', set.map(c => `${c}; Max-Age=86400; Path=/`));
    }
    res.setHeader('Content-Type', 'text/plain');
    res.end(`Cookie sent: ${req.headers.cookie ?? '(none)'}`);
  });
  await new Promise(r => server.listen(0, '127.0.0.1', r));
  server.unref();
  return `http://127.0.0.1:${server.address().port}`;
}

// The cookies a page says it got, sorted ("a=1; b=2"), or "(none)".
export function sentCookies(text) {
  const sent = String(text ?? '').replace(/^Cookie sent: /, '');
  return sent === '(none)' ? sent : sent.split('; ').sort().join('; ');
}

// The v10 key (PosixKeyProvider: PBKDF2-HMAC-SHA1("peanuts", "saltysalt", 1)).
const V10_KEY = crypto.pbkdf2Sync('peanuts', 'saltysalt', 1, 16, 'sha1');

// A v10 row's value: AES-128-CBC with 16 spaces as IV, behind a SHA-256 of
// the host (cookie database version 24).
function decryptV10(encrypted, host) {
  const d = crypto.createDecipheriv('aes-128-cbc', V10_KEY, Buffer.alloc(16, ' '));
  const plain = Buffer.concat([d.update(encrypted.subarray(3)), d.final()]);
  const hash = crypto.createHash('sha256').update(host).digest();
  return plain.subarray(0, 32).equals(hash) ? plain.subarray(32).toString() : '(bad hash)';
}

export async function keyringSession(site) {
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
  const logText = () => {
    try { return readFileSync(relaunchLog, 'utf8'); } catch { return ''; }
  };
  return {
    keyring,
    profile,
    async quit() {
      const v = await (await fetch(`http://127.0.0.1:${CDP_PORT}/json/version`)).json();
      const b = await connect(v.webSocketDebuggerUrl);
      await b.send('Browser.close');
      b.close();
      await waitFor(async () => !(await up()), 20000);
      await sleep(2000);
    },
    async start() {
      const out = openSync(relaunchLog, 'a');
      koan = spawn(args[0], [...args.slice(1), 'about:blank'],
                   { env: keyring.env, stdio: ['ignore', out, out] });
      await waitFor(up, 30000);
      await waitFor(async () => (await pages()).length, 15000);
    },
    // Opens `url` in a new tab and returns the page's text.
    async visit(url) {
      const { targetId } = (await browserCall('Target.createTarget', { url })).result;
      const page = await waitFor(async () => (await pages()).find(p => p.id === targetId), 15000);
      return waitFor(() => evalIn(page, `document.readyState === 'complete' &&
          location.href.startsWith(${JSON.stringify(site)}) && document.body.innerText`), 20000);
    },
    // Closes the site's tabs whose path is in `paths`: a restored tab would
    // set its cookies again on the next start.
    async closeTabs(paths) {
      for (const p of (await pages()).filter(p => paths.some(s => p.url === site + s))) {
        await browserCall('Target.closeTarget', { targetId: p.id });
      }
      await sleep(500);
    },
    // The rows of cookie `name` in Default/Cookies: [{tag, value}], value
    // read back for v10 rows (v11 needs the keyring's key).
    rows(name) {
      const db = new DatabaseSync(`${profile}/Default/Cookies`, { readOnly: true });
      try {
        return db.prepare(`SELECT host_key, encrypted_value FROM cookies WHERE name = ?`)
            .all(name).map(r => {
              const enc = Buffer.from(r.encrypted_value);
              const tag = enc.subarray(0, 3).toString();
              return { tag, value: tag === 'v10' ? decryptV10(enc, r.host_key) : null };
            });
      } finally {
        db.close();
      }
    },
    // The restarted Koan's log so far; .slice() it from an earlier length.
    logText,
  };
}

// A short description of rows(): "v11", "v10 new2", "2 rows: ...", "none".
export function describeRows(rows) {
  const one = r => (r.value === null ? r.tag : `${r.tag} ${r.value}`);
  if (!rows.length) return 'none';
  return rows.length === 1 ? one(rows[0]) : `${rows.length} rows: ${rows.map(one).join(', ')}`;
}

// The log's lines about the cookie store or SQLite that are errors.
export function cookieStoreErrors(log) {
  return log.split('\n').filter(l => /:(ERROR|FATAL)[:\]]/.test(l) &&
      /cookie|sqlite|sql\/|sql::|database/i.test(l));
}
