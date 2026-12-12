# Pins and tiles are one list per profile; every window has an unloaded tab for each

> Date: 2026-12-06 · Status: agent decision, owner to review · Decided by: agent, on the owner's answers
> ([owner answers](2026-12-06-owner-answers-shell-base.md): tiles too, pins per profile, menu Close closes, unloaded
> greyed)

The profile owns an ordered list of pinned entries: `{id, url, title, tile}`, tiles first. Every normal window of
the profile shows each entry as a real Chrome pinned tab, in list order; a window that doesn't have one yet gets it
**unloaded** (a restored tab that loads when selected). Only the list is shared: each window's tab has its own page,
history and loaded state. A tile is an entry with `tile` set, shown in a grid above the pinned rows.

## Why this model

The old build's [window sync](../features/window-sync.md) shared *live tabs* across windows: one window held the
page, the others placeholders, and pages moved between windows on select. That needed a model of which window owns
each page, placeholders, deferred page moves, a closed set so a stale window couldn't undo a close, and hooks on
window close. Most of its bugs came from those states.

Here the only shared thing is a small list, and each window converges to it:

- **States:** an entry is in the list or not. A window's tab for it is loaded or unloaded (Chrome's own states, the
  same as any restored or discarded tab). Nothing records which window "has" a pin.
- **One direction:** only a user's action in a window writes the list (pin, unpin, Close, reorder among pinned,
  tile on or off). Every window is then reconciled to the list in a posted task: missing entries get an unloaded
  tab, stale ones go, duplicates go, order is fixed. Reconciling is idempotent and never writes the list (except to
  adopt a pinned tab that has no entry at all, e.g. pinned by an extension or from an old profile).
- **Real tabs, not virtual rows:** the shell, Ctrl+1-9, extensions, session restore and the tab menu all see real
  tabs; no row type the core doesn't know. An unloaded tab costs a WebContents with no renderer.
- **Matching a tab to its entry** is by an id saved on the tab's navigation entries (the session extended info
  handler pinned tabs already used for the pinned URL), so session restore, crash restore and reopen-closed-tab
  carry it with no extra hook. The pinned URL itself now lives in the list.

Ruled out: (1) mirroring live tabs (above). (2) Virtual rows for entries a window hasn't opened, real tabs made on
select: a second row kind in the shell, invisible to extensions and Ctrl+1-9, and a tab that comes and goes. (3)
Keeping Chrome's per-window pins and copying changes between windows as events: events race, and a missed one
leaves windows apart for good.

## What happens when

- **New window**: an unloaded tab per entry, in order, then its own new tab.
- **Closing a window**: its tabs close with it; the list is unchanged (closes during `closing_all()` or shutdown are
  never read as the user closing a pin).
- **Pinning in window A while B is open**: the entry is added where it sits in A; B gets an unloaded tab in the
  same place, with the entry's title (and the favicon from history).
- **Navigating a pinned tab in A**: only A's page changes. B is untouched; the pinned URL is the list's.
- **Ctrl+W / close button / middle click**: per window, as before (home, unload, previous tab).
- **The tab menu's Close**: removes the entry, so the pin goes from every window. In other windows a copy that only
  shows its pinned page closes quietly (nothing is lost); one that is selected or away from its pinned page
  (someone may be using it) is unpinned into a normal tab, never closed. Ctrl+Shift+T
  brings it back as a pin everywhere. (Closing "only this window's copy" can't exist in this model: the window
  would get it straight back, unloaded, which is what Ctrl+W already does.)
- **Unpin in A**: the same as Close, except A's tab stays as a normal tab.
- **Moving a pinned tab to another window** (drag out, Move tab to new window, `tabs.move`): the moved tab keeps
  its entry; the target drops its unloaded copy, A gets a new unloaded one.
- **Restart**: session restore brings back each window's pinned tabs (pages, histories) with their ids; after
  restore every window is reconciled to the list.
- **Crash**: the same. The list is written to disk at once when an entry is added or removed (`CommitPendingWrite`);
  a reorder or a tile change waits for the profile's next scheduled write, so a crash can lose that change only
  (#843). The session file can lag a few seconds, so a pin made just before the crash comes back as an unloaded tab,
  and a pin removed just before is removed again (closed unless it is the selected tab, which becomes a normal tab;
  if it was the last pin, so that the list is empty, its tabs stay as normal tabs, since an empty list is also what a
  lost list looks like). A pin made just before the crash may also leave its page as a
  normal tab next to the pinned one, when the session hadn't saved the pin yet.
- **Duplicating a pinned tab**: the copy carries the same id, so it is a duplicate; a loaded duplicate is unpinned
  into a normal tab (Zen does the same), an unloaded one closes.
- **Incognito** (and Guest): its own list, in memory only, shared by that session's incognito windows and gone with
  them. The regular profile's pins never show there, and incognito pins never reach disk.
- **Several profiles**: one list each; a window follows only its own profile's.
- **Popups, app and devtools windows**: not part of it (normal windows only).

Known edge, accepted then fixed (2026-12-06): reopening a closed *window* (Ctrl+Shift+T) whose pins were removed
after it closed brought those pins back, because a pinned tab arriving outside session restore was read as the user
pinning it. A reopened window's pinned tabs are now reconciled to the list instead
([pinned-tabs](../features/pinned-tabs.md), "Reopened windows").

## Tiles

- A tile is an entry with `tile` set; tiles come first in the list and in each window's pinned tabs, so Ctrl+1 is
  the first tile, as in Zen. At most 12 (Zen's `zen.tabs.essentials.max`).
- Named **Essentials** in the UI (Zen's name, which Koan started from; Arc calls them Favorites).
- Become a tile: drag a tab onto the tile area (with none, a drop area appears at the top while dragging), the tab
  menu's "Add to Essentials", or the URL bar command. Zen has no default key for it, so neither does Koan.
- Stop being a tile: drag it below the grid (it becomes a pinned row or, further down, a normal tab), "Remove from
  Essentials" (it becomes the first pinned row), or Unpin / Close (gone).
- Grid: Zen's column rule, `repeat(auto-fit, minmax(max(23.7%, 48px), 1fr))`: four across from a ~230 px sidebar,
  fewer when narrower, and a lone tile or two fill the width. Tile 46 px high, gap 4.
- A tile's close button, Ctrl+W and middle click behave as a pinned row's (home, unload).

## Supersedes

"Pins per window" and "rows only, no Essentials" in the [pinned tabs model](2026-12-06-pinned-tabs-model.md).
Feature note: [pinned-tabs](../features/pinned-tabs.md).
