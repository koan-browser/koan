// Copyright 2026 The Koan Authors
// Use of this source code is governed by the MIT license that can be
// found in the LICENSE file.

// chrome://koan-welcome: Koan's optional first-run setup (onboarding v2,
// #181) in shadcn's look. Welcome, shortcuts, import (one click, #648), the
// default browser (after an import), colours (the Zen look only), search
// engine, done; every step can be skipped, and nothing changes until its
// Next (or the import step's Import). The page builds its DOM without
// innerHTML (WebUI pages enforce Trusted Types).

import {addWebUiListener, sendWithPromise} from 'chrome://resources/js/cr.js';

// ---- DOM helpers.

function el(tag, attributes = {}, ...children) {
  const element = document.createElement(tag);
  for (const [name, value] of Object.entries(attributes)) {
    if (name === 'className') {
      element.className = value;
    } else if (value === true) {
      element.setAttribute(name, '');
    } else if (value !== false && value !== undefined && value !== null) {
      element.setAttribute(name, String(value));
    }
  }
  element.append(...children.filter(child => child !== null));
  return element;
}

function icon(name) {
  return el('span', {className: 'icon', 'data-icon': name, 'aria-hidden': true});
}

// `busy`: disabled, with a spinner (the import step while it works).
// `destructive`: shadcn's destructive button (the replace's confirmation).
function button(label, {primary = false, outline = false, destructive = false,
                        iconBefore, iconAfter, busy = false, disabled = false,
                        onClick}) {
  const element = el(
      'button', {
        type: 'button',
        className: `button ${primary ? 'primary' : outline ? 'outline' : 'ghost'}${
            destructive ? ' destructive' : ''}`,
        disabled: busy || disabled,
      },
      busy ? spinner() : iconBefore ? icon(iconBefore) : null,
      el('span', {}, label), iconAfter && !busy ? icon(iconAfter) : null);
  if (onClick) {
    element.addEventListener('click', onClick);
  }
  return element;
}

function spinner() {
  const element = icon('loader-circle');
  element.classList.add('spin');
  return element;
}

// A radio card: [radio] [mark] title / detail [badge].
function choice({group, value, checked, title, detail, mark, badge}) {
  const input = el('input', {type: 'radio', name: group, value});
  input.checked = !!checked;
  return el(
      'label', {className: 'choice'}, input,
      el('span', {className: 'radio', 'aria-hidden': true}), mark ?? null,
      el('span', {className: 'choice-text'},
         el('span', {className: 'choice-title'}, title),
         detail ? el('span', {className: 'choice-detail'}, detail) : null),
      badge ? el('span', {className: 'badge'}, badge) : null);
}

// A name's initial on a muted tile.
function initialTile(name) {
  return el('span', {className: 'tile', 'aria-hidden': true},
            (name.trim()[0] ?? '?').toUpperCase());
}

// A browser's app icon (a data: URL from the browser side), else its
// initial.
function browserTile(source) {
  if (!source.icon) {
    return initialTile(source.name);
  }
  return el('span', {className: 'tile app', 'aria-hidden': true},
            el('img', {src: source.icon, alt: ''}));
}

// A search engine's mark (icons/<mark>.svg) on the tile, else its initial.
function engineTile(engine) {
  return engine.mark ?
      el('span', {className: 'tile', 'aria-hidden': true},
         el('span', {className: 'icon mark', 'data-icon': engine.mark})) :
      initialTile(engine.name);
}

// ---- The steps.

// What the user picked, kept across Back and Next.
const gChoices = {
  shortcuts: {},  // row id -> 'zen' | 'chrome'
  importSource: 'none',
  // The user picked a browser (or "Start fresh") themselves: the welcome no
  // longer picks one for them.
  importPicked: false,
  // Browser (its value in the list) -> the items to bring, as bits; every
  // item it has until the user unticks some.
  importItems: {},
  // "Choose what to bring" is open.
  importItemsOpen: false,
  engine: null,
};

// The one-click import (#648; koan_welcome_handler.h): its state as the
// browser side sends it ("import-changed"), from the import step's Import
// on; null before. {state: 'checking' | 'waiting' | 'importing' | 'done',
// browser, items: [{bit, label, state}], keychainNote, succeeded,
// searchImported, restart, notes}.
let gImport = null;

// After a replace (#655) whose import failed or didn't finish, "Restore my
// previous Koan data": null, 'restoring', 'restarting' or 'failed'.
let gRestore = null;

// A Chromium-based browser found is picked for the user (the most recently
// used, its "All profiles" when it has several), until they pick themselves.
function preselectImportSource(data) {
  if (gChoices.importPicked || gImport) {
    return;
  }
  // A replace (#655) is for the browser Koan remembers.
  const saved = data.importSources.findIndex(source => source.saved);
  const index = saved >= 0 && data.mode !== 'firstRun' ?
      saved :
      data.importSources.findIndex(source => source.chromium);
  gChoices.importSource = index >= 0 ? String(index) : 'none';
}

