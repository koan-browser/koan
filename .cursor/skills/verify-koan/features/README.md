# Koan verification map

This directory is the maintained source for verifying user-facing behavior in Koan. Read this index before driving the browser, then follow the matching feature recipe.

## Baseline preconditions

- Launch Koan with a disposable profile directory using `launch` in [control-koan.mjs](../scripts/control-koan.mjs).
- Run headless with a self-contained HTML `data:` URL so verification never depends on external network access.
- Run `doctor` before every recipe and require `"ok": true` and `"hasSidebar": true`.
- When testing unbuilt `shell/src/` edits on an installed release Flatpak, pass `--shell-source "$PWD/shell/out"` and confirm `"shellSourceRefused": false`.
- Never drive an instance not launched by this verification run.

## Driving conventions

- Start each recipe from an expanded sidebar on the default state unless the recipe states otherwise.
- Target controls by `--label`, `--id`, or `--selector` through [control-koan.mjs](../scripts/control-koan.mjs), keeping pixel coordinates only for edge-hover peek zones.
- Treat every command and quoted accessible label as literal.
- Verify C++ core or patch behavior only against a binary built from the code under test, never through WebUI event simulation.
- Keep proof files inside `evidenceDir` intact during and after cleanup.

## Proof and skip reporting

- Capture both the action and the observable resulting state, not only a final screen.
- Visual proof includes an accessibility tree file from `aria --out` and PNG screenshots inspected with `read_file`.
- State mutation proof checks a second user-facing read, such as reopening a panel or checking updated widget state.
- Record the feature ID and entry point alongside each captured artifact.
- Report an unreachable path or unmet precondition as a failure with the exact command and error output, rather than weakening the recipe.
- Never claim an entry point is verified by testing a different stand-in path.

## Feature entry contract

Each feature file starts with an H1 title and one paragraph describing user-visible behavior. Each file uses four H2 sections in this order.

1. `Sub-features` lists short IDs with one sentence per behavior.
2. `How to get to it (user POV)` lists user entry points.
3. `Driving it with control-koan` starts with `Preconditions:` and pairs each action with an exact command and observable result.
4. `Gotchas` lists known traps or core-build dependencies.

## Features

- [Sidebar position and resizing](./sidebar-and-resize.md) covers sidebar width dragging, clamping, double-click reset, keyboard resize, and left or right placement.
- [Compact mode](./compact-mode.md) covers hiding the sidebar, pointer edge peek, dismiss on leave, and keyboard shortcut entry.
- [URL bar and commands](./url-bar-and-commands.md) covers floating URL entry, command search, running harmless commands, and Escape dismissal.
- [Tabs and pinned tabs](./tabs-and-pins.md) covers opening tabs, switching tabs, pinning, unloading pinned tabs, and closing tabs.
- [Split view](./split-view.md) covers side-by-side and stacked split layouts, divider drag and keyboard resize, double-click reset, and unsplitting.
- [Bookmarks](./bookmarks.md) covers bookmarking a page with the star editor, toggling the sidebar bookmarks panel, searching, and returning to tabs.
