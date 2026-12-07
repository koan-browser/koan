// End-to-end test of a Space connected over SSH (#445, #470): Koan's managed
// tunnel against a throwaway sshd in a network namespace of its own
// (lib/sshd.mjs), with its own keys, known_hosts and `ssh -F` config
// (space_ssh.flags), never the tester's. The box's 127.0.0.1:<port> page
// ("Served by the box") differs from this machine's on the same port ("This
// machine"), so a page shows which way it went.
//
// The profiles and Spaces come from prefs/space_ssh.json: Start (direct), and
// one Space per test host: Box (testbox), New (accept-new in the config),
// Pass (a key passphrase), Pw (password only), Banner (a ProxyCommand that
// forges ssh's old proof lines and squats Koan's port), Tarpit (a server
// that never finishes key exchange), Notice (a "touch your key" notice, then
// the tarpit) and Stall (signs in, then never prints Koan's ready line).
//
// Checks:
// - fail closed: before the host key is trusted, after it is refused, and
//   while the box is down, the Space's page fails and is never this machine's;
//   other Spaces stay direct;
// - the Trust dialog: Don't Connect leaves known_hosts empty and the dot red;
//   Reconnect, Trust and Connect connect, the failed tab reloads to the box's
//   page, one ssh runs, and Settings › Profiles says so;
// - the box going down and coming back: the dot leaves green and comes back
//   by itself;
// - review 3: "StrictHostKeyChecking accept-new" still shows the Trust dialog;
//   forged proof lines never connect (the squatter gets no connection, and
//   ssh's own tunnel connects next); a cancelled password sends no password
//   (the sshd log);
// - review 4: a stall before ssh signs in (Tarpit) ends after 30 s and is
//   retried; a notice doesn't stop that clock (Notice); a stall after it
//   (Stall) turns red after 30 s and isn't retried;
// - a key passphrase: Cancel, then Sign In;
// - the last tab: 30 s after it closes the ssh is gone and the dot is grey;
// - quit leaves no ssh.
// Skipped (exit 77) where an unprivileged user and network namespace or
// sshd isn't available. Linux only (run.sh).
//
// SSH_E2E_ONLY=review3 or review4 runs only those checks (the videos').
// The Stall check needs Koan to run with SHELL=lib/ssh_stall_shell.sh (ssh
// runs LocalCommand through $SHELL); otherwise it is skipped.
//
// noexec (finding 4), only when Koan's TMPDIR is on a noexec mount (e.g. a
// FUSE mount with -o noexec): the password dialog still appears, the helper
// running from <profile>/KoanSsh. With SSH_E2E_NOEXEC_MOUNT=<command> (run
// as `<command> <dir>`, it mounts a noexec file system on <dir>), that
// folder is made noexec too: then ssh isn't started at all, the dot says
// why, and the sshd gets no password.
import { spawnSync } from 'node:child_process';
import fs from 'node:fs';
import http from 'node:http';
import os from 'node:os';
import net from 'node:net';
import { CDP_PORT, browserCall, check, connect, evalIn, finish, markDocument, pages, sleep,
         viewMouse, viewTree, waitFor, waitLoaded, typeInto, openMenus, pickMenu } from './lib/koan.mjs';
import { fatalInLog, skip, skipped, spaceButtons } from './lib/mac.mjs';
import { PASSPHRASE, sshBoxWhyNot, startBox, stallShell, tunnelSshPids } from './lib/sshd.mjs';

const ONLY_REVIEW3 = process.env.SSH_E2E_ONLY === 'review3';
const ONLY_REVIEW4 = process.env.SSH_E2E_ONLY === 'review4';
const FULL = !ONLY_REVIEW3 && !ONLY_REVIEW4;
// Captions for a recorded run (the PR test recorder's PRTEST_STEPS).
const step = text => {
  console.log(`STEP  ${text}`);
  if (process.env.PRTEST_STEPS) {
    fs.appendFileSync(process.env.PRTEST_STEPS, JSON.stringify({ t: Date.now(), text }) + '\n');
  }
};
const look = (ms = 1500) => sleep(ms);

const why = sshBoxWhyNot();
if (why) skip(`space_ssh: ${why}; the fail-closed and tunnel-state checks need a throwaway sshd`);

