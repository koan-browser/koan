// Unit test of sidebar context menu builder (src/sidebar_menu.ts), run by
// CI's "Shell builds" job:
//
//   node tools/test_sidebar_menu.mjs
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {dirname, join} from 'node:path';
import {test} from 'node:test';
import {fileURLToPath} from 'node:url';
import {transformSync} from 'esbuild';

const file = join(dirname(fileURLToPath(import.meta.url)), '..', 'src',
                  'sidebar_menu.ts');
const {code} = transformSync(readFileSync(file, 'utf8'),
                             {loader: 'ts', format: 'esm', target: 'es2024'});
const {buildSidebarMenuItems} = await import(
    'data:text/javascript;base64,' + Buffer.from(code).toString('base64'));

function baseContext(overrides = {}) {
  return {
    compact: false,
    sidebarRight: false,
    sidebarLayoutCore: true,
    hasCustomWidth: false,
    bookmarksShown: false,
    isMac: false,
    commandStates: {},
    ...overrides,
  };
}

function byId(items, id) {
  return items.find(item => item.id === id);
}

test('default Linux sidebar menu order, labels, shortcuts and enabled states', () => {
  const items = buildSidebarMenuItems(baseContext());
  assert.deepEqual(
      items.map(i => i.id),
      [
        'new-tab',
        'reopen-closed-tab',
        'new-window',
        'new-incognito-window',
        'sep-layout',
        'toggle-sidebar',
        'toggle-sidebar-position',
        'sep-nav',
        'bookmarks-panel',
        'history',
        'downloads',
        'settings',
      ]);

  assert.equal(byId(items, 'new-tab').label, 'New tab');
  assert.equal(byId(items, 'new-tab').shortcut, 'Ctrl+T');
  assert.equal(byId(items, 'reopen-closed-tab').shortcut, 'Ctrl+Shift+T');
  assert.equal(byId(items, 'new-window').shortcut, 'Ctrl+N');
  assert.equal(byId(items, 'new-incognito-window').shortcut, 'Ctrl+Shift+N');
  assert.equal(byId(items, 'toggle-sidebar').label, 'Hide sidebar');
  assert.equal(byId(items, 'toggle-sidebar').shortcut, 'Ctrl+S');
  assert.equal(
      byId(items, 'toggle-sidebar-position').label, 'Move sidebar to right');
  assert.equal(byId(items, 'toggle-sidebar-position').shortcut, '');
  assert.equal(byId(items, 'bookmarks-panel').label, 'Bookmarks');
  assert.equal(byId(items, 'bookmarks-panel').shortcut, 'Ctrl+Shift+B');
  assert.equal(byId(items, 'history').shortcut, 'Ctrl+H');
  assert.equal(byId(items, 'downloads').shortcut, 'Ctrl+J');
  assert.equal(byId(items, 'settings').shortcut, '');
  assert.ok(items.filter(i => i.type === 'action').every(i => !i.disabled));
});

test('macOS shortcuts use Command/Shift symbols', () => {
  const items = buildSidebarMenuItems(baseContext({isMac: true}));
  assert.equal(byId(items, 'new-tab').shortcut, '⌘T');
  assert.equal(byId(items, 'reopen-closed-tab').shortcut, '⇧⌘T');
  assert.equal(byId(items, 'new-window').shortcut, '⌘N');
  assert.equal(byId(items, 'new-incognito-window').shortcut, '⇧⌘N');
  assert.equal(byId(items, 'toggle-sidebar').shortcut, '⌘S');
  assert.equal(byId(items, 'bookmarks-panel').shortcut, '⇧⌘B');
  assert.equal(byId(items, 'history').shortcut, '⌘Y');
  assert.equal(byId(items, 'downloads').shortcut, '⇧⌘J');
  assert.equal(byId(items, 'settings').shortcut, '⌘,');
});

test('compact, sidebarRight, bookmarksShown and custom width toggle labels and items', () => {
  const items = buildSidebarMenuItems(baseContext({
    compact: true,
    sidebarRight: true,
    hasCustomWidth: true,
    bookmarksShown: true,
  }));
  assert.equal(byId(items, 'toggle-sidebar').label, 'Show sidebar');
  assert.equal(
      byId(items, 'toggle-sidebar-position').label, 'Move sidebar to left');
  assert.equal(byId(items, 'reset-sidebar-width').label, 'Reset sidebar width');
  assert.equal(byId(items, 'reset-sidebar-width').shortcut, '');
  assert.equal(byId(items, 'reset-sidebar-width').disabled, false);
  assert.equal(byId(items, 'bookmarks-panel').label, 'Back to tabs');
});

test('hides toggle-sidebar-position when sidebarLayoutCore is false', () => {
  const items = buildSidebarMenuItems(baseContext({sidebarLayoutCore: false}));
  assert.equal(byId(items, 'toggle-sidebar-position'), undefined);
});

test('commandStates disables core-gated actions while shell-local actions stay enabled', () => {
  const items = buildSidebarMenuItems(baseContext({
    hasCustomWidth: true,
    commandStates: {
      'new-tab': false,
      'reopen-closed-tab': false,
      'new-window': false,
      'new-incognito-window': false,
      'toggle-sidebar': false,
      'toggle-sidebar-position': false,
      'reset-sidebar-width': false,
      'bookmarks-panel': false,
      'history': false,
      'downloads': false,
      'settings': false,
    },
  }));
  // Shell-local actions are never disabled by commandStates.
  assert.equal(byId(items, 'new-tab').disabled, false);
  assert.equal(byId(items, 'toggle-sidebar').disabled, false);
  assert.equal(byId(items, 'reset-sidebar-width').disabled, false);
  assert.equal(byId(items, 'bookmarks-panel').disabled, false);

  // Core commands respect commandStates === false.
  assert.equal(byId(items, 'reopen-closed-tab').disabled, true);
  assert.equal(byId(items, 'new-window').disabled, true);
  assert.equal(byId(items, 'new-incognito-window').disabled, true);
  assert.equal(byId(items, 'toggle-sidebar-position').disabled, true);
  assert.equal(byId(items, 'history').disabled, true);
  assert.equal(byId(items, 'downloads').disabled, true);
  assert.equal(byId(items, 'settings').disabled, true);
});
