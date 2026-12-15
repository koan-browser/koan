# Tabs and pinned tabs

Koan displays tabs vertically in a virtualized sidebar list with separate Essentials tiles, pinned rows above a divider, and scrolling unpinned tabs below.

## Sub-features

- `tab-open` adds a tab when submitting from `Ctrl+T`/`Cmd+T` or sidebar `+ New Tab`, or via external target creation, and displays its row in `Tabs`.
- `tab-switch` activates a tab row on click or roving-tabindex keyboard selection and updates content view and URL pill.
- `tab-close` closes an unpinned tab via its row `Close tab` button or middle-click.
- `tab-pinned-unload` unloads a pinned tab via `Unload tab (stays pinned)`, middle-click, or `Ctrl+W`/`Cmd+W` without removing the pin.

## How to get to it (user POV)

- Open a tab by pressing `Ctrl+T` (`Cmd+T` on macOS) or clicking `+ New Tab` in the sidebar and submitting a URL or page, or by following a link that opens a tab.
- Click any tab row in the vertical `Tabs` list (or use `ArrowUp`/`ArrowDown` + `Enter` or `Space` while focused in `Tabs`) to focus that page, and press `Delete` on a focused row to close it.
- Click `Close tab` on the active row (or hover an inactive row to reveal `Close tab`, or middle-click the row) to close an unpinned tab.
- Press `Ctrl+Shift+D` (`Cmd+Shift+D` on macOS), drag a tab across `#pinnedDivider`, or use the tab context menu to pin/unpin (or add/remove Essentials); click `Unload tab (stays pinned)`, middle-click, or press `Ctrl+W`/`Cmd+W` on a pinned tab to unload it.

## Driving it with control-koan

Preconditions:

- Koan is healthy via `control-koan.mjs doctor` with at least one open tab.

- **Open second tab.** Run `control-koan.mjs open --url "data:text/html,%3Ctitle%3ESecond%20Tab%3C/title%3E%3Ch1%3ETwo%3C/h1%3E"`, then run `control-koan.mjs aria --out <evidenceDir>/tabs-two.aria.txt`. Two `tab` entries appear under `tablist` `Tabs` (plus the sidebar button whose ARIA name is `"New Tab"` while rendered visually as `+ New Tab`), with `Second Tab` selected.
- **Switch tabs.** Focus the active tab and switch via keyboard: `control-koan.mjs focus --selector "webui-browser-tab[active]"`, `control-koan.mjs key --key ArrowUp`, `control-koan.mjs key --key Enter`, then `control-koan.mjs wait --ms 150`. Verify `aria-selected` / `active` switches to `Koan Verify` and `dragInProgress` stays `false` (see Gotchas for why headless CDP avoids left-clicking tab rows).
- **Pin active tab.** Run `control-koan.mjs key --target page --key d --modifiers ctrl,shift` (`--modifiers cmd,shift` on macOS) and `control-koan.mjs wait --ms 250`. Run `control-koan.mjs eval '(() => { const ts = document.querySelector("webui-browser-app").shadowRoot.getElementById("tabstrip").shadowRoot; const tab = ts.querySelector("webui-browser-tab[pinned]"); return {dividerEmpty: ts.getElementById("pinnedDivider").hasAttribute("empty"), closeLabel: tab?.shadowRoot?.querySelector(".close")?.getAttribute("aria-label")}; })()'`. `#pinnedDivider` loses `empty` (`false`) and the pinned tab's action button becomes `Unload tab (stays pinned)`.
- **Unload pinned tab.** Run `control-koan.mjs click --label "Unload tab (stays pinned)"`, `control-koan.mjs wait --ms 350`, and `control-koan.mjs screenshot --out <evidenceDir>/tabs-pinned-unloaded.png`. The pinned tab stays above `#pinnedDivider` with `[unloaded]`, loses `[closable]`, and the other tab (`Second Tab`) becomes active.
- **Reactivate and unpin.** Re-activate the unloaded pinned tab via `control-koan.mjs focus --selector "webui-browser-tab[active]"`, `control-koan.mjs key --key ArrowUp`, `control-koan.mjs key --key Enter`, `control-koan.mjs wait --ms 300`, then unpin with `control-koan.mjs key --target page --key d --modifiers ctrl,shift`, `control-koan.mjs wait --ms 250`, and capture `control-koan.mjs screenshot --out <evidenceDir>/tabs-list.png`. `#pinnedDivider` regains `empty`.
- **Close via button and middle-click.** Open a third tab (`control-koan.mjs open --url "data:text/html,%3Ctitle%3EThird%20Tab%3C/title%3E%3Ch1%3EThree%3C/h1%3E"`), close the active tab with `control-koan.mjs click --label "Close tab"` (`control-koan.mjs` skips `pointer-events: none` inactive close buttons; note `Target.createTarget` can open a new tab inactive behind an already active tab so `Close tab` closes whichever tab is active), then middle-click another row such as `Second Tab` with `control-koan.mjs click --label "Second Tab" --button middle` to verify `auxclick` closes it.

## Gotchas

- **Headless CDP tab-row left click:** Left-clicking a `webui-browser-tab` row runs `TabDragService.startDrag()` on `mousedown`. Under Linux `--ozone-platform=headless`, synthetic CDP `mouseReleased` cannot terminate Aura's native drag session, leaving `tabstrip.dragInProgress === true` until relaunch. Use roving-tabindex keyboard navigation (`focus --selector "webui-browser-tab[active]"` + `ArrowUp`/`ArrowDown` + `Enter`) to switch tabs in headless CDP; middle-click (`--button middle`) and clicking `.close` (`Close tab` / `Unload tab (stays pinned)`) return early before `startDrag` and are safe.
- The unpinned tab list virtualizes rows so only visible rows plus overscan exist in the DOM at high tab counts. Query visible `webui-browser-tab` rows rather than assuming thousands of offscreen rows are mounted.
- Closing the last remaining tab in a window closes the browser window when that tab is unpinned; if pinned tabs remain, closing the last unpinned tab keeps the window open, and unloading/closing a sole **pinned** tab resets it to its pinned URL and keeps the window open.
- `Delete` closes the currently focused tab row and `Space` activates it alongside `Enter` (`tab_strip.ts:901-953`).
- Unloading a pinned tab keeps the row visible above the divider with a dimmed `unloaded` state rather than removing it. Split-view tabs share `#contentRegion` and are covered in [split-view.md](./split-view.md).
