// Generates Local Storage + IndexedDB written by a real Helium for
// http://koan-import.test (the #644 browser test's fixture). Throwaway HOME
// and profile; only a local server; nothing else is visited.
import http from 'node:http';
import { spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';

const [, , heliumRoot, work] = process.argv;
const ud = path.join(work, 'ud');
const home = path.join(work, 'home');
fs.rmSync(work, { recursive: true, force: true });
fs.mkdirSync(home, { recursive: true });

const page = `<!doctype html><title>start</title><script>
localStorage.setItem('koan-import', 'fixture-local');
const open = indexedDB.open('koan-import', 1);
open.onupgradeneeded = () => open.result.createObjectStore('store');
open.onsuccess = () => {
  const tx = open.result.transaction('store', 'readwrite');
  tx.objectStore('store').put('fixture-idb', 'key');
  tx.oncomplete = () => { open.result.close(); document.title = 'done'; };
};
</script>`;
const server = http.createServer((req, res) => {
  res.writeHead(200, { 'content-type': 'text/html' });
  res.end(page);
});
await new Promise(r => server.listen(0, '127.0.0.1', r));
const port = server.address().port;

const env = { ...process.env, HOME: home, XDG_CONFIG_HOME: path.join(home, '.config'),
  XDG_CACHE_HOME: path.join(home, '.cache'), XDG_DATA_HOME: path.join(home, '.local/share'),
  LD_LIBRARY_PATH: path.join(heliumRoot, 'usr/lib') };
const child = spawn(path.join(heliumRoot, 'opt/helium/chrome'), [
  '--headless=new', `--user-data-dir=${ud}`, '--no-first-run', '--password-store=basic',
  '--disable-sync', '--no-default-browser-check',
  `--host-resolver-rules=MAP koan-import.test 127.0.0.1:${port}`,
  '--remote-debugging-port=0', 'http://koan-import.test/'], { env, stdio: ['ignore', 'ignore', 'pipe'] });
let stderr = '';
child.stderr.on('data', d => { stderr += d; });
const exited = new Promise(r => child.on('exit', r));

const sleep = ms => new Promise(r => setTimeout(r, ms));
let cdpPort;
for (let i = 0; i < 100 && !cdpPort; i++) {
  await sleep(200);
  try { cdpPort = fs.readFileSync(path.join(ud, 'DevToolsActivePort'), 'utf8').split('\n')[0]; } catch {}
}
let done = false;
for (let i = 0; i < 100 && !done; i++) {
  await sleep(200);
  try {
    const list = await (await fetch(`http://127.0.0.1:${cdpPort}/json/list`)).json();
    done = list.some(t => t.title === 'done');
  } catch {}
}
console.log('page done:', done);
await sleep(1500);
const version = await (await fetch(`http://127.0.0.1:${cdpPort}/json/version`)).json();
const ws = new WebSocket(version.webSocketDebuggerUrl);
await new Promise(r => ws.addEventListener('open', r));
ws.send(JSON.stringify({ id: 1, method: 'Browser.close' }));
const code = await Promise.race([exited, sleep(15000).then(() => 'timeout')]);
console.log('exit:', code);
if (code === 'timeout') child.kill('SIGKILL');
server.close();
if (!done) console.log(stderr.slice(-2000));
