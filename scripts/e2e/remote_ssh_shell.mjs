// End-to-end test of SSH remote profiles in the shell (#445 slice 2): the
// "Connect over SSH" dialog, the state dot and its menu, and ssh's prompts,
// driven through the shell's DOM over the DevTools protocol (the shell is the
// chrome://webui-browser target), against a throwaway sshd in a network
// namespace of its own (lib/sshd.mjs) with its own keys, known_hosts and
// `ssh -F` config (remote_ssh_shell.flags). Never the tester's ~/.ssh or
// agent. The box's 127.0.0.1:<port> page ("Served by the box") differs from
// this machine's on the same port ("This machine"), so a page shows which
// way it went.
//
// Checks:
// - the dialog: opened from the profile button's menu, it offers the config's
//   Host aliases as the host is typed, and Enter connects;
// - fail closed before the host key is trusted: the Trust prompt shows the
//   fingerprint, the page fails meanwhile and is never this machine's;
// - Don't Trust: the dot turns red, known_hosts stays empty, the profile
//   stays failed (no retry);
// - Reconnect from the dot's menu, Trust: green, the failed tab reloads to
//   the box's page, one ssh;
// - the box going down and coming back: the dot leaves green, the page fails
//   (never this machine's), the dot comes back green by itself;
// - a key passphrase: Cancel ("cancelled", ssh gone), then Reconnect and
//   the passphrase: green;
// - a shell reload while a prompt waits: the prompt comes back;
// - a password-only host: Cancel sends no password at all (the sshd log);
// - Stop using <host>: the dot goes, no ssh is left, and the page is this
//   machine's again (the profile is direct).
//
// Needs a build with the core of #445 slice 2 (the "koan-remote" event); it
// has never run (written before the first such build). Run it on Linux, on
// the unpacked build of the pull request, for example:
//   KOAN_OUT=../../.cache/pr-builds/<pr>/app/files/koan \
//     scripts/e2e/run.sh remote_ssh_shell
// Koan runs only a root-owned /usr/bin/ssh: run it as a normal user on a
// machine where that is true (not inside a user namespace). Skipped (exit 77)
// where an unprivileged user and network namespace or sshd isn't available.
import fs from 'node:fs';
import http from 'node:http';
import net from 'node:net';

import { CDP_PORT, browserCall, check, connect, evalIn, finish, pages, sleep, waitFor }
    from './lib/koan.mjs';
import { skip } from './lib/mac.mjs';
import { PASSPHRASE, sshBoxWhyNot, startBox, tunnelSshPids } from './lib/sshd.mjs';

const step = text => {
  console.log(`STEP  ${text}`);
  if (process.env.PRTEST_STEPS) {
    fs.appendFileSync(process.env.PRTEST_STEPS, JSON.stringify({ t: Date.now(), text }) + '\n');
  }
};

const why = sshBoxWhyNot();
if (why) skip(`remote_ssh_shell: ${why}; the checks need a throwaway sshd`);

const freePort = () => new Promise(resolve => {
  const s = net.createServer().listen(0, '127.0.0.1', () => {
    const { port } = s.address();
    s.close(() => resolve(port));
  });
});
const PAGE_PORT = await freePort();
const PASSWORD_PORT = await freePort();
// This machine's page, on the port the box serves its own on.
http.createServer((req, res) => {
  res.writeHead(200, { 'content-type': 'text/html; charset=utf-8', 'cache-control': 'no-store' });
  res.end('<!doctype html><title>This machine</title><h1>This machine</h1>');
}).listen(PAGE_PORT, '127.0.0.1');
const URL = `http://localhost:${PAGE_PORT}/`;

const dir = process.env.SSH_TEST_DIR ?? `${process.env.KOAN_PROFILE}/ssh-test`;
const box = await startBox({ dir, pagePort: PAGE_PORT, passwordPort: PASSWORD_PORT });
const sshFor = host => tunnelSshPids(box.config).filter(pid => {
  try {
    return fs.readFileSync(`/proc/${pid}/cmdline`, 'utf8').split('\0').filter(Boolean).at(-1) === host;
  } catch {
    return false;
  }
});

