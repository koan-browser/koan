# Tabs and pinned tabs

Koan displays tabs vertically in a virtualized sidebar list with separate Essentials tiles, pinned rows above a divider, and scrolling unpinned tabs below.

## Sub-features

- `tab-open` adds a tab from `Ctrl+T` submission or external target creation and displays its row in `Tabs`.
- `tab-switch` activates a tab row on click and updates content view and URL pill.
- `tab-close` closes an unpinned tab via its row `Close tab` button.
- `tab-pinned-unload` unloads a pinned tab via its `Unload tab (stays pinned)` button without removing the pin.

## How to get to it (user POV)

- Open a tab using `Ctrl+T` and choosing a URL or page, or click a link that opens a tab.
- Click any tab row in the vertical `Tabs` list in the sidebar to focus that page.
- Hover a tab row and click `Close tab` (or middle-click the row) to close an unpinned tab.
- Press `Ctrl+Shift+D` to pin or unpin the active tab above the pinned divider.

## Driving it with control-koan

Preconditions:

- Koan is healthy via `control-koan.mjs doctor` with at least one open tab.

- **Open second tab.** Run `control-koan.mjs open --url "data:text/html,%3Ctitle%3ESecond%20Tab%3C/title%3E%3Ch1%3ETwo%3C/h1%3E"`, then run `control-koan.mjs aria --out <evidenceDir>/tabs-two.aria.txt`. Two `tab` entries appear under `tablist` `Tabs`, with `Second Tab` selected.
- **Pin active tab.** Run `control-koan.mjs key --target page --key d --modifiers ctrl,shift` and `control-koan.mjs wait --ms 200`. Inside `webui-browser-app`'s shadow root (`tabstrip` shadow root), `#pinnedDivider` loses its `empty` attribute (`document.querySelector('webui-browser-app').shadowRoot.getElementById('tabstrip').shadowRoot.getElementById('pinnedDivider').hasAttribute('empty')` is `false`) and the pinned tab row gains `Unload tab (stays pinned)` in place of `Close tab`.
- **Unpin active tab.** Run `control-koan.mjs key --target page --key d --modifiers ctrl,shift` again to restore the unpinned row before closing or cleanup.
- **Switch and middle-close tabs.** Click the first tab row in the sidebar or verify `aria-selected` toggles between the two tabs when clicking their row elements. Capture `<evidenceDir>/tabs-list.png`, then middle-click the second tab with `control-koan.mjs click --label "Second Tab" --button middle` to verify `auxclick` closes it.

## Gotchas

- The unpinned tab list virtualizes rows so only visible rows plus overscan exist in the DOM at high tab counts. Query visible `webui-browser-tab` rows rather than assuming thousands of offscreen rows are mounted.
- Closing the last open tab in a window closes the browser window unless another tab stays open.
- Unloading a pinned tab keeps the row visible above the divider with a dimmed `unloaded` state rather than removing it. Split-view tabs (`Ctrl+Alt+V` / `Ctrl+Alt+H` / `Ctrl+Alt+U`) share the content region and are not yet covered by this recipe.
