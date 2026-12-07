// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
//
// Contains material ported from Zen Browser, Copyright the Zen Browser
// contributors (https://github.com/zen-browser/desktop), MPL-2.0:
//   zen-preferences.ftl (strings)
//   ZenKeyboardShortcuts.mjs (macOS key notation)
// Koan's changes, Copyright 2026 The Koan Authors, are under the same
// licence.

// Koan's panes in chrome://settings, laid out like Zen's preferences: a
// SettingsPlugin (chrome/browser/resources/settings/settings_main/
// settings_plugin.ts) in the sections chrome://settings/koan/<pane>, so
// Chromium's menu lists them and its search finds them (koan_settings_ui.h).
// Everything shown comes from the browser (koan_settings_rows.cc and
// koan_shortcut_table.cc); add settings there, not here.

// Only chrome://resources modules the settings bundle keeps shared may be
// imported here (BUNDLE_JS_EXCLUDES, ui/webui/resources/tools/
// bundle_js_excludes.gni): the bundle has its own copy of every other one, and
// a second copy defines its elements twice (cr-iconset, 2026-11-12: the whole
// settings app failed to start).
import {addWebUiListener, sendWithPromise} from 'chrome://resources/js/cr.js';

// The page's router (chrome://settings/settings.js re-exports it). Imported
// dynamically: settings_main.ts imports this module (hook patch), so it runs
// before Chromium's settings app is defined, and the menu's koan: icons
// exist when the menu first draws them.
const settingsModule = import('./settings.js');

// Koan's sections are chrome://settings/koan/<pane> (route.ts hook).
const PANE_PATH = '/koan/';

let settings;
let currentPane;
// The plugin's shadow root, where the panes are drawn.
let root;
// The search, from Chromium's toolbar; '' shows the current pane.
let query = '';
// Settings > Agent Control > Saved containers (KoanAgentContainersHandler);
// null where agent control isn't built.
let agentContainers = null;
// Settings > Tab Management > Profiles (KoanProfilesHandler): {profiles,
// colors}, and what each profile keeps on disk, by id.
let profiles = null;
let profileSizes = {};
// What the last action in the group did, kept while the group is redrawn
// (a delete redraws it before it is done).
let profilesStatus = {text: '', error: false};
// Settings > Agent Control > Set up agents on this Mac
// (KoanAgentSetupHandler); null where agent control isn't built.
let agentSetup = null;
// The browser Koan remembers (#655): {name, profile, found}, null if none,
// undefined until known.
let importSource;
// Functions that bring the controls on screen up to date with the prefs.
let updaters = [];

// Creates an element. Children may be nodes or strings (text, never HTML).
function h(tag, props = {}, ...children) {
  const el = document.createElement(tag);
  for (const [key, value] of Object.entries(props)) {
    if (key === 'class') {
      el.className = value;
    } else if (key === 'dataset') {
      Object.assign(el.dataset, value);
    } else if (key.startsWith('on')) {
      el.addEventListener(key.slice(2), value);
    } else if (key.includes('-')) {
      el.setAttribute(key, value);
    } else {
      el[key] = value;
    }
  }
  el.append(...children.filter(child => child !== null));
  return el;
}

function prefValue(pref) {
  return settings.prefs[pref];
}

function updateAll() {
  for (const update of updaters) {
    update();
  }
}

// Settings panes ------------------------------------------------------------

function rowsOf(group) {
  return settings.rows.filter(row => row.group === group.id);
}

function paneHasContent(pane) {
  return pane.id === settings.shortcutsPane ||
      settings.groups.some(g => g.pane === pane.id && rowsOf(g).length);
}

async function setPref(row, value) {
  if (!await sendWithPromise('koanSetPref', row.pref, value)) {
    updateAll();
  }
}

function renderRow(row) {
  let el;
  // In the other look (Row::look) a look's own setting does nothing.
  const otherLook = () =>
      row.look !== undefined && prefValue(row.lookPref) !== row.look;
  const disabled = () => row.managed || otherLook() ||
      (row.dependsOn !== undefined && prefValue(row.dependsOn) !== true);
  switch (row.control) {
    case 'checkbox': {
      const input = h('input', {
        type: 'checkbox',
        onchange: () => setPref(row, input.checked),
      });
      el = h('label', {class: 'row checkbox'}, input, h('span', {}, row.label));
      updaters.push(() => {
        input.checked = prefValue(row.pref) === true;
        input.disabled = disabled();
      });
      break;
    }
    case 'menu': {
      const select = h(
          'select', {
            'aria-label': row.label,
            onchange: () => setPref(row, row.options[select.selectedIndex].value),
          },
          ...row.options.map(option => h('option', {}, option.label)));
      // The wrapper draws the chevron (koan_settings.css, .select).
      el = h('div', {class: 'row menu'}, h('span', {}, row.label),
             h('span', {class: 'select'}, select));
      updaters.push(() => {
        select.selectedIndex =
            row.options.findIndex(o => o.value === prefValue(row.pref));
        select.disabled = disabled();
      });
      break;
    }
    case 'textarea': {
      // A theme pasted from ui.shadcn.com/themes or tweakcn.com; the browser
      // checks it and keeps the old theme if it isn't one.
      const area = h('textarea', {
        'aria-label': row.label,
        spellcheck: false,
        placeholder: ':root {\n  --background: oklch(1 0 0);\n  --primary: ' +
            'oklch(0.205 0 0);\n}\n.dark {\n  --background: oklch(0.145 0 0);\n}',
      });
      const status = h('span', {class: 'theme-status', role: 'status'});
      const apply = async () => {
        const ok = await sendWithPromise('koanSetPref', row.pref, area.value.trim());
        status.classList.toggle('error', !ok);
        status.textContent = ok ?
            (area.value.trim() ? 'Theme applied' : 'Theme removed') :
            'That is not a theme: expected CSS with --background, ' +
                '--primary … in :root and .dark';
      };
      el = h('div', {class: 'row theme-paste'}, h('span', {}, row.label), area,
             h('div', {class: 'theme-actions'},
               h('button', {onclick: apply}, 'Apply'),
               h('button', {onclick: () => {
                 area.value = '';
                 apply();
               }}, 'Remove'),
               status));
      updaters.push(() => {
        if (root.activeElement !== area) {
          area.value = prefValue(row.pref) || '';
        }
        area.disabled = disabled();
      });
      break;
    }
    case 'layout': {
      const cards = row.options.map(
          option => h(
              'button', {
                class: 'layout-card',
                role: 'radio',
                dataset: {value: String(option.value)},
                onclick: () => setPref(row, option.value),
              },
              h('div', {class: `preview preview-${option.preview}`},
                h('div', {class: 'mock-window'}, h('div', {class: 'mock-toolbar'}),
                  h('div', {class: 'mock-body'},
                    h('div', {class: 'mock-sidebar'}, h('i'), h('i'), h('i'),
                      h('i'), h('i')),
                    h('div', {class: 'mock-page'})))),
              h('span', {}, option.label)));
      el = h('div', {class: 'row layout-list', role: 'radiogroup',
                     'aria-label': row.label}, ...cards);
      updaters.push(() => {
        cards.forEach((card, i) => {
          const selected = row.options[i].value === prefValue(row.pref);
          card.classList.toggle('selected', selected);
          card.setAttribute('aria-checked', String(selected));
          card.disabled = disabled();
        });
      });
      break;
    }
    case 'button': {
      // A command, e.g. Customize Chrome's toolbar editor (Row::command).
      el = h('div', {class: 'row action'},
             h('button', {
               class: 'reset-button',
               onclick: () => chrome.send('koanRunCommand', [row.command]),
             }, row.label));
      break;
    }
    default:
      return null;
  }
  updaters.push(() => el.classList.toggle('disabled', disabled()));
  el.classList.toggle('indent', row.indent);
  if (row.pref) {
    el.dataset.pref = row.pref;
  }
  if (row.managed) {
    el.title = 'Set by your organization';
  }
  if (!row.note) {
    return el;
  }
  // Like Zen's warnings, e.g. zenTabsCycleByAttributeWarning.
  const note = h('p', {class: 'description row-note',
                      dataset: {note: row.pref ?? `command-${row.command}`}},
                 row.note);
  updaters.push(() => {
    note.hidden = (row.notePref !== undefined &&
                   !(prefValue(row.pref) === true &&
                     prefValue(row.notePref) === true)) ||
        (row.look !== undefined && !otherLook());
  });
  const fragment = document.createDocumentFragment();
  fragment.append(el, note);
  return fragment;
}