function shortcutsStep(data) {
  const preset = () => {
    const values = Object.values(gChoices.shortcuts);
    if (values.every(value => value === 'zen')) {
      return 'zen';
    }
    return values.every(value => value === 'chrome') ? 'chrome' : 'custom';
  };
  return {
    id: 'shortcuts',
    icon: 'keyboard',
    title: 'Pick your shortcuts',
    description:
        'Koan uses Zen\'s keys, which give a few of Chrome\'s keys a new ' +
        'job. Keep them, or keep Chrome\'s where they differ.',
    skip: () => !data.shortcutRows.length,
    render(body) {
      const presets = el(
          'div', {className: 'choice-list', role: 'radiogroup',
                  'aria-label': 'Shortcut set'},
          choice({
            group: 'shortcut-preset',
            value: 'zen',
            checked: preset() === 'zen',
            title: 'Zen\'s shortcuts',
            detail: 'Compact mode on ⌘S, Spaces on ⌥⌘← →.',
            badge: 'Recommended',
          }),
          choice({
            group: 'shortcut-preset',
            value: 'chrome',
            checked: preset() === 'chrome',
            title: 'Chrome\'s shortcuts',
            detail: 'Save page on ⌘S, tabs on ⌥⌘← →.',
          }));
      const rows = el('div', {className: 'key-rows'});
      for (const row of data.shortcutRows) {
        const segments = el('div', {
          className: 'segments',
          role: 'radiogroup',
          'aria-label': row.title,
        });
        for (const side of ['zen', 'chrome']) {
          const input = el('input', {
            type: 'radio',
            name: `shortcut-${row.id}`,
            value: side,
            'aria-label': `${row.title}: ${row[side].label} (${row[side].keys})`,
          });
          input.checked = gChoices.shortcuts[row.id] === side;
          input.addEventListener('change', () => {
            gChoices.shortcuts[row.id] = side;
            for (const presetInput of presets.querySelectorAll('input')) {
              presetInput.checked = presetInput.value === preset();
            }
          });
          segments.appendChild(el(
              'label', {className: 'segment'}, input,
              el('kbd', {}, row[side].keys),
              el('span', {}, row[side].label)));
        }
        rows.appendChild(el('div', {className: 'key-row'},
                            el('span', {className: 'key-row-title'}, row.title),
                            segments));
      }
      presets.addEventListener('change', event => {
        for (const row of data.shortcutRows) {
          gChoices.shortcuts[row.id] = event.target.value;
          rows.querySelector(
                  `input[name='shortcut-${row.id}'][value='${
                      event.target.value}']`)
              .checked = true;
        }
      });
      body.append(
          presets, rows,
          el('p', {className: 'step-note'},
             'Change any shortcut later in Settings › Keyboard Shortcuts.'));
    },
    commit() {
      chrome.send('setShortcuts', [{...gChoices.shortcuts}]);
    },
  };
}