// ---- The shell, through its DOM.
async function shellTarget() {
  const list = await (await fetch(`http://127.0.0.1:${CDP_PORT}/json/list`)).json();
  return list.find(t => t.url.startsWith('chrome://webui-browser') && t.webSocketDebuggerUrl);
}
// Evaluates `expression` in the shell (its document), with a user gesture.
async function shell(expression) {
  const target = await waitFor(shellTarget, 10000);
  if (!target) throw new Error('no shell target (chrome://webui-browser)');
  return evalIn(target, expression, true);
}
const APP = `document.querySelector('webui-browser-app')`;
const SR = `${APP}.shadowRoot`;
const DOT = `${SR}.querySelector('koan-remote-dot')?.shadowRoot`;
const PROMPT = `${SR}.querySelector('koan-ssh-prompt-dialog')?.shadowRoot`;
const CONNECT = `${SR}.querySelector('koan-ssh-connect-dialog')?.shadowRoot`;

// The core's last "koan-remote" and "koan-ssh-prompts", as the shell holds them.
const remote = async () => JSON.parse(await shell(`JSON.stringify(${APP}.remote_)`) ?? 'null');
const prompts = async () => JSON.parse(await shell(`JSON.stringify(${APP}.sshPrompts_)`) ?? '[]');
const dotColor = () => shell(`${APP}.getAttribute('remote') || ''`);
const waitState = async (states, timeout = 15000) => await waitFor(async () => {
  const r = await remote();
  return r?.remote && states.includes(r.state) ? r : null;
}, timeout);
const describe = async () => JSON.stringify(await remote());
// The prompt the dialog shows (its kind), once one waits.
const waitPrompt = async (kind, timeout = 15000) => await waitFor(async () =>
  (await prompts()).find(p => p.kind === kind) &&
      await shell(`!!${PROMPT}?.querySelector('dialog')?.open`), timeout);
const promptClick = id => shell(`(${PROMPT}.querySelector('#${id}').click(), true)`);
// Trust and Yes ignore clicks for 600 ms after a prompt shows
// (YES_DELAY_MS in ssh_prompt_dialog.ts).
const promptYes = async () => {
  await sleep(700);
  return promptClick('yes');
};
const dotMenu = async item => {
  await shell(`(${DOT}.querySelector('#dot').click(), true)`);
  await sleep(300);
  return shell(`(() => { const b = ${DOT}.querySelector('#${item}');
      if (!b || b.disabled) return false; b.click(); return true; })()`);
};

// "Connect over SSH…" from the profile button's menu, the host typed into
// the dialog, Enter. Returns the aliases the dialog offered for `typed`.
async function connectFromDialog(host, typed = host) {
  await shell(`(${SR}.querySelector('#avatarButton').click(), true)`);
  await sleep(300);
  await shell(`(${SR}.querySelectorAll('#profileMenu .menuItem')[1].click(), true)`);
  const open = await waitFor(() => shell(`!!${CONNECT}?.querySelector('dialog')?.open`), 5000);
  if (!open) return null;
  const setField = text => shell(`(() => { const i = ${CONNECT}.querySelector('#host');
      i.value = ${JSON.stringify(text)};
      i.dispatchEvent(new Event('input', {bubbles: true, composed: true})); return true; })()`);
  await setField(typed);
  await sleep(500);  // The aliases arrive from the core.
  const offered = await shell(`[...${CONNECT}.querySelectorAll('.option')].map(o => o.textContent.trim())`);
  await setField(host);
  await shell(`(${CONNECT}.querySelector('#host').dispatchEvent(new KeyboardEvent('keydown',
      {key: 'Enter', bubbles: true, composed: true})), true)`);
  return offered ?? [];
}

// ---- Pages.
async function openTab(url = URL) {
  const targetId = (await browserCall('Target.createTarget', { url })).result?.targetId;
  return await waitFor(async () => (await pages()).find(p => p.id === targetId), 8000);
}
// Which page a tab shows: 'box', 'here', or the error page's text.
async function shows(page) {
  const text = await evalIn(page, 'document.body?.innerText ?? ""') ?? '';
  if (text.includes('Served by the box')) return 'box';
  if (text.includes('This machine')) return 'here';
  return `error page: ${text.replace(/\s+/g, ' ').slice(0, 80)}`;
}
// Reloads `page` and waits for its next document to finish loading.
async function reload(page) {
  const c = await connect(page.webSocketDebuggerUrl);
  await c.send('Page.enable');
  await c.send('Page.reload', { ignoreCache: true });
  await sleep(300);
  await waitFor(async () => (await c.send('Runtime.evaluate',
      { expression: 'document.readyState', returnByValue: true })).result?.result?.value === 'complete',
      10000);
  c.close();
}
const failsClosed = async page => (await shows(page)).startsWith('error page');

