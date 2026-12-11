// Setup of split_picker.mjs, run by scripts/e2e/run.sh and
// scripts/mac/suite.sh before Koan starts (KOAN_PROFILE set): a profile whose
// saved pinned list (koan.pinned_tabs) already holds Chrome's tab picker, as
// builds before #830 saved it, next to an ordinary pinned page. Such a list
// brought back a lone picker at every start, which crashed the browser.
import { mkdirSync, writeFileSync } from 'node:fs';
import path from 'node:path';

const profile = process.env.KOAN_PROFILE;
if (!profile) {
  console.error('setup/split_picker.mjs: KOAN_PROFILE is not set');
  process.exit(1);
}
mkdirSync(path.join(profile, 'Default'), { recursive: true });
writeFileSync(path.join(profile, 'Default', 'Preferences'), JSON.stringify({
  koan: {
    pinned_tabs: [
      { id: 'split-picker-seed-0', title: 'Version', url: 'chrome://version/', tile: false },
      { id: 'split-picker-seed-1', title: '',
        url: 'chrome://tab-search.top-chrome/split_new_tab_page.html', tile: false },
    ],
  },
}));
// Tells the test the list was seeded.
writeFileSync(path.join(profile, 'split_picker.seeded'), '');
console.log('split_picker: seeded a pinned list holding the tab picker');