// The groups of `pane`, under their section headings. With `query`, only
// what matches it.
function renderGroups(pane, query) {
  const out = [];
  let section = null;
  for (const group of settings.groups.filter(g => g.pane === pane.id)) {
    // In the Profiles section (renderProfiles()).
    if (group.id === 'profiles') {
      continue;
    }
    let rows = rowsOf(group);
    if (query && !matches(query, group.header, group.description, group.section)) {
      rows = rows.filter(row => matches(query, row.label,
          ...row.options.map(option => option.label)));
    }
    if (!rows.length) {
      continue;
    }
    if (group.section !== section) {
      section = group.section;
      out.push(h('h1', {}, section));
    }
    out.push(h('section', {class: 'group', id: `group-${group.id}`},
               h('h2', {}, group.header),
               h('p', {class: 'description'}, group.description),
               ...rows.map(renderRow)));
  }
  return out;
}

function matches(query, ...texts) {
  return texts.some(text => text && text.toLowerCase().includes(query));
}

// Keyboard shortcuts ----------------------------------------------------------

const KEY_NAMES = {
  8: 'Backspace', 9: 'Tab', 13: 'Enter', 27: 'Esc', 32: 'Space',
  33: 'PageUp', 34: 'PageDown', 35: 'End', 36: 'Home', 37: '←', 38: '↑',
  39: '→', 40: '↓', 45: 'Insert', 46: 'Delete', 106: '*', 107: '+',
  109: '-', 110: '.', 111: '/', 186: ';', 187: '=', 188: ',', 189: '-',
  190: '.', 191: '/', 192: '`', 219: '[', 220: '\\', 221: ']', 222: '\'',
};

// Zen's display: Ctrl+Win+Alt+⇧+Key, and on macOS "⌃ ⌘ ⌥ ⇧ Key" (also
// shortcuts::DisplayText() in koan_shortcut_table.cc, for the command
// palette). ⌘ is the key Zen calls "accel" there.
function modifiersText(modifiers) {
  const m = settings.shortcuts.modifiers;
  const mac = settings.shortcuts.mac;
  return [
    [m.ctrl, '⌃', 'Ctrl'], [m.meta, '⌘', 'Win'], [m.alt, '⌥', 'Alt'],
    [m.shift, '⇧', '⇧'],
  ].filter(([flag]) => modifiers & flag)
      .map(([, glyph, name]) => mac ? `${glyph} ` : `${name}+`)
      .join('');
}

function keyName(code) {
  if (settings.shortcuts.mac) {
    const glyph = {13: '↩', 27: '⎋', 32: '␣'}[code];
    if (glyph) {
      return glyph;
    }
  }
  if ((code >= 48 && code <= 57) || (code >= 65 && code <= 90)) {
    return String.fromCharCode(code);
  }
  if (code >= 96 && code <= 105) {
    return `Num${code - 96}`;
  }
  if (code >= 112 && code <= 135) {
    return `F${code - 111}`;
  }
  return KEY_NAMES[code] ?? `#${code}`;
}

function shortcutText(key) {
  return modifiersText(key.modifiers) + keyName(key.key);
}

function sameKey(a, b) {
  return a.key === b.key && a.modifiers === b.modifiers;
}

// Like the browser's shortcut_table: a key with Ctrl, Alt or Win (⌘), or a
// function key.
function isValidKey(key) {
  const m = settings.shortcuts.modifiers;
  return (key.key >= 112 && key.key <= 135) ||
      (key.modifiers & (m.ctrl | m.alt | m.meta)) !== 0;
}

function isTabCycling(key) {
  return settings.shortcuts.tabCycling.some(k => sameKey(k, key));
}

function conflictOf(key, action) {
  return settings.shortcuts.actions.find(
      other => other.id !== action.id && other.keys.some(k => sameKey(k, key)));
}

function groupTitle(id) {
  return settings.shortcuts.groups.find(g => g.id === id)?.title ?? '';
}

// The shortcut being edited, as in Zen's gZenCKSSettings: type the keys,
// then Escape saves them; Backspace clears the shortcut; Tab leaves it.
const editor = {action: null, latest: null, saved: true};

function setNote(input, kind, text) {
  input.parentElement.querySelector('.shortcut-note')?.remove();
  if (kind) {
    input.after(h('div', {class: `shortcut-note ${kind}`}, text));
  }
}

// The action's current state (the list is replaced when shortcuts change).
function actionById(id) {
  return settings.shortcuts.actions.find(a => a.id === id);
}

function showKeys(input, action) {
  const key = actionById(action.id).keys[0];
  input.value = key ? shortcutText(key) : 'Not set';
  input.classList.toggle('not-set', !key);
}

function onShortcutFocus(input, action) {
  editor.action = action;
  editor.latest = null;
  editor.saved = true;
  input.classList.remove('invalid', 'unsaved');
  input.classList.add('editing');
  setNote(input, null);
  // Let every key reach the page, even the browser's own shortcuts.
  chrome.send('koanSetEditing', [true]);
}

// Saves `key` (what was typed) for `action`, or says why it can't be.
async function commitShortcut(input, action, key) {
  const conflict = conflictOf(key, action);
  let problem = null;
  if (conflict) {
    problem =
        `Conflicts with ${groupTitle(conflict.group)} -> ${conflict.label}`;
  } else if (isTabCycling(key)) {
    problem = settings.shortcuts.mac ?
        '⌃ Tab and ⌃ Page Up/Down switch tabs' :
        'Ctrl+Tab and Ctrl+Page Up/Down switch tabs';
  } else if (!isValidKey(key)) {
    problem = settings.shortcuts.mac ?
        'Use ⌃, ⌥ or ⌘ with the key, or a function key' :
        'Use Ctrl, Alt or Win with the key, or a function key';
  }
  if (problem) {
    input.classList.add('invalid');
    setNote(input, 'conflict', problem);
  } else if (await sendWithPromise('koanSetShortcut', action.id, key)) {
    input.classList.remove('invalid');
    input.classList.add('valid');
    setTimeout(() => input.classList.remove('valid'), 1000);
    if (settings.shortcuts.chromium.some(k => sameKey(k, key))) {
      setNote(input, 'replaces', 'Replaces Chromium\'s shortcut for this key');
    }
  } else {
    input.classList.add('invalid');
    setNote(input, 'conflict', 'This key can\'t be used for a shortcut');
  }
}

function onShortcutBlur(input, action) {
  chrome.send('koanSetEditing', [false]);
  input.classList.remove('editing');
  // Leaving the field with keys typed saves them too (Zen asks for Escape;
  // people click away).
  const unsaved = editor.saved ? null : editor.latest;
  editor.action = null;
  editor.latest = null;
  editor.saved = true;
  if (unsaved) {
    commitShortcut(input, action, unsaved);
  }
  // The field shows the key that is bound; a refused one stays explained by
  // its note.
  showKeys(input, action);
}

async function onShortcutKeyDown(event, input, action) {
  event.preventDefault();
  const m = settings.shortcuts.modifiers;
  const modifiers = (event.ctrlKey ? m.ctrl : 0) | (event.altKey ? m.alt : 0) |
      (event.shiftKey ? m.shift : 0) | (event.metaKey ? m.meta : 0);
  if (!modifiers && event.key === 'Tab') {
    editor.saved = true;
    input.blur();
    return;
  }
  // Escape saves the keys typed, as in Zen. So does a bare Enter, which would
  // otherwise replace them with "↩": a shortcut needs a modifier or an F-key,
  // so Enter alone is never one.
  if (!modifiers && (event.key === 'Escape' ||
                     (event.key === 'Enter' && editor.latest))) {
    if (editor.latest) {
      await commitShortcut(input, action, editor.latest);
    }
    editor.saved = true;
    input.blur();
    return;
  }
  if (!modifiers && event.key === 'Enter') {
    return;
  }
  if (!modifiers && event.key === 'Backspace') {
    editor.latest = null;
    editor.saved = true;
    input.classList.remove('invalid');
    input.value = 'Not set';
    input.classList.add('not-set');
    setNote(input, null);
    sendWithPromise('koanSetShortcut', action.id, null);
    return;
  }
  input.classList.remove('invalid', 'not-set');
  if (['Control', 'Alt', 'Shift', 'Meta', 'OS', 'AltGraph'].includes(event.key)) {
    input.value = modifiersText(modifiers);
    return;
  }
  editor.latest = {key: event.keyCode, modifiers};
  editor.saved = false;
  input.value = shortcutText(editor.latest);
}

