#!/usr/bin/env node
// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

// Pinned tabs whose list is lost are kept, unpinned, not closed (#843;
// src/browser/koan_pinned_tabs.cc, PinnedTabsController::Reconcile).
//
//   node scripts/e2e/pinned_tabs_lost_list.mjs <chrome> [--keep <dir>]
//
// Starts the build headless on a fresh profile with three local pages and a
// small test extension (chrome.tabs only), pins two of the pages through it,
// quits, removes the profile's pinned list ("koan.pinned_tabs") from
// Preferences, as a reset or lost Preferences file would, and starts again.
// Session restore brings the two tabs back pinned, with entry ids the list
// no longer has. Passes when both pages are still open afterwards and
// neither is pinned. Before the fix, the copies that were not the selected
// tab were closed. Exits 0 on pass, 1 on fail, 2 when the run did not work.

import {spawn} from 'node:child_process';
import fs from 'node:fs';
import http from 'node:http';
import os from 'node:os';
import path from 'node:path';

const args = process.argv.slice(2);
const chrome = args[0];
if (!chrome) {
  console.error('usage: pinned_tabs_lost_list.mjs <chrome> [--keep <dir>]');
  process.exit(2);
}
const keep = args[1] === '--keep' ? args[2] : null;
const work = keep ?? fs.mkdtempSync(path.join(os.tmpdir(), 'koan-pinned-'));
fs.mkdirSync(work, {recursive: true});
const profile = path.join(work, 'profile');
const ext = path.join(work, 'ext');
fs.mkdirSync(ext, {recursive: true});
fs.writeFileSync(path.join(ext, 'manifest.json'), JSON.stringify({
  manifest_version: 3,
  name: 'Koan pinned tabs test',
  version: '1',
  permissions: ['tabs'],
  background: {service_worker: 'bg.js'},
}));
fs.writeFileSync(path.join(ext, 'bg.js'), '// Driven over CDP.\n');

const sleep = ms => new Promise(r => setTimeout(r, ms));

const server = http.createServer((req, res) => {
  res.setHeader('content-type', 'text/html');
  res.end(`<title>${req.url}</title><p>${req.url}</p>`);
});
await new Promise(r => server.listen(0, '127.0.0.1', r));
const site = `http://127.0.0.1:${server.address().port}`;
const cdpPort = 9300 + Math.floor(Math.random() * 500);

let proc = null;
function start(urls) {
  const flags = [
    '--no-first-run', '--no-default-browser-check', '--password-store=basic',
    `--user-data-dir=${profile}`, `--remote-debugging-port=${cdpPort}`,
    `--load-extension=${ext}`,
  ];
  if (process.platform === 'linux') {
    flags.unshift('--ozone-platform=headless');
  }
  proc = spawn(chrome, [...flags, ...urls], {stdio: 'ignore'});
}
async function stop() {
  if (!proc) {
    return;
  }
  const exited = new Promise(r => proc.once('exit', r));
  proc.kill('SIGTERM');
  const timer = setTimeout(() => proc.kill('SIGKILL'), 30000);
  await exited;
  clearTimeout(timer);
  proc = null;
}

// Evaluates `expression` in the test extension's service worker.
async function inExtension(expression) {
  for (let i = 0; i < 60; i++) {
    let targets = [];
    try {
      targets = await (await fetch(`http://127.0.0.1:${cdpPort}/json/list`))
                    .json();
    } catch {
    }
    const worker = targets.find(
        t => t.type === 'service_worker' && t.url.endsWith('/bg.js'));
    if (worker) {
      const ws = new WebSocket(worker.webSocketDebuggerUrl);
      await new Promise((r, j) => {
        ws.onopen = r;
        ws.onerror = j;
      });
      const reply = new Promise(r => {
        ws.onmessage = m => {
          const msg = JSON.parse(m.data);
          if (msg.id === 1) {
            r(msg);
          }
        };
      });
      ws.send(JSON.stringify({
        id: 1,
        method: 'Runtime.evaluate',
        params: {expression, awaitPromise: true, returnByValue: true},
      }));
      const msg = await reply;
      ws.close();
      if (msg.result?.exceptionDetails) {
        throw new Error(JSON.stringify(msg.result.exceptionDetails));
      }
      return msg.result?.result?.value;
    }
    await sleep(500);
  }
  throw new Error('no test extension service worker');
}

const tabsOf = `chrome.tabs.query({}).then(ts => ts.map(t => ({
    url: t.url || t.pendingUrl || '', pinned: t.pinned, active: t.active})))`;
const ours = tabs => tabs.filter(t => t.url.startsWith(site));

let code = 2;
try {
  start([`${site}/a`, `${site}/b`, `${site}/c`]);
  await sleep(4000);
  await inExtension(`chrome.tabs.query({}).then(ts => Promise.all(ts
      .filter(t => /\\/(a|b)$/.test(t.url))
      .map(t => chrome.tabs.update(t.id, {pinned: true}))))`);
  await sleep(2000);
  const before = ours(await inExtension(tabsOf));
  console.log('before quit:', JSON.stringify(before));
  if (before.filter(t => t.pinned).length !== 2) {
    throw new Error('could not pin the two pages');
  }
  // The session file is written a few seconds after a change.
  await sleep(5000);
  await stop();

  const prefsFile = path.join(profile, 'Default', 'Preferences');
  const prefs = JSON.parse(fs.readFileSync(prefsFile, 'utf8'));
  const list = prefs.koan?.pinned_tabs ?? [];
  console.log('pinned list entries before the reset:', list.length);
  if (list.length !== 2) {
    throw new Error('the pinned list was not written');
  }
  delete prefs.koan.pinned_tabs;
  fs.writeFileSync(prefsFile, JSON.stringify(prefs));

  start([]);
  await sleep(8000);
  const after = ours(await inExtension(tabsOf));
  console.log('after restart:', JSON.stringify(after));
  const open = name => after.some(t => t.url === `${site}/${name}`);
  const pinned = after.filter(t => t.pinned).length;
  if (open('a') && open('b') && pinned === 0) {
    console.log('PASS: both pages kept, unpinned');
    code = 0;
  } else {
    console.log(`FAIL: a open ${open('a')}, b open ${open('b')}, ` +
                `${pinned} pinned`);
    code = 1;
  }
} catch (e) {
  console.log('FAIL to run:', e.message);
  code = 2;
} finally {
  await stop();
  server.close();
  if (!keep) {
    fs.rmSync(work, {recursive: true, force: true});
  }
}
process.exit(code);
