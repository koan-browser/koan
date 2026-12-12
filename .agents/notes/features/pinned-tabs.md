# Pinned tabs and tiles (Essentials)

> Status: built in the new shell (rethink/v1), Linux only so far · Platforms: macOS, Linux · Updated: 2026-12-06
> Code: `src/browser/koan_pinned_tabs.{h,cc}` (profile list, window reconcile, close), `src/browser/koan_menus.cc`
> (Add to / Remove from Essentials), `src/browser/koan_shell_events.cc` (`koan-pinned-tabs`, `koanClosePinnedTab`,
> `koanResetPinnedTab`, `koanPlacePinnedTab`, `reset-pinned-tab`, `toggle-essential`), `shell/src/tab_strip/`
> (`tab_strip.*`, `tab.*`, `tab_drag_delegate.ts`, `tab_tree.ts`), `shell/src/content_region.ts` (webviews, [session-restore](session-restore.md));
> patches `chrome/browser/chrome_browser_main.cc`, `chrome/browser/profiles/pref_service_builder_utils.cc`,
> `chrome/browser/ui/browser_commands.cc`, `.../tab_strip_model_impl/tab_context_menu_adapter_impl.cc`,
> `components/performance_manager/performance_manager_tab_helper.cc` (+ `BUILD.gn` deps)
> Related: [model](../decisions/2026-12-06-pinned-tabs-model.md), [per profile, tiles](../decisions/2026-12-06-pinned-set-per-profile.md)
> (agent decision, owner to review), [owner answers](../decisions/2026-12-06-owner-answers-shell-base.md),
> [no Spaces](../decisions/2026-12-05-no-spaces.md), [sidebar-tabs](sidebar-tabs.md), [session-restore](session-restore.md),
> old build: [pinned-essentials](pinned-essentials.md), [window-sync](window-sync.md)

A pinned tab is a page someone lives in (mail, calendar, chat, a doc): it is always there, in the same place, and
however far they browse from it or however often they "close" it, it comes back to the same page. Koan has them
because with no Spaces ([decision](../decisions/2026-12-05-no-spaces.md)) the sidebar is tab groups, vertical tabs
and pinned tabs, and the pinned tab is what makes Arc and Zen feel like home rather than a pile of tabs. A few
favourites can be **tiles** (Essentials) above the pinned rows: the same thing, shown as an icon.

## What a pinned tab is

- **One list per profile**: ordered entries `{id, pinned URL, title, tile}`, tiles first. Every normal window of
  the profile shows each entry as a Chrome pinned tab, in that order; a window that hasn't opened one shows it
  unloaded (greyed out) until selected. Only the list is shared: each window's tab has its own page and history.
