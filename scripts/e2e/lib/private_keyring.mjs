// A throwaway GNOME Keyring on a private D-Bus session bus, for tests of what
// Koan keeps in the Linux keyring (#610). It never touches the user's own
// keyring or screen:
// - the bus has no service files, so nothing on it is D-Bus-activated (not
//   the system's gnome-keyring, which would open the user's keyring files,
//   and not a prompter, which would open on the real screen);
// - the keyring's files live in a temp folder, removed at exit;
// - its password is a fixed dummy, given only to the daemon when it starts
//   (the way a login unlocks it). Nothing ever types it into a prompt.
//
// Koan uses the keyring when it runs with `env: keyring.env` and
// --password-store=gnome-libsecret.
import { execFileSync, spawn } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';

const sleep = ms => new Promise(r => setTimeout(r, ms));
const DUMMY_PASSWORD = 'koan-e2e-dummy';
export const LOGIN = '/org/freedesktop/secrets/collection/login';

// Starts the bus and the keyring daemon (unlocked). With no prompter on the
// bus, an unlock prompt fails at once, as a cancelled one does;
// startPrompter() shows prompts on a private desktop instead.
export async function startPrivateKeyring() {
  // Short: a unix socket path has at most 107 bytes.
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'koan-kr-'));
  fs.chmodSync(dir, 0o700);
  for (const sub of ['data', 'run', 'config']) {
    fs.mkdirSync(path.join(dir, sub), { mode: 0o700 });
  }
  const socket = path.join(dir, 'bus');
  fs.writeFileSync(path.join(dir, 'bus.conf'), `<!DOCTYPE busconfig PUBLIC
 "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN"
 "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">
<busconfig>
  <type>session</type>
  <listen>unix:path=${socket}</listen>
  <policy context="default">
    <allow send_destination="*" eavesdrop="true"/>
    <allow eavesdrop="true"/>
    <allow own="*"/>
  </policy>
</busconfig>
`);
  const children = [];
  const env = { ...process.env, DBUS_SESSION_BUS_ADDRESS: `unix:path=${socket}` };
  delete env.DBUS_SESSION_BUS_PID;
  // The keyring daemon and the prompter get no display but the one asked for.
  const quiet = { ...env, XDG_DATA_HOME: path.join(dir, 'data'),
                  XDG_RUNTIME_DIR: path.join(dir, 'run'),
                  XDG_CONFIG_HOME: path.join(dir, 'config') };
  delete quiet.DISPLAY;
  delete quiet.WAYLAND_DISPLAY;

  const bus = spawn('dbus-daemon', ['--nofork', `--config-file=${dir}/bus.conf`],
                    { stdio: 'ignore' });
  children.push(bus);
  for (let i = 0; i < 50 && !fs.existsSync(socket); i++) await sleep(100);
  if (!fs.existsSync(socket)) throw new Error('private keyring: dbus-daemon did not start');

  const call = (object, method, ...args) => execFileSync('gdbus', [
    'call', '--session', '--timeout', '10', '--dest', 'org.freedesktop.secrets',
    '--object-path', object, '--method', method, ...args],
    { env, encoding: 'utf8', timeout: 15000, stdio: 'pipe' }).trim();

  let daemon = null;
  // Starts the keyring daemon, unlocking the login keyring with the dummy
  // password (creating it the first time).
  async function startDaemon() {
    daemon = spawn('gnome-keyring-daemon',
                   ['--foreground', '--unlock', '--components=secrets',
                    `--control-directory=${path.join(dir, 'run')}`],
                   { env: quiet, stdio: ['pipe', 'ignore', 'ignore'] });
    children.push(daemon);
    daemon.stdin.end(DUMMY_PASSWORD);
    for (let i = 0; i < 50; i++) {
      try {
        if (call('/org/freedesktop/secrets', 'org.freedesktop.DBus.Properties.Get',
                 'org.freedesktop.Secret.Service', 'Collections').includes(LOGIN)) return;
      } catch {}
      await sleep(200);
    }
    throw new Error('private keyring: gnome-keyring-daemon did not start');
  }
  async function stopDaemon() {
    if (!daemon) return;
    const gone = new Promise(r => daemon.once('exit', r));
    daemon.kill();
    await Promise.race([gone, sleep(5000)]);
    daemon = null;
  }
  await startDaemon();

  const prop = (object, iface, name) =>
      call(object, 'org.freedesktop.DBus.Properties.Get', iface, name);
  const keyring = {
    env,
    dir,
    // Locks the login keyring, as when it isn't unlocked at login.
    lock: () => call('/org/freedesktop/secrets', 'org.freedesktop.Secret.Service.Lock',
                     `['${LOGIN}']`),
    locked: () => prop(LOGIN, 'org.freedesktop.Secret.Collection', 'Locked').includes('true'),
    // Starts a gcr-prompter on this bus, showing on the Wayland display
    // `waylandSocket` (an absolute path: a private desktop's, never the
    // user's). It quits when idle, so start it just before the prompt.
    async startPrompter(waylandSocket) {
      const p = spawn('/usr/lib/gcr-prompter', [], {
        env: { ...quiet, WAYLAND_DISPLAY: waylandSocket, GDK_BACKEND: 'wayland' },
        stdio: 'ignore',
      });
      children.push(p);
      await sleep(1000);
    },
    // Restarts the daemon unlocked: the login keyring unlocked at login.
    async unlockByRelogin() {
      await stopDaemon();
      await startDaemon();
    },
    // The labels of the login keyring's items (they are readable while it is
    // locked too).
    labels() {
      const items = prop(LOGIN, 'org.freedesktop.Secret.Collection', 'Items')
          .match(/'\/[^']+'/g) ?? [];
      return items.map(i => prop(i.slice(1, -1), 'org.freedesktop.Secret.Item', 'Label')
          .match(/'(.*)'/)?.[1]);
    },
    stop() {
      for (const c of children.reverse()) {
        try { c.kill(); } catch {}
      }
      try { fs.rmSync(dir, { recursive: true, force: true }); } catch {}
    },
  };
  process.on('exit', () => keyring.stop());
  return keyring;
}
