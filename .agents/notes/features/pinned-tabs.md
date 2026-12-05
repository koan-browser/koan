# Pinned tabs

> Status: built in the new shell (rethink/v1), Linux only so far · Platforms: macOS, Linux · Updated: 2026-12-06
> Code: `src/browser/koan_pinned_tabs.{h,cc}`, `src/browser/koan_shell_events.cc` (`koan-pinned-tabs`,
> `koanClosePinnedTab`, `koanResetPinnedTab`, `reset-pinned-tab`), `shell/src/tab_strip/` (`tab_strip.*`, `tab.*`,
> `tab_drag_delegate.ts`, `tab_tree.ts`), `shell/src/content_region.ts` (`reattachTab`); patches
> `chrome/browser/chrome_browser_main.cc`, `chrome/browser/ui/browser_commands.cc`,
> `components/performance_manager/performance_manager_tab_helper.cc` (+ `BUILD.gn` deps)
> Related: [decision (proposed)](../decisions/2026-12-06-pinned-tabs-model.md), [no Spaces](../decisions/2026-12-05-no-spaces.md),
> [sidebar-tabs](sidebar-tabs.md), [session-restore](session-restore.md), [old build](pinned-essentials.md)

A pinned tab is a page someone lives in (mail, calendar, chat, a doc): it is always there, in the same place, and
however far they browse from it or however often they "close" it, it comes back to the same page. Koan has them
because with no Spaces ([decision](../decisions/2026-12-05-no-spaces.md)) the sidebar is tab groups, vertical tabs
and pinned tabs, and the pinned tab is what makes Arc and Zen feel like home rather than a pile of tabs.

## What a pinned tab is

Chrome's own pinned tab, plus one remembered page. Nothing else:

- **Pinned state, order, page history, restart, Ctrl+Shift+T, extensions' `pinned`**: Chrome's. Koan stores no list
  of pinned tabs and no prefs.
- **The pinned URL**: the page the tab was on when it was pinned. The only thing Koan adds.
- **Close sends it home instead of losing it**: Ctrl+W (Cmd+W), its close button or a middle click send the tab back
  to its pinned URL, unload it, and select the tab used before it (Zen's default "reset, unload, switch"; Arc does
  the same). With no other tab to go to, it goes back to its page and stays.
- **Away from home** (another page than the pinned URL, ignoring the `#fragment`): a slash before the title; hovering
  the favicon turns it into a back arrow that goes home. The URL bar's "Back to pinned page" command does the same
  for the selected tab.
- **Unloaded** (closed, or restored and not yet shown): its icon and title fade back; selecting it loads it.

## Flow

- **Pin / unpin**: drag a tab across the line under the pinned tabs (with none pinned, a "Drop here to pin" place
  appears at the top while dragging); the tab menu's Pin / Unpin; "Pin or unpin tab" in the URL bar's commands.
  The dragged row is the same element throughout: it crosses the line, the rows around slide out of its way, and on
  drop it glides into its slot. Pinning by any path takes the current page as the pinned URL.
- **Rows, not tiles**: pinned tabs are rows above a thin line, then the tabs and groups, then "+ New Tab". The close
  button of a pinned row is a dash ("Unload tab (stays pinned)"); it hides when the tab is unloaded and already home.
- **Really closing a pinned tab**: unpin it, or the tab menu's "Close" (Chrome's, kept as the way out).
- Keyboard: Ctrl+W, the URL bar's commands (Ctrl+L, `>`: "Pin or unpin tab", "Back to pinned page").

## Why this model (and what was ruled out)

- **Chrome's pinned state, not Koan state.** Session restore, window close/reopen, Ctrl+Shift+T, Sync and
  extensions already know pinned tabs. The old build's "Space-pinned" tabs were Koan state on ordinary tabs and
  needed ~2100 lines and 13 patches to keep in place ([old build](pinned-essentials.md)).
- **The pinned URL rides on the navigation entries** (a `sessions::ExtendedInfoHandler`), not on session tab extra
  data: Chrome rewrites navigations whenever it rebuilds the session file, so the URL survives rebuilds, restart,
  crash restore and reopen-closed-tab with one registration hook. Tab extra data is dropped on rebuild unless
  `SessionServiceBase::BuildCommandsForTab` is patched (what the old build did) and needs a second hook to read it
  back. Prefs or a Koan file would be a second store that can disagree with the session.
- **Reset, then unload, as Zen does.** Considered: unload now and open the pinned URL when the tab is next selected
  (no background load). Ruled out: until then the row shows the old page's title and icon, and a restart restores
  the old page. Cost of the chosen way: one background load of the pinned page per close of a tab that was away.
