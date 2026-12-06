# Bookmarks

> Status: built in the new shell (rethink/v1), Linux only so far · Platforms: macOS, Linux · Updated: 2026-12-06
> Code: `shell/src/bookmarks/` (`bookmarks_store.ts`, `bookmarks_panel.*`, `bookmark_editor.*`), `shell/src/app.*`
> (star, sidebar views), `src/browser/koan_shell_events.{h,cc}` (`koanOpenBookmark`, `koan-bookmark-editor`),
> `patches/chrome/browser/ui/webui_browser/webui_browser_window.cc.patch` (`ShowBookmarkBubble`)
> Related: [sidebar-tabs](sidebar-tabs.md), [url-bar](url-bar.md), [compact-mode](compact-mode.md),
> [command-palette](command-palette.md), [shell/AGENTS.md](../../../shell/AGENTS.md)

Bookmarks are the pages someone wants back later without keeping a tab open. Koan keeps them because people arrive
with years of them (imports from Chrome, Arc, Zen), Ctrl+D is muscle memory, and the URL bar already ranks them. The
surface is small on purpose: a calm list in the sidebar, the URL bar's star, and the URL bar's search. Organizing
large trees stays in Chrome's own manager (`chrome://bookmarks`, "Bookmark manager" in the URL bar's commands).

- **Swap motion** (2026-12-06): tabs slide left and fade fast, the panel slides in and fades in a beat later, so the
  two never show text over each other; `@starting-style` animates the lazily created panel on first open too
  (`shell/src/app.css`, `#sidebarViews`). [Feel pass](../findings/shell-feel-pass-2026-12-06.md).

## Product

- **Where:** a second view of the sidebar, in place of the tab list (Arc puts its library in the sidebar too).
  Not Chrome's right-hand side panel: that takes width from the page, and it sits far from the button that opened
  it. The URL pill, window buttons and footer stay; tabs come back with the same button, Esc or the panel's ×.
- **One list:** Chrome's "Bookmarks bar" and "Other bookmarks" show as one list, bar first. Koan has no bookmarks
  bar, so the split means nothing here, and Ctrl+D files into whichever folder was used last (often "Other").
  Mobile and managed bookmarks keep their folder at the end, shown only when not empty.