function importStep(data) {
  const picked = () =>
      data.importSources[Number.parseInt(gChoices.importSource, 10)] ?? null;
  // The picked browser's items to bring.
  const pickedItems = () => {
    const source = picked();
    if (!source) {
      return 0;
    }
    return gChoices.importItems[gChoices.importSource] ??
        source.items.reduce((all, item) => all | item.bit, 0);
  };
  // A browser imported right here (not a bookmarks file, which Chromium's
  // dialog picks after the setup).
  const oneClick = () => !!picked() && !picked().dialog;
  const name = () => gImport?.browser ?? picked()?.name ?? '';
  const keychainNote = () => el(
      'p', {className: 'step-note'},
      `macOS will ask once for ${name()}'s key, so your passwords and ` +
          'sign-ins come with you.');
  let autoStarted = false;
  // After a replace: its import didn't finish at an earlier start, or the
  // remembered browser is gone; the user chose to pick another instead.
  let choosingAnother = false;
  const replaceProblem = () => data.mode === 'replaceImport' && !gImport &&
      !choosingAnother && (data.replaceRetry || !picked()?.saved);
  const savedName = () => data.savedSourceName || 'your old browser';
  const restoreButton = () => {
    const element = button('Restore my previous Koan data', {
      outline: true,
      busy: gRestore === 'restoring' || gRestore === 'restarting',
      onClick: () => {
        gRestore = 'restoring';
        chrome.send('restorePrevious');
        gWelcome.refresh('import');
      },
    });
    element.dataset.restore = '';
    return element;
  };
  const startImport = () => {
    chrome.send('startImport', [
      Number.parseInt(gChoices.importSource, 10),
      pickedItems(),
    ]);
  };
  return {
    id: 'import',
    icon: 'hard-drive-download',
    get title() {
      if (gRestore === 'restarting') {
        return 'Koan is restarting';
      }
      if (gRestore === 'failed') {
        return 'Koan couldn\'t restore your data';
      }
      if (replaceProblem()) {
        return data.replaceRetry ?
            `The import from ${savedName()} didn't finish` :
            `${savedName()}'s data isn't there any more`;
      }
      switch (gImport?.state) {
        case 'waiting':
          return `Quit ${name()} to continue`;
        case 'checking':
        case 'importing':
          return `Bringing everything from ${name()}`;
        case 'finishing':
          return 'Finishing…';
        case 'done':
          return gImport.succeeded ? `Everything from ${name()} is here` :
                                     'The import didn\'t finish';
      }
      return 'Bring your stuff along';
    },
    get description() {
      if (gRestore === 'restarting') {
        return 'It comes back with your Koan data as it was before.';
      }
      if (gRestore === 'failed') {
        return 'Nothing changed. Try the import again, or pick a browser.';
      }
      if (replaceProblem()) {
        return 'Your previous Koan data is kept. Restore it, or ' +
            (picked()?.saved ? 'try the import again.' :
                               'pick a browser to import from.');
      }
      if (data.mode === 'replaceImport' && gImport?.state === 'done' &&
          !gImport.succeeded) {
        return `Nothing came along from ${name()}. Your previous Koan ` +
            'data is kept: restore it, or try again.';
      }
      switch (gImport?.state) {
        case 'waiting':
          return `${name()} is still open. Quit it, and the import starts ` +
              'by itself. Koan won\'t close it for you.';
        case 'checking':
        case 'importing':
          return `This takes a moment. Nothing changes in ${name()}.`;
        case 'finishing':
          return `Getting ${name()}'s sign-ins ready for when Koan restarts.`;
        case 'done':
          return gImport.succeeded ?
              'Here is what came along.' :
              `Nothing came along from ${name()}. Try again, or skip this ` +
                  'step.';
      }
      return 'Pick the browser you use now, and bring everything it has in ' +
          'one click.';
    },
    render(body, card, welcome) {
      // After a replace's restart (#655): the remembered browser's import,
      // by itself, with everything.
      if (replaceProblem() || gRestore) {
        return;
      }
      if (data.mode === 'replaceImport' && !gImport && !autoStarted &&
          picked()?.saved) {
        autoStarted = true;
        startImport();
      }
      if (gImport) {
        renderImport(body);
        return;
      }
      const list = el('div', {
        className: 'choice-list',
        role: 'radiogroup',
        'aria-label': 'Import from',
      });
      list.appendChild(choice({
        group: 'import',
        value: 'none',
        checked: gChoices.importSource === 'none',
        title: 'Start fresh',
        detail: 'Don\'t import anything.',
        mark: el('span', {className: 'tile', 'aria-hidden': true},
                 icon('sparkles')),
      }));
      // Only what the importer found: Koan's browsers (Zen, Arc, Chrome...,
      // the most recently used first), then Chromium's (on macOS Safari,
      // Firefox and a bookmarks file); with nothing found, the import dialog
      // itself.
      data.importSources.forEach((source, index) => {
        list.appendChild(choice({
          group: 'import',
          value: String(index),
          checked: gChoices.importSource === String(index),
          title: source.name,
          detail: source.profile || null,
          mark: browserTile(source),
        }));
      });
      if (!data.importSources.length) {
        list.appendChild(choice({
          group: 'import',
          value: 'dialog',
          checked: gChoices.importSource === 'dialog',
          title: 'Import from another browser…',
          detail: 'Opens the import window after setup.',
          mark: el('span', {className: 'tile', 'aria-hidden': true},
                   icon('hard-drive-download')),
        }));
      }
      list.addEventListener('change', event => {
        gChoices.importSource = event.target.value;
        gChoices.importPicked = true;
        welcome.refresh('import');
      });
      body.append(list);
      const source = picked();
      if (!oneClick() || !source.items.length) {
        return;
      }
      // Everything is ticked; the checkboxes stay here for less.
      const items = el('details', {className: 'import-items'},
                       el('summary', {}, 'Choose what to bring'));
      items.open = gChoices.importItemsOpen;
      items.addEventListener('toggle', () => {
        gChoices.importItemsOpen = items.open;
      });
      const grid = el('div', {className: 'import-item-grid'});
      for (const item of source.items) {
        const input = el('input', {
          type: 'checkbox',
          name: 'import-item',
          value: String(item.bit),
        });
        input.checked = !!(pickedItems() & item.bit);
        input.addEventListener('change', () => {
          gChoices.importItems[gChoices.importSource] = input.checked ?
              pickedItems() | item.bit :
              pickedItems() & ~item.bit;
          welcome.refresh('import');
        });
        grid.append(el(
            'label', {className: 'check-option'}, input,
            el('span', {className: 'checkbox', 'aria-hidden': true},
               icon('check')),
            el('span', {className: 'choice-title'}, item.label)));
      }
      items.append(grid);
      body.append(items);
      if (source.keychainNote) {
        body.append(keychainNote());
      }
    },
    // After a replace whose import can't run: Restore, which brings back
    // what the user had, has the keyboard.
    focus(card) {
      return replaceProblem() ? card.querySelector('.step-foot [data-restore]') :
                                null;
    },
    foot(welcome) {
      if (gRestore === 'restoring' || gRestore === 'restarting') {
        return [restoreButton()];
      }
      if (replaceProblem()) {
        return [
          restoreButton(),
          el('span', {className: 'spacer'}),
          picked()?.saved ?
              button('Try again', {
                primary: true,
                onClick: () => {
                  choosingAnother = true;
                  startImport();
                },
              }) :
              button('Choose a browser', {
                primary: true,
                onClick: () => {
                  choosingAnother = true;
                  welcome.refresh('import');
                },
              }),
        ];
      }
      const back = button(
          'Back', {iconBefore: 'arrow-left', onClick: () => welcome.back()});
      const spacer = el('span', {className: 'spacer'});
      const skip = button('Skip', {onClick: () => welcome.skipStep()});
      const next = label => button(label, {
        primary: true,
        iconAfter: 'arrow-right',
        onClick: () => welcome.next(),
      });
      switch (gImport?.state) {
        case 'checking':
        case 'waiting':
          // No import while the browser is open: back to the list.
          return [
            button('Cancel', {
              onClick: () => {
                chrome.send('cancelImport');
                gImport = null;
                welcome.refresh('import');
              },
            }),
            spacer,
            button(`Import from ${name()}`, {primary: true, busy: true}),
          ];
        case 'importing':
          return [spacer, button('Importing…', {primary: true, busy: true})];
        case 'finishing':
          return [spacer, button('Finishing…', {primary: true, busy: true})];
        case 'done':
          if (gImport.succeeded) {
            return [back, spacer, next('Next')];
          }
          return [
            data.mode === 'replaceImport' ? restoreButton() : back,
            spacer,
            skip,
            button('Try again', {
              primary: true,
              onClick: () => {
                gImport = null;
                startImport();
              },
            }),
          ];
      }
      if (!oneClick()) {
        return [back, spacer, skip, next('Next')];
      }
      return [
        back,
        spacer,
        skip,
        button(`Import from ${picked().name}`, {
          primary: true,
          iconAfter: 'arrow-right',
          disabled: !pickedItems(),
          onClick: startImport,
        }),
      ];
    },
    // Skip: nothing to import, whatever an earlier Next said.
    onSkip() {
      if (!gImport) {
        gChoices.importSource = 'none';
      }
      chrome.send('import', [false]);
    },
    // Next with nothing imported here: "Start fresh", or Chromium's import
    // dialog after the setup (a bookmarks file, or no browser found).
    commit() {
      if (gImport) {
        return;
      }
      const index = Number.parseInt(gChoices.importSource, 10);
      chrome.send('import', [
        gChoices.importSource !== 'none',
        Number.isInteger(index) ? index : -1,
      ]);
    },
  };

  // The import itself: the wait for the browser to quit, each item's
  // progress, then what came along.
  function renderImport(body) {
    if (gImport.state === 'waiting') {
      body.append(el(
          'div', {className: 'import-wait', role: 'status'},
          picked() ? browserTile(picked()) : initialTile(name()),
          el('span', {className: 'choice-text'},
             el('span', {className: 'choice-title'},
                `Waiting for ${name()} to quit…`),
             el('span', {className: 'choice-detail'},
                'Quit it from its menu, or close all its windows.')),
          spinner()));
    }
    if (gImport.state === 'done' && !gImport.succeeded) {
      return;
    }
    const progress = el('ul', {className: 'import-progress'});
    for (const item of gImport.items) {
      progress.append(el(
          'li', {'data-state': item.state},
          item.state === 'done'   ? icon('check') :
              item.state === 'active' ? spinner() :
                                        el('span', {className: 'dot', 'aria-hidden': true}),
          el('span', {}, item.label)));
    }
    body.append(progress);
    if (gImport.keychainNote && gImport.state !== 'done') {
      body.append(keychainNote());
    }
    for (const note of gImport.notes ?? []) {
      body.append(el('p', {className: 'step-note'}, note));
    }
  }
}

