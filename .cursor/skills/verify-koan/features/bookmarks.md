# Bookmarks

Users can bookmark the current page from the star button and edit its name or folder inline, or switch the sidebar tab strip into a searchable bookmarks view.

## Sub-features

- `bookmark-star` bookmarks an unbookmarked page on click and opens the anchored bookmark editor popover.
- `bookmark-edit-save` renames or moves a bookmark inside the popover and closes cleanly on `Done`.
- `bookmark-panel-toggle` replaces the tab list with `koan-bookmarks-panel` when clicking `Bookmarks` in the footer or pressing `Ctrl+Shift+B`.
- `bookmark-panel-search` filters rows dynamically via `Search bookmarks` and returns to tabs via `Back to tabs` or `Escape`.

## How to get to it (user POV)

- Click the star button (`Bookmark this page` or `Edit bookmark`) inside the URL pill, or press `Ctrl+D`.
- Click the `Bookmarks` icon button in the sidebar footer, or press `Ctrl+Shift+B`.
- Type into `Search bookmarks` inside the panel to filter by title or URL.
- Click `Back to tabs` (or press `Escape` when the search field is clear) to return to the tab list.

## Driving it with control-koan

Preconditions:

- Koan is healthy via `control-koan.mjs doctor` with the sidebar expanded on a bookmarkable page.

- **Bookmark active page.** Run `control-koan.mjs click --label "Bookmark this page"`. The star button `aria-label` updates to `Edit bookmark` and `Bookmark added` dialog popover opens (`#card` in `#bookmarkEditor`, showing `Edit bookmark` if already starred). Capture `<evidenceDir>/bookmark-editor.png`.
- **Close editor.** Click `Done` inside `#bookmarkEditor` with `control-koan.mjs click --id "done"`. The popover closes and the star remains active (`aria-pressed="true"`).
- **Open bookmarks panel.** Run `control-koan.mjs click --label "Bookmarks" --role button` (disambiguates `#bookmarksButton` from the panel's heading/tree). `#bookmarksButton` sets `aria-pressed="true"`, the `.tabstripDiv` wrapper receives `inert` (`document.querySelector('webui-browser-app').shadowRoot.getElementById('tabstrip').closest('[inert]') !== null` is `true`), and `koan-bookmarks-panel` opens with heading `Bookmarks` and search input `Search bookmarks`. Capture `<evidenceDir>/bookmarks-panel.png`.
- **Search bookmarks.** Run `control-koan.mjs focus --label "Search bookmarks"` and `control-koan.mjs type --text "Verify"`, then capture `<evidenceDir>/bookmarks-search.aria.txt`. The filtered tree renders matching saved items.
- **Return to tabs.** Run `control-koan.mjs click --label "Back to tabs"`. `#bookmarksButton` clears `aria-pressed="false"` and the `Tabs` list is active again.

## Gotchas

- `chrome://newtab` keeps `#starButton` hidden (`showLocationIconButton_` is false only on `chrome://newtab`; `about:blank`, `http(s):`, and `data:` pages show the star).
- Pressing `Escape` in `koan-bookmarks-panel` while a search query is typed clears the query first, and a second `Escape` closes the panel back to tabs.
- When compact mode hides the sidebar, `#bookmarkEditor` centers in the window at `top: max(48px, 20vh)` instead of anchoring to `#addressSlot`. When docked on the right side (`sidebar-right`), the editor anchors to `#addressSlot`'s right edge (`align: 'end'`).