function renderShortcut(action) {
  const input = h('input', {
    class: 'shortcut-input',
    id: `shortcut-${action.id}`,
    readOnly: true,
    dataset: {id: action.id},
    onfocus: () => onShortcutFocus(input, action),
    onblur: () => onShortcutBlur(input, action),
    onkeydown: event => onShortcutKeyDown(event, input, action),
  });
  updaters.push(() => {
    if (editor.action?.id !== action.id) {
      showKeys(input, action);
    }
  });
  return h('div', {class: 'shortcut'},
           h('label', {htmlFor: input.id}, action.label), input);
}

function renderShortcuts(query) {
  const groups = [];
  for (const group of settings.shortcuts.groups) {
    const actions = settings.shortcuts.actions.filter(
        a => a.available && a.group === group.id &&
            (!query || matches(query, a.label, group.title)));
    if (actions.length) {
      groups.push(h('section', {class: 'shortcut-group'},
                    h('h2', {}, group.title), ...actions.map(renderShortcut)));
    }
  }
  if (query) {
    return groups.length ? [h('h1', {}, 'Keyboard Shortcuts'), ...groups] : [];
  }
  return [
    h('h1', {}, 'Keyboard Shortcuts'),
    h('section', {class: 'group', id: 'shortcuts'},
      h('h2', {}, 'Customize your keyboard shortcuts'),
      h('p', {class: 'description'},
        'Change the default keyboard shortcuts to your liking and improve ' +
            'your browsing experience'),
      h('button', {
        class: 'reset-button',
        id: 'reset-shortcuts',
        onclick: () => {
          // Zen asks before resetting too.
          if (confirm('Reset all keyboard shortcuts to their defaults?')) {
            sendWithPromise('koanResetShortcuts');
          }
        },
      }, 'Reset to Default'),
      ...groups),
  ];
}

// Agent Control: set up agents ----------------------------------------------

// One button that lets agents on this Mac find Koan: it links
// ~/.local/bin/koan to the koan tool in this app and writes a small
// koan-browser skill into each installed agent's skills directory. Only on
// a click (design decision 10); run it again after an update. Koan's
// Flatpak (Linux) cannot write to the home folder: there the pane shows
// the command that does the same from a terminal (`koan setup`).
function renderAgentSetup(query) {
  if (!agentSetup ||
      (query && !matches(query, 'set up agents on this mac',
                         'set up agents on this computer', 'agent skill',
                         'command line tool', 'koan command',
                         ...agentSetup.agents.map(a => a.name)))) {
    return [];
  }
  // "this Mac", or "this computer" on Linux (KoanAgentSetupHandler).
  const machine = agentSetup.machine || 'this Mac';
  if (agentSetup.sandboxed) {
    return renderSandboxedAgentSetup(machine);
  }
  const status = h('span', {class: 'theme-status', id: 'agent-setup-status'});
  // What a click did, said after the pane is drawn again.
  const run = async (request, done) => {
    status.textContent = 'Working…';
    for (const button of root.querySelectorAll('#group-agent-setup button')) {
      button.disabled = true;
    }
    agentSetup = await request();
    render();
    const problems = agentSetup.problems;
    const shown = root.getElementById('agent-setup-status');
    if (shown) {
      shown.textContent = problems.length ? problems.join(' ') : done;
      shown.classList.toggle('error', problems.length > 0);
    }
  };
  const installed = agentSetup.agents.filter(a => a.installed);
  const anySetUp = agentSetup.linked || agentSetup.agents.some(a => a.setUp);
  const agentLines = agentSetup.agents.filter(a => a.installed || a.setUp)
      .map(a => h('p', {class: 'description indent'},
                  `${a.setUp ? '✓' : '–'} ${a.name}: ` +
                      (a.setUp ? `knows Koan (${a.path})` : 'not set up')));
  const link = agentSetup.linked ?
      `✓ The koan command: ${agentSetup.link}` +
          (agentSetup.onPath ? '' :
               '. ~/.local/bin doesn’t seem to be on your shell’s PATH: ' +
                   'agents use the full path instead, or add ' +
                   'export PATH="$HOME/.local/bin:$PATH" to ' +
                   (machine === 'this Mac' ? '~/.zshrc' :
                                             '~/.bashrc or ~/.zshrc')) :
      `– The koan command: not linked (${agentSetup.link})`;
  return [
    h('section', {class: 'group', id: 'group-agent-setup'},
      h('h2', {}, `Set up agents on ${machine}`),
      h('p', {class: 'description'},
        `Lets the coding agents on ${machine} (Claude Code, Codex, ` +
            'Cursor and others) find Koan on their own: it links the koan ' +
            'command and ' +
            'adds a small “koan-browser” skill to each agent’s skills ' +
            'folder. Agents still ask you before they connect. Set up again ' +
            'after you move Koan.'),
      agentSetup.cliExists ? null :
          h('p', {class: 'description'},
            'This build of Koan has no koan command.'),
      h('p', {class: 'description indent'}, link),
      ...agentLines,
      installed.length || agentLines.length ? null :
          h('p', {class: 'description indent'},
            'No agents found. Install one, then set up again.'),
      h('div', {class: 'row theme-paste'},
        h('div', {class: 'theme-actions'},
          h('button', {
            id: 'agent-setup-button',
            disabled: !agentSetup.cliExists,
            onclick: () => run(() => sendWithPromise('koanSetUpAgents'),
                               'Set up.'),
          }, anySetUp ? 'Set Up Again' : 'Set Up Agents'),
          anySetUp ? h('button', {
            id: 'agent-setup-remove',
            onclick: () => run(() => sendWithPromise('koanRemoveAgentSetup'),
                               'Removed.'),
          }, 'Remove') : null,
          status))),
  ];
}

// "Switch to Koan" (#655): the browser the user came from, its data again
// (replacing Koan's, after a confirmation in the window), another browser's,
// or the setup again. Each opens the welcome over this window.
function renderSwitch(query) {
  if (importSource === undefined ||
      (query && !matches(query, 'switch to koan', 'replace', 'import',
                         'run setup again', 'choose another browser',
                         importSource?.name ?? ''))) {
    return [];
  }
  const source = importSource?.found ? importSource : null;
  return [
    h('section', {class: 'group', id: 'group-switch'},
      h('h2', {}, 'Switch to Koan'),
      h('p', {class: 'description'},
        source ?
            `You came from ${source.name}${
                source.profile ? ` (${source.profile})` : ''}. Replace ` +
                `what is in Koan with what ${source.name} has now: ` +
                'bookmarks, history, passwords, Spaces, extensions, ' +
                'sign-ins, open tabs and settings. Koan asks you first.' :
            'Bring everything from another browser, replacing what is in ' +
                'Koan. Koan asks you first.'),
      h('div', {class: 'row theme-paste'},
        h('div', {class: 'theme-actions'},
          source ? h('button', {
            id: 'switch-replace',
            onclick: () => chrome.send('koanReplaceData'),
          }, `Replace with ${source.name}'s data`) : null,
          h('button', {
            id: 'switch-choose',
            onclick: () => chrome.send('koanChooseBrowser'),
          }, 'Choose another browser…'),
          h('button', {
            id: 'switch-setup',
            onclick: () => chrome.send('koanRunSetupAgain'),
          }, 'Run setup again')))),
  ];
}