// ---- Direct first.
step('The profile is direct: localhost is this machine, no dot');
const tab = await openTab();
await sleep(1500);
check('The page is this machine\'s', await shows(tab) === 'here', await shows(tab));
check('No dot while direct', (await remote())?.remote === false &&
      await shell(`!${SR}.querySelector('koan-remote-dot')`), await describe());

// ---- The dialog and the Trust prompt.
step('Connect over SSH: the dialog offers the config\'s aliases; Enter connects');
const offered = await connectFromDialog('testbox', 'testb');
check('The dialog offered testbox for "testb"', (offered ?? []).includes('testbox'),
      JSON.stringify(offered));
check('The profile is remote with testbox', !!await waitFor(async () =>
      (await remote())?.host === 'testbox', 5000), await describe());

step('The host key isn\'t known: the Trust prompt, the page fails meanwhile');
check('The Trust prompt shows', !!await waitPrompt('hostKey'), JSON.stringify(await prompts()));
const fingerprint = await shell(`${PROMPT}.querySelector('#fingerprint')?.textContent?.trim() ?? ''`);
check('...with the fingerprint in full', /^SHA256:[A-Za-z0-9+/]{43}$/.test(fingerprint), fingerprint);
check('...and Don\'t Trust has focus (Enter refuses)',
      await shell(`${PROMPT}.activeElement?.id`) === 'no', await shell(`${PROMPT}.activeElement?.id`));
check('The heading asks about the key, the line under it names the host',
      await shell(`${PROMPT}.querySelector('#heading')?.textContent?.trim()`) ===
          'Trust this host key?' &&
      (await shell(`${PROMPT}.querySelector('#destination')?.textContent ?? ''`))
          .includes('testbox'));
check('The dot is yellow while ssh waits', await dotColor() === 'yellow', await dotColor());
await reload(tab);
check('The page fails, never this machine\'s', await failsClosed(tab), await shows(tab));
check('known_hosts is still empty', box.knownHosts().trim() === '', box.knownHosts());

step('Don\'t Trust: red, nothing trusted, no retry');
await promptClick('no');
const refused = await waitState(['failed']);
check('The state is failed: the key wasn\'t trusted',
      refused?.failure === 'host-key-not-verified', await describe());
check('The dot is red', await dotColor() === 'red', await dotColor());
check('known_hosts is still empty', box.knownHosts().trim() === '', box.knownHosts());
await sleep(3000);
check('It doesn\'t retry by itself', (await remote())?.state === 'failed' &&
      sshFor('testbox').length === 0, await describe());

step('Reconnect from the dot\'s menu, then Trust');
check('The menu has Reconnect', await dotMenu('reconnect'));
check('The Trust prompt shows again', !!await waitPrompt('hostKey'));
await promptYes();
check('Connected, and the dot is green', !!await waitState(['connected']) &&
      await dotColor() === 'green', await describe());
check('The failed tab reloads itself to the box\'s page',
      !!await waitFor(async () => await shows(tab) === 'box', 10000), await shows(tab));
check('known_hosts now has testbox', /^testbox /m.test(box.knownHosts()), box.knownHosts());
check('One ssh runs', sshFor('testbox').length === 1, JSON.stringify(sshFor('testbox')));

// ---- The box goes down and comes back.
step('The box goes down: the dot leaves green, the page fails');
box.down();
check('The dot turns yellow (reconnecting)', !!await waitState(['reconnecting', 'connecting']) &&
      await dotColor() === 'yellow', await describe());
const down = await remote();
check('...with a reason', !!down?.failure || down?.state === 'connecting', JSON.stringify(down));
await reload(tab);
check('The page fails while the box is down, never this machine\'s', await failsClosed(tab),
      await shows(tab));
