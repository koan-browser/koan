# Quick window

> Status: not on the new base; old build only, see develop history · Platforms: macOS, Linux · Updated: 2026-12-06
> Code: `src/browser/ui/views/koan_quick_window*.{h,cc}`, `patches/chrome/browser/ui/startup/startup_browser_creator_impl.cc.patch`, `patches/chrome/browser/ui/navigator/browser_navigator.cc.patch`
> Related: [spaces](spaces.md), [space-profiles](../upstream/space-containers.md), [url-bar](url-bar.md), [window-chrome](window-chrome.md), [glance](glance.md), [window-sync](window-sync.md), [upstream audit](../upstream/quick-window.md)
> **Current build, before the 2026-12-05 rethink: evidence of what was built and what went wrong, not the spec.**
> The feature is redesigned from scratch ([roadmap](../product/roadmap.md)); Zen parity was dropped on 2026-11-21.

Arc's Little Arc: a link clicked in another app opens in a small one-page window over that app, so the main window
keeps what it shows; the user reads it and closes it, or moves the page into a Space. Opt-in. Zen has none
(zen-browser/desktop#5293, #4633 ask for it). Shipped by [#524](https://github.com/koan-browser/koan/pull/524) for
[#472](https://github.com/koan-browser/koan/issues/472).

## Product

- Off by default: Settings > Tab Management > Workspaces > "Links from other apps open in": *A Space (Space routing)*
  (default) or *A quick window*. Row note: a link matching a Space route still opens in its Space.
- A link from another app opens in a quick window only if all hold: setting is *A quick window*; http(s); matches no
  Space route (a route to "Most recent space" counts as a route); profile not private; a normal window with tabs
  exists to come back to; that window is not a lone new tab page. Otherwise it opens as before. One window per link.
- The page loads in the profile of the Space it would have gone to (default route for external links, else the most
  recent Space), so logins apply. Moving it keeps that profile; in a Space with another profile the colour line shows.
- Moving to a Space keeps the same page: no reload, scroll and typed text stay.
- New tabs the page opens go to the most recent normal window. A background tab (Cmd-click, middle-click) leaves the
  quick window in front; a foreground one brings the main window forward.
- Not restored after restart, not in Recently Closed windows, no Spaces, not synced, not in the Library.
- Private windows, a lone new tab page window, no window open (macOS) and Linux cold start (link starts Koan,
  session restores) all keep the old behaviour.
- Differs from Arc: empty quick window's search is the main window's floating URL bar (popup address is read-only);
  Enter in the Spaces menu needs Down first outside Windows, so Accel+O is the one-key path.

## Flow

- **Window:** centred on the display for new windows, 60% x 75% of the work area, clamped 480 x 360 to 1000 x 840.
  One top row, no title bar: lock + read-only address (drags the window, double-click maximizes), then Move to Space
  and Close (Glance's round buttons). macOS: traffic lights at the row start, no Koan Close (red light closes).
  Linux: frame shows no caption buttons; Koan's Close is the only one; minimize via desktop keys. Page below as an
  inset rounded card, like the main window.
- **Close:** Esc (page keeps it if it handles the key), Accel+W, Close button / red light; macOS also Shift+Cmd+W.
- **Move to Space:** button lists the most recent window's Spaces, most recent first; pick one: page becomes its
  last tab, Space shown, main window activated, quick window closes. Accel+O: straight to the most recent Space.
  No Spaces there: "Move to Window"; no normal window left: "Move to New Window".
- **New Quick Window:** Cmd+Option+N (macOS), Ctrl+Alt+Shift+N (Linux); also File > New Quick Window (macOS), command
  palette, shortcut editor. Opens the most recent normal window's floating URL bar; what the user picks opens in a
  quick window (existing tab rows still switch to the tab; Esc / click outside opens nothing). Available only while
  the URL bar flag is on (`features::IsUrlBarEnabled`).
- **Where links come from:** macOS: Mail, Slack, `open <url>`, Handoff. Linux: `koan <url>`, `xdg-open`,
  `flatpak run dev.koan.Koan <url>` while Koan runs.
- User doc: `docs/USAGE.md` "Quick window"; parity row in `docs/ZEN_PARITY.md`.

## Tech

Design, option table (chosen B: popup + Koan's look through existing hooks) and upstream map:
[upstream/quick-window.md](../upstream/quick-window.md). Summary:

- **Window type:** `Browser::TYPE_POPUP` with `BrowserWindowCreateParams::omit_from_session_restore = true`
  (`OpenQuickWindow()`). Every Koan controller checks `GetIsNormalType()`, so no Spaces / sync / Library;
  `KoanWindowSync::ShouldSync()` needs a normal window. Upstream's `GetBrowserWindowForDisposition()` sends a popup's
  new tabs to `FindTabbedBrowser()`.
- **Entry point:** both platforms meet in `StartupBrowserCreatorImpl::OpenTabsInBrowser()` (macOS
  `OpenStartupTabsInBrowserWithProfile()`; Linux process singleton -> `ProcessCommandLineAlreadyRunning()` ->
  `RestoreOrCreateBrowser()`), marked external by `ScopedExternalLinks` / Linux `ScopedCommandLineLinks`.
  `TakeQuickWindowLinks()` opens qualifying links, returns the rest; if Linux handed a quick window as `browser`, it
  swaps in `QuickWindowHome()`. Linux passes the XDG activation token (`QuickWindowLoad::startup_id`).
- **Move:** `TabStripModel::DetachWebContentsAtForInsertion()` + `InsertWebContentsAt()` (as upstream's
  `ConvertPopupToTabbedBrowser()`); a `TabModel` can't cross window types, so tab-level state (find bar text) resets.
- **Rules (pure):** `koan_quick_window_rules.{h,cc}`: `OpensInQuickWindow(LinkFacts)`, `QuickWindowBounds()`,
  `MoveMenuOrder()`.
- **Controller:** `KoanQuickWindowController` (owned by `KoanBrowserViewController`, quick windows only; marked by
  `MarkQuickWindowIfRequested()` during `OpenQuickWindow()`): buttons widget, `RowTargeter` (address events go to the
  row so Linux drag doesn't select text), `IsCaptionAt()`, `StyleRow()` (`kColorToolbar`, insets for lights and
  buttons), accelerators Esc / Accel+O / macOS Shift+Cmd+W (normal priority).
- **Container:** `QuickWindowContainer()` picks the Space's serialized container (#318).
- **New Quick Window:** `Action::kNewQuickWindow` (`koan_shortcut_table.cc`), `OpenEmptyQuickWindow()` ->
  `KoanUrlBarController::OpenForQuickWindow()`; pick -> `OpenQuickWindowFromUrlBar()` in one posted task that closes
  the bar first, then opens the window (else it opened behind the main window on macOS).
- **Pref:** `koan.space_routing.external_links_open_in` (`prefs::kExternalLinksOpenIn`): `space` | `quick-window`.
  Settings row in `src/browser/ui/webui/koan_settings_rows.cc` (`kExternalLinkTargets`).

Hook patches (REBASE rows "Quick window ..."):

| Patch | Hook |
|---|---|
| `chrome/browser/ui/startup/startup_browser_creator_impl.cc.patch` | `OpenTabsInBrowser()`: `koan::TakeQuickWindowLinks()` (shares the file with #500's `ScopedCommandLineLinks`) |
| `chrome/browser/ui/navigator/browser_navigator.cc.patch` | `Navigate()`: `koan::MaybeKeepQuickWindowInFront()` lowers `kShowWindow` for a background tab from a quick window |
| `chrome/browser/ui/views/frame/browser_view.cc.patch` | `ShouldShowWindowTitle()` false for `koan::OwnsWindowTopRow()`; `NonClientHitTest()` `HTCAPTION` where `koan::IsWindowCaptionAt()` |
| `chrome/browser/ui/views/frame/opaque_browser_frame_view.cc.patch` (+ `frame/BUILD.gn`) | Linux: no caption buttons for `OwnsWindowTopRow()`; `IsFrameCondensed()` keeps border and resize edges |
| `chrome/browser/ui/views/frame/browser_native_widget_mac.mm.patch` | `PopulateCreateWindowParams()`: transparent title bar over full-size content |
| `chrome/browser/ui/views/frame/multi_contents_view.cc.patch` | asks `koan::DrawsContentCard()` (adds quick windows to `UseContentCard()`) |

macOS Shift+Cmd+W needs no patch (`AppController -updateMenuItemKeyEquivalents` hides it for popups; controller
registers it). Hooks live in `koan_browser_view_hooks.{h,cc}`, `koan_traffic_lights.cc`, `koan_content_card.cc`.

Tests:
- `koan_unittests`: `KoanQuickWindowRulesTest.*` (`koan_quick_window_rules_unittest.cc`), `KoanShortcutTable.NewQuickWindowKey`.
- `koan_browsertests`: `KoanQuickWindowBrowserTest.*` (`src/test/browser/koan_quick_window_browsertest.cc`, drives
  Linux's `ProcessCommandLineAlreadyRunning()` path): default, opens, route wins, web only, move keeps page, Space
  profile, `OneRowDrawnByKoan`, Esc, `BackgroundTabLeavesQuickWindowInFront`, `UrlBarPickOpensAfterTheBarCloses`,
  `CloseWindowKeyCloses` (Mac).
  `TakesTheSpacesProfile` excluded from Linux CI (`scripts/ci/linux_run_tests.sh`, #718).
- Mac steps: `scripts/mac/steps/quick_window.md` (QW1-QW12).

## Decisions

- 2026-11-30: popup window (`TYPE_POPUP`), not a New Blank Window: no tab strip to hide, upstream already routes its new tabs and keeps it out of session restore when flagged ([#524](https://github.com/koan-browser/koan/pull/524)).
- 2026-11-30: hook at `OpenTabsInBrowser()`, the one place both platforms' external links meet; Linux links marked external for the first time ([#524](https://github.com/koan-browser/koan/pull/524)).
- 2026-11-30: opt-in setting; Space routes always win over the quick window ([#472](https://github.com/koan-browser/koan/issues/472)).
- 2026-11-30: page created in the would-be Space's container; keeps its partition when moved ([#524](https://github.com/koan-browser/koan/pull/524)).
- 2026-11-30: one Koan-drawn row (option B: existing hooks, +20/-5 lines in 5 patches) over a second frame class ([#524](https://github.com/koan-browser/koan/pull/524)).
- 2026-11-30: Linux keeps frame caption buttons hidden (not edge-revealed) to avoid a second close; bottom window corners stay square ([#524](https://github.com/koan-browser/koan/pull/524)).
- 2026-11-30: address is drag area, not selectable (as Little Arc) ([#524](https://github.com/koan-browser/koan/pull/524)).
- 2026-11-30: Accel+O as the one-key move, since plain Enter belongs to the page and Views menus don't preselect outside Windows ([#524](https://github.com/koan-browser/koan/pull/524)).
- 2026-11-30: New Quick Window is the main window's floating URL bar; Cmd+Option+N on macOS (takes Chrome's New Split View key), Ctrl+Alt+Shift+N on Linux (Ctrl+Alt+N is Create Space) ([#524](https://github.com/koan-browser/koan/pull/524)).
- 2026-11-30: background tab from a quick window doesn't raise the main window (Little Arc, not Firefox) ([#524](https://github.com/koan-browser/koan/pull/524)).

## Open questions

- Linux CI excludes `KoanQuickWindowBrowserTest.TakesTheSpacesProfile` with the Space-profile tests: https://github.com/koan-browser/koan/issues/718
- Rounded bottom window corners on Linux: frame change for every window, no issue filed (unverified whether tracked).
- Popup address-row hairline (`kColorLocationBarBorderOpaque`) mapped to `kColorToolbar` for every popup, so sign-in popups lose it; no per-window colour without a patch. No issue filed.