const freePort = () => new Promise(resolve => {
  const s = net.createServer().listen(0, '127.0.0.1', () => {
    const { port } = s.address();
    s.close(() => resolve(port));
  });
});
const PAGE_PORT = await freePort();
const PASSWORD_PORT = await freePort();
// This machine's page, on the port the box serves its own on.
const here = http.createServer((req, res) => {
  res.writeHead(200, { 'content-type': 'text/html; charset=utf-8', 'cache-control': 'no-store' });
  res.end('<!doctype html><title>This machine</title><body style="background:#f5dcd7;' +
          'font:24px sans-serif"><h1>This machine</h1><p>Not the SSH host.</p>');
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

// ---- Koan's UI.
const buttons = async () => await waitFor(async () => {
  const found = spaceButtons(await viewTree());
  return found.length > 1 ? found : null;
}, 10000) ?? [];
// Shows the Space `name` (a click on its button; a second one if the first
// didn't take).
async function show(name) {
  for (let i = 0; i < 2; i++) {
    const button = (await buttons()).find(b => b.name === name);
    if (!button) return false;
    if (button.active) return true;
    await viewMouse(button.view, 'mousePressed', 6, 6);
    await viewMouse(button.view, 'mouseReleased', 6, 6);
    if (await waitFor(async () => (await buttons()).find(b => b.name === name)?.active, 5000)) {
      return true;
    }
  }
  console.log(`show(${name}) failed: ${JSON.stringify((await buttons()).map(b => [b.name, b.active]))}`);
  return false;
}
async function openIn(name, url = URL) {
  if (!await show(name)) return null;
  const targetId = (await browserCall('Target.createTarget', { url })).result?.targetId;
  return await waitFor(async () => (await pages()).find(p => p.id === targetId), 8000);
}
const click = async view => {
  await viewMouse(view, 'mousePressed', Math.round(view.w / 2), Math.round(view.h / 2));
  await viewMouse(view, 'mouseReleased', Math.round(view.w / 2), Math.round(view.h / 2));
  await sleep(600);
};
// The shown Space header's SSH dot: {view, text} (its tooltip, "SSH: host —
// state"), or null.
async function dot() {
  const vs = await viewTree();
  const v = vs.find(v => v.shown && v.cls === 'LabelButton' && v.path.includes('KoanSpaceHeaderView') &&
                         (v.props.TooltipText ?? '').startsWith('SSH: '));
  return v ? { view: v, text: v.props.TooltipText } : null;
}
const dotText = async () => (await dot())?.text ?? '(no dot)';
const waitDot = async (re, timeout) => await waitFor(async () => re.test(await dotText()), timeout);
// A dialog's button by its label, while the dialog shows.
const dialogButton = async label => (await viewTree()).find(
    v => v.shown && v.cls === 'MdTextButton' && v.props.Text === label);
const dialogTitled = async title => (await viewTree()).some(
    v => v.shown && v.cls === 'Label' && v.props.Text === title);
// Which page a tab shows: 'box', 'here', or the error page's text.
async function shows(page) {
  const text = await evalIn(page, 'document.body?.innerText ?? ""') ?? '';
  if (text.includes('Served by the box')) return 'box';
  if (text.includes('This machine')) return 'here';
  return `error page: ${text.replace(/\s+/g, ' ').slice(0, 80)}`;
}
// Reloads `page` and waits for the new document (the page or its error page)
// to load, not a fixed time (#820).
const reload = async page => {
  const mark = await markDocument(page);
  await evalIn(page, 'location.reload(), true');
  await waitLoaded(page, { since: mark });
};
// The dot's menu › Reconnect (the second item from the end).
async function reconnect() {
  const d = await dot();
  if (!d) return false;
  await click(d.view);
  const menu = await waitFor(async () => openMenus(await viewTree()).at(-1), 3000);
  if (!menu) return false;
  return !await pickMenu(menu.items.length - 2);
}

const up = async () => !!await fetch(`http://127.0.0.1:${CDP_PORT}/json/version`).catch(() => null);
const alive = async () => !!(await browserCall('Browser.getVersion').catch(() => null))?.result?.product;

// Box's tabs, to close them all for the last-tab check.
const boxTabs = [];

const names = (await buttons()).map(b => b.name).join();
check('The stored Spaces are recreated',
      names === 'Start,Box,New,Pass,Pw,Banner,Tarpit,Notice,Stall', names);

if (FULL) {
  // ---- Direct, then the Trust dialog.
  step('Start (no profile) is direct: localhost there is this machine');
  const start = await openIn('Start');
  // The page takes about 2 s on the private Linux desktop (#820).
  await waitLoaded(start);
  check('Start shows this machine\'s page', await shows(start) === 'here', await shows(start));

  step('A tab in Box starts its tunnel: Trust testbox? appears, the page fails');
  const boxPage = await openIn('Box');
  boxTabs.push(boxPage);
  const trust = await waitFor(() => dialogButton('Trust and Connect'), 15000);
  check('The Trust dialog asks about testbox', !!trust && await dialogTitled('Trust testbox?'));
  check('...the page fails meanwhile, never this machine\'s',
        (await shows(boxPage)).startsWith('error page'), await shows(boxPage));
  check('...and known_hosts is still empty', box.knownHosts().trim() === '', box.knownHosts());
  await look();

  step('Don\'t Connect: the dot turns red, nothing is trusted');
  await click(await dialogButton('Don’t Connect'));
  check('The dot says the key wasn\'t trusted',
        !!await waitDot(/Can’t connect: The host's key wasn't trusted/, 10000), await dotText());
  check('known_hosts is still empty', box.knownHosts().trim() === '', box.knownHosts());
  await reload(boxPage);
  check('The page still fails', (await shows(boxPage)).startsWith('error page'), await shows(boxPage));
  await look();

  step('Reconnect from the dot\'s menu, then Trust and Connect');
  check('The dot\'s menu has Reconnect', await reconnect());
  const trust2 = await waitFor(() => dialogButton('Trust and Connect'), 15000);
  check('The Trust dialog shows again', !!trust2);
  if (trust2) await click(trust2);
  check('The dot turns green', !!await waitDot(/— Connected$/, 15000), await dotText());
  check('The failed tab reloads itself to the box\'s page',
        !!await waitFor(async () => await shows(boxPage) === 'box', 10000), await shows(boxPage));
  check('known_hosts now has testbox', /^testbox /m.test(box.knownHosts()), box.knownHosts());
  check('One ssh runs for Box', sshFor('testbox').length === 1, JSON.stringify(sshFor('testbox')));
  await reload(start);
  check('Start is still direct', await shows(start) === 'here', await shows(start));
  await look();

  step('Settings › Profiles shows Box\'s SSH host and state');
  const settingsId = (await browserCall('Target.createTarget',
      { url: 'chrome://settings/koan/tabs' })).result.targetId;
  const settings = await waitFor(async () => (await pages()).find(p => p.id === settingsId), 8000);
  const proxyText = settings && await waitFor(() => evalIn(settings,
      `(() => { try { return koanSettingsRoot.getElementById('profile-proxy-user:sboxprofile')
          .textContent; } catch { return null; } })()`), 15000);
  check('Box\'s row says SSH testbox · Connected', proxyText === 'SSH testbox · Connected',
        String(proxyText));
  await browserCall('Target.closeTarget', { targetId: settingsId });

  // ---- The box goes down and comes back.
  step('The box goes down: the dot leaves green, the page fails');
  box.down();
  check('The dot leaves Connected', !!await waitDot(/— (Reconnecting|Connecting)/, 15000),
        await dotText());
  await reload(boxPage);
  check('The page fails while the box is down, never this machine\'s',
        (await shows(boxPage)).startsWith('error page'), await shows(boxPage));
  step('The box comes back: the tunnel reconnects by itself');
  box.up();
  check('The dot turns green again', !!await waitDot(/— Connected$/, 70000), await dotText());
  await reload(boxPage);
  check('The page is the box\'s again', await shows(boxPage) === 'box', await shows(boxPage));
  check('Still one ssh for Box', sshFor('testbox').length === 1, JSON.stringify(sshFor('testbox')));

  // ---- A key passphrase.
  step('Pass: Sign in to testbox-pass asks for the key\'s passphrase, masked');
  const passPage = await openIn('Pass');
  const trust3 = await waitFor(() => dialogButton('Trust and Connect'), 15000);
  if (trust3) await click(trust3);
  const signIn = await waitFor(() => dialogButton('Sign In'), 15000);
  const field = (await viewTree()).find(v => v.shown && v.cls === 'Textfield' &&
                                             v.path.includes('BubbleDialogModelHostContentsView'));
  check('The dialog has a password field', !!signIn && !!field &&
        /PASSWORD/.test(field.props.TextInputType ?? field.props.InputType ?? 'PASSWORD'),
        JSON.stringify(field?.props ?? {}));
  await click(await dialogButton('Cancel'));
  check('Cancel: "Sign-in cancelled"', !!await waitDot(/Can’t connect: Sign-in cancelled/, 10000),
        await dotText());
  step('Reconnect, type the passphrase, Sign In');
  await reconnect();
  await waitFor(() => dialogButton('Sign In'), 15000);
  const field2 = (await viewTree()).find(v => v.shown && v.cls === 'Textfield' &&
                                              v.path.includes('BubbleDialogModelHostContentsView'));
  if (field2) await typeInto(field2, PASSPHRASE);
  await click(await dialogButton('Sign In'));
  check('Pass connects with the passphrase', !!await waitDot(/— Connected$/, 15000), await dotText());
  check('...and its page is the box\'s',
        !!await waitFor(async () => await shows(passPage) === 'box', 10000), await shows(passPage));
}

// Banner, Pw and Stall use testbox's key (HostKeyAlias): trusted above, or
// here.
if (!FULL) box.trust('testbox');

// Seconds since `start`.
const since = start => Math.round((Date.now() - start) / 1000);
const sshCount = host => sshFor(host).length;
// Waits up to `timeout` for `host`'s attempt with the ssh `first` to end in a
// retry: the dot says "Reconnecting: <why>", or (if that second went by
// between two looks) `first` is gone, a new ssh runs and the dot isn't red.
// What was seen, or null.
const RETRY_TEXT = /Reconnecting: The host or the network didn't answer within 30 seconds/;
async function waitRetry(host, first, timeout) {
  return await waitFor(async () => {
    const text = await dotText();
    if (RETRY_TEXT.test(text)) return text;
    const now = sshFor(host);
    if (first.length === 1 && !now.includes(first[0]) && now.length === 1 &&
        !/Can’t connect/.test(text)) {
      return `retried: ssh ${first[0]} → ${now[0]}, ${text}`;
    }
    return null;
  }, timeout);
}

if (!ONLY_REVIEW3) {
  // ---- Review 4, finding 1: a notice doesn't stop the watchdog.
  step('Notice: ssh shows a "touch your key" notice, and then the server says nothing');
  const noticeStart = Date.now();
  await openIn('Notice');
  const notice = await waitFor(async () => await dialogTitled('Connecting to testbox-notice') &&
                                           /Waiting for you to sign in$/.test(await dotText()), 15000);
  check('The notice shows, and the dot waits (yellow)', !!notice, await dotText());
  await look(2500);
  const noticeSsh = sshFor('testbox-notice');
  step('About 30 s after the notice: the attempt ends and is retried (before review 4: stuck on the notice)');
  const noticeRetry = await waitRetry('testbox-notice', noticeSsh, 45000);
  check('The watchdog ends the attempt after the notice (28-45 s)',
        !!noticeRetry && since(noticeStart) >= 28 && since(noticeStart) <= 45,
        `${noticeRetry ?? await dotText()} after ${since(noticeStart)} s`);
  check('...and closes the notice', !await dialogTitled('Connecting to testbox-notice'));
  // The notice comes once (ssh_proxy.py): the next attempt is the plain tarpit.
  check('The next attempt starts by itself (yellow again, one ssh)',
        !!await waitDot(/— Connecting…$/, 10000) && sshCount('testbox-notice') === 1,
        `${await dotText()}, ssh ${JSON.stringify(sshFor('testbox-notice'))}`);
  await look(2500);
  // A notice still open (before the fix) would keep the other Spaces out of
  // reach. The Spaces' tabs stay open; their tunnels keep retrying.
  const hide = await dialogButton('Hide');
  if (hide) await click(hide);

  // ---- Review 3 finding 3, review 4 finding 2: a server that never
  // finishes key exchange. The attempt ends after 30 s and, since ssh hadn't
  // signed in, is retried.
  step('Tarpit: the server sends its version and then nothing');
  const tarpitStart = Date.now();
  await openIn('Tarpit');
  await sleep(15000);
  check('After 15 s, still connecting (yellow)', /— Connecting…$/.test(await dotText()), await dotText());
  const firstSsh = sshFor('testbox-tarpit');
  step('About 30 s in: the attempt ends and is retried (before review 4: red for good)');
  const retrying = await waitRetry('testbox-tarpit', firstSsh, 30000);
  check('The attempt ends after the timeout (28-45 s): retried, not red',
        !!retrying && since(tarpitStart) >= 28 && since(tarpitStart) <= 45,
        `${retrying ?? await dotText()} after ${since(tarpitStart)} s`);
  check('...and its ssh is gone', firstSsh.length === 1 &&
        !firstSsh.some(pid => sshFor('testbox-tarpit').includes(pid)),
        `${JSON.stringify(firstSsh)} → ${JSON.stringify(sshFor('testbox-tarpit'))}`);
  check('The dot turns yellow again: the next attempt runs by itself',
        !!await waitDot(/— Connecting…$/, 10000) && sshCount('testbox-tarpit') === 1,
        `${await dotText()}, ssh ${JSON.stringify(sshFor('testbox-tarpit'))}`);
  await look(2500);

  // ---- Review 4, finding 2: a stall after ssh signed in isn't retried.
  if (process.env.SHELL !== stallShell) {
    skipped('Stall (signed in, never ready)', `Koan's SHELL isn't ${stallShell}`);
  } else {
    step('Stall: ssh signs in, then never says the tunnel is ready');
    const signIns = () => (box.keyLog().match(/Accepted publickey/g) ?? []).length;
    const signInsBefore = signIns();
    const stallStart = Date.now();
    const stallPage = await openIn('Stall');
    check('The box accepts the sign-in',
          !!await waitFor(() => signIns() > signInsBefore, 15000), `${signIns()} sign-ins`);
    await sleep(10000);
    check('10 s in, still connecting (yellow)', /— Connecting…$/.test(await dotText()),
          await dotText());
    check('...and the page fails, never this machine\'s',
          (await shows(stallPage)).startsWith('error page'), await shows(stallPage));
    step('About 30 s in: red, "ssh signed in but didn\'t open it", and no retry');
    const red = await waitDot(/Can’t connect: Koan couldn't confirm the tunnel: ssh signed in/, 35000);
    check('The dot turns red after the timeout (28-45 s)',
          !!red && since(stallStart) >= 28 && since(stallStart) <= 45,
          `${await dotText()} after ${since(stallStart)} s`);
    check('...and its ssh is gone', sshCount('testbox-stall') === 0,
          JSON.stringify(sshFor('testbox-stall')));
    await look(10000);
    check('10 s later: still red, no new attempt',
          /Can’t connect: Koan couldn't confirm/.test(await dotText()) &&
          sshCount('testbox-stall') === 0,
          `${await dotText()}, ssh ${JSON.stringify(sshFor('testbox-stall'))}`);
  }
}

if (!ONLY_REVIEW4) {
  // ---- Review 3, finding 1: accept-new in the config still asks.
  step('New: the config says StrictHostKeyChecking accept-new, and Koan still asks');
  const newPage = await openIn('New');
  const trustNew = await waitFor(() => dialogButton('Trust and Connect'), 15000);
  check('accept-new: the Trust dialog appears for testbox-new',
        !!trustNew && await dialogTitled('Trust testbox-new?'), await dotText());
  check('...and testbox-new isn\'t in known_hosts yet', !/^testbox-new /m.test(box.knownHosts()),
        box.knownHosts());
  await look(2500);
  if (trustNew) await click(trustNew);
  check('After Trust and Connect, New connects', !!await waitDot(/— Connected$/, 15000), await dotText());
  check('...and testbox-new is in known_hosts', /^testbox-new /m.test(box.knownHosts()),
        box.knownHosts());
  check('...the page is the box\'s', !!await waitFor(async () => await shows(newPage) === 'box', 10000),
        await shows(newPage));

  // ---- Finding 2: forged proof lines and a squatter on Koan's port.
  step('Banner: a ProxyCommand forges ssh\'s proof lines and squats Koan\'s port');
  const bannerPage = await openIn('Banner');
  check('The forged lines were printed and the port squatted', !!await waitFor(() => box.forged(), 15000));
  check('Banner connects through ssh\'s own tunnel (the next port)',
        !!await waitDot(/— Connected$/, 30000), await dotText());
  check('The squatter got no connection', box.fakeSocksLog().trim() === '',
        box.fakeSocksLog().trim() || 'none');
  check('...and the page is the box\'s',
        !!await waitFor(async () => await shows(bannerPage) === 'box', 10000), await shows(bannerPage));
  await look();

  // ---- Cancelling a password sends none (review 2, and finding 4's check).
  step('Pw: a password-only host; Cancel sends no password');
  await openIn('Pw');
  const trustPw = await waitFor(() => dialogButton('Trust and Connect'), 15000);
  if (trustPw) await click(trustPw);
  const pwSignIn = await waitFor(() => dialogButton('Sign In'), 15000);
  check('The password dialog appears (Sign in to testbox-pw)',
        !!pwSignIn && await dialogTitled('Sign in to testbox-pw'));
  await look();
  if (pwSignIn) await click(await dialogButton('Cancel'));
  check('Cancel: "Sign-in cancelled"', !!await waitDot(/Can’t connect: Sign-in cancelled/, 10000),
        await dotText());
  await sleep(1000);
  check('The sshd got no password request', box.passwordRequests() === 0,
        `${box.passwordRequests()} request(s)`);

  // ---- Finding 4: a noexec temporary folder.
  const noexec = dir => /(^|,)noexec(,|$)/.test(
      spawnSync('findmnt', ['-no', 'OPTIONS', '-T', dir], { encoding: 'utf8' }).stdout.trim());
  const fallback = `${process.env.KOAN_PROFILE}/Default/KoanSsh`;
  if (!noexec(os.tmpdir())) {
    skipped('noexec checks', `TMPDIR (${os.tmpdir()}) isn't mounted noexec`);
  } else {
    check('TMPDIR is noexec, and the password dialog still came: the helper ran from the profile',
          !!pwSignIn && fs.existsSync(fallback), fallback);
    if (!process.env.SSH_E2E_NOEXEC_MOUNT) {
      skipped('noexec profile folder', 'SSH_E2E_NOEXEC_MOUNT is not set');
    } else {
      step('The profile folder is noexec too: Koan doesn\'t start ssh');
      const mount = spawnSync(process.env.SSH_E2E_NOEXEC_MOUNT, [fallback], { encoding: 'utf8' });
      process.on('exit', () => spawnSync('fusermount3', ['-u', fallback]));
      check('The profile\'s helper folder is now noexec', mount.status === 0 && noexec(fallback),
            mount.stderr);
      await show('Pw');
      await reconnect();
      check('The dot says Koan can\'t ask for passwords here',
            !!await waitDot(/Can’t connect: Koan can't ask for passwords here/, 10000), await dotText());
      check('...no password dialog', !await dialogButton('Sign In'));
      check('...no ssh for testbox-pw', sshFor('testbox-pw').length === 0,
            JSON.stringify(sshFor('testbox-pw')));
      await look(2500);
      check('...and the sshd still got no password request', box.passwordRequests() === 0,
            `${box.passwordRequests()} request(s)`);
    }
  }
}

if (FULL) {
  // ---- The last tab, then quit.
  step('Close Box\'s tabs: 30 s later its ssh is gone and the dot is grey');
  await show('Box');
  const before = sshFor('testbox').length;
  for (const p of boxTabs) await browserCall('Target.closeTarget', { targetId: p.id });
  await sleep(10000);
  check('10 s after the last tab, Box\'s ssh still runs (it waits 30 s)',
        before === 1 && sshFor('testbox').length === 1, `${before} → ${sshFor('testbox').length}`);
  check('About 30 s after, Box\'s ssh is gone',
        !!await waitFor(async () => sshFor('testbox').length === 0, 35000),
        JSON.stringify(sshFor('testbox')));
  check('...and the dot is grey (not connected)',
        !!await waitDot(/Not connected \(it connects when a tab opens\)/, 5000), await dotText());
  check('Koan is alive', await alive());
  check('Nothing fatal in the log', !fatalInLog(), fatalInLog());

  step('Quit: no ssh is left');
  await openIn('Box');
  await waitDot(/— Connected$/, 15000);
  const running = tunnelSshPids(box.config).length;
  const v = await (await fetch(`http://127.0.0.1:${CDP_PORT}/json/version`)).json();
  const browser = await connect(v.webSocketDebuggerUrl);
  await browser.send('Browser.close');
  browser.close();
  for (let i = 0; i < 60 && await up(); i++) await sleep(500);
  check('Quit leaves no ssh', running >= 1 &&
        !!await waitFor(async () => tunnelSshPids(box.config).length === 0, 8000),
        `${running} before, ${tunnelSshPids(box.config).length} after`);
}

box.stop();
here.close();
finish();
