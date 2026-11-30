// End-to-end test: agent control works in Koan's Flatpak (#628), approved per
// `koan` process. Inside the Flatpak's user namespace the kernel won't let
// the browser read a host program's /proc/<pid>/exe, so Koan can't verify
// which program connects; it serves such a program as unverified and asks
// the user about each new process (koan_agent_peer.h, koan_agent_session.h).
// The pairing and the dialog are covered by the unit tests and the PR's
// Flatpak test; this checks what a user of the Flatpak sees in Settings, and
// that the gateway runs there as it does elsewhere.
//
// Agent ready is on in the seeded Local State (local_state/
// agent_control_flatpak.json). In and out of a Flatpak the pane has its rows
// and "Set up agents", and the gateway listens. In the Flatpak, "Set up
// agents" is the command to run on the host, and it says that each koan
// process is asked about, marked unverified.
//
//   scripts/e2e/run.sh agent_control_flatpak
//   Against the Flatpak: start it with --remote-debugging-port=$CDP_PORT,
//   --user-data-dir=<dir> and that Local State, then
//   CDP_PORT=... KOAN_CHROME_ARGS=--user-data-dir=<dir> node <this file>
//   (KOAN_PROFILE_ON_HOST=<dir as the host sees it>, if it differs).
import fs from 'node:fs';
import path from 'node:path';
import {
  browserCall, check, evalIn, finish, pages, searchSettings, settingsCall, showPane, sleep,
  waitFor,
} from './lib/koan.mjs';
import { skipped } from './lib/mac.mjs';

const J = JSON.stringify;
const targetId = (await browserCall('Target.createTarget',
    { url: 'chrome://settings/koan/agents', newWindow: true })).result.targetId;
const settings = await waitFor(async () => (await pages()).find(p => p.id === targetId), 8000);
await waitFor(() => evalIn(settings,
    `window.koanSettingsRoot?.getElementById('pane')?.childElementCount > 0`), 8000);
const info = await settingsCall(settings, 'koanGetSettings');
check('The settings page opens with Koan\'s rows', (info?.rows?.length ?? 0) > 0);
// The setup handler says whether Koan runs in a Flatpak (it then shows the
// command to run on the host instead of a button).
const setup = await settingsCall(settings, 'koanGetAgentSetup');
const inFlatpak = !!setup?.sandboxed;
console.log(`(${inFlatpak ? 'in the Flatpak' : 'not in a Flatpak'})`);

const agentGroups = new Set(info.groups.filter(g => g.pane === 'agents').map(g => g.id));
const agentRows = info.rows.filter(r => agentGroups.has(r.group));
await evalIn(settings, showPane('agents'));
await sleep(500);
const pane = await waitFor(() => evalIn(settings, `(() => {
  const pane = koanSettingsRoot.getElementById('pane');
  return pane?.childElementCount ? {
    text: pane.textContent,
    setup: !!koanSettingsRoot.getElementById('group-agent-setup'),
    button: !!koanSettingsRoot.getElementById('agent-setup-button'),
    command: koanSettingsRoot.getElementById('agent-setup-command')?.textContent ?? null,
    unverified: koanSettingsRoot.getElementById('agent-setup-unverified')?.textContent ?? null,
  } : null;
})()`), 4000);

check('The Agent Control pane has its rows (Agent ready among them)',
      agentRows.some(r => r.pref === 'koan.agent_control.enabled'),
      agentRows.map(r => r.pref).join(', '));
check('...and no "not available" note (option A is gone)',
      !info.agentControlOff && !/isn.t available in the Flatpak/.test(pane?.text ?? ''));
check('...and "Set up agents" is shown', !!pane?.setup);
check('...and the pane names no Mac off the Mac',
      process.platform === 'darwin' || !/\bMac\b/.test(pane?.text ?? ''));

if (inFlatpak) {
  check('Flatpak: "Set up agents" gives the command to run on the host, not a button',
        !pane?.button && / setup$/.test(pane?.command ?? ''), J(pane?.command));
  check('Flatpak: it says each koan process is asked about, marked unverified',
        /each new koan process/.test(pane?.unverified ?? '') &&
            /unverified/.test(pane?.unverified ?? ''),
        J(pane?.unverified));
} else {
  check('Not in a Flatpak: "Set up agents" is a button, with no Flatpak note',
        pane?.button && pane?.unverified === null, J({...pane, text: undefined}));
}

const args = (process.env.KOAN_CHROME_ARGS ?? '').split('\n').filter(Boolean);
const userDataDir = process.env.KOAN_PROFILE_ON_HOST ??
    args.find(a => a.startsWith('--user-data-dir='))?.split('=').slice(1).join('=');
const discovery = userDataDir && path.join(userDataDir, 'AgentControl', 'agent.json');
if (!discovery) {
  skipped('With Agent ready on, the gateway listens', 'no --user-data-dir in KOAN_CHROME_ARGS');
} else {
  check(`${inFlatpak ? 'Flatpak' : 'Not in a Flatpak'}: with Agent ready on, the gateway ` +
            'listens (AgentControl/agent.json)',
        await waitFor(() => fs.existsSync(discovery), 8000), discovery);
}
await evalIn(settings, searchSettings('agent'));
check('A search for "agent" shows "Set up agents"',
      await waitFor(() => evalIn(settings,
          `!!koanSettingsRoot.getElementById('group-agent-setup')`), 4000));
await browserCall('Target.closeTarget', { targetId });
finish();
