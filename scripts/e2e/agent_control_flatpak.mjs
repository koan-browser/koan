// End-to-end test: agent control is off in Koan's Flatpak, and the Agent
// Control pane says so (#489, PR #514, option A). Inside the Flatpak's user
// namespace the kernel won't let the browser read a host program's
// /proc/<pid>/exe, so it can't name a program that connects; until it asks
// again per `koan` process instead (the follow-up), the gateway doesn't
// start there and the pane has no switches and no setup.
//
// Agent ready is on in the seeded Local State (local_state/
// agent_control_flatpak.json). Outside a Flatpak (run.sh's build) the test
// checks that the pane is the usual one and the gateway listens; in the
// Flatpak, that the pane has only the note and nothing listens.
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
const inFlatpak = !!info?.agentControlOff;
console.log(`(${inFlatpak ? 'in the Flatpak' : 'not in a Flatpak'})`);

const agentGroups = new Set(info.groups.filter(g => g.pane === 'agents').map(g => g.id));
const agentRows = info.rows.filter(r => agentGroups.has(r.group));
await evalIn(settings, showPane('agents'));
await sleep(500);
const pane = await waitFor(() => evalIn(settings, `(() => {
  const pane = koanSettingsRoot.getElementById('pane');
  return pane?.childElementCount ? {
    text: pane.textContent,
    note: koanSettingsRoot.getElementById('agent-control-off')?.textContent ?? null,
    setup: !!koanSettingsRoot.getElementById('group-agent-setup'),
    controls: pane.querySelectorAll('input, select, button, textarea').length,
  } : null;
})()`), 4000);

const args = (process.env.KOAN_CHROME_ARGS ?? '').split('\n').filter(Boolean);
const userDataDir = process.env.KOAN_PROFILE_ON_HOST ??
    args.find(a => a.startsWith('--user-data-dir='))?.split('=').slice(1).join('=');
const discovery = userDataDir && path.join(userDataDir, 'AgentControl', 'agent.json');

if (inFlatpak) {
  check('Flatpak: the Agent Control pane says agent control isn\'t available yet',
        /isn.t available in the Flatpak yet/.test(pane?.note ?? ''), J(pane?.note));
  check('...and has no switch, menu or button (no Set Up Agents, no containers)',
        pane && pane.controls === 0 && !pane.setup, J(pane && {...pane, text: undefined}));
  check('...and the page gets no Agent Control rows', agentRows.length === 0,
        agentRows.map(r => r.pref).join(', '));
  check('...nor will it set Agent ready', !await settingsCall(settings, 'koanSetPref',
        'koan.agent_control.enabled', false));
  check('...and the pane names no Mac', !/\bMac\b/.test(pane?.text ?? ''));
  if (!discovery) {
    skipped('Flatpak: the gateway doesn\'t start', 'no --user-data-dir in KOAN_CHROME_ARGS');
  } else {
    // Agent ready is on in Local State; the gateway would have written its
    // discovery file in well under this.
    await sleep(4000);
    check('Flatpak: with Agent ready on, the gateway doesn\'t start (no AgentControl/agent.json)',
          !fs.existsSync(discovery), discovery);
  }
  await evalIn(settings, searchSettings('agent'));
  check('Flatpak: a search for "agent" shows the note',
        await waitFor(() => evalIn(settings,
            `!!koanSettingsRoot.getElementById('agent-control-off')`), 4000));
} else {
  check('Not in a Flatpak: the Agent Control pane has its rows and no Flatpak note',
        agentRows.some(r => r.pref === 'koan.agent_control.enabled') && pane && !pane.note,
        J(pane?.note));
  check('...and "Set up agents" is shown', !!pane?.setup);
  if (!discovery) {
    skipped('Not in a Flatpak: the gateway listens', 'no --user-data-dir in KOAN_CHROME_ARGS');
  } else {
    check('Not in a Flatpak: with Agent ready on, the gateway listens (AgentControl/agent.json)',
          await waitFor(() => fs.existsSync(discovery), 8000), discovery);
  }
}
await browserCall('Target.closeTarget', { targetId });
finish();