// After an import: Koan as the default browser, with the system's own
// confirmation (macOS asks). Left out when Koan already is, or can't be.
function defaultBrowserStep(data) {
  let setting = false;
  return {
    // (Not after a replace: Koan was the user's browser before it.)
    id: 'default-browser',
    icon: 'globe',
    title: 'Make Koan your default browser',
    description: data.isMac ?
        'Links you open in other apps open in Koan. macOS asks you to ' +
            'confirm.' :
        'Links you open in other apps open in Koan.',
    skip: () => !gImport?.succeeded || data.defaultBrowser !== 'other' ||
        data.mode === 'replaceImport',
    foot(welcome) {
      return [
        button('Back', {iconBefore: 'arrow-left', onClick: () => welcome.back()}),
        el('span', {className: 'spacer'}),
        button('Not now', {onClick: () => welcome.skipStep()}),
        button('Make Koan the default', {
          primary: true,
          onClick: async () => {
            if (setting) {
              return;
            }
            setting = true;
            data.defaultBrowser = await sendWithPromise('setDefaultBrowser');
            setting = false;
            welcome.next();
          },
        }),
      ];
    },
  };
}

// "Replace with <browser>'s data" (#655), from Settings or the one-time
// card: re-importing replaces Koan's data, it doesn't merge. The browser
// Koan remembers, or ("Choose another browser…") one picked from the list,
// then a confirmation of what is replaced, Cancel focused. Once confirmed
// and the browser has quit, Koan stages the replace and restarts; the fresh
// profile then imports the rest (the import step, "replaceImport").
let gReplace = null;  // 'checking' | 'waiting' | 'staging' | 'restarting' | 'failed'
function replaceStep(data) {
  let confirming = data.mode === 'replace';
  const picked = () =>
      data.importSources[Number.parseInt(gChoices.importSource, 10)] ?? null;
  const name = () => picked()?.name ?? '';
  // The remembered browser is gone (its folder deleted): the list instead.
  const choosing = () => !confirming || !picked();
  const replaced = [
    'Bookmarks', 'History', 'Passwords saved in Koan', 'Spaces and pinned tabs',
    'Extensions and their settings', 'Sign-ins and site data', 'Open tabs',
    'Settings and site permissions',
  ];
  return {
    id: 'replace',
    icon: 'hard-drive-download',
    get title() {
      switch (gReplace) {
        case 'waiting':
          return `Quit ${name()} to continue`;
        case 'checking':
        case 'staging':
          return `Getting ${name()}'s data ready`;
        case 'restarting':
          return 'Koan is restarting';
        case 'failed':
          return 'Nothing was replaced';
      }
      return choosing() ? 'Replace Koan\'s data' :
                          `Replace with ${name()}'s data?`;
    },
    get description() {
      switch (gReplace) {
        case 'waiting':
          return `${name()} is still open. Quit it, and Koan goes on by ` +
              'itself. Koan won\'t close it for you.';
        case 'checking':
        case 'staging':
          return 'This takes a moment.';
        case 'restarting':
          return `When it is back, it brings the rest from ${name()}.`;
        case 'failed':
          return `Koan couldn't get ${name()}'s data ready. Your data in ` +
              'Koan is as it was.';
      }
      return choosing() ?
          'Pick the browser whose data replaces what is in Koan now.' :
          `Everything you did in Koan since switching is replaced by what ` +
              `${name()} has now. This can't be undone.`;
    },
    render(body, card, welcome) {
      if (gReplace) {
        if (gReplace === 'waiting') {
          body.append(el(
              'div', {className: 'import-wait', role: 'status'},
              picked() ? browserTile(picked()) : initialTile(name()),
              el('span', {className: 'choice-text'},
                 el('span', {className: 'choice-title'},
                    `Waiting for ${name()} to quit…`),
                 el('span', {className: 'choice-detail'},
                    'Quit it from its menu, or close all its windows.')),
              spinner()));
        }
        return;
      }
      if (choosing()) {
        const list = el('div', {
          className: 'choice-list',
          role: 'radiogroup',
          'aria-label': 'Replace with',
        });
        data.importSources.forEach((source, index) => {
          if (source.dialog) {
            return;
          }
          list.appendChild(choice({
            group: 'import',
            value: String(index),
            checked: gChoices.importSource === String(index),
            title: source.name,
            detail: source.profile || null,
            mark: browserTile(source),
          }));
        });
        list.addEventListener('change', event => {
          gChoices.importSource = event.target.value;
          gChoices.importPicked = true;
          welcome.refresh('replace');
        });
        body.append(list);
        return;
      }
      const list = el('ul', {className: 'import-progress replace-list'});
      for (const label of replaced) {
        list.append(el('li', {}, icon('x'), el('span', {}, label)));
      }
      body.append(
          el('p', {className: 'step-note'}, 'What is replaced:'), list,
          el('p', {className: 'step-note'},
             'Koan\'s own look and layout stay. Koan restarts to finish.'));
    },
    foot(welcome) {
      const cancel = button('Cancel', {
        outline: true,
        onClick: () => {
          if (gReplace === 'waiting' || gReplace === 'checking') {
            chrome.send('cancelReplace');
            gReplace = null;
            welcome.refresh('replace');
            return;
          }
          welcome.skip();
        },
      });
      cancel.dataset.cancel = '';
      const spacer = el('span', {className: 'spacer'});
      switch (gReplace) {
        case 'checking':
        case 'waiting':
        case 'staging':
          return [
            ...(gReplace === 'staging' ? [] : [cancel]),
            spacer,
            button('Replace and restart', {primary: true, busy: true}),
          ];
        case 'restarting':
          return [spacer, button('Restarting…', {primary: true, busy: true})];
        case 'failed':
          return [cancel, spacer, button('Try again', {
                    primary: true,
                    onClick: () => {
                      gReplace = null;
                      welcome.refresh('replace');
                    },
                  })];
      }
      if (choosing()) {
        return [cancel, spacer, button(
            picked() ? `Replace with ${picked().name}'s data` : 'Replace',
            {
              primary: true,
              disabled: !picked(),
              onClick: () => {
                confirming = true;
                welcome.refresh('replace');
              },
            })];
      }
      return [
        cancel, spacer, button('Replace and restart', {
          primary: true,
          destructive: true,
          onClick: () => chrome.send(
              'replaceWith', [Number.parseInt(gChoices.importSource, 10)]),
        }),
      ];
    },
    // The confirmation's default is Cancel.
    focus(card) {
      return !gReplace && !choosing() ?
          card.querySelector('.step-foot [data-cancel]') :
          null;
    },
  };
}