- **The pinned URL**: the page the tab was on when it was pinned. Browsing in one window changes nothing elsewhere.
- **Close sends it home instead of losing it**: Ctrl+W (Cmd+W), its close button or a middle click send the tab back
  to its pinned URL (loading it in the background when it was away), unload it, and select the tab used before it
  (Zen's "reset, unload, switch"). With no other tab to go to, it goes back to its page and stays. Per window.
- **The tab menu's Close closes it for real**: the pin goes from every window (owner, 2026-12-06).
- **Away from home** (another page than the pinned URL, ignoring the `#fragment`): a slash before the title (a dot
  under a tile's icon); hovering the favicon turns it into a back arrow that goes home. The URL bar's "Back to pinned
  page" command does the same for the selected tab.
- **Unloaded** (closed, restored and not yet shown, or not yet opened in this window): its icon turns grey and fades,
  its title fades.

## Flow

- **Pin / unpin**: drag a tab across the line under the pinned rows (with none pinned, a "Drop here to pin" place
  appears while dragging); the tab menu's Pin / Unpin; Ctrl+Shift+D; "Pin or unpin tab" in the URL bar's commands.
  Pinning takes the current page as the pinned URL. Unpinning anywhere removes the pin from every window; the tab
  where it was done stays as a normal tab.
- **Tiles**: drag a pinned row up across the gap under the tiles (with none, a "Drop here for Essentials" place
  appears at the top while dragging); the tab menu's "Add to Essentials" / "Remove from Essentials"; the URL bar's
  "Add to or remove from Essentials". No key (Zen has none). Out of the tiles: drag a tile below them (it becomes a
  pinned row where dropped, or further down a normal tab), or "Remove from Essentials" (first pinned row). At most
  12 (Zen's `zen.tabs.essentials.max`); the drag and the menu refuse a 13th.
- **Grid**: Zen's column rule: a column is at least 23.7% of the strip and 48 px, gap 4, so four fit from ~230 px;
  fewer tiles than that fill the width. Tile 46 px high, radius 12, the favicon alone, title in the tooltip; the
  selected tile is the same card as a selected row.
- **Motion**: one keyed list in one CSS grid (tiles take a cell, everything else spans it), so a row dragged up
  becomes a tile in place and every row and tile that moves slides (FLIP on transform, with scale when a row turns
  into a tile or back). A dragged row moves up and down; a dragged tile follows the pointer and the tile under it
  makes room.
- Keyboard: Ctrl+W, Ctrl+1-8 count tiles first (Chrome's order), the URL bar's commands (Ctrl+L, `>`).

## Windows, restart, crash

Full list of cases in the [decision](../decisions/2026-12-06-pinned-set-per-profile.md). In short: a new window gets
every pin unloaded; closing a window or quitting leaves the list alone; pinning, unpinning, the menu's Close,
reordering or a tile change in one window reaches the others in the next task; another window's copy of a removed
pin closes quietly unless it is selected or away from its pinned page (then it becomes a normal tab, so nothing is
lost); a duplicated pinned tab becomes a normal tab; restart and crash come back from Chrome's session and are then
brought in line with the list (a pin made seconds before a crash comes back as a pinned unloaded tab, its page as a
normal tab). A pinned tab whose entry id the list doesn't know and didn't remove in this run is judged by whether
the list has any entries (#843). While the list is empty (the list pref lost or reset, a profile copied without
`Preferences`), every such tab becomes a normal tab, never closed; before, every such copy but the selected one was
closed. With a non-empty list such an id is a pin removed in an earlier run (a window reopened from Recently closed
after a restart still holds it), and the copy is closed unless it is selected, as before. Incognito has its own list
in memory, shared by that session's incognito windows.

## Why this model (and what was ruled out)

- **The profile owns a list; every window has a real, possibly unloaded, tab per entry**
  ([decision](../decisions/2026-12-06-pinned-set-per-profile.md)): fewest states (an entry is in the list or not; a
  tab is loaded or not), one direction (user actions write the list, windows are reconciled to it, idempotently),
  real tabs for the shell, extensions, Ctrl+1-9 and session restore. Ruled out: mirroring live tabs across windows
  (the old [window sync](window-sync.md): page owner, placeholders, page moves, a closed set, most of its bugs),
  virtual rows for unopened pins, and copying events between windows.
- **The entry id rides on the navigation entries** (a `sessions::ExtendedInfoHandler`), not on session tab extra
  data: Chrome rewrites navigations whenever it rebuilds the session file, so the id survives rebuilds, restart,
  crash restore and reopen-closed-tab with one registration hook.
- **The list is a profile pref, committed at once when an entry comes or goes** (`CommitPendingWrite`), so after a
  crash it is never behind the session file; a reorder or tile change waits for the profile's next scheduled write
  (#843: a crash loses only that change). Incognito keeps it in memory so incognito pins never reach disk.
- **Reset, then unload, as Zen does** (owner confirmed the background load, 2026-12-06).
- **Rows and tiles, one kind of pin**: a tile is a pinned entry with a flag, same pinned URL, close and restore.
  Tiles carry no title, so rows stay the default; tiles are for a few favourites.
- **Named Essentials** in the UI (Zen's name, which Koan started from; Arc says Favorites). Agent decision, owner to
  review.
- **Not ported from the old build** (each can come back if missed): editing or replacing the pinned URL, custom
  titles and icons, keep-the-site rules, Glance for cross-site links, six selectable close behaviours, the tile count
  badge "n / 12" in the menu, a favicon-tinted tile background.

## Tech

- `koan_pinned_tabs.h` (hooks, header only, `//koan/browser:pinned_tabs_hooks`) / `.cc` (`:pinned_tabs`, linked
  through `webui_browser:impl`).
  - `PinnedList` (Profile user data): entries, loaded from pref `koan.pinned_tabs` (list of dicts), saved and
    committed at once on an add or a remove (`Write::kNow`); memory only off the record. Keeps tiles first, at most `kMaxPinnedTiles` (12). Remembers
    removed entries' URLs for the run (to judge other windows' copies).
  - `PinnedIdInfoHandler`: extended info key `koan_pinned_id`; `PinnedIdData` is `NavigationEntry` user data. Unpinning
    clears it, so only pinned tabs carry an id. Registered by `StartPinnedTabs()` from `ChromeBrowserMainParts`.
  - `PinnedTabsController` (one, observes `GlobalBrowserCollection` and every normal window's `TabStripModel`):
    a pin (`OnTabPinnedStateChanged`, or a pinned tab inserted outside session restore) with no known id is adopted
    into the list after the entry of the pinned tab before it; an unpin or a `kDeleted` removal of a tab with an id
    (not during `closing_all()`) removes the entry; a move among pinned tabs reorders it. Each change schedules
    `ReconcileAll()` (posted, coalesced; retried every 250 ms while session restore runs), which per window adopts
    id-less pinned tabs, releases stale copies and duplicates, moves tabs to list order and adds missing ones with
    `chrome::AddRestoredTab(select=false, pin=true)` plus `TabUIHelper::SetPendingNavigationState()` for title and
    history favicon. The controller's own changes run under `applying_` so they aren't read as the user's.
    `AddPinnedTabsChangedCallback` fires after each pass (the shell handler resends pinned info).
    The controller is a `NoDestructor` singleton, so it drops its observations in `OnProfileManagerDestroying()`;
    one left on `GlobalBrowserCollection` dangled and aborted every quit of DCHECK builds
    ([finding](../findings/exit-dangling-ptr-2026-12-06.md)).
  - `PinnedTabHelper` (WebContentsUserData on every pinned tab): copies the id onto each new committed entry and
    re-saves it (`SessionService::UpdateTabNavigation`); clears the pending title/icon on the first commit; unloads a
    reset tab on `DidStopLoading` unless it was selected meanwhile.
  - Close: `HandleCloseTabCommand` from `chrome::CloseTab` (only a lone active pinned tab, not a split or multi
    selection) and `koanClosePinnedTab` from the shell. `PlacePinnedTab` (tile on/off at an index) for drops,
    the menu and the URL bar command; it moves this window's tab at once.
- `koan_menus.cc`: "Add to Essentials" / "Remove from Essentials" (command `0x4B0A0`) before Pin; the adapter asks
  `IsTabMenuCommandEnabled` / `ExecuteTabMenuCommand` first. Strings are English, not localized yet.
- `koan_shell_events.cc`: sends `koan-pinned-tabs` `[{id: handle, pinnedUrl, unloaded, tile}]` once per batch of
  changes, only when it changed; takes `koanPlacePinnedTab [id, tile, index]`. `reset-pinned-tab` and
  `toggle-essential` are command names outside `kCommands`.
- Shell: `tab_strip.ts` builds rows tiles, tile divider, pinned rows, pinned divider, rest (tile flag from the core,
  overridden by a drop until the core confirms); `--tile-columns` from the strip width (ResizeObserver) and tile
  count; FLIP on `transform` with translate and scale. `tab_drag_delegate.ts`: rows swap by middles in one
  dimension and cross dividers (pinned divider: pin; tile divider: tile, refused at 12); a tile moves to the tile
  under the pointer and leaves the tiles when the pointer is 20 px below them. Drops on or off the tiles go to
  `koanPlacePinnedTab`, other drops through the tab strip API's `moveNode` as before.
- **Webium can't discard tabs as shipped in M159** (finding, 2026-12-06): see the PM patch in REBASE ("Discarding a
  Webium tab"); a discarded tab's webview goes and a new one is made when the tab is shown (`content_region.ts`,
  "koan-tab-pages", for every tab since 2026-12-06: [session-restore](session-restore.md)).
- `AddUnloadedTab` saves its entry without page state: one built from a never-loaded entry carries document sequence
  number -1, and after a restart the renderer committing it was killed (a dead pinned copy). Fixed 2026-12-06.
- Split view's tab picker (`chrome::kChromeUISplitViewNewTabPageURL`) is never an entry (#830): split from a pinned
  tab, Chrome pins it with its partner, but `Adopt` skips it, `Reconcile` leaves it where it is (no id, not stale, and
  entries are placed around it: `PinnedSlot`), the list drops a saved picker on load, and its close button closes it.
  Saved as a pin, every restart added an unloaded picker copy that crashed the browser when it loaded
  ([split-view](split-view.md)). The tab picked in it is pinned by Chrome and adopted like any new pin.
- REBASE rows: "Pinned tabs and tiles: ...", "Discarding a Webium tab".

Verified on Linux (2026-12-06, dev build, CDP, three windows): pin in one window shows unloaded and greyed (history
favicon, grey) in the others; new window gets every pin unloaded; selecting an unloaded tile loads it; navigating
away in one window leaves the others alone; Ctrl+W sends home and unloads per window; a real close (the tab strip
close path the menu's Close takes) removes the pin everywhere, a selected copy elsewhere becoming a normal tab;
unpin in one window removes it everywhere; tile by URL bar command, by drag (unpinned row to tile, through the
pinned rows), tile reorder by drag, tile out to a pinned row by drag, all followed in every window; restart (SIGTERM)
and crash (kill -9) keep list, tiles and order in every window, including a pin made 300 ms before the kill;
closing a window keeps the pins; duplicate of a pinned tab is a normal tab; incognito pins stay out of the pref and
are shared by incognito windows. Frames of the drags in `.tmp/pinned2/` (not committed).
Not verified: macOS; the native tab menu's two new items clicked (built, not clicked: CDP can't drive the native
menu); real-pointer drags (driven through the drop-target calls, as before); light theme (no new colours: tints of
`currentColor` and `--color-toolbar`); 5000 tabs; two profiles at once (by construction: per-profile list). No
automated tests yet.

**Reopened windows.** A closed window reopened with Ctrl+Shift+T brought back pins removed after it closed. Fixed 2026-12-06: a window
created while `TabRestoreService::IsRestoring()` is marked as reopened, and its pinned tabs are not adopted into
the list; reconcile then treats a removed pin's tab as a stale copy (closed if unloaded or at its pinned page,
else unpinned into a normal tab) and adds the pins the list has now. A single closed pinned tab reopened into an
existing window is still re-pinned. Edge: a single pinned tab reopened when its window is gone (Chrome makes a new
window for it) counts as a window reopen and comes back unpinned or not at all. Verified (Linux, CDP): pin two
tabs, open a second window, close the first, unpin one in the second, Ctrl+Shift+T: the reopened window has only
the remaining pin; the removed pin's tab was unloaded and closed quietly.

## Decisions

- 2026-12-06: Chrome's pinned tabs plus a pinned URL, close sends home ([model](../decisions/2026-12-06-pinned-tabs-model.md)), accepted with changes.
- 2026-12-06: owner: tiles too, per profile, menu Close closes, unloaded greyed ([answers](../decisions/2026-12-06-owner-answers-shell-base.md)); background load on close ([answers](../decisions/2026-12-06-owner-answers-leftovers-order.md)).
- 2026-12-06: agent decision, owner to review: one list per profile with an unloaded tab per entry in every window;
  menu Close removes the pin everywhere; other windows' copies close unless selected or away; tiles named Essentials,
  cap 12, Zen's grid, no key ([decision](../decisions/2026-12-06-pinned-set-per-profile.md)).

## Open questions

- Surface Embed after discard: fix in C++ (reconnect to the new main frame), then the shell could keep webviews
  across discards ([session-restore](session-restore.md)).
- Localize the menu and URL bar strings with the rest of Koan's strings (`TODO(koan)` in `koan_menus.cc`, among them
  the app menu's "Import browser data…" label, #842, and `omnibox_commands.ts`).