step('The box comes back: the tunnel reconnects by itself');
box.up();
check('The dot turns green again', !!await waitState(['connected'], 70000), await describe());
await reload(tab);
check('The page is the box\'s again', await shows(tab) === 'box', await shows(tab));

// ---- A key passphrase, and a shell reload while it waits.
step('Another host, testbox-pass: its key asks for a passphrase');
await connectFromDialog('testbox-pass');
// testbox-pass is a host key alias of its own: trusted first, as a user would.
if (await waitFor(async () => (await prompts()).find(p => p.kind === 'hostKey' ||
                                                          p.kind === 'passphrase'), 15000) &&
    (await prompts())[0]?.kind === 'hostKey') {
  await promptYes();
}
check('The passphrase prompt shows', !!await waitPrompt('passphrase'), JSON.stringify(await prompts()));
check('...with one masked field, focused',
      await shell(`${PROMPT}.querySelector('#secret')?.type`) === 'password' &&
      await shell(`${PROMPT}.activeElement?.id`) === 'secret');
step('The shell reloads while the prompt waits: the prompt comes back');
const before = (await prompts()).map(p => p.id);
await shell('(location.reload(), true)');
await sleep(2500);
check('The same prompt is shown again', !!await waitPrompt('passphrase') &&
      JSON.stringify((await prompts()).map(p => p.id)) === JSON.stringify(before),
      JSON.stringify(await prompts()));
step('Cancel: the attempt ends, ssh is gone');
await promptClick('cancel');
check('Failed: cancelled', (await waitState(['failed']))?.failure === 'cancelled', await describe());
check('No ssh for testbox-pass', !!await waitFor(() => sshFor('testbox-pass').length === 0, 5000));
step('Reconnect, the passphrase, Continue');
await dotMenu('reconnect');
check('The passphrase prompt shows again', !!await waitPrompt('passphrase'));
step('An answer too long for ssh: refused in the dialog, the prompt stays');
await shell(`(() => { const i = ${PROMPT}.querySelector('#secret');
    i.value = 'x'.repeat(1100);
    i.dispatchEvent(new Event('input', {bubbles: true, composed: true})); return true; })()`);
await promptClick('continue');
check('The dialog says the answer is too long and keeps the prompt',
      (await shell(`${PROMPT}.querySelector('#error')?.textContent ?? ''`)).includes('too long') &&
      !!await waitPrompt('passphrase', 2000));
await shell(`(() => { const i = ${PROMPT}.querySelector('#secret');
    i.value = ${JSON.stringify(PASSPHRASE)};
    i.dispatchEvent(new Event('input', {bubbles: true, composed: true})); return true; })()`);
await promptClick('continue');
check('Connected through testbox-pass', !!await waitState(['connected']) &&
      (await remote())?.host === 'testbox-pass', await describe());
check('The field is empty again (the shell keeps no copy)',
      await shell(`${PROMPT}?.querySelector('#secret')?.value ?? ''`) === '');

// ---- A password that is cancelled is never sent.
step('testbox-pw (password only): Cancel sends no password');
await connectFromDialog('testbox-pw');
check('The password prompt shows', !!await waitPrompt('password'), JSON.stringify(await prompts()));
await promptClick('cancel');
check('Failed: cancelled', (await waitState(['failed']))?.failure === 'cancelled', await describe());
await sleep(1000);
check('The sshd got no password request at all', box.passwordRequests() === 0,
      `${box.passwordRequests()} request(s)`);

// ---- Stop using.
step('Back to testbox, then Stop using testbox: direct again at once');
await connectFromDialog('testbox');
check('Connected to testbox', !!await waitState(['connected']), await describe());
check('The menu has Stop using', await dotMenu('stop'));
check('The profile is direct and the dot is gone', !!await waitFor(async () =>
      (await remote())?.remote === false && await shell(`!${SR}.querySelector('koan-remote-dot')`),
      5000), await describe());
check('No ssh is left', !!await waitFor(() => tunnelSshPids(box.config).length === 0, 5000),
      JSON.stringify(tunnelSshPids(box.config)));
await reload(tab);
check('The page is this machine\'s again', await shows(tab) === 'here', await shows(tab));

box.stop();
finish();