// Zen's colours step (ZenWelcome.mjs, the "colors" page), in the Zen look
// only: the shadcn look has no Space themes (no `data.themePicker`), and
// leaves it out. The Space theme picker opens over a box on the card that
// the page sizes from the panel, as Zen's ("overlap": the panel's top-left
// at the box's), and stays while the step shows; what it picks is the first
// Space's theme, saved as the picker closes on leaving the step, with Zen's
// fade.
function colorsStep(data) {
  let removeListeners = null;
  return {
    id: 'colors',
    icon: 'palette',
    title: 'Your space, your colors.',
    description: 'Personalize your browser by giving each space its own ' +
        'unique color identity.',
    // Zen's page has Next only: the picker's theme is the choice.
    noSkip: true,
    render(body, card) {
      // Zen: the panel's size less its shadow (Koan's size has none).
      const anchor = el('div', {id: 'welcome-colors-anchor'});
      anchor.style.width = `${data.themePicker.width}px`;
      anchor.style.height = `${data.themePicker.height}px`;
      body.appendChild(anchor);
      const place = () => {
        if (!anchor.isConnected) {
          return;
        }
        const r = anchor.getBoundingClientRect();
        chrome.send('showThemePicker', [r.x, r.y, r.width, r.height]);
      };
      // Where the box comes to rest after the card's entry animation (from
      // the next frame, once the card is laid out); again when the page lays
      // out anew (a resize, a scroll of a short window).
      requestAnimationFrame(
          () => Promise
                    .all(card.getAnimations().map(
                        animation => animation.finished))
                    .then(place, () => {}));
      addEventListener('resize', place);
      addEventListener('scroll', place, true);
      removeListeners = () => {
        removeEventListener('resize', place);
        removeEventListener('scroll', place, true);
      };
    },
    leave() {
      removeListeners?.();
      removeListeners = null;
      chrome.send('closeThemePicker');
    },
  };
}

