# URL bar and commands

Users navigate pages, switch open tabs, and invoke browser actions directly from the URL bar inside the sidebar or in its centered floating overlay.

## Sub-features

- `urlbar-float-shortcut` opens the floating URL bar popover (centered over the page area when the sidebar is expanded above 900 px wide, or over the window in compact mode and at `<= 900 px`) via `Ctrl+L`/`Cmd+L` or `Ctrl+T`/`Cmd+T`.
- `urlbar-command-filter` lists matching Koan commands when typing `>` or command keywords.
- `urlbar-command-run` executes harmless single-step commands such as opening settings or moving the sidebar.
- `urlbar-escape` closes the floating URL bar without altering the active tab URL or opening a blank tab.

## How to get to it (user POV)

- Click the URL pill below the sidebar header navigation buttons.
- Press `Ctrl+L` (`Cmd+L` on macOS; also `Alt+D`, `Ctrl+K`, or `Ctrl+E`) to edit the current address, or `Ctrl+T` (`Cmd+T` on macOS) / `+ New Tab` to open a new-tab command bar.
- Type `>` (or press `Tab` on an empty bar) to browse all built-in browser commands, or type keywords such as `settings`, `split`, or `sidebar position`.
- Press `Escape` (or `Ctrl+W`/`Cmd+W` in new-tab mode) to cancel and return focus to the active page.

## Driving it with control-koan

Preconditions:

- Koan is healthy via `control-koan.mjs doctor` with an active tab open.

- **Float URL bar.** Run `control-koan.mjs key --target page --key l --modifiers ctrl` (use `--modifiers cmd` on macOS). Check `control-koan.mjs eval "(() => { const b = document.querySelector('webui-browser-app').shadowRoot.getElementById('addressBox'); return {open: b.matches(':popover-open'), attr: b.getAttribute('popover')}; })()"` and run `control-koan.mjs screenshot --out <evidenceDir>/urlbar-float.png`. `#addressBox` opens as a top-layer popover (`popover="manual"`) centered over the page area (or full window in compact mode / `<= 900 px`) with focus inside the searchbox input.
- **List commands.** Run `control-koan.mjs type --text ">"` and `control-koan.mjs aria --out <evidenceDir>/urlbar-commands.aria.txt`. A `listbox` named `Commands` becomes visible with `option` entries.
- **Filter for a command.** Run `control-koan.mjs key --key Backspace`, then `control-koan.mjs type --text ">sidebar"` and `control-koan.mjs aria --out <evidenceDir>/urlbar-commands-sidebar.aria.txt`. The `Commands` listbox narrows to sidebar-related commands including `Move sidebar to other side` and `Toggle sidebar`.
- **Dismiss with Escape.** In `>` commands mode, run `control-koan.mjs key --key Escape` twice (first `Escape` clears the typed query and hides `dropdown-is-visible`; second `Escape` closes `#addressBox` `:popover-open` and restores the active tab display text in the pill — host with `www.` stripped and port kept for `http:`/`https:`, raw URL minus trailing slashes for `data:`/`chrome://`, or empty on `chrome://newtab`).
- **Open new-tab mode and run a harmless command.** Run `control-koan.mjs key --target page --key t --modifiers ctrl` (confirm `newTabMode` is `true` and tab count is unchanged), run `control-koan.mjs type --text ">sidebar position"`, then `control-koan.mjs key --key Enter` and `control-koan.mjs screenshot --out <evidenceDir>/urlbar-command-run.png`. `sidebar-right` toggles, `#addressBox` closes, and no blank tab is created; repeat `>sidebar position` + `Enter` to restore left placement.

## Gotchas

- Pressing `Ctrl+T` (`Cmd+T` on macOS) opens the URL bar in new-tab mode and creates no tab unless the user submits an entry.
- Commands without `harmless: true` (such as closing tabs or quitting) only auto-select on `Enter` in `>` commands mode once at least 2 trimmed characters follow `>` (`query.length >= 2`); outside `>` mode `Enter` only picks a learned, harmless, multi-word (`label.includes(' ')`) exact-label match (and mixed mode with learned commands can render two `Commands` listboxes: `#learnedCommands` above and `#commands` below matches).
- CDP browser shortcuts (`Ctrl+L`/`Cmd+L`, `Ctrl+T`/`Cmd+T`) require `--target page` so unhandled `rawKeyDown` events reach Chromium's browser accelerator handler (`--modifiers ctrl` on Linux, `--modifiers cmd` on macOS); keep `type` and `Escape` on default `--target shell`.
