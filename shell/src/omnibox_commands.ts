// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be found in
// the LICENSE file.

// Koan: browser commands in the URL bar (research/omnibox.md). Separate
// command palettes died (Edge's, Chrome's Commander); commands inside the URL
// bar lasted (Arc, Zen, Firefox, Vivaldi). They show only when relevant: in
// commands mode (">" first, or Tab on an empty bar) every command is listed;
// otherwise a query of 3+ characters that doesn't look like an address shows
// up to three good matches under the results, never taking Enter from them.
//
// Commands run in the core by name (src/browser/koan_shell_events.cc lists
// what it accepts). Scoring is Zen's
// (ZenUBActionsProvider): cheap enough for ~40 commands on every keystroke.
//
// The bar learns which commands get used (Zen's ZenUBResultsLearner): the
// core keeps a score per command, -5..+5, in a profile pref
// (src/browser/koan_command_ranking.h) and sends it here; this file only
// reads it. A used command rises, one shown and passed over sinks, once per
// engagement (passedOverCommands). Learned commands (score > 0) come first
// and, typed in, show above the results; one wins Enter only when the text is
// its whole label of two words or more, and only a harmless one. Note:
// .agents/notes/features/url-bar.md ("Command ranking").

// TODO(koan): localize the labels with the rest of the shell's strings.

export interface OmniboxCommand {
  id: string;
  label: string;
  keywords?: string[];
  icon: string;
  // Shortcut shown on the row: [macOS, Linux]. A copy of the core's keys
  // (Chromium's accelerator table with Koan's over it,
  // src/browser/koan_accelerators.cc); keep the two in step.
  shortcut?: [string, string];
  // Harmless when run by mistake (it opens, shows or moves something): it may
  // take Enter from a typed label, and lead a ">" list before two characters
  // are typed (matchCommands). Opt-in, so a new command is safe by default.
  // Commands that close, quit, stop, clear, reset or grant something never
  // set it: they run from ">" mode, picked (shell/tools/
  // test_omnibox_commands.mjs checks the ids).
  harmless?: boolean;
  // Shows only when the core says it applies ("koanCommandStates" has it
  // true): a core that doesn't know it never offers it.
  needsState?: boolean;
}