function searchStep(data) {
  return {
    id: 'search',
    icon: 'search',
    title: 'Choose your search engine',
    description: data.choiceScreen ?
        'Pick the engine that answers what you type in the address bar. ' +
            'You can change it later in Settings.' :
        'It answers what you type in the address bar. You can change it ' +
            'later in Settings.',
    // Skipped when a policy sets the engine (no engines then), or when the
    // import brought the browser's own (its settings, #647).
    skip: () => !data.engines.length || !!gImport?.searchImported,
    render(body) {
      const list = el('div', {
        className: 'choice-list',
        role: 'radiogroup',
        'aria-label': 'Search engine',
      });
      for (const engine of data.engines) {
        list.appendChild(choice({
          group: 'engine',
          value: String(engine.id),
          checked: String(engine.id) === String(gChoices.engine),
          title: engine.name,
          mark: engineTile(engine),
        }));
      }
      list.addEventListener('change', event => {
        gChoices.engine = Number(event.target.value);
      });
      body.appendChild(list);
    },
    // Set on Next. In a choice screen region (the EEA) the list is
    // Chromium's, in its order, with nothing preselected, and Next records
    // the choice (Chromium's own dialog then never shows); elsewhere Brave
    // is preselected.
    commit() {
      if (gChoices.engine !== null) {
        chrome.send('setSearchEngine', [gChoices.engine]);
      }
    },
  };
}