- **Rows, not tiles.** Tiles (Arc favourites, Zen Essentials, this shell's first cut) show only a favicon: no title
  for two docs from one site, no room for the way home or the unloaded state, and dragging a row into a 2-D grid
  can't be one element sliding to its place. One presentation for one kind of pin.
- **No Essentials / second kind of pin.** Arc and Zen have two (favourites shared across Spaces, pinned per Space).
  With no Spaces, one kind covers both; a second kind needs state outside Chrome's pinned bit.
- **Not ported from the old build** (each can come back if missed): editing or replacing the pinned URL, custom
  titles and icons, keep-the-site rules (other host typed in a pinned tab opens a new tab), Glance for cross-site
  links, six selectable close behaviours, the same pins in every window.

## Tech

- `koan_pinned_tabs.h` (hooks, header only, `//koan/browser:pinned_tabs_hooks`) / `.cc` (`:pinned_tabs`, linked
  through `webui_browser:impl`).
  - `PinnedUrlInfoHandler`: extended info key `koan_pinned_url`; `PinnedUrlData` is `NavigationEntry` user data
    (cloned with entries). Registered by `RegisterPinnedTabSessionData()` from `ChromeBrowserMainParts`, after
    `ContentSerializedNavigationDriver::SetInstance()`, before restore.
  - `PinnedTabHelper` (WebContentsUserData, attached to every pinned tab): copies the URL onto each new committed
    entry and re-saves it (`SessionService::UpdateTabNavigation`, since `SessionTabHelper` saved it first); unloads a
    reset tab on `DidStopLoading` unless it was selected meanwhile.
  - Setting the URL writes it on every entry and re-saves the ones the session keeps (`gMaxPersistNavigationCount`
    around the current one). The data stays on entries after unpinning; it is read only while pinned, and pinning
    always overwrites it.
  - Close: `HandleCloseTabCommand` from `chrome::CloseTab` (only a lone active pinned tab, not a split or multi
    selection) and `koanClosePinnedTab` from the shell. Picks the most recently used other tab
    (`GetLastActiveTimeTicks`). Unload is `TabLifecycleUnitExternal::DiscardTab(EXTERNAL)`, discard in place.
- `koan_shell_events.cc`: the handler observes the window's `TabStripModel` and sends `koan-pinned-tabs`
  `[{id: handle, pinnedUrl, unloaded}]` once per batch of changes, only when it changed; `OnTabPinnedStateChanged`
  sets the URL on pin. `reset-pinned-tab` is a command name outside `kCommands` (enabled when the selected tab is
  pinned and away).
- Shell: one keyed list with a divider row (`tab_tree.ts` `DividerRow`), so a row crossing it is the same element
  and the FLIP slide applies. The drag swaps with the divider like with a row and flips `pinned`; the drop moves the
  tab into the pinned collection's path (`TabTree.pinnedPath()`) or the unpinned collection, and Chrome pins or
  unpins it (`TabStripModelAdapterImpl::MoveTab`). Ids to the core are tab handles (first half of the node id).
- **Webium can't discard tabs as shipped in M159** (finding, 2026-12-06): every tab is a Surface Embed child whose
  PM page node has the shell's frame as embedder, and `PageNodeImpl::OnAboutToBeDiscarded` DCHECKs there is none
  (crash with `dcheck_always_on`). The PM patch unhooks the embedder around the discard. After the discarded tab
  reloads, Surface Embed shows a sad face; the shell remakes that tab's webview when the core reports it unloaded
  (`content_region.ts` `reattachTab`). Both affect any discard (Memory Saver, `chrome.tabs.discard`), not only
  pinned tabs; the shell fix only covers tabs the core reports (pinned ones).
- REBASE rows: "Pinned tabs: pinned URL in the session, close resets", "Discarding a Webium tab".

Verified on Linux (2026-12-06, dev build, CDP): pin by command and by drag (to an empty and a non-empty pinned
section), unpin by drag, Ctrl+W on an away pinned tab (home, unloaded, previous tab selected, reselect loads it
with a working webview), close button and middle click, back arrow, "Back to pinned page" command, pinned URL kept
through 9 navigations and a restart, and through a crash restore. Not verified: macOS, real-pointer drags (CDP
clicks leave Chrome's native tab drag session open, so drags were driven through the drop-target calls), light
theme (no new colours: tints of `currentColor`), several windows, 5000 tabs. No automated tests yet.

## Decisions

- 2026-12-06: model above ([proposed](../decisions/2026-12-06-pinned-tabs-model.md)), owner to confirm.

## Open questions

- Rows only, or tiles for a few favourites too? (decision file)
- Pins per window (Chrome's) or the same pins in every window (Arc)? Today: per window.
- Should the tab menu's Close on a pinned tab also send it home rather than close it?
- Surface Embed after discard: fix in C++ (reconnect to the new main frame) so every discard works, then drop
  `reattachTab`.
