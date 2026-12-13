# URL bar and commands

Users navigate pages, switch open tabs, and invoke browser actions directly from the URL bar inside the sidebar or in its centered floating overlay.

## Sub-features

- `urlbar-float-shortcut` opens the floating URL bar centered over the window via `Ctrl+L` or `Ctrl+T`.
- `urlbar-command-filter` lists matching Koan commands when typing `>` or command keywords.
- `urlbar-command-run` executes harmless single-step commands such as opening settings or moving the sidebar.
- `urlbar-escape` closes the floating URL bar without altering the active tab URL or opening a blank tab.

## How to get to it (user POV)

- Click the URL pill below the sidebar header navigation buttons.
- Press `Ctrl+L` to edit the current address, or `Ctrl+T` to open a new-tab command bar.
- Type `>` to browse all built-in browser commands, or type keywords such as `settings`, `split`, or `sidebar position`.
- Press `Escape` to cancel typing and return focus to the active page.

## Driving it with control-koan

Preconditions:

- Koan is healthy via `control-koan.mjs doctor` with an active tab open.

- **Float URL bar.** Run `control-koan.mjs key --target page --key l --modifiers ctrl`. Check `eval "(() => { const b = document.querySelector('webui-browser-app').shadowRoot.getElementById('addressBox'); return {open: b.matches(':popover-open'), attr: b.getAttribute('popover')}; })()"` and capture `<evidenceDir>/urlbar-float.png`. `#addressBox` opens as a centered top-layer popover with focus inside the searchbox input.
- **List commands.** Run `control-koan.mjs type --text ">"` and capture `<evidenceDir>/urlbar-commands.aria.txt`. A `listbox` named `Commands` becomes visible with `option` entries.
- **Filter for a command.** Press `Backspace` or clear input, then run `control-koan.mjs type --text ">sidebar"`. The `Commands` listbox narrows to sidebar-related commands including `Toggle sidebar`.
- **Dismiss with Escape.** Run `control-koan.mjs key --key Escape` twice when a `Commands` list is visible (first `Escape` clears the typed query and hides `dropdown-is-visible`; second `Escape` closes `#addressBox` `:popover-open` and restores the active tab host text in the pill).

## Gotchas

- Pressing `Ctrl+T` opens the URL bar in new-tab mode and creates no tab unless the user submits an entry.
- Destructive commands (closing tabs, quitting) are marked non-harmless; in commands mode (`>`), `Enter` runs a non-harmless first row at 2 or more typed characters (`query.length >= 2`), whereas outside `>` mode `Enter` only picks a harmless exact-label match learned by usage.
- CDP browser shortcuts (`Ctrl+L`, `Ctrl+T`) require `--target page` so unhandled `rawKeyDown` events reach Chromium's browser accelerator handler; keep `type` and `Escape` on default `--target shell`.