export const COMMANDS: OmniboxCommand[] = [
  {id: 'new-window', label: 'New window', icon: 'cr:open-in-new',
   shortcut: ['⌘N', 'Ctrl+N'], harmless: true},
  {id: 'new-incognito-window', label: 'New incognito window',
   keywords: ['private'], icon: 'cr:security',
   shortcut: ['⇧⌘N', 'Ctrl+Shift+N'], harmless: true},
  {id: 'close-tab', label: 'Close tab', icon: 'cr:close',
   shortcut: ['⌘W', 'Ctrl+W']},
  {id: 'reopen-closed-tab', label: 'Reopen closed tab',
   keywords: ['restore tab', 'undo close'], icon: 'cr:history',
   shortcut: ['⇧⌘T', 'Ctrl+Shift+T'], harmless: true},
  {id: 'duplicate-tab', label: 'Duplicate tab', icon: 'koan:copy',
   harmless: true},
  {id: 'close-other-tabs', label: 'Close other tabs', icon: 'cr:close'},
  {id: 'pin-tab', label: 'Pin or unpin tab', icon: 'koan:pin',
   shortcut: ['⇧⌘D', 'Ctrl+Shift+D'], harmless: true},
  {id: 'reset-pinned-tab', label: 'Back to pinned page',
   keywords: ['reset pinned tab', 'home'], icon: 'cr:arrow-back'},
  {id: 'toggle-essential', label: 'Add to or remove from Essentials',
   keywords: ['tile', 'favorite', 'favourite', 'pin'], icon: 'koan:star-outline',
   harmless: true},
  {id: 'group-tab', label: 'Add tab to new group', icon: 'cr:group-filled',
   harmless: true},
  {id: 'move-tab-to-new-window', label: 'Move tab to new window',
   keywords: ['detach'], icon: 'koan:tab', harmless: true},
  {id: 'split-tabs', label: 'Split view with next tab',
   keywords: ['side by side', 'split'], icon: 'koan:split',
   shortcut: ['⇧⌘\\', 'Ctrl+Alt+V'], harmless: true},
  {id: 'split-stacked', label: 'Split view, stacked',
   keywords: ['split', 'top and bottom'], icon: 'koan:split',
   shortcut: ['⇧⌘−', 'Ctrl+Alt+H'], harmless: true},
  {id: 'unsplit', label: 'Unsplit', keywords: ['split', 'close split view'],
   icon: 'koan:split', shortcut: ['⌃⇧−', 'Ctrl+Alt+U']},
  {id: 'split-view', label: 'Split view with a tab you pick',
   keywords: ['side by side', 'split'], icon: 'koan:split',
   shortcut: ['⌥⌘N', 'Alt+Shift+N'], harmless: true},
  {id: 'next-tab', label: 'Next tab', icon: 'cr:arrow-forward',
   shortcut: ['⌃Tab', 'Ctrl+Tab'], harmless: true},
  {id: 'previous-tab', label: 'Previous tab', icon: 'cr:arrow-back',
   shortcut: ['⌃⇧Tab', 'Ctrl+Shift+Tab'], harmless: true},
  {id: 'mute-site', label: 'Mute or unmute site',
   keywords: ['sound', 'audio'], icon: 'koan:volume-off', harmless: true},
  {id: 'reload', label: 'Reload page', keywords: ['refresh'], icon: 'koan:refresh',
   shortcut: ['⌘R', 'Ctrl+R'], harmless: true},
  {id: 'hard-reload', label: 'Hard reload', keywords: ['refresh', 'cache'],
   icon: 'koan:refresh', shortcut: ['⇧⌘R', 'Ctrl+Shift+R'], harmless: true},
  {id: 'copy-url', label: 'Copy URL', keywords: ['copy link', 'share'],
   icon: 'koan:copy', shortcut: ['⇧⌘C', 'Ctrl+Shift+C'], harmless: true},
  {id: 'bookmark-tab', label: 'Bookmark this tab', keywords: ['star'],
   icon: 'cr:star-filled', shortcut: ['⌘D', 'Ctrl+D'], harmless: true},
  {id: 'find', label: 'Find in page', icon: 'cr:search',
   shortcut: ['⌘F', 'Ctrl+F'], harmless: true},
  {id: 'print', label: 'Print', icon: 'cr:print-filled',
   shortcut: ['⌘P', 'Ctrl+P'], harmless: true},
  {id: 'save-page', label: 'Save page as', icon: 'cr:download',
   shortcut: ['⌥⇧⌘S', 'Ctrl+Alt+Shift+S'], harmless: true},
  {id: 'qr-code', label: 'Create QR code', keywords: ['share'],
   icon: 'koan:qr-code', harmless: true},
  {id: 'zoom-in', label: 'Zoom in', keywords: ['bigger'],
   icon: 'koan:zoom-in', shortcut: ['⌘+', 'Ctrl++'], harmless: true},
  {id: 'zoom-out', label: 'Zoom out', keywords: ['smaller'],
   icon: 'koan:zoom-out', shortcut: ['⌘−', 'Ctrl+−'], harmless: true},
  {id: 'zoom-reset', label: 'Reset zoom', keywords: ['actual size'],
   icon: 'cr:search', shortcut: ['⌘0', 'Ctrl+0']},
  {id: 'fullscreen', label: 'Full screen', icon: 'cr:fullscreen',
   shortcut: ['⌃⌘F', 'F11'], harmless: true},
  {id: 'toggle-sidebar', label: 'Toggle sidebar',
   keywords: ['compact mode', 'hide sidebar'], icon: 'webui-browser:sidebar',
   shortcut: ['⌘S', 'Ctrl+S'], harmless: true},
  {id: 'toggle-sidebar-position', label: 'Move sidebar to other side',
   keywords: ['sidebar position', 'sidebar left', 'sidebar right',
              'tabs on the right', 'right sidebar', 'left sidebar'],
   icon: 'webui-browser:sidebar', harmless: true},
  {id: 'history', label: 'History', icon: 'cr:history',
   shortcut: ['⌘Y', 'Ctrl+H'], harmless: true},
  {id: 'downloads', label: 'Downloads', icon: 'cr:download',
   shortcut: ['⇧⌘J', 'Ctrl+J'], harmless: true},
  // Run by the shell itself: the sidebar's bookmarks panel.
  {id: 'bookmarks-panel', label: 'Bookmarks', keywords: ['favorites', 'saved'],
   icon: 'cr:star-filled', shortcut: ['⇧⌘B', 'Ctrl+Shift+B'], harmless: true},
  {id: 'bookmark-manager', label: 'Bookmark manager',
   keywords: ['organize bookmarks'], icon: 'cr:star-filled',
   shortcut: ['⌥⌘B', 'Ctrl+Shift+O'], harmless: true},
  {id: 'settings', label: 'Settings', keywords: ['preferences', 'options'],
   icon: 'cr:settings-filled', shortcut: ['⌘,', ''], harmless: true},
  // Chrome's import dialog (.agents/notes/features/importer.md).
  {id: 'import-data', label: 'Import browser data',
   keywords: ['import from another browser', 'import bookmarks', 'passwords',
              'firefox', 'chrome', 'switch', 'migrate'],
   icon: 'cr:download', harmless: true},
  {id: 'extensions', label: 'Extensions', keywords: ['add-ons'],
   icon: 'cr:chrome-extension-filled', harmless: true},
  {id: 'clear-browsing-data', label: 'Clear browsing data',
   keywords: ['delete history', 'cookies', 'cache'], icon: 'cr:delete',
   shortcut: ['⇧⌘⌫', 'Ctrl+Shift+Del']},
  {id: 'devtools', label: 'Developer tools',
   keywords: ['inspect', 'console'], icon: 'cr:computer',
   shortcut: ['⌥⌘I', 'Ctrl+Shift+I'], harmless: true},
  {id: 'view-source', label: 'View page source', icon: 'cr:computer',
   shortcut: ['⌥⌘U', 'Ctrl+U'], harmless: true},
  {id: 'task-manager', label: 'Task manager', keywords: ['memory'],
   icon: 'cr:computer', shortcut: ['', 'Shift+Esc'], harmless: true},
  // Run by the shell itself: the window's profile over SSH (#445). Not in
  // Incognito (the core says so).
  {id: 'connect-ssh', label: 'Connect over SSH',
   keywords: ['remote', 'ssh', 'tunnel', 'proxy', 'localhost', 'server'],
   icon: 'cr:computer', harmless: true},
  // Agents (src/browser/koan_agent_scope.h); each shows only when it applies.
  {id: 'stop-agent', label: 'Stop agent in this tab',
   keywords: ['revoke', 'detach'], icon: 'cr:close'},
  {id: 'stop-all-agents', label: 'Stop all agents',
   keywords: ['revoke', 'detach'], icon: 'cr:close'},
  // The agent extensions "Stop all agents" paused, turned back on.
  {id: 'resume-agents', label: 'Resume agents',
   keywords: ['turn agents back on', 'enable', 'unpause'], icon: 'cr:history',
   needsState: true},
  {id: 'lend-tab', label: 'Let agent use this tab',
    keywords: ['lend', 'share tab with agent'], icon: 'koan:tab'},
  // Koan's own updater (.agents/notes/features/updates.md): the About page
  // and a check now.
  {id: 'about-koan', label: 'About Koan', keywords: ['version'],
   icon: 'webui-browser:info', harmless: true},
  {id: 'check-for-updates', label: 'Check for Updates',
   keywords: ['update', 'update now'], icon: 'koan:refresh', harmless: true},
  {id: 'quit', label: 'Quit Koan', keywords: ['exit'], icon: 'cr:close',
   shortcut: ['⌘Q', 'Ctrl+Q']},
  // Shows only once something was learned, and never in Incognito.
  {id: 'reset-command-ranking', label: 'Reset command ranking',
   keywords: ['forget learned commands'], icon: 'cr:history'},
];

