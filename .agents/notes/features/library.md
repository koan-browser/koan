# Library

> Status: built (command redirect and own dangerous-download UI planned) · Platforms: macOS, Linux · Updated: 2026-12-05
> Code: `src/browser/ui/views/koan_library_*`, `src/browser/koan_library_logic.*`, `src/browser/ui/views/koan_download_animation.*`, `src/browser/ui/views/koan_zen_download_animation.*`, `patches/chrome/browser/download/download_prefs.cc.patch`, `patches/chrome/browser/ui/views/download/bubble/download_toolbar_ui_controller.cc.patch`
> Related: [spaces](spaces.md), [space-profiles](../upstream/space-containers.md), [sidebar-tabs](sidebar-tabs.md), [compact-mode](compact-mode.md), [shortcuts](shortcuts.md), [themes-look](themes-look.md), [upstream audit 3 §3](../upstream/split-glance-library-media.md), [Zen behaviour](../research/zen/behaviour/library.md), [space-history audit](../upstream/space-history.md)
> **Current build, before the 2026-12-05 rethink: evidence of what was built and what went wrong, not the spec.**
> The feature is redesigned from scratch ([roadmap](../product/roadmap.md)); Zen parity was dropped on 2026-11-21.

Zen's Library: one panel that slides in over the sidebar with Downloads, Spaces and History, so history and
downloads live in the browser's own chrome instead of Chromium's `chrome://history` / `chrome://downloads` tabs.
Also owns Zen's download animation (the icon that flies to the Library button).

## Product

- Follows Zen 1.24b: sections in Zen's order (Downloads, Spaces, History), Zen's sizes and spring, opens on the
  last section used. Zen's Media and Boosts sections are not ported.
- Only normal windows of a regular profile have a Library. Private windows: keys fall back to Chrome (History
  notice, `chrome://downloads`).
- A download is never opened by itself. Koan never marks a download "open when done" (Zen does): a Safe Browsing
  verdict can arrive after the Library closed, and a file kept from a warning would then open. A held-back
  (dangerous / insecure) download only ever goes to Chrome's warning.
- Nothing offers to delete history where policy forbids it (`AllowDeletingBrowserHistory`), as on Chrome's page.
- Forgetting / clearing acts on the profile the History filter shows and names it in the question; All profiles
  acts on every profile. Koan addition: "Forget About This Site" (Firefox has it, Zen does not).
- No Chromium download surface pops up unbidden: the partial download bubble is off by default (Zen's
  `alwaysOpenPanel=false`); Chrome's "Show downloads when they are done" setting turns it back on.
- Known gaps vs Zen: no hover stack of recent downloads on the Library button, no drag-out of rows, Spaces cards
  list tabs instead of a live sidebar copy, no "Clear Download Preview". See `docs/ZEN_PARITY.md` "Library".

## Flow