// Koan's Flatpak: the same setup, as a command the user runs once on the
// host (the sandbox has no way to write ~/.local/bin or the agents' folders,
// and a permission that let it would let a compromised browser out).
function renderSandboxedAgentSetup(machine) {
  const status = h('span', {class: 'theme-status', id: 'agent-setup-status'});
  const command = agentSetup.setupCommand;
  return [
    h('section', {class: 'group', id: 'group-agent-setup'},
      h('h2', {}, `Set up agents on ${machine}`),
      h('p', {class: 'description'},
        `Lets the coding agents on ${machine} (Claude Code, Codex, Cursor ` +
            'and others) find Koan on their own: it links the koan ' +
            'command as ~/.local/bin/koan and adds a small “koan-browser” ' +
            'skill to each agent’s skills folder. Koan runs in a Flatpak ' +
            'sandbox and can’t write to your home folder, so run this ' +
            'once in a terminal. The link follows Koan’s updates.'),
      h('p', {class: 'description', id: 'agent-setup-unverified'},
        'In the Flatpak, Koan can’t check which program connects to it. ' +
            'So it asks you about each new koan process, once per agent ' +
            'session, and the dialog shows the name and command line the ' +
            'program gives itself, marked “unverified”. Allow it only if ' +
            'you just started an agent. The approval ends when that ' +
            'process does.'),
      agentSetup.cliExists ? null :
          h('p', {class: 'description'},
            'This build of Koan has no koan command.'),
      h('p', {class: 'description indent', id: 'agent-setup-command'},
        command),
      h('p', {class: 'description indent'},
        'To undo it: the same command with --remove.'),
      h('div', {class: 'row theme-paste'},
        h('div', {class: 'theme-actions'},
          h('button', {
            id: 'agent-setup-copy',
            disabled: !agentSetup.cliExists,
            onclick: async () => {
              try {
                await navigator.clipboard.writeText(command);
                status.textContent = 'Copied. Paste it into a terminal.';
                status.classList.remove('error');
              } catch (e) {
                status.textContent = 'Couldn’t copy: select the command ' +
                    'above and copy it.';
                status.classList.add('error');
              }
            },
          }, 'Copy Command'),
          status))),
  ];
}

// Agent Control: saved containers --------------------------------------------

// The saved agent containers, with Add and Delete, and which agent client may
// use each one. Grants last until Koan quits or the clients' pairings are
// forgotten, like the pairings themselves.
function renderAgentContainers(query) {
  if (!agentContainers ||
      (query && !matches(query, 'saved containers', 'containers',
                         ...agentContainers.containers.map(c => c.name)))) {
    return [];
  }
  const granted = (client, container) => agentContainers.grants.some(
      ([c, id]) => c === client && id === container);
  const status = h('span', {class: 'theme-status'});
  const name = h('input', {
    type: 'text',
    class: 'container-name',
    maxLength: 64,
    placeholder: 'Name, e.g. GitHub bot',
    'aria-label': 'New saved container name',
  });
  const add = async () => {
    const value = name.value.trim();
    if (!value) {
      return;
    }
    if (await sendWithPromise('koanCreateAgentContainer', value)) {
      name.value = '';
      status.textContent = '';
    } else {
      status.textContent = 'That name is taken or not allowed';
    }
  };
  name.addEventListener('keydown', event => {
    if (event.key === 'Enter') {
      add();
    }
  });
  // The user's real profiles (#760) come after the saved containers: one is
  // the user's own, with their logins, and is never deleted here.
  const containers = agentContainers.containers.map(container => h(
      'div', {class: 'row saved-container'},
      h('div', {class: 'saved-container-header'},
        h('span', {class: 'saved-container-name'},
          container.profile ? `${container.name} (your profile)` :
                              container.name),
        ...(container.profile ? [] : [h('button', {
          class: 'reset-button',
          onclick: () => {
            if (confirm(`Delete “${container.name}”? Its logins, cookies ` +
                        'and site data are deleted too.')) {
              sendWithPromise('koanDeleteAgentContainer', container.name);
            }
          },
        }, 'Delete')])),
      ...(agentContainers.clients.length ?
              agentContainers.clients.map(client => {
                const input = h('input', {
                  type: 'checkbox',
                  checked: granted(client.id, container.id),
                  onchange: () => sendWithPromise(
                      'koanSetAgentContainerGrant', client.id, container.id,
                      input.checked),
                });
                return h('label', {class: 'row checkbox indent'}, input,
                         h('span', {}, `${client.label || 'Unnamed agent'}` +
                                           (client.connected ? '' :
                                                ' (not connected)')));
              }) :
              [h('p', {class: 'description'},
                 'Connect an agent to choose which may use it.')])));
  return [
    h('section', {class: 'group', id: 'group-agent-containers'},
      h('h2', {}, 'Saved containers'),
      h('p', {class: 'description'},
        'An agent works in a new, empty container unless you give it a ' +
            'saved one, which keeps its logins between tasks. Only the ' +
            'agents you tick here may use a saved container, and only when ' +
            'they ask for it by name. Your choices last until Koan quits or ' +
            'you stop all agents.' +
            (agentContainers.containers.some(c => c.profile) ?
                 ' An agent you tick under one of your profiles may work ' +
                     'there, with that profile’s logins, while Your logins ' +
                     'is on and Strict is off. What agents can use applies ' +
                     'there too.' :
                 '')),
      ...containers,
      h('div', {class: 'row theme-paste'},
        h('div', {class: 'theme-actions'}, name,
          h('button', {onclick: add}, 'Add'), status))),
  ];
}

// Tab Management: profiles ---------------------------------------------------

// The Spaces' profiles (Zen's containers per Space, #477): each with its
// colour, its name, the Spaces that use it and what it keeps on disk.
// Rename, change colour, clear its data (signs out of everything in its
// Spaces) and delete it (Firefox's container removal: its tabs close, its
// Spaces go back to Default as in Zen, its data is deleted).

function bytesText(bytes) {
  if (bytes === undefined) {
    return '';
  }
  const units = ['bytes', 'KB', 'MB', 'GB'];
  let value = bytes;
  let unit = 0;
  while (value >= 1000 && unit < units.length - 1) {
    value /= 1000;
    unit++;
  }
  return unit ? `${value.toFixed(value < 10 ? 1 : 0)} ${units[unit]}` :
                `${value} ${units[0]}`;
}

function listText(names) {
  const quoted = names.map(name => `“${name}”`);
  return quoted.length < 2 ?
      quoted.join('') :
      `${quoted.slice(0, -1).join(', ')} and ${quoted[quoted.length - 1]}`;
}

function tabsText(count) {
  return count === 1 ? '1 open tab' : `${count} open tabs`;
}

// What a profile's row says under its name.
function profileSummary(profile) {
  const parts = [profile.spaces.length ?
                     `Used by ${listText(profile.spaces)}` :
                     'No Space uses it'];
  if (profile.openTabs) {
    parts.push(tabsText(profile.openTabs));
  }
  const size = bytesText(profileSizes[profile.id]);
  if (size) {
    parts.push(`${size} on this device`);
  }
  return parts.join(' · ');
}

// The question before a delete: what goes, and what happens to the Spaces
// and tabs that use it.
function deleteQuestion(profile) {
  const lines = [`Delete the profile “${profile.name}”?`,
                 profile.real ?
                     // A real profile (#749) goes with everything in it.
                     'Its history, cookies, logins, passwords, bookmarks, ' +
                         'extensions and site data are deleted from this ' +
                         'device.' :
                     'Its history, closed tabs, cookies, logins and site ' +
                         'data are deleted from this device. Bookmarks and ' +
                         'passwords are kept.'];
  if (profile.spaces.length) {
    lines.push(`${listText(profile.spaces)} ` +
               `${profile.spaces.length === 1 ? 'uses' : 'use'} it and ` +
               'will use Default.');
  }
  if (profile.openTabs) {
    // Essentials and pinned tabs are easy to miss as "tabs" (#510).
    const kept = [];
    if (profile.essentials) {
      kept.push(profile.essentials === 1 ? '1 Essential' :
                                           `${profile.essentials} Essentials`);
    }
    if (profile.pinnedTabs) {
      kept.push(profile.pinnedTabs === 1 ? '1 pinned tab' :
                                           `${profile.pinnedTabs} pinned tabs`);
    }
    lines.push(`Its ${tabsText(profile.openTabs)}` +
               (kept.length ? `, including ${kept.join(' and ')},` : '') +
               ' will close.');
  }
  return lines.join('\n\n');
}

async function reloadProfileSizes() {
  profileSizes = await sendWithPromise('koanGetProfileSizes');
  for (const profile of profiles?.profiles ?? []) {
    const summary = root?.getElementById(`profile-summary-${profile.id}`);
    if (summary) {
      summary.textContent = profileSummary(profile);
    }
  }
}

