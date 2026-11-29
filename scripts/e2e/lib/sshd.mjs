// A throwaway SSH host for the space_ssh e2e test: an unprivileged sshd in a
// network namespace of its own (lib/ssh_box.py), with its own host key,
// client keys (one with a passphrase), authorized_keys, known_hosts and an
// `ssh -F` config for Koan's --koan-ssh-config. It never uses the tester's
// keys, agent, known_hosts or ~/.ssh/config, and its 127.0.0.1 is its own: a
// page on 127.0.0.1:<pagePort> there differs from this machine's.
//
// Hosts in the config (all reach the same box, through lib/ssh_proxy.py):
//   testbox         key login (id_box), strict host key checking "ask"
//   testbox-new     the same with "StrictHostKeyChecking accept-new"
//   testbox-pass    a key with the passphrase PASSPHRASE
//   testbox-pw      password only: a second sshd, on this machine's
//                   127.0.0.1:`passwordPort` (direct TCP, no ProxyCommand: a
//                   failing askpass then makes ssh send an empty password).
//                   passwordRequests() counts the password requests it got.
//   testbox-banner  testbox's key; its ProxyCommand prints the old proof
//                   lines for Koan's port and listens there itself, once
//   testbox-tarpit  a server that sends its version and then stalls in key
//                   exchange (ssh_proxy.py tarpit)
//   testbox-notice  a ProxyCommand that shows a notice through ssh's askpass
//                   helper ("Confirm user presence", as for a security key)
//                   on the first connection, and then acts as the tarpit
//   testbox-stall   testbox's key; it signs in, and then its LocalCommand
//                   (Koan's ready line) hangs, when Koan runs with
//                   SHELL=lib/ssh_stall_shell.sh (stallShell)
//
// Linux only; needs unprivileged user and network namespaces (unshare -rn),
// /usr/bin/sshd, ssh-keygen, ip and python3: sshBoxWhyNot() says what's
// missing.
import { execFileSync, spawn, spawnSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const LIB = path.dirname(fileURLToPath(import.meta.url));
export const PASSPHRASE = 'koan-e2e-passphrase';
const KEY_PORT = 2222;

// Why the box can't run here, or null.
export function sshBoxWhyNot() {
  if (process.platform !== 'linux') return 'the throwaway sshd needs Linux namespaces';
  for (const tool of ['/usr/bin/sshd', '/usr/bin/ssh-keygen', '/usr/bin/python3']) {
    if (!fs.existsSync(tool)) return `${tool} isn't installed`;
  }
  const ns = spawnSync('unshare', ['-rn', 'sh', '-c', 'ip link set lo up'], { encoding: 'utf8' });
  if (ns.status !== 0) {
    return `no unprivileged user and network namespace (unshare -rn: ${
        (ns.stderr || ns.error?.message || `exit ${ns.status}`).trim()})`;
  }
  return null;
}

const write = (file, text, mode = 0o600) => {
  fs.writeFileSync(file, text);
  fs.chmodSync(file, mode);
};

// Creates the keys and configs in `dir` (made 0700) and starts the box. The
// box's page is on its own 127.0.0.1:`pagePort`; the password-only sshd
// listens on this machine's 127.0.0.1:`passwordPort`.
export async function startBox({ dir, pagePort, passwordPort }) {
  fs.mkdirSync(dir, { recursive: true });
  fs.chmodSync(dir, 0o700);
  const at = name => path.join(dir, name);
  const keygen = (file, passphrase = '') => {
    if (!fs.existsSync(file)) {
      execFileSync('/usr/bin/ssh-keygen', ['-q', '-t', 'ed25519', '-N', passphrase,
                                           '-C', 'koan-e2e', '-f', file]);
    }
  };
  keygen(at('box_host_key'));
  keygen(at('id_box'));
  keygen(at('id_pass'), PASSPHRASE);
  write(at('authorized_keys'),
        fs.readFileSync(at('id_box.pub'), 'utf8') + fs.readFileSync(at('id_pass.pub'), 'utf8'));
  if (!fs.existsSync(at('known_hosts'))) write(at('known_hosts'), '');
  const sshd = (port, auth) => `Port ${port}
ListenAddress 127.0.0.1
HostKey ${at('box_host_key')}
PidFile none
AuthorizedKeysFile ${at('authorized_keys')}
StrictModes no
UsePAM no
AllowTcpForwarding yes
PermitTTY no
LogLevel DEBUG1
PerSourcePenalties no
${auth}
`;
  write(at('sshd_key.conf'), sshd(KEY_PORT,
      'PubkeyAuthentication yes\nPasswordAuthentication no\nKbdInteractiveAuthentication no'));
  write(at('sshd_password.conf'), sshd(passwordPort,
      'PubkeyAuthentication no\nPasswordAuthentication yes\nKbdInteractiveAuthentication no\n' +
      'PermitEmptyPasswords no'));
  const proxy = args => `/usr/bin/python3 ${path.join(LIB, 'ssh_proxy.py')} ${args}`;
  // Specific hosts first: for each option, the first value ssh reads wins.
  write(at('config'), `Host testbox-pass
  IdentityFile ${at('id_pass')}
Host testbox-pw
  HostName 127.0.0.1
  Port ${passwordPort}
  HostKeyAlias testbox
  ProxyCommand none
  PubkeyAuthentication no
  PreferredAuthentications password
  User tester
Host testbox-banner
  HostKeyAlias testbox
  ProxyCommand ${proxy(`forge ${dir} box.sock ${at('fake-socks.log')}`)}
Host testbox-tarpit
  ProxyCommand ${proxy('tarpit')}
Host testbox-notice
  ProxyCommand ${proxy(`notice ${dir}`)}
Host testbox-stall
  HostKeyAlias testbox
Host testbox-new
  StrictHostKeyChecking accept-new
Host *
  IdentityFile ${at('id_box')}
  IdentitiesOnly yes
  IdentityAgent none
  UserKnownHostsFile ${at('known_hosts')}
  GlobalKnownHostsFile /dev/null
  UpdateHostKeys no
  ProxyCommand ${proxy(`relay ${dir} box.sock`)}
`);
  fs.rmSync(at('forged-once'), { force: true });
  fs.rmSync(at('notice-once'), { force: true });
  for (const log of ['sshd-0.log', 'sshd-1.log', 'fake-socks.log']) write(at(log), '');

  const inner = ['/usr/bin/python3', path.join(LIB, 'ssh_box.py'), '--dir', dir,
                 '--page-port', String(pagePort),
                 '--sshd', at('sshd_key.conf'), '--bridge', `box.sock:${KEY_PORT}`];
  const uid = process.getuid(), gid = process.getgid();
  // Root in the outer user namespace brings the loopback up; the nested one
  // maps the tester's uid back, so sshd runs as the tester.
  const box = spawn('unshare', ['-rn', 'sh', '-c',
      `ip link set lo up && exec unshare --user --map-user=${uid} --map-group=${gid} -- "$@"`,
      'box', ...inner], { stdio: ['ignore', 'pipe', 'inherit'] });
  const ready = await new Promise(resolve => {
    let out = '';
    const timer = setTimeout(() => resolve(false), 15000);
    box.stdout.on('data', d => {
      out += d;
      if (out.includes('ready')) {
        clearTimeout(timer);
        resolve(true);
      }
    });
    box.on('exit', () => resolve(false));
  });
  const passwordSshd = spawn('/usr/bin/sshd', ['-D', '-e', '-f', at('sshd_password.conf')],
      { stdio: ['ignore', 'ignore', fs.openSync(at('sshd-1.log'), 'a')] });
  const stop = () => {
    try { box.kill('SIGTERM'); } catch {}
    try { passwordSshd.kill('SIGTERM'); } catch {}
  };
  process.on('exit', stop);
  if (!ready) {
    stop();
    throw new Error('the throwaway sshd box did not start');
  }
  const read = name => fs.existsSync(at(name)) ? fs.readFileSync(at(name), 'utf8') : '';
  return {
    dir,
    config: at('config'),
    // The box's state.
    down: () => box.kill('SIGUSR1'),
    up: () => box.kill('SIGUSR2'),
    stop,
    knownHosts: () => read('known_hosts'),
    // Trusts the box's key for `alias`, as if the user had before.
    trust: alias => fs.appendFileSync(at('known_hosts'),
        `${alias} ${fs.readFileSync(at('box_host_key.pub'), 'utf8').split(' ').slice(0, 2).join(' ')}\n`),
    keyLog: () => read('sshd-0.log'),
    passwordLog: () => read('sshd-1.log'),
    // Password requests the password-only sshd got (an empty one included).
    passwordRequests: () =>
      (read('sshd-1.log').match(/userauth-request for user \S+ service \S+ method password/g) ?? [])
          .length,
    fakeSocksLog: () => read('fake-socks.log'),
    forged: () => fs.existsSync(at('forged-once')),
  };
}

// The SHELL Koan must run with for testbox-stall: ssh runs LocalCommand
// through $SHELL -c.
export const stallShell = path.join(LIB, 'ssh_stall_shell.sh');

// The pids of the tunnels' ssh processes that use `config` (ssh -F config).
export function tunnelSshPids(config) {
  const r = spawnSync('pgrep', ['-f', '--', `^/usr/bin/ssh .*-F ${config} `], { encoding: 'utf8' });
  return r.stdout.split('\n').filter(Boolean).map(Number);
}
