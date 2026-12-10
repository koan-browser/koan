// End-to-end test of the quit key on Linux (#838): Ctrl+Q quits Koan from a
// page that takes every key (preventDefault), as the app menu's Exit does,
// and the tab comes back on the next start. (The shell isn't a CDP page
// target: Ctrl+Q with the sidebar focused is a by-hand check.) Before #838 no
// key quit on Linux: Chromium binds none there and Koan's table added none.
//
//   scripts/e2e/run.sh quit_key
//
// macOS: Cmd+Q is the menu bar's (AppController), which CDP keys don't reach;
// check it by hand (see the pull request's test plan).
import { spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { CDP_PORT, CTRL, IS_MAC, SHIFT, check, finish, key, pages, sleep, waitFor }
  from './lib/koan.mjs';

if (IS_MAC) {
  console.log('SKIP quit_key: Cmd+Q goes through the menu bar on macOS; test it by hand');
  process.exit(0);
}

const VK_Q = 81;
const args = process.env.KOAN_CHROME_ARGS.split('\n').filter(Boolean);
const profile = args.find(a => a.startsWith('--user-data-dir='))?.split('=').slice(1).join('=');
const up = () => fetch(`http://127.0.0.1:${CDP_PORT}/json/version`,
                       { signal: AbortSignal.timeout(2000) }).then(() => true, () => false);
const exitType = () => {
  try {
    return JSON.parse(fs.readFileSync(path.join(profile, 'Default', 'Preferences'), 'utf8'))
        ?.profile?.exit_type;
  } catch {
    return undefined;
  }
};

// Starts Koan again on the same profile, without URLs (the session restores).
let relaunched;
process.on('exit', () => relaunched?.kill());
async function relaunch() {
  relaunched = spawn(args[0], args.slice(1), { stdio: 'ignore' });
  await waitFor(up, 30000);
  await sleep(3000);
}

// A key press that quits can end the browser before its key up is sent.
const press = (target, modifiers, name) => key(target, VK_Q, modifiers, name).catch(() => {});

const quitPage = ps => ps.find(p => p.url.includes('quit_key.html'));

// 1. Ctrl+Q in a page that takes every key.
const page = quitPage(await pages());
check('The test page is open', !!page);
await press(page, CTRL, 'q');
const quit = await waitFor(async () => !(await up()), 15000);
check('Ctrl+Q in a page that takes every key quits Koan', !!quit);
if (!quit) finish();
check('...as a normal exit (Preferences profile.exit_type)', exitType() === 'Normal',
      `exit_type ${exitType()}`);

// 2. The tab comes back on the next start, as after the app menu's Exit.
await relaunch();
const after = await pages();
const again = quitPage(after);
check('After the quit, the next start restores the tab', !!again,
      after.map(p => p.url).join(' '));

// 3. Ctrl+Shift+Q is not a quit key: Koan's is Ctrl+Q, and Chromium binds none
// on Linux.
if (again) {
  await press(again, CTRL | SHIFT, 'Q');
  await sleep(3000);
  check('Ctrl+Shift+Q does not quit', await up());
}
finish();