function sayInProfiles(text, error = false) {
  profilesStatus = {text, error};
  const status = root?.getElementById('profiles-status');
  if (status) {
    status.textContent = text;
    status.classList.toggle('error', error);
  }
}

// What else is kept with a profile (#477's last item): its proxy (#445) and
// the extensions that are off in it (#473). The proxy is read only here: an
// SSH host is set with the Space menu's Connect over SSH… (#470), a fixed
// server with the --koan-container-proxy switch.
function profileProxy(profile) {
  const proxy = profile.proxy;
  const value = h('span', {
    class: 'profile-detail-value',
    id: `profile-proxy-${profile.id}`,
    title: 'Set an SSH host with Connect over SSH… in the Space menu',
  });
  if (!proxy) {
    value.append('Direct');
  } else if (proxy.ssh) {
    value.append(h('span', {class: 'profile-proxy-server'}, `SSH ${proxy.ssh}`));
    if (proxy.state) {
      value.append(h('span', {
        class: proxy.disconnected ? 'profile-proxy-down' : '',
      }, ` · ${proxy.state}`));
    }
  } else {
    if (proxy.server) {
      value.append(h('span', {class: 'profile-proxy-server'}, proxy.server));
    }
    if (proxy.disconnected) {
      value.append(h('span', {class: 'profile-proxy-down'},
                     proxy.server ? ' · Disconnected' : 'Disconnected'));
    }
  }
  return [h('span', {class: 'profile-detail-label'}, 'Proxy'), value];
}

function profileExtensions(profile) {
  const off = profile.extensionsOff;
  const value = h(
      'span',
      {class: 'profile-detail-value', id: `profile-extensions-${profile.id}`},
      ...(off.length ?
              off.map(extension => h(
                          'span', {class: 'profile-extension'},
                          h('img', {
                            src: extension.icon,
                            alt: '',
                            width: 16,
                            height: 16,
                          }),
                          h('span', {}, extension.name))) :
              ['All extensions on']));
  // The list is edited for a Space (the Space menu's Extensions…).
  const used = profile.spaces.length > 0;
  const change = h('button', {
    class: 'profile-change',
    disabled: !used,
    title: used ? `Turn extensions on or off in “${profile.name}”` :
                  'Give a Space this profile to change its extensions',
    'aria-label': `Change the extensions of “${profile.name}”`,
    onclick: async () => {
      if (!await sendWithPromise('koanShowProfileExtensions', profile.id)) {
        sayInProfiles('No Space uses this profile', true);
      }
    },
  }, 'Change…');
  value.append(change);
  return [h('span', {class: 'profile-detail-label'}, 'Extensions off'), value];
}

// A profile's own settings, with real profiles (#759): its search engine,
// downloads folder, and its extensions, passwords and addresses and cards,
// each opened as a tab of the profile. Chromium keeps them per profile.
function profileSettings(profile) {
  const settings = profile.settings;
  if (!settings) {
    return [];
  }
  const id = profile.id;
  const engine = h('select', {
    id: `profile-engine-${id}`,
    'aria-label': `Search engine of “${profile.name}”`,
    disabled: settings.searchEngineManaged || !settings.searchEngines.length,
    onchange: async () => {
      if (!await sendWithPromise('koanSetProfileSearchEngine', id,
                                 engine.value)) {
        sayInProfiles('That search engine can’t be set', true);
      }
    },
  }, ...(settings.searchEngines.length ?
             settings.searchEngines.map(e => h('option', {value: e.id},
                                               e.name)) :
             [h('option', {value: ''}, 'Loading…')]));
  engine.value = settings.searchEngine;
  const folder = h('span', {
    class: 'profile-folder',
    id: `profile-downloads-${id}`,
    title: settings.downloadFolder,
  }, settings.downloadFolder);
  const change = h('button', {
    class: 'profile-change',
    id: `profile-downloads-change-${id}`,
    disabled: settings.downloadFolderManaged,
    'aria-label': `Change the downloads folder of “${profile.name}”`,
    onclick: () => sendWithPromise('koanChooseProfileDownloadFolder', id),
  }, 'Change…');
  const page = (label, which) => [
    h('span', {class: 'profile-detail-label'}, label),
    h('span', {class: 'profile-detail-value'},
      h('button', {
        class: 'profile-change',
        id: `profile-page-${id}-${which}`,
        'aria-label': `${label} of “${profile.name}”`,
        onclick: () => sendWithPromise('koanShowProfilePage', id, which),
      }, 'Manage…')),
  ];
  return [h(
      'div', {class: 'profile-details'},
      h('span', {class: 'profile-detail-label'}, 'Search engine'),
      h('span', {class: 'profile-detail-value'},
        h('span', {class: 'select'}, engine)),
      h('span', {class: 'profile-detail-label'}, 'Downloads'),
      h('span', {class: 'profile-detail-value'}, folder, change),
      ...page('Extensions', 'extensions'),
      ...page('Passwords', 'passwords'),
      ...page('Addresses and cards', 'autofill'))];
}

// A real profile's proxy (#795): none, a proxy server, or an SSH host Koan
// runs a tunnel to, set here. A container's rules: everything in the
// profile goes through it, and while it can't be reached nothing loads.
function profileProxySetting(profile) {
  const id = profile.id;
  const proxy = profile.proxy;
  const kind = h(
      'select', {
        id: `profile-proxy-kind-${id}`,
        'aria-label': `Proxy of “${profile.name}”`,
      },
      h('option', {value: 'direct'}, 'Direct'),
      h('option', {value: 'server'}, 'Proxy server'),
      h('option', {value: 'ssh'}, 'SSH tunnel'));
  kind.value = proxy?.ssh ? 'ssh' : proxy?.server ? 'server' : 'direct';
  const text = h('input', {
    type: 'text',
    class: 'container-name profile-proxy-text',
    id: `profile-proxy-text-${id}`,
    'aria-label': `Proxy server or SSH host of “${profile.name}”`,
    value: proxy?.ssh || proxy?.server || '',
  });
  const save = h('button', {
    class: 'profile-change',
    id: `profile-proxy-save-${id}`,
    'aria-label': `Save the proxy of “${profile.name}”`,
    onclick: async () => {
      if (await sendWithPromise('koanSetProfileProxy', id, kind.value,
                                text.value.trim())) {
        sayInProfiles(`Saved the proxy of “${profile.name}”.`);
      } else if (kind.value === 'ssh') {
        sayInProfiles('That isn’t a host ssh can connect to. Use host, ' +
                          'user@host or user@host:port.',
                      true);
      } else {
        sayInProfiles('Use socks5://, http:// or https:// with a host and ' +
                          'port, e.g. socks5://127.0.0.1:1080.',
                      true);
      }
    },
  }, 'Save');
  const showKind = () => {
    text.hidden = kind.value === 'direct';
    text.placeholder = kind.value === 'ssh' ?
        'host, user@host, or a Host from ~/.ssh/config' :
        'socks5://127.0.0.1:1080';
  };
  kind.addEventListener('change', showKind);
  showKind();
  const value = h('span', {class: 'profile-detail-value'},
                  h('span', {class: 'select'}, kind), text, save);
  if (proxy?.ssh) {
    value.append(h('button', {
      class: 'profile-change',
      id: `profile-proxy-reconnect-${id}`,
      'aria-label': `Reconnect the SSH tunnel of “${profile.name}”`,
      onclick: () => sendWithPromise('koanReconnectProfileProxy', id),
    }, 'Reconnect'));
  }
  const state = proxy?.ssh ? proxy.state :
                             (proxy?.disconnected ? 'Disconnected' : '');
  return [h(
      'div', {class: 'profile-details'},
      h('span', {class: 'profile-detail-label'}, 'Proxy'), value,
      ...(state ? [
        h('span', {class: 'profile-detail-label'}),
        h('span', {
          class: `profile-detail-value${
              proxy?.disconnected ? ' profile-proxy-down' : ''}`,
          id: `profile-proxy-state-${id}`,
        }, state),
      ] :
                  []))];
}