// The core's learned score per command id (absent: 0).
export type CommandRanking = Record<string, number>;

export interface ScoredCommand {
  command: OmniboxCommand;
  score: number;
  // What the bar learned of it, -5..+5.
  rank: number;
  // Indices into the label of the characters the query matched, for bold.
  matched: number[];
}

// Zen's thresholds: a mixed-in command must match well; in commands mode
// anything plausible shows.
const MIXED_THRESHOLD = 92;
const MODE_THRESHOLD = 30;
const MIXED_LIMIT = 3;

function isWordStart(text: string, i: number): boolean {
  return i === 0 || /[\s\-_./]/.test(text[i - 1]!);
}

// Zen's scorer (ZenUBActionsProvider.sys.mjs): exact, then prefix, then a
// fuzzy subsequence that rewards word starts and runs and costs gaps.
function scoreText(query: string, text: string):
    {score: number, matched: number[]} {
  const t = text.toLowerCase();
  if (t === query) {
    return {score: EXACT, matched: [...Array(text.length).keys()]};
  }
  if (t.startsWith(query)) {
    return {score: 1e5 + query.length, matched: [...Array(query.length).keys()]};
  }
  let score = 0;
  let run = 0;
  let last = -1;
  const matched: number[] = [];
  for (const ch of query) {
    const i = t.indexOf(ch, last + 1);
    if (i === -1) {
      return {score: 0, matched: []};
    }
    score += 10;
    if (isWordStart(t, i)) {
      score += 15;
    }
    if (i === last + 1 && last !== -1) {
      run++;
      score += 20 * run;
    } else {
      run = 0;
      if (last !== -1) {
        score -= Math.min(i - last - 1, 10);
      }
    }
    matched.push(i);
    last = i;
  }
  return {score, matched};
}