- **Folders** open in place (a chevron that turns; rows below slide down, the folder's rows drop in). Open folders
  are shell state: lost with a shell restart, like a scroll position.
- **Search** filters titles and URLs as you type, flat, with the folder path as a hint, capped at 200. The URL bar
  remains the main way to find a bookmark; this is for browsing.
- **Open:** click or Enter opens in the current tab; Ctrl (Cmd) for a background tab, with Shift for a foreground
  one, Shift alone for a window, middle click for a background tab. Chrome's conventions, so nobody relearns them.
- **Change:** rename (F2 or the menu, inline), delete (Delete, with an Undo card for 6 s and Ctrl+Z), new folder
  (header button; inside the focused folder, else at the end), reorder by drag (the others open a gap where the row
  will land; over a folder's middle the folder lights up to take it) or Alt+Up/Down.
- **Bookmark this page:** Ctrl+D (Cmd+D) or the star at the right of the URL pill. The core bookmarks the page at
  once; a card under the star (Chrome's bubble, Koan-styled) offers name, folder, Remove and Done. Any way of closing
  it but Remove keeps the bookmark with what was typed, as Chrome's bubble does. Remove removes every bookmark of the
  page, so the star goes out. The star shows on hover and focus, and always (filled, in the accent) when the page is
  bookmarked. In compact mode with the sidebar away the card shows at the top centre of the window.
- **Not here, on purpose:** a bookmarks bar, sorting, multi-select, editing a bookmark's URL, "open all" for a
  folder (Chrome's >15-tab confirmation is a Views dialog Webium may not have), import (see
  [importer](importer.md)). Each is a permanent cost; add one when someone needs it.

## Flow

- Open: the footer's bookmark button (shows pressed while open), "Bookmarks" in the URL bar's commands
  (`>bookmarks`), or Ctrl+Shift+B / Cmd+Shift+B from the page or the shell (the same key closes it). Opening
  focuses the search field. In compact mode the key brings the sidebar out with the panel; it stays while the panel
  has focus and goes back when the panel closes, unless the pointer is on it.
- Keys in the panel: type to search; Down from the field enters the list; Up/Down/Home/End move; Right/Left open,
  close or go to the parent; Enter opens; F2 renames; Delete deletes; Alt+Up/Down moves; Shift+F10 or the menu key
  opens the row menu (also right click or the row's ⋮); Esc clears the search, then closes the panel.
- Row menu: Open, Open in new tab, Open in new window, Rename, Delete (folders: New folder inside, Rename, Delete).
- Ctrl+D / Cmd+D from the page or the shell, or a click on the star: the editor card, name selected; Enter or Done
  closes it, Esc and a click outside too. Focus returns to the page (Ctrl+D) or the star (click).

## Tech

- Data: upstream's bookmarks API (`components/browser_apis/bookmarks/bookmarks_api.mojom`, `BookmarksService`, bound
  by `WebUIBrowserUI` through `BookmarksServiceFeature`, which queues until the model loads). One snapshot, then
  events on an associated observer. `bookmarks_store.ts` is the shell's single client: the URL bar's star, the editor
  and the panel share it. It keeps the core's tree as delivered plus only commands in flight (delete, move, rename),
  applied over the tree so rows react in the same frame; the service answers a command after the events it caused
  (same pipe), so the pending command is dropped on its answer and a refusal shows the core's state again.
- Gotcha: a `getBookmarks()` whose `stream` is never bound stalls every later reply on that remote (found with a
  DevTools snippet). The store always binds it; scripts must use the store's remote, not a fresh one.
- API UUIDs are the API's own (`bookmark_uuid_mapper.h`), not `BookmarkNode::uuid()`. The core opens a bookmark by
  the API's `legacy.id` (the model id).
- Load: the store loads in a task after the shell's first frame (the star needs it); the panel is built the first
  time it opens. The panel virtualizes: rows have one height (32 px) and sit at `index * 32` by transform, only the
  visible rows plus 8 each side exist, so a 10k-bookmark folder costs what 30 rows cost. Search runs on the shell's
  main thread over every bookmark; fine for thousands, unmeasured at 100k.
- Motion: transform, `scale`, `translate`, `rotate` and opacity only, from `motion.css` tokens; a row that changes
  place slides there (200 ms ease-out, sampled: 32 → 192 px over ~200 ms on opening a folder); searching turns
  slides off so results don't travel. The sidebar's two views cross-slide 24 px with a fade.
- Colours: `--color-*` and tints of the sidebar's text; accent `--color-sys-primary` (star, Done, drop target),
  `--color-sys-error` (Delete, Remove), `--color-bookmark-folder-icon`. Favicons through `chrome://favicon2`
  (`getFaviconForPageURL`), so only pages visited in this profile have one.
- Core (`src/browser/koan_shell_events.cc`): `koanOpenBookmark` [model id, disposition] →
  `bookmarks::OpenAllIfAllowed()` (a bookmark navigation, as Chrome's bookmark surfaces do); `koan-bookmark-editor`
  {url, alreadyBookmarked} from `koan::ShowBookmarkEditor()`.
- Patch: `webui_browser_window.cc` `ShowBookmarkBubble` calls `koan::ShowBookmarkEditor()` (Webium's is a stub).
  Ctrl+D is upstream's `IDC_BOOKMARK_THIS_TAB` from the accelerator table, so it works with the page or the shell
  focused; the star runs the same command (`koanRunCommand` "bookmark-tab"). REBASE row in `docs/REBASE.md`.
- Removed: Webium's bookmark bar (`bookmark_bar*`, `bookmark*`, never shown in Koan but loaded at start) and its
  side-panel bookmark tree (`bookmarks/bookmarks*`, `bookmark_tree_node*`).
- Tests: none automated. Verified by hand over CDP on Linux (Wayland), 2026-12-06: open/close, folders, keyboard
  path, search, rename, delete and undo, Alt+arrows, drag into gap and into a folder, row menu, open in current,
  background and foreground tab, star and Ctrl+D card, Remove, compact-mode card, empty state, light and dark.

## Decisions

- 2026-12-06 (owner): Ctrl+Shift+B / Cmd+Shift+B opens the panel
  ([decision](../decisions/2026-12-06-owner-answers-leftovers-order.md)). Core: `IDC_SHOW_BOOKMARK_SIDE_PANEL` on
  the key in `koan_accelerators.cc`, answered by the shell (`koan::RunShellAccelerator` → "koan-toggle-bookmarks");
  Chrome's bookmarks-bar key goes, as Koan has no bar. Agent decision, owner to review: Zen's own fit would be
  Firefox's Ctrl+B (bookmarks sidebar, kept by Zen), not taken: Ctrl+B is bold in every web editor, and Zen's
  sidebar is not where Zen users go for bookmarks.
- 2026-12-06 (agent, for the owner to confirm): a sidebar view, not Chrome's side panel; bar and Other merged into
  one list; Chrome's open-key conventions; the core bookmarks first and the shell edits after (one path for Ctrl+D
  and the star); no bookmarks bar.

## Open questions

- macOS: unbuilt and unseen (⌘ handling in the panel reads `metaKey`).
- Large profiles: 10k+ bookmarks not measured (load, search per keystroke).
- A mock of the store for the shell's dev loop in an ordinary tab (shell/AGENTS.md "Keep the loop fast").