// Default, the host, with real profiles (#759): its own settings; it has no
// name or colour of Koan's and can't be deleted.
function renderDefaultProfile(profile) {
  return h(
      'div', {class: 'row profile profile-default'},
      h('div', {class: 'profile-header'},
        h('span', {class: 'profile-default-name'}, profile.name)),
      h('p', {class: 'description', id: `profile-summary-${profile.id}`},
        'The profile a Space uses unless you pick another. It can’t be ' +
            'deleted.'),
      ...profileSettings(profile));
}

// Delete Profile… with real profiles (#759): Arc's rule and wording. A
// profile no Space uses is deleted with everything in it; while Spaces use
// it, the dialog lists them, and each moves to another profile first (the
// Space menu's Set Profile, which asks before its tabs reopen there). The
// dialog stays open while the list changes, and follows it.
let deleteDialog = null;
let deleteDialogProfile = null;

function deleteDialogContent(profile) {
  const others = [
    ...(profiles.defaultProfile ? [profiles.defaultProfile] : []),
    ...profiles.profiles.filter(p => p.id !== profile.id),
  ];
  const content = [h('h2', {id: 'profile-delete-title'},
                     `Delete “${profile.name}”?`)];
  const used = profile.spaces.length > 0;
  if (used) {
    content.push(h(
        'p', {class: 'description'},
        `A Profile can’t be deleted while a Space uses it. Move ` +
            `${profile.spaces.length === 1 ? 'this Space' : 'these Spaces'} ` +
            'to another Profile first.'));
    content.push(h(
        'ul', {class: 'dialog-spaces'},
        ...profile.spaces.map((name, i) => {
          const target = h('select', {
            'aria-label': `Profile for “${name}”`,
            class: 'dialog-space-target',
          }, ...others.map(p => h('option', {value: p.id}, p.name)));
          const move = h('button', {
            class: 'reset-button dialog-space-move',
            onclick: async () => {
              move.disabled = true;
              if (!await sendWithPromise('koanMoveSpaceToProfile',
                                         profile.spaceIds[i], target.value)) {
                move.disabled = false;
                return;
              }
              // The list comes again once the Space has moved. Cancel in the
              // question changes nothing: Move works again once the page has
              // the focus back from it.
              window.addEventListener('focus', () => {
                move.disabled = false;
              }, {once: true});
            },
          }, 'Move');
          return h('li', {class: 'dialog-space'},
                   h('span', {class: 'dialog-space-name'}, name),
                   h('span', {class: 'select'}, target), move);
        })));
  } else {
    content.push(h(
        'p', {class: 'description'},
        `Deleting “${profile.name}” will permanently remove any cookies, ` +
            'history, preferences, and logins that belong to this Profile.'));
    if (profile.openTabs) {
      content.push(h('p', {class: 'description'},
                     `Its ${tabsText(profile.openTabs)} will close.`));
    }
  }
  const cancel = h('button', {
    class: 'reset-button',
    id: 'profile-delete-cancel',
    onclick: () => deleteDialog.close(),
  }, 'Cancel');
  const remove = h('button', {
    class: 'reset-button destructive',
    id: 'profile-delete-confirm',
    disabled: used,
    onclick: async () => {
      deleteDialog.close();
      sayInProfiles('Deleting…');
      const ok = await sendWithPromise('koanDeleteProfile', profile.id);
      sayInProfiles(ok ? `Deleted “${profile.name}”.` : 'Something went wrong',
                    !ok);
      reloadProfileSizes();
    },
  }, 'Delete');
  content.push(h('div', {class: 'dialog-actions'}, cancel, remove));
  return content;
}

function updateDeleteDialog() {
  if (!deleteDialog?.open) {
    return;
  }
  const profile = profiles?.profiles.find(p => p.id === deleteDialogProfile);
  if (!profile) {
    deleteDialog.close();
    return;
  }
  deleteDialog.replaceChildren(...deleteDialogContent(profile));
}

function showDeleteDialog(profile) {
  if (!deleteDialog) {
    // Outside the pane, which a list change draws again.
    deleteDialog = h('dialog', {
      class: 'koan-dialog',
      id: 'profile-delete-dialog',
      'aria-labelledby': 'profile-delete-title',
    });
    root.append(deleteDialog);
  }
  deleteDialogProfile = profile.id;
  deleteDialog.replaceChildren(...deleteDialogContent(profile));
  deleteDialog.showModal();
}

function renderProfile(profile) {
  const say = sayInProfiles;
  const name = h('input', {
    type: 'text',
    class: 'container-name profile-name',
    value: profile.name,
    maxLength: 64,
    'aria-label': 'Profile name',
  });
  const rename = async () => {
    const value = name.value.trim();
    if (value === profile.name) {
      name.value = profile.name;
      return;
    }
    if (!value || !await sendWithPromise('koanRenameProfile', profile.id,
                                         value)) {
      name.value = profile.name;
      say('That name isn’t allowed', true);
      return;
    }
    say('');
  };
  name.addEventListener('change', rename);
  name.addEventListener('keydown', event => {
    if (event.key === 'Enter') {
      name.blur();
    } else if (event.key === 'Escape') {
      name.value = profile.name;
      name.blur();
    }
  });
  const dot = h('span', {class: 'profile-dot', 'aria-hidden': 'true'});
  const current = profiles.colors.find(c => c.color === profile.color);
  dot.style.setProperty('--profile-color', current?.css ?? 'transparent');
  const colors = h(
      'div',
      {class: 'profile-colors', role: 'radiogroup', 'aria-label': 'Colour'},
      ...profiles.colors.map(color => {
        const swatch = h('button', {
          class: 'profile-color',
          role: 'radio',
          title: color.name,
          'aria-label': color.name,
          'aria-checked': String(color.color === profile.color),
          onclick: () =>
              sendWithPromise('koanSetProfileColor', profile.id, color.color),
        });
        swatch.style.setProperty('--profile-color', color.css);
        return swatch;
      }));
  const clear = h('button', {
    class: 'reset-button',
    onclick: () => {
      if (confirm(`Clear the data of “${profile.name}”?\n\nYou are signed ` +
                  'out of every site in the Spaces that use it: its ' +
                  'cookies, site data and cache are deleted. Its tabs stay ' +
                  'open, and the profile stays.')) {
        run('koanClearProfileData', `Cleared “${profile.name}”.`,
            'Clearing…');
      }
    },
  }, 'Clear Data…');
  const remove = h('button', {
    class: 'reset-button destructive',
    onclick: () => {
      if (profile.real) {
        // Arc's rule and its question (#759).
        showDeleteDialog(profile);
      } else if (confirm(deleteQuestion(profile))) {
        run('koanDeleteProfile', `Deleted “${profile.name}”.`, 'Deleting…');
      }
    },
  }, 'Delete Profile…');
  const run = async (message, done, working) => {
    clear.disabled = remove.disabled = true;
    say(working);
    const ok = await sendWithPromise(message, profile.id);
    clear.disabled = remove.disabled = false;
    say(ok ? done : 'Something went wrong', !ok);
    reloadProfileSizes();
  };
  return h(
      'div', {class: 'row profile'},
      h('div', {class: 'profile-header'}, dot, name),
      h('p', {class: 'description', id: `profile-summary-${profile.id}`},
        profileSummary(profile)),
      // A container's proxy and extensions; a real profile (#749) has
      // settings of its own (#759) and its own proxy (#795), and its
      // extensions are its own.
      ...(profile.real ? [...profileSettings(profile),
                          ...profileProxySetting(profile)] :
                         [h('div', {class: 'profile-details'},
                            ...profileProxy(profile),
                            ...profileExtensions(profile))]),
      colors, h('div', {class: 'profile-actions'}, clear, remove));
}

// New Profile, with real profiles (#749): a name, then Create.
function renderNewProfile() {
  const name = h('input', {
    type: 'text',
    class: 'container-name profile-name',
    id: 'profile-new-name',
    placeholder: 'New profile name',
    maxLength: 64,
    'aria-label': 'New profile name',
  });
  const create = h('button', {
    class: 'reset-button',
    id: 'profile-create',
    disabled: true,
  }, 'New Profile');
  name.addEventListener('input', () => {
    create.disabled = !name.value.trim();
  });
  const make = async () => {
    const value = name.value.trim();
    if (!value) {
      return;
    }
    create.disabled = true;
    const id = await sendWithPromise('koanCreateProfile', value);
    if (!id) {
      create.disabled = false;
      sayInProfiles('That name isn’t allowed', true);
      return;
    }
    // The list came while the name had the focus (koan-profiles-changed
    // leaves a row being typed in alone): shown now.
    name.value = '';
    name.blur();
    render();
    sayInProfiles(`Made “${value}”.`);
  };
  create.addEventListener('click', make);
  name.addEventListener('keydown', event => {
    if (event.key === 'Enter') {
      make();
    }
  });
  return h('div', {class: 'row profile profile-new'},
           h('div', {class: 'profile-header'}, name, create));
}