const EXACT = 1e6;

function scoreCommand(
    query: string, command: OmniboxCommand, rank: number): ScoredCommand {
  const best = scoreText(query, command.label);
  let score = best.score;
  for (const keyword of command.keywords ?? []) {
    // A keyword match ranks the command but highlights nothing in the label.
    score = Math.max(score, scoreText(query, keyword).score);
  }
  return {
    command,
    score,
    rank,
    matched: best.score === score ? best.matched : [],
  };
}

// The whole label typed comes first; then what the bar learned; then how
// well the text matched.
function compareScored(a: ScoredCommand, b: ScoredCommand): number {
  return Number(b.score === EXACT) - Number(a.score === EXACT) ||
      b.rank - a.rank || b.score - a.score;
}

// Looks like an address or a URL being typed: commands stay out of the way.
function looksLikeAddress(text: string): boolean {
  return /^[a-z][a-z0-9+.-]*:/i.test(text) ||
      (/^\S+\.\S+$/.test(text) && !text.endsWith('.')) ||
      text.startsWith('localhost');
}

export function isCommandsMode(input: string): boolean {
  return input.startsWith('>');
}

// What the bar shows of the commands for `input`: the rows, best first; how
// many of them go above Chrome's results (learned ones, typed in); and the
// row Enter runs (-1: Chrome's default result keeps Enter).
export interface CommandMatches {
  rows: ScoredCommand[];
  above: number;
  enterIndex: number;
}

// The commands to show for `input`. `enabled` holds the core's last word on
// which commands are enabled (unknown ones show); `ranking` what the bar
// learned. Costs one pass over ~40 commands and a sort of the few that match.
export function matchCommands(
    input: string, enabled: Record<string, boolean>,
    ranking: CommandRanking): CommandMatches {
  const available = COMMANDS.filter(
      command => command.needsState ? enabled[command.id] === true :
                                      enabled[command.id] !== false);
  const rankOf = (command: OmniboxCommand) => ranking[command.id] ?? 0;
  if (isCommandsMode(input)) {
    const query = input.slice(1).trim().toLowerCase();
    const rows = query ?
        available.map(command => scoreCommand(query, command, rankOf(command)))
            .filter(scored => scored.score > MODE_THRESHOLD) :
        available.map(
            command => ({command, score: 0, rank: rankOf(command), matched: []}));
    rows.sort(compareScored);
    // In commands mode the first row is what Enter runs, unless it isn't
    // harmless and fewer than two characters are typed (">", ">c", Tab on an
    // empty bar), where a much-used Close tab would lead: then nothing is
    // selected, Enter does nothing, and the arrows reach every row.
    const first = rows[0];
    return {
      rows,
      above: 0,
      enterIndex: first && (first.command.harmless || query.length >= 2) ?
          0 :
          -1,
    };
  }
  const query = input.trim().toLowerCase();
  if (query.length < 3 || looksLikeAddress(query)) {
    return {rows: [], above: 0, enterIndex: -1};
  }
  const rows =
      available.map(command => scoreCommand(query, command, rankOf(command)))
          .filter(scored => scored.score > MIXED_THRESHOLD)
          .sort(compareScored)
          .slice(0, MIXED_LIMIT);
  const above = rows.filter(scored => scored.rank > 0).length;
  // A command takes Enter from the results only for its whole label, and
  // only once the user ran it from here (Zen lets any match take it). Only a
  // harmless one (Quit, Close other tabs run from commands mode only), and
  // never a one-word label ("History", "Settings", "Print"), which is as
  // likely a plain search.
  const first = rows[0];
  const enterIndex = first && first.rank > 0 && first.command.harmless &&
          first.command.label.includes(' ') &&
          first.command.label.toLowerCase() === query ?
      0 :
      -1;
  return {rows, above, enterIndex};
}

// The rows an engagement passed over, to sink once each: when the user opens
// a result or runs a command (`used`, its index in `rows`), every other
// command shown; in commands mode only the rows above the one run, since the
// full list isn't a choice the user saw, and none before 2 characters are
// typed after ">" (Zen). Typing past a command, or leaving the bar, counts
// nothing.
export function passedOverCommands(
    input: string, rows: ScoredCommand[], used: number): string[] {
  if (isCommandsMode(input)) {
    if (input.slice(1).trim().length < 2 || used < 0) {
      return [];
    }
    return rows.slice(0, used).map(scored => scored.command.id);
  }
  return rows.filter((_, index) => index !== used)
      .map(scored => scored.command.id);
}
