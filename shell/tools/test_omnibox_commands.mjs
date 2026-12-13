// Unit test of the URL bar's commands (src/omnibox_commands.ts), run by CI's
// "Shell builds" job after `pnpm install`:
//
//   node tools/test_omnibox_commands.mjs
//
// 1. No command that closes, quits, stops, clears, resets or lends (grants)
//    something is marked harmless, so none takes Enter from typed text.
// 2. matchCommands: the cases that took Enter before #842 no longer do, and
//    in ">" mode a command that isn't harmless is not pre-selected before two
//    characters are typed.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {dirname, join} from 'node:path';
import {test} from 'node:test';
import {fileURLToPath} from 'node:url';
import {transformSync} from 'esbuild';

const file = join(dirname(fileURLToPath(import.meta.url)), '..', 'src',
                  'omnibox_commands.ts');
const {code} = transformSync(readFileSync(file, 'utf8'),
                             {loader: 'ts', format: 'esm', target: 'es2024'});
const {COMMANDS, matchCommands} = await import(
    'data:text/javascript;base64,' + Buffer.from(code).toString('base64'));

const NEVER_HARMLESS = ['close', 'quit', 'stop', 'clear', 'reset', 'lend'];
// Every command learned as much as it can be (+5).
const learned = Object.fromEntries(COMMANDS.map(c => [c.id, 5]));
const enterId = (input, ranking = learned) => {
  const m = matchCommands(input, {}, ranking);
  return m.enterIndex >= 0 ? m.rows[m.enterIndex].command.id : null;
};

test('no closing, quitting, stopping, clearing, resetting or lending command is harmless', () => {
  const wrong = COMMANDS.filter(
      c => c.harmless && c.id.split('-').some(w => NEVER_HARMLESS.includes(w)));
  assert.deepEqual(wrong.map(c => c.id), []);
  // The list the review named, by id, in case one is renamed.
  for (const id of ['close-tab', 'close-other-tabs', 'clear-browsing-data',
                    'stop-agent', 'stop-all-agents', 'quit', 'reset-pinned-tab',
                    'lend-tab', 'reset-command-ranking']) {
    const command = COMMANDS.find(c => c.id === id);
    assert.ok(command, `${id} exists`);
    assert.ok(!command.harmless, `${id} is not harmless`);
  }
});

test('typed text never runs these on Enter, however much they were used', () => {
  for (const text of ['quit koan', 'close tab', 'close other tabs',
                      'clear browsing data', 'stop all agents',
                      'stop agent in this tab', 'back to pinned page',
                      'let agent use this tab', 'reset command ranking',
                      'reset zoom', 'unsplit']) {
    assert.equal(enterId(text), null, text);
  }
});

test('a one-word label never takes Enter from typed text', () => {
  for (const text of ['history', 'settings', 'print', 'downloads', 'bookmarks',
                      'extensions']) {
    assert.equal(enterId(text), null, text);
  }
});

test('a learned harmless label of two words or more still takes Enter', () => {
  assert.equal(enterId('reload page'), 'reload');
  assert.equal(enterId('duplicate tab'), 'duplicate-tab');
  // Not learned: no.
  assert.equal(enterId('reload page', {}), null);
  // Not the whole label: no.
  assert.equal(enterId('reload pag'), null);
});

test('">" mode: nothing that is not harmless is pre-selected before two characters', () => {
  const closeLearned = {'close-tab': 5};
  // Close tab leads ">" and ">c" when it is much used: nothing is selected.
  assert.equal(matchCommands('>', {}, closeLearned).rows[0].command.id,
               'close-tab');
  assert.equal(enterId('>', closeLearned), null);
  assert.equal(matchCommands('>c', {}, closeLearned).rows[0].command.id,
               'close-tab');
  assert.equal(enterId('>c', closeLearned), null);
  // Still listed, so the arrows reach it.
  assert.ok(matchCommands('>', {}, closeLearned).rows.some(
      r => r.command.id === 'close-tab'));
  // Two characters or more: the first row is selected, whatever it is.
  assert.equal(enterId('>cl', closeLearned), 'close-tab');
  assert.equal(enterId('>quit', {}), 'quit');
  // A harmless leader is selected at once.
  assert.equal(enterId('>', {'history': 5}), 'history');
  // Nothing learned: ">" lists in order, New window first (harmless).
  assert.equal(enterId('>', {}), 'new-window');
});

test('toggle-sidebar-position command matches right/left sidebar queries', () => {
  const cmd = COMMANDS.find(c => c.id === 'toggle-sidebar-position');
  assert.ok(cmd && cmd.harmless);
  for (const query of ['right sidebar', 'sidebar position', 'tabs on the right']) {
    const matches = matchCommands(query, {}, {});
    assert.ok(matches.rows.some(r => r.command.id === 'toggle-sidebar-position'),
              query);
  }
});