function renderProfiles(query) {
  // The section's settings (the "profiles" group's rows: Ask before moving
  // a tab to a Space with another profile, #756).
  const settingRows = rowsOf({id: 'profiles'});
  if (!profiles ||
      (query && !matches(query, 'profiles', 'containers', 'cookies',
                         'site data', 'logins', 'delete profile',
                         'extensions off', 'search engine', 'downloads',
                         'passwords', 'addresses',
                         ...profiles.profiles.map(p => p.name),
                         ...settingRows.map(row => row.label)))) {
    return [];
  }
  const status = h('span', {
    class: `theme-status${profilesStatus.error ? ' error' : ''}`,
    id: 'profiles-status',
  }, profilesStatus.text);
  const rows = profiles.profiles.map(renderProfile);
  const real = profiles.real;
  // Default first, with real profiles (#759).
  const defaultRow = profiles.defaultProfile ?
      [renderDefaultProfile(profiles.defaultProfile)] :
      [];
  return [h(
      'section', {class: 'group', id: 'group-profiles'},
      h('h2', {}, 'Profiles'),
      h('p', {class: 'description'},
        real ?
            // Real profiles (#749, kKoanRealProfiles).
            'Each profile keeps its own cookies, site data, history, ' +
                'passwords, bookmarks, extensions, search engine and ' +
                'downloads folder. Pick one for a Space in Create a Space, ' +
                'or with Set Profile in the Space’s menu.' :
            'Profiles are used to separate cookies and site data between ' +
                'spaces. Pick one for a Space in Create a Space, or with ' +
                'Set Profile in the Space’s menu. Bookmarks and passwords ' +
                'are shared. Each profile keeps its own history (Keep ' +
                'history apart for each profile, in Workspaces), and an ' +
                'extension can be turned off in it (Extensions… in the ' +
                'Space’s menu).'),
      ...defaultRow,
      ...(rows.length ? rows :
                        [h('p', {class: 'description indent'},
                           real ? 'No profiles yet.' :
                                  'No profiles yet. Make one with New ' +
                                      'Profile… in a Space’s Set Profile ' +
                                      'menu.')]),
      ...(real ? [renderNewProfile()] : []),
      ...settingRows.map(renderRow),
      h('div', {class: 'row theme-paste'},
        h('div', {class: 'theme-actions'}, status)))];
}

// Tab Management's groups, with Profiles after Workspaces (Spaces use them).
function withProfiles(groups, query) {
  const profileGroups = renderProfiles(query);
  if (!profileGroups.length) {
    return groups;
  }
  const at = groups.findIndex(el => el.id === 'group-workspaces');
  if (at < 0) {
    return [...groups, h('h1', {}, 'Profiles'), ...profileGroups];
  }
  return [...groups.slice(0, at + 1), ...profileGroups,
          ...groups.slice(at + 1)];
}

function renderPane(pane, query) {
  // Chromium's menu lists every pane (settings_menu.html hook); one whose
  // rows are all hidden (agent control off by policy) says so.
  if (!query && !paneHasContent(pane)) {
    return [h('h1', {}, pane.title),
            h('p', {class: 'empty'},
              'Your organization has turned these settings off.')];
  }
  if (pane.id === settings.shortcutsPane) {
    return renderShortcuts(query);
  }
  const groups = renderGroups(pane, query);
  if (pane.id === 'tabs') {
    return withProfiles(groups, query);
  }
  if (pane.id === 'looks') {
    return [...groups, ...renderSwitch(query)];
  }
  return pane.id === 'agents' ?
      [...groups, ...renderAgentSetup(query), ...renderAgentContainers(query)] :
      groups;
}

// Page ------------------------------------------------------------------------

// Returns how many settings match `query` across the panes (0 without one).
function render() {
  if (!root || !settings) {
    return 0;
  }
  updaters = [];
  const pane = root.getElementById('pane');
  let count = 0;
  if (query) {
    pane.replaceChildren(...settings.panes.flatMap(p => renderPane(p, query)));
    // The settings found, for Chromium's results count and "No results".
    count = pane.querySelectorAll('.row, .shortcut').length;
  } else {
    const current = settings.panes.find(p => p.id === currentPane);
    pane.replaceChildren(...(current ? renderPane(current) : []));
  }
  updateAll();
  return count;
}

// The pane a route shows: chrome://settings/koan/<pane>, and the first pane
// at chrome://settings/ (Koan's Look and Feel is the top-level section).
function paneForRoute(route, router) {
  if (route === router.getRoutes().BASIC) {
    return settings.panes[0]?.id;
  }
  if (!route.path.startsWith(PANE_PATH)) {
    return null;
  }
  const id = route.path.slice(PANE_PATH.length);
  return settings.panes.some(p => p.id === id) ? id : settings.panes[0]?.id;
}

function reloadLookTokens() {
  // The panes draw from the same tokens as the browser: fetch them again.
  const href = `koan_tokens.css?${Date.now()}`;
  for (const link of [document.getElementById('koan-look-tokens'),
                      root?.getElementById('look-tokens')]) {
    if (link) {
      link.href = href;
    }
  }
  // Chromium's controls: the style (shadcn or Zen) may have changed.
  reloadChromiumSheet();
}

const ready = (async () => {
  settings = await sendWithPromise('koanGetSettings');
  // Not awaited: where agent control isn't built nothing answers.
  sendWithPromise('koanGetAgentContainers').then(containers => {
    agentContainers = containers;
    render();
  });
  sendWithPromise('koanGetProfiles').then(list => {
    profiles = list;
    render();
    reloadProfileSizes();
  });
  sendWithPromise('koanGetAgentSetup').then(setup => {
    agentSetup = setup;
    render();
  });
  sendWithPromise('koanGetImportSource').then(source => {
    importSource = source;
    render();
  });
  addWebUiListener('koan-pref-changed', (pref, value) => {
    settings.prefs[pref] = value;
    updateAll();
    if (pref.startsWith('koan.look.')) {
      reloadLookTokens();
    }
  });
  addWebUiListener('koan-agent-containers-changed', containers => {
    agentContainers = containers;
    // Don't take the text out of a name being typed.
    if ((query || currentPane === 'agents') &&
        !root?.activeElement?.classList.contains('container-name')) {
      render();
    }
  });
  addWebUiListener('koan-profiles-changed', list => {
    profiles = list;
    // Don't take the text out of a name being typed.
    if ((query || currentPane === 'tabs') &&
        !root?.activeElement?.classList.contains('profile-name')) {
      render();
    }
    updateDeleteDialog();
    reloadProfileSizes();
  });
  // Spaces and tabs change in the windows: what uses a profile is fetched
  // again when the page is shown.
  document.addEventListener('visibilitychange', () => {
    if (document.visibilityState === 'visible' && profiles) {
      sendWithPromise('koanGetProfiles').then(list => {
        profiles = list;
        if ((query || currentPane === 'tabs') &&
            !root?.activeElement?.classList.contains('profile-name')) {
          render();
        }
        updateDeleteDialog();
        reloadProfileSizes();
      });
    }
  });
  addWebUiListener('koan-shortcuts-changed', shortcuts => {
    settings.shortcuts = shortcuts;
    updateAll();
  });
})();

// The look's tokens for the whole page too: its fonts, and Chromium's
// sections in the look (koan_settings_ui.cc, LookStylesheet()).
document.head.append(h('link', {
  rel: 'stylesheet',
  id: 'koan-look-tokens',
  href: 'koan_tokens.css',
}));