| Action | macOS | Linux |
|---|---|---|
| Open / close | ⌥⇧L, Library button (first in the sidebar's bottom bar), palette "Open Library" | Alt+Shift+L, same button / palette |
| History section | ⌘Y, ⌘⇧H | Ctrl+H, Ctrl+Shift+H |
| Downloads section | ⌘J (Chrome's ⇧⌘J left to Chrome) | Ctrl+Shift+Y |
| Close | Esc, back arrow, same key again, opening a tab, swipe back | same |
| Open by swipe | swipe past the first Space (touchpad) | same, Wayland or X11 touchpad (#529) |

- Section key toggles: opens on that section, switches to it, or closes if already shown.
- **Downloads:** newest first, search, type and date filters; row hover: cancel / retry / show in folder, **⋯**
  (open, cancel, retry, copy file, copy link, remove from list, delete file after asking, review warning).
  Click finished = show in folder; click held-back = Chrome's warning (download bubble if the toolbar is drawn,
  else `chrome://downloads`). Picture previews. Progress ring on the Downloads tab. Tab right-click: clear list,
  open `chrome://downloads`.
- **Spaces:** card per Space tinted with its theme's primary colour; rename, emoji picker, theme picker, drag to
  reorder (bottom bar follows), **⋯** (Change Icon, Theme…, Unload, Unload All Other, Create, Delete); **+**
  opens the Create-a-Space form. Panel widens to fit the cards.
- **History:** last 120 days by day, 100 rows a page (scroll loads more). Filter: when, sort (date, site, most
  visited, last visited), source (history / recently closed tabs incl. auto-closed ones), profile (once a Space
  profile exists; default = active Space's). Click opens in a new tab; ⌘/Ctrl- or middle-click opens in background
  and keeps the Library open. Tab right-click: clear by range (hour, 12 h, today, week, month, all), open
  `chrome://history`.
- Tabs on the right: panel slides from the right; bottom bar reversed so the Library button sits under the back
  button (#542).
- Reduce motion: no slide; no download animation.
- **Download animation:** icon flies from the last click to the Library button, else the toolbar downloads button,
  else (compact mode hiding the sidebar) a tile with the Library icon at the sidebar-side bottom corner.
- Still Chromium's: Mac menu items (History > Show Full History, Tools > Downloads), ⌥⌘L and the app menu run
  Chrome's commands and open `chrome://history` / `chrome://downloads` (audit LB1 not done).
- Settings: no Koan settings row. Flags `koan-library`, `koan-download-animation` in chrome://flags; pref
  `koan.downloads.download_animation` has no UI.

## Tech

- **Model:** Koan widget, upstream data ([audit 3 §3.1](../upstream/split-glance-library-media.md)). No hook patch for
  the panel itself; REBASE rows "Library panel / where the sidebar is / History / closed tabs / Downloads /
  reordering Spaces / swipe's scroll capture" (all "no patch") list the upstream APIs to re-check on rebase.
- `KoanLibraryController` (`koan_library.h`, `koan_library_controller.cc`): per window, owned by
  `KoanBrowserViewController`. `TYPE_CONTROL` child widget over `GetArea()` = contents container ∪ sidebar
  (`VerticalTabStripRegionView`). `IsAvailable()` = `features::IsLibraryEnabled()` + normal type + not OTR.
  Spring 450 ms; width eases 300 ms via a layer clip (`GetLibraryClip`), widget bounds change once per switch
  (#730). Widget kept 30 s after close (`kCleanupDelay`), `KeepAlive()` holds it while a confirm dialog is up,
  `KeepOpenWhile()` for background opens. Esc accelerator registered while open. `CreateLibraryButton()` used by
  `koan_workspaces.cc`. Swipe API `StartSwipe/SwipeTo/EndSwipe` driven by `koan_swipe_edge_actions.*`.
- `koan_library_motion.*`: sidebar/panel choreography (`GetLibraryMotion`, Zen's `min(1, progress*3)`).
- `koan_library_view.*`: shell, side tabs, `KoanLibraryRow`, `KoanLibraryPill`, `KoanLibraryMenu`, confirm dialog,
  `IsDeletingHistoryAllowed()`. `koan_library_ui.*`: sizes (`kSideWidth` 110, `kSectionWidth` 308), radii via
  `look::ScaleRadius`, `LibrarySection` enum. `koan_library_icons.*`: painted section icons.
  Colours: `koan/browser/ui/color/koan_color_id.h`; child widget keeps the window's scheme via
  `KoanThemeController::AdjustChildColorKey()`.
- Sections (`koan_library_sections.h`):
  - `koan_library_downloads.cc`: `AllDownloadItemNotifier`, rows keyed by GUID, retry via
    `DownloadUrlParameters` + `DownloadSource::RETRY`, previews ≤20 MB decoded out of process (`data_decoder`),
    few at a time (#449). `ShowWarning()` → `DownloadToolbarUIController::OpenSecuritySubpage` if toolbar drawn,
    else `chrome://downloads`.
  - `koan_library_history.cc`: `HistoryService::QueryHistory` (`kHistoryDays` 120, `kPageSize` 100),
    `TabRestoreService` + `koan.tabs.auto_closed` for closed tabs, `BrowsingDataRemover` for clear / forget site,
    per-profile filter via `koan/browser/containers/koan_history_profiles.h` (#474, gated by
    `koan.workspaces.separate_history`).
  - `koan_library_spaces.cc`: thin view over `KoanWorkspaceController` (`MoveSpace()` → `MoveGroupTo`);
    card drag maths in `koan_library_logic.*` (`DropSlot`, `CardShift`, also `FormatUrl`, `SiteOf`).
- Prefs (`koan_prefs.h`): `koan.library.last_section` (default "history"), `koan.library.history_closed_tabs`,
  `koan.downloads.download_animation` (true). Features: `kKoanLibrary`, `kKoanDownloadAnimation` (both on).
- Download animation: `KoanDownloadAnimation` observes `DownloadManager::OnDownloadCreated`; last press from a
  root-view pre-target handler or `OnPagePressed()` (fed by `KoanWindowDragController`'s page mouse callback);
  arc/timing in `koan_zen_download_animation.*`.
- Hook patches:
  - `download_toolbar_ui_controller.cc.patch`: `ShowPendingDownloadStartedAnimation` returns early when
    `koan::ShowsDownloadAnimation()`; `OnBubbleAnchorAssembled` anchors the bubble to the URL pill when the toolbar
    is hidden (shared with [url-bar](url-bar.md)).
  - `download_prefs.cc.patch`: `download_bubble.partial_view_enabled` default false.
- Keys: `koan_shortcut_table.cc` (`kLibrary`, `kLibraryHistory`, `kDownloads`), run in `koan_shortcuts.cc`
  (high priority on macOS to beat menu key equivalents); Mac menu shows Koan's key on Chrome's Downloads item
  (`koan_main_menu_mac.mm` `kRelocated`).
- Tests: `koan_library_logic_unittest.cc`, `koan_library_motion_unittest.cc`, `koan_zen_logic_unittest.cc`
  (animation); browser test `KoanSpaceHistoryBrowserTest.LibraryFilterActsOnOne`; e2e `scripts/e2e/library.mjs`,
  `library_history.mjs`, `library_downloads.mjs`, `download_animation.mjs`, `tabs_right_rtl.mjs`; Mac user flows
  UF-SW-6/7 (`.agents/notes/architecture/user-flows.md`).

## Decisions

- 2026-11-02: Library is a child widget covering the page, not moving it aside (Chromium's page is a native surface); data from Chromium services, Spaces a thin view. https://github.com/koan-browser/koan/pull/64 (https://github.com/koan-browser/koan/issues/43)
- 2026-11-02: Never set open-when-complete; held-back downloads go to Chrome's warning (bubble or `chrome://downloads`). https://github.com/koan-browser/koan/pull/64
- 2026-11-02: Zen's download animation replaces Chrome's download-started arrow (hook early return). https://github.com/koan-browser/koan/pull/66
- 2026-11-05: Partial download bubble off by default; bubble anchors to the URL pill with the toolbar hidden. https://github.com/koan-browser/koan/pull/163
- 2026-11-05: Mac keys follow Zen: ⌘J Downloads, ⌘Y / ⌘⇧H History, registered at high priority. https://github.com/koan-browser/koan/pull/90
- 2026-11-11: Swiping past the first Space opens the Library (Zen edge action). https://github.com/koan-browser/koan/pull/284
- 2026-11-24: Download previews small and decoded a few at a time; only dimmed rows get a layer. https://github.com/koan-browser/koan/pull/449, https://github.com/koan-browser/koan/pull/448
- 2026-11-27: History filter per Space profile; forget acts on the shown profile. https://github.com/koan-browser/koan/pull/525, https://github.com/koan-browser/koan/pull/583
- 2026-11-29: Tabs on the right reverse the bottom bar so the Library button sits under the back button. https://github.com/koan-browser/koan/pull/545
- 2026-11-29: History and Downloads page in 100 rows on scroll. https://github.com/koan-browser/koan/pull/608
- 2026-12-03: Width eases with a layer clip; widget bounds change once per section switch. https://github.com/koan-browser/koan/pull/730

## Open questions

- One stale frame on section switch with tabs on the right (Mac). https://github.com/koan-browser/koan/issues/733
- Home / End don't jump in History and Downloads lists. https://github.com/koan-browser/koan/issues/637
- Untracked (no issue found): audit LB1 (redirect `IDC_SHOW_HISTORY` / `IDC_SHOW_DOWNLOADS` to the Library), LB4 (Koan's own Keep / Delete for held-back downloads), LB11 (leak detector).