function getSteps(data) {
  if (data.mode === 'replace' || data.mode === 'replaceChoose') {
    return [replaceStep(data)];
  }
  if (data.mode === 'replaceImport') {
    return [
      importStep(data),
      {
        id: 'done',
        icon: 'circle-check-big',
        title: 'Koan is like new',
        get description() {
          return gImport?.succeeded ?
              `Everything is from ${gImport.browser} now.` :
              'Enjoy browsing.';
        },
      },
    ];
  }
  return [
    {
      id: 'welcome',
      icon: 'sparkles',
      title: 'The only browser you need',
      description: 'Set Koan up in a minute. Every step is optional, and ' +
          'you can change all of it later in Settings.',
    },
    shortcutsStep(data),
    importStep(data),
    defaultBrowserStep(data),
    ...(data.themePicker ? [colorsStep(data)] : []),
    searchStep(data),
    {
      id: 'done',
      icon: 'circle-check-big',
      title: 'You\'re all set',
      // #661: Koan restarts once as the setup closes, to finish the import.
      get description() {
        return gImport?.restart ?
            `Koan restarts once to finish bringing your sign-ins from ${
                gImport.browser}.` :
            'Enjoy browsing.';
      },
    },
  ];
}

// ---- The flow.

class Welcome {
  #steps;
  #index = 0;
  constructor(steps) {
    this.#steps = steps;
    const list = document.getElementById('welcome-steps');
    for (const step of steps) {
      list.appendChild(el('li', {'data-step': step.id, 'aria-label': step.title}));
    }
    this.#render();
  }

  get #step() {
    return this.#steps[this.#index];
  }

  next() {
    this.#step.commit?.();
    this.#go(1);
  }

  back() {
    this.#go(-1);
  }

  // Leaves the setup: what Next already applied stays. On the last step it
  // is the same as Start browsing (a chosen import opens).
  skip() {
    endSetup(this.#index === this.#steps.length - 1 ? 'finish' : 'skip');
  }

  finish() {
    endSetup('finish');
  }

  // A step's own Skip: nothing of it applies.
  skipStep() {
    this.#step.onSkip?.();
    this.#go(1);
  }

  #go(direction) {
    let index = this.#index + direction;
    while (this.#steps[index]?.skip?.()) {
      index += direction;
    }
    if (index < 0 || index >= this.#steps.length) {
      return;
    }
    this.#step.leave?.();
    this.#index = index;
    this.#render();
  }

  // Data that came after the page did (the browsers found, the engines
  // loaded, the import's progress): the step dots, and the step if it is the
  // one showing (in place, without the entry animation).
  refresh(stepId) {
    if (this.#step.id === stepId) {
      this.#render(/*animate=*/ false);
      return;
    }
    for (const [i, item] of
         [...document.querySelectorAll('#welcome-steps li')].entries()) {
      item.hidden = !!this.#steps[i].skip?.();
    }
  }

  #render(animate = true) {
    const step = this.#step;
    const last = this.#index === this.#steps.length - 1;
    for (const [i, item] of
         [...document.querySelectorAll('#welcome-steps li')].entries()) {
      item.toggleAttribute('current', i === this.#index);
      item.toggleAttribute('done', i < this.#index);
      item.hidden = !!this.#steps[i].skip?.();
    }
    document.getElementById('welcome-skip').hidden = last;

    const card = document.getElementById('welcome-card');
    card.setAttribute('step', step.id);
    if (animate) {
      card.removeAttribute('entering');
      // (Restarts the entry animation.)
      void card.offsetWidth;
      card.setAttribute('entering', '');
    }

    const head = el('div', {className: 'step-head'},
                    el('div', {className: 'step-badge'}, icon(step.icon)),
                    el('h1', {id: 'welcome-title'}, step.title),
                    el('p', {}, step.description));
    const body = el('div', {className: 'step-body'});
    step.render?.(body, card, this);
    const foot = el('div', {className: 'step-foot'});
    if (step.foot) {
      foot.append(...step.foot(this));
    } else if (step.id === 'welcome') {
      foot.append(
          button('Get started', {
            primary: true,
            iconAfter: 'arrow-right',
            onClick: () => this.next(),
          }),
          button('Skip setup', {onClick: () => this.skip()}));
    } else if (last) {
      foot.append(button('Start browsing', {
        primary: true,
        iconAfter: 'arrow-right',
        onClick: () => this.finish(),
      }));
    } else {
      foot.append(
          button('Back', {iconBefore: 'arrow-left', onClick: () => this.back()}),
          el('span', {className: 'spacer'}),
          ...(step.noSkip ?
                  [] :
                  [button('Skip', {onClick: () => this.skipStep()})]),
          button('Next', {
            primary: true,
            iconAfter: 'arrow-right',
            onClick: () => this.next(),
          }));
    }
    card.replaceChildren(head, ...(body.childElementCount ? [body] : []), foot);
    card.setAttribute('aria-labelledby', 'welcome-title');
    // The keyboard starts on the step's own choice (step.focus), its choice,
    // else its main button.
    (step.focus?.(card) ?? card.querySelector('input:checked') ??
     card.querySelector('.step-foot .button.primary'))
        ?.focus({preventScroll: true});
  }
}

