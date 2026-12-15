# Bookmarks

Users can bookmark the current page from the star button and edit its name or folder inline, or switch the sidebar tab strip into a searchable bookmarks view.

## Sub-features

- `bookmark-star` bookmarks an unbookmarked page on click and opens the anchored bookmark editor popover.
- `bookmark-edit-save` renames or moves a bookmark inside the popover and closes cleanly on `Done`.
- `bookmark-panel-toggle` replaces the tab list with `koan-bookmarks-panel` when clicking `Bookmarks` in the footer or pressing `Ctrl+Shift+B` (`Cmd+Shift+B` on macOS).
- `bookmark-panel-search` filters rows dynamically via `Search bookmarks` and returns to tabs via `Back to tabs` or `Escape`.

## How to get to it (user POV)

- Click the star button (`Bookmark this page` or `Edit bookmark`) inside the URL pill, or press `Ctrl+D` (`Cmd+D` on macOS).
- Click the `Bookmarks` icon button in the sidebar footer, or press `Ctrl+Shift+B` (`Cmd+Shift+B` on macOS).
- Type into `Search bookmarks` inside the panel to filter by title or URL.
- Click `Back to tabs` (or press `Escape` when the search field is clear, or from a tree row) to return to the tab list.

## Driving it with control-koan

Preconditions:

- Koan is healthy via `control-koan.mjs doctor` with the sidebar expanded on a bookmarkable page.

- **Bookmark active page.** Run `control-koan.mjs click --label "Bookmark this page"` and `control-koan.mjs wait --ms 250`. The star button `aria-label` updates to `Edit bookmark` and `Bookmark added` dialog popover opens (`#card` in `#bookmarkEditor`, showing `Edit bookmark` if already starred) with `#name` focused and selected. Run `control-koan.mjs screenshot --out <evidenceDir>/bookmark-editor.png`.
- **Rename and save in editor.** Type a distinct title with `control-koan.mjs type --text "Koan Verify Renamed"`, then click `Done` inside `#bookmarkEditor` with `control-koan.mjs click --id "done"`. The popover closes and the star remains active (`aria-pressed="true"`).
- **Open bookmarks panel.** Run `control-koan.mjs click --label "Bookmarks" --role button` (disambiguates `#bookmarksButton` from the panel's `<span id="heading">Bookmarks</span>` and `tree "Bookmarks"`). `#bookmarksButton` sets `aria-pressed="true"`, the `.tabstripDiv` wrapper receives `inert` (`document.querySelector('webui-browser-app').shadowRoot.getElementById('tabstrip').closest('[inert]') !== null` is `true`), and `koan-bookmarks-panel` opens with visible title `Bookmarks`, `searchbox "Search bookmarks"`, and `tree "Bookmarks"` (note `#heading` is a `<span>`, so `aria` lists `tree "Bookmarks"` rather than an ARIA `heading`). Run `control-koan.mjs screenshot --out <evidenceDir>/bookmarks-panel.png`.
- **Search bookmarks.** Run `control-koan.mjs focus --label "Search bookmarks"` and `control-koan.mjs type --text "Renamed"`, then run `control-koan.mjs aria --out <evidenceDir>/bookmarks-search.aria.txt`. The filtered `tree "Bookmarks"` renders the renamed saved item.
- **Return to tabs.** Run `control-koan.mjs key --key Escape` while `#search` has focus to verify the query clears first while the panel stays open, then run `control-koan.mjs click --label "Back to tabs"`. `#bookmarksButton` clears `aria-pressed="false"` and the `Tabs` list is active again.

## Gotchas

- `chrome://newtab` keeps `#starButton` hidden (`showLocationIconButton_` is false initially and on `chrome://newtab`; `about:blank`, `http(s):`, and `data:` pages show it). `#starButton` is also `display: none` while `#addressBox[popover]` is open or the searchbox has `:focus-within`, and an unstarred `#starButton` has `opacity: 0` until hover or `:focus-visible` (still clickable via CDP, invisible in unhovered screenshots).
- Two-step `Escape` (first press clears search query, second press closes the panel) applies while `#search` is focused. Pressing `Escape` on a `#list` tree item closes the panel on the first press; during an inline row rename, `Escape` cancels only the rename without closing the panel (`bookmarks_panel.ts:752-761`), and header buttons (`New folder`, `Back to tabs`) do not handle `Escape`.
- When compact mode hides the sidebar and it is not peeking, `#bookmarkEditor` centers in the window at `top: max(48px, 20vh)` instead of anchoring to `#addressSlot`; while compact sidebar is peeking (`[peek]`), the editor stays anchored (`app.ts:524-525`). When docked on the right side (`sidebar-right`), the editor anchors to `#addressSlot`'s right edge (`align: 'end'`).