// Chromium's controls in the look (koan_chromium.css: shadcn's Card, Switch,
// Select, Button, Input and sidebar menu; empty in the Zen style). They set
// their sizes inside their own shadow roots, which the document's styles
// don't reach, so this one sheet is adopted into every shadow root of the
// page, after the element's own styles: when the root is attached (Polymer's
// elements add <style>s to it, which adopted sheets follow), and again, last,
// whenever its adopted sheets are set (Lit's elements set theirs right after).
const chromiumSheet = new CSSStyleSheet();
const adopted =
    Object.getOwnPropertyDescriptor(ShadowRoot.prototype, 'adoptedStyleSheets');
// (settings.mjs fails if the restyle is missing, so a Blink change here is
// loud; the page itself must still start.)
if (adopted?.set) {
  Object.defineProperty(ShadowRoot.prototype, 'adoptedStyleSheets', {
    configurable: true,
    enumerable: adopted.enumerable,
    get() {
      return adopted.get.call(this);
    },
    set(sheets) {
      const others = [...sheets].filter(s => s !== chromiumSheet);
      adopted.set.call(this, [...others, chromiumSheet]);
    },
  });
  const attachShadow = Element.prototype.attachShadow;
  Element.prototype.attachShadow = function(init) {
    const shadowRoot = attachShadow.call(this, init);
    adopted.set.call(shadowRoot, [chromiumSheet]);
    return shadowRoot;
  };
}

// fetch() refuses chrome:// URLs ("URL scheme "chrome" is not supported"), so
// the sheet loads as a <link> that applies nowhere (media "not all") and its
// rules are copied. Only the latest load counts: the look can change quickly.
let chromiumSheetLoad = 0;
function reloadChromiumSheet() {
  const load = ++chromiumSheetLoad;
  return new Promise(resolve => {
    const link = h('link', {
      rel: 'stylesheet',
      media: 'not all',
      href: `koan_chromium.css?${Date.now()}`,
    });
    const done = () => {
      if (load === chromiumSheetLoad) {
        try {
          const text = [...(link.sheet?.cssRules ?? [])]
                           .map(rule => rule.cssText)
                           .join('\n');
          chromiumSheet.replaceSync(text);
          // Empty in the Zen style.
          updateThemedColors(text !== '');
        } catch (e) {
          console.warn('Koan: koan_chromium.css', e);
        }
      }
      link.remove();
      resolve();
    };
    link.addEventListener('load', done);
    link.addEventListener('error', done);
    document.head.append(link);
  });
}

// Chromium's controls take their --color-* colours from
// chrome://theme/colors.css, which Koan's colour mixers make
// (koan_shadcn_color_mixer.cc maps the tokens onto kColorSys*). Chromium's
// settings app adds that sheet only with its 2026 refresh (settings_ui.ts,
// addThemedColors_()), which is off, so without this its sections draw in
// Chromium's fallback colours (cr_shared_vars.css: Google blue). In the
// shadcn style Koan adds it and keeps it current as Chromium would; with the
// refresh on, Chromium's own sheet is there and Koan leaves it alone.
async function updateThemedColors(on) {
  const html = document.documentElement;
  if (html.hasAttribute('webui-refresh-2026') ||
      html.hasAttribute('settings-refresh-2026')) {
    return;
  }
  try {
    // The bundle may have its own copy of this module (see the imports at
    // the top): it defines no elements, and only this copy is started.
    const {ColorChangeUpdater, COLORS_CSS_SELECTOR} = await import(
        'chrome://resources/cr_components/color_change_listener/colors_css_updater.js');
    const links = document.querySelectorAll(COLORS_CSS_SELECTOR);
    if (!on) {
      links.forEach(link => link.remove());
      return;
    }
    const updater = ColorChangeUpdater.forDocument();
    updater.start();
    if (links.length) {
      // The look (its mode) may have changed the colours.
      await updater.refreshColorsCss();
      return;
    }
    document.body.append(h('link', {
      rel: 'stylesheet',
      href: 'chrome://theme/colors.css?sets=ui,chrome',
    }));
  } catch (e) {
    console.warn('Koan: chrome://theme/colors.css', e);
  }
}

// Before Chromium's settings app draws (this module's importers wait for it),
// so its sections never flash in Chromium's look; never longer than a second.
await Promise.race(
    [reloadChromiumSheet(), new Promise(resolve => setTimeout(resolve, 1000))]);

// The menu items' icons (settings_menu.html hook: koan:<pane>), Zen's.
const SVG = 'http://www.w3.org/2000/svg';
const ICONS = {
  looks: {fill: 'currentColor', d: 'M4 1h8v6.5H9.3V14a1.3 1.3 0 0 1-2.6 0V7.5H4z'},
  tabs: {d: 'M3.1 2.6h9.8a1.6 1.6 0 0 1 1.6 1.6v7.6a1.6 1.6 0 0 1-1.6 1.6H3.1a1.6 1.6 0 0 1-1.6-1.6V4.2a1.6 1.6 0 0 1 1.6-1.6zM1.5 5.6h13'},
  shortcuts: {d: 'M2.7 3.6h10.6a1.6 1.6 0 0 1 1.6 1.6v5.6a1.6 1.6 0 0 1-1.6 1.6H2.7a1.6 1.6 0 0 1-1.6-1.6V5.2a1.6 1.6 0 0 1 1.6-1.6zM4 6.6h.5M7.2 6.6h.5M10.4 6.6h.5M5 9.6h6'},
  agents: {d: 'M4.6 5.1h6.8a2 2 0 0 1 2 2v4.3a2 2 0 0 1-2 2H4.6a2 2 0 0 1-2-2V7.1a2 2 0 0 1 2-2zM8 5.1V2.4M6 8.6v1.2M10 8.6v1.2M1 9h1.6M13.4 9H15'},
};
{
  const defs = document.createElementNS(SVG, 'defs');
  for (const [id, icon] of Object.entries(ICONS)) {
    const g = document.createElementNS(SVG, 'g');
    g.id = id;
    const path = document.createElementNS(SVG, 'path');
    path.setAttribute('d', icon.d);
    // Presentation attributes win over cr-icon's inherited fill.
    path.setAttribute('fill', icon.fill ?? 'none');
    path.setAttribute('stroke', icon.fill ? 'none' : 'currentColor');
    path.setAttribute('stroke-width', '1.25');
    path.setAttribute('stroke-linecap', 'round');
    path.setAttribute('stroke-linejoin', 'round');
    g.append(path);
    defs.append(g);
  }
  const svg = document.createElementNS(SVG, 'svg');
  svg.append(defs);
  // Not defined yet: the settings bundle's own cr-iconset upgrades it when it
  // loads, before the menu draws, and registers it where the menu's icons
  // look. Attributes, which the element reads when it upgrades.
  const iconset = document.createElement('cr-iconset');
  iconset.setAttribute('name', 'koan');
  iconset.setAttribute('size', '16');
  iconset.append(svg);
  document.head.append(iconset);
}

// <koan-settings-page> (settings_main.html hook): one plugin for every Koan
// section, showing the pane of the current route.
class KoanSettingsPageElement extends HTMLElement {
  constructor() {
    super();
    root = this.attachShadow({mode: 'open'});
    root.append(
        h('link', {rel: 'stylesheet', href: 'koan_settings.css'}),
        h('link', {rel: 'stylesheet', href: 'koan_tokens.css', id: 'look-tokens'}),
        h('div', {id: 'pane'}));
    // For the end-to-end tests, which can't reach into Chromium's shadow
    // roots by themselves.
    window.koanSettingsRoot = root;
  }

  async connectedCallback() {
    const {Router} = await settingsModule;
    await ready;
    if (!this.isConnected) {
      return;
    }
    this.router_ = Router.getInstance();
    this.router_.addObserver(this);
    this.currentRouteChanged(this.router_.getCurrentRoute());
  }

  disconnectedCallback() {
    this.router_?.removeObserver(this);
    this.router_ = null;
  }

  // RouteObserverMixinInterface.
  currentRouteChanged(route) {
    const pane = paneForRoute(route, this.router_);
    if (pane && pane !== currentPane) {
      currentPane = pane;
      if (!query) {
        render();
      }
    }
  }

  // SettingsPlugin: Chromium's search asks every section; this one filters
  // Koan's settings, across its panes.
  async searchContents(text) {
    await ready;
    query = text.trim().toLowerCase();
    const count = render();
    return {canceled: false, matchCount: count, wasClearSearch: !query};
  }
}

customElements.define('koan-settings-page', KoanSettingsPageElement);