// ---- The window around the page.

// Empty space (not the card, not a control) drags the window, as a title bar.
let gWindowDragging = false;
document.addEventListener('mousedown', event => {
  if (event.button !== 0 ||
      event.target.closest('#welcome-card, button, input, label, a')) {
    return;
  }
  gWindowDragging = true;
  chrome.send('startWindowDrag');
});
// The drag ends with the button: the first move without it (on macOS the
// window server took the release, so the page never saw a mouseup).
document.addEventListener('mousemove', event => {
  if (gWindowDragging && !(event.buttons & 1)) {
    gWindowDragging = false;
    chrome.send('endWindowDrag');
  }
});
document.addEventListener('mouseup', () => {
  gWindowDragging = false;
});

// Browser chrome, not a page: no Back / Reload / Inspect menu.
document.addEventListener('contextmenu', event => event.preventDefault());

// Ends the setup, once (a double click or a held Enter doesn't send twice).
let gEnded = false;
function endSetup(message) {
  if (gEnded) {
    return;
  }
  gEnded = true;
  chrome.send(message);
}

// Skip setup and Esc work from the first frame, before the page's data.
let gWelcome = null;
function skipSetup() {
  if (gWelcome) {
    gWelcome.skip();
  } else {
    endSetup('skip');
  }
}
document.getElementById('welcome-skip').addEventListener('click', skipSetup);
// The page's Tab stops in order: a radio group is one stop (its checked
// radio, else its first).
function tabStops() {
  const groups = new Set();
  return [...document.querySelectorAll(
              'button:not([disabled]), input:not([disabled]), a[href], ' +
              '[tabindex]:not([tabindex="-1"])')]
      .filter(element => element.getClientRects().length)
      .filter(element => {
        if (element.type !== 'radio') {
          return true;
        }
        if (groups.has(element.name)) {
          return false;
        }
        const checked = document.querySelector(
            `input[type=radio][name="${CSS.escape(element.name)}"]:checked`);
        if (checked && checked !== element) {
          return false;
        }
        groups.add(element.name);
        return true;
      });
}

document.addEventListener('keydown', event => {
  if (event.key === 'Escape') {
    event.preventDefault();
    skipSetup();
    return;
  }
  // The page covers the window, as a modal dialog: Tab wraps within it.
  // Past its last control the window would move the keyboard on to the
  // browser's own views under the page (the URL bar, which then opens over
  // the page and takes its clicks).
  if (event.key === 'Tab' && !event.altKey && !event.ctrlKey &&
      !event.metaKey) {
    const stops = tabStops();
    if (!stops.length) {
      event.preventDefault();
      return;
    }
    const at = stops.indexOf(document.activeElement);
    const wrap = event.shiftKey ? at <= 0
                                : at === -1 || at === stops.length - 1;
    if (wrap) {
      event.preventDefault();
      stops.at(event.shiftKey ? -1 : 0).focus();
    }
  }
});
document.getElementById('welcome').hidden = false;

async function start() {
  const data = await sendWithPromise('getWelcomeData');
  if (!data) {
    // Not the first-run screen (the page typed into a tab): nothing to do.
    document.body.replaceChildren();
    return;
  }
  document.documentElement.toggleAttribute('data-mac', data.isMac);
  for (const row of data.shortcutRows) {
    gChoices.shortcuts[row.id] = row.chosen;
  }
  gChoices.engine = data.defaultEngine;
  preselectImportSource(data);
  if (data.mode === 'replace' || data.mode === 'replaceChoose') {
    // Leaving changes nothing: Cancel.
    document.querySelector('#welcome-skip span:last-child').textContent =
        'Cancel';
  }
  gWelcome = new Welcome(getSteps(data));
  addWebUiListener('restore-changed', state => {
    gRestore = state;
    gWelcome.refresh('import');
  });
  addWebUiListener('replace-changed', state => {
    gReplace = state;
    gWelcome.refresh('replace');
  });
  // The page is answered within a few seconds with what is ready; the rest
  // comes when it is (koan_welcome_handler.h).
  addWebUiListener('import-sources-changed', sources => {
    data.importSources = sources;
    preselectImportSource(data);
    gWelcome.refresh('import');
  });
  addWebUiListener('import-changed', state => {
    const wasDone = gImport?.state === 'done';
    gImport = state;
    if (state.state === 'done' && state.succeeded && !wasDone) {
      // Whether to offer making Koan the default browser next.
      sendWithPromise('getDefaultBrowser').then(result => {
        data.defaultBrowser = result;
        gWelcome.refresh('default-browser');
      });
    }
    gWelcome.refresh('import');
  });
  addWebUiListener('engines-changed', engines => {
    // (The search step was skipped until now: nothing was picked on it.)
    Object.assign(data, engines);
    gChoices.engine = data.defaultEngine;
    gWelcome.refresh('search');
  });
}

start();
