# Pinned tabs and Essentials

> Status: not on the new base; old build only, see develop history; new base: [pinned-tabs](pinned-tabs.md) · Platforms: macOS, Linux · Updated: 2026-12-06
> Code: `src/browser/ui/views/koan_pinned*`, `src/browser/ui/views/koan_essentials*`, `src/browser/ui/views/koan_stored_tab.*`, hook patches below
> Related: [sidebar-tabs](sidebar-tabs.md), [spaces](spaces.md), [space-profiles](../upstream/space-containers.md), [folders](folders.md), [glance](glance.md), [split-view](split-view.md), [window-sync](window-sync.md), [session-restore](session-restore.md), [url-bar](url-bar.md), [upstream audit §5](../upstream/split-glance-library-media.md), [Zen behaviour](../research/zen/behaviour/essentials-and-pinned.md), [phase 2 research](../research/phase2-workspaces-essentials.md)
> **Current build, before the 2026-12-05 rethink: evidence of what was built and what went wrong, not the spec.**
> The feature is redesigned from scratch ([roadmap](../product/roadmap.md)); Zen parity was dropped on 2026-11-21.
> New shell: [pinned-tabs](pinned-tabs.md).

Zen's two kinds of pinned tab. **Essentials**: tiles at the top of the sidebar, shared by the Spaces of a profile.
**Pinned tabs**: rows in one Space's pinned section, above the separator. Both remember a pinned URL and survive
close, Clear and restarts. Koan has them because they are Zen's core "tabs you keep" model.

## Product

- Essentials: square tiles, up to 4 per row, max 12 per profile grid; shown in every Space of that profile. Profile-specific
  grids are Zen's `separate-essentials`, on by default; off = one grid for all Spaces.
- Pinned tab: belongs to its Space, sits between Space header and separator; unpinned it goes below "+ New Tab".
- Pinned URL: set on pin. Away from it, a slash after the icon offers "Back to pinned url"; ⌘-click first moves the current page to a new tab.
- Closing (⌘W, close button, middle click) never closes by default: Zen's "reset, unload, switch". Six Zen behaviours selectable.
  An already unloaded pinned tab (not an Essential) closes from its close button.
- Never touched by Close Other Tabs, Close Tabs Below, Back-with-no-history close, Clear (⌘⇧K), freezing, auto-close.
- Keeps its site: another host typed in its URL bar opens a new tab; a link to another host opening a new tab goes to Glance. Both toggleable.
- Duplicate of either kind = normal tab of the active Space without pinned URL (Zen Z39; Chromium would make another pinned tab).
- A split view is one unit: pin/unpin/Essentials ops and drags take both tabs; a split is never half pinned.
- Same Essentials and pinned tabs in every synced window ([window-sync](window-sync.md)).
- Differs from Zen: grid column count is width-based capped at 4; Zen's tile-count rule (6 or 9 tiles -> 3 per row, 5 ->
  25 %) is not ported. Selected tile is plain white, no favicon-colour glow (`essentials-favicon-bg` off). Promo drop
  zone is bigger than Zen's (whole sidebar top above the Space header's middle).

## Flow

| Action | Mac | Linux |
|---|---|---|
| Pin / unpin to Space | ⌘⇧D, tab menu Pin / Unpin | Ctrl+Shift+D |
| Close (runs close behaviour) | ⌘W | Ctrl+W, Ctrl+F4 |
| Reset to pinned URL | reset button, tab menu; shortcut "Reset Pinned Tab to Pinned URL" (unbound by default) | same |

- Tab menu (before Pin): "Add to Essentials" with "n / 12" (greyed when the tab's profile grid isn't shown or full; a split
  counts 2) or "Remove from Essentials"; "Change Label…" (not on Essentials or icons-only sidebar), "Change Icon…" (emoji
  picker); "Unload" after Pin. Essentials hide Pin and Close Tab. At the end, for one pinned tab/split: "Edit Pinned URL"
  submenu (Replace with Current URL, Edit…) and "Reset Pinned Tab" ("Essential" wording for Essentials).
- Loaded pinned tab shows Zen's dash ("Unload and switch to tab") instead of close on hover.
- Double-click a row label renames (pref `koan.tabs.rename_tabs`); toasts in Zen's wording (renamed, URL replaced / updated / invalid).
- Drag: section under the pointer decides. Above separator = pinned (keeps or takes pinned URL), below = normal (forgets it);
  onto grid = Essential, tiles open a gap; out of grid = pinned or normal by section. Empty grid: Zen's "Add to Essentials"
  promo appears on drag. Another profile's tab dropped on the grid bounces with a toast. 13th refused. Esc cancels; no tear-off.
- Keyboard / extension moves (⌃⇧PgUp/PgDn, `tabs.move`) never pin or unpin. Extension `tabs.update({pinned})` makes an Essential.
- ⌘1–9 and Ctrl+Tab count only shown Essentials; picking a hidden one elsewhere switches to its profile's first Space.
- Essential playing audio keeps favicon, 16px speaker badge top-right; click toggles mute without selecting.
- Command palette: Pin / Unpin Tab, Add to / Remove from Essentials ([command-palette](command-palette.md)).
- Settings > Tab Management > Pinned Tabs: close behaviour, restore to pinned URL on startup (off), profile-specific
  Essentials (on), other sites from URL bar in new tab (on). Glance group: links to other sites in Glance (on).
- No agent / `koan` CLI surface for pinning.

## Tech

- **Model**: Essentials = Chromium pinned tabs (`PinnedTabCollection`, outside every group, valid in any focused group,
  so shown in every Space). Space-pinned tabs are NOT Chromium-pinned: ordinary tabs at the top of the Space's group,
  flagged `KoanTabState::pinned_in_space`, kept in place by `KoanPinnedTabController::Normalize()`. Upstream pin/unpin
  always ungroups and exits focus mode on the active tab; Koan heals after (`SetEssential` reads the Space first).
  Detail and PN verdicts: [upstream audit §5](../upstream/split-glance-library-media.md) (dated 2026-11-05; PN1, PN2,
  PN4 fixed since, per REBASE rows and ZEN_PARITY).
- **The check every feature uses**: `koan::IsPinnedForUser()` (`koan_pinned.h`), never `TabInterface::IsPinned()` for
  "leave pinned tabs alone". REBASE.md has the `git grep IsPinned` diff routine for each rebase.
- `KoanPinnedTabController` (`koan_pinned_tabs.{h,cc}`, ~2100 lines), one per window, owned by `KoanBrowserViewController`:
  pin/unpin, Essentials (`kMaxEssentials = 12`, counted per grid), drops (`DropInEssentials`, `DropEssentialInSpace`,
  `DropTabsInSpace`, called by `koan_tab_drag`), close behaviour, reset/replace/edit, rename, icon, unload, `SetSyncedPin` for window sync.
- `KoanTabState` on the WebContents: `pinned_url`, `pinned_in_space`, `reset_pending`, `custom_title`, `custom_icon`;
  serialized to session extra data key `koan.pinned_tab` (`koan_session_data.h`); `OnRestoringPinnedTab` is the restore hook.
- Without session restore: Space-pinned tabs stored per Space in `koan.workspaces.list` as `StoredTab` (`koan_stored_tab.h`); Essentials from Chromium's list.
- Grid: `koan_essentials.{h,cc}` (column cap, eased height, empty-grid width, compact reveal keeps the grid, drag gap,
  tile paint). Profile grids: `koan_essentials_profiles.{h,cc}` (#479). Promo + drop line views: `koan_essentials_promo.{h,cc}`.
  Audio badge: `koan_essentials_audio.{h,cc}` (pure) + `koan_essentials_audio_badge.{h,cc}` (view). Row decoration
  (reset button, unload dash, rename, icon picker): `koan_pinned_tab_views.{h,cc}`. Host rules: `koan_pinned_site.h`
  (pure). Pinned-tab Glance: `koan_pinned_glance.cc`, owned by [glance](glance.md). URL bar rule: `koan_url_bar_controller.cc`.
- Prefs (`src/browser/koan_prefs.h`): `koan.pinned_tabs.close_shortcut_behavior` (`reset-unload-switch`),
  `koan.pinned_tabs.restore_to_pinned_url` (false), `koan.workspaces.separate_essentials` (true), `kOpenPinnedInNewTab`
  (true), `kGlanceOpenPinnedExternalLinks` (true), `koan.tabs.rename_tabs` (true). Settings rows in `src/browser/ui/webui/koan_settings_rows.cc`.
- Feature `kKoanPinnedTabs` (default on, `chrome://flags#koan-pinned-tabs`).
- Freezing / Memory Saver exemption: `PageLiveStateDecorator::SetIsPinnedTab` set from the user's pin, composed with the agent lease (`koan_agent_lease.h`).

Hook patches (all `patches/chrome/browser/...`):

| Patch | Hooks |
|---|---|
| `ui/browser_commands.cc` | `CloseTab` -> `HandleCloseTabCommand`; `DuplicateTabAt` -> `OnTabDuplicated` |
| `ui/tabs/tab_data.cc` | `AdjustTabData`: custom label/icon, no throbber |
| `ui/tabs/tab_strip_model.cc` | `GetTabsClosedByCommand` asks `IsPinnedForUser` (shared file with spaces, menus) |
| `ui/browser_live_tab_context.cc` | reopened tab keeps `koan.pinned_tab` data (shared session-data hook) |
| `ui/views/tabs/common/tab_view.cc` | `OnTabViewCreated` (reset button, audio badge), `OnTabViewColorsChanged` (unload dash), tile stays a tile on hover |
| `ui/views/tabs/common/tab_strip_collection_controller.cc` | close button / middle click -> `HandleTabCloseRequest` |
| `ui/views/tabs/common/tab_view_vertical_layout.cc` | `HidesTabAlertIndicator` on tiles |
| `ui/views/tabs/common/vertical_tab_style_views.cc` | tile paint via `PaintSidebarTab` -> `PaintEssentialsTile` |
| `ui/views/tabs/common/pinned_tab_container_view.cc` | grid collapse state |
| `ui/views/tabs/common/pinned_tab_container_view_vertical_layout.cc` | column cap, layout bounds, drag gap order, hidden other-profile tiles |
| `ui/views/tabs/common/tab_strip_view_layout.cc` | grid eased height / min height (shared with Space header, sidebar rows) |
| `ui/layout_constants.cc` | tile height / radius |
| `ui/omnibox/chrome_omnibox_client.cc` | pinned tab keeps its site (URL bar), shared with [url-bar](url-bar.md) |
| `chrome_content_browser_client.cc` | `CanCreateWindow`: cross-site link -> Glance, shared with [glance](glance.md) |

Relied on, not owned: `components/performance_manager/freezing/*` patches (freezing exemptions), `src/browser/koan_tab_hooks.cc` `ShouldCloseTabOnBack` (no patch).

Tests:
- Unit (`koan_unittests`): `KoanPinnedSiteTest`, `KoanEssentialsAudioTest`, `KoanStoredTabTest`, `KoanSpaceDragLogicTest.*` (gap, promo zone, tile image).
- Browser (`koan_browsertests`): `KoanEssentialsDropBrowserTest` (8), `KoanEssentialsProfilesBrowserTest` (7); pinned
  cases also in `koan_sidebar_transitions`, `koan_session_restore`, `koan_crash_restore`, `koan_window_sync`, `koan_tab_management`.
- e2e: `scripts/e2e/pinned.mjs` (full feature, Mac native-menu steps skip), `essentials_audio.mjs`. Mac video flows:
  `scripts/mac/video/flows/{essentials,essentials_drag,pin_drag}.mjs`.

## Decisions

- 2026-10-20: Essentials are tiles, up to 4 across, via a column cap on upstream's pinned grid. https://github.com/koan-browser/koan/pull/50
- 2026-10-22: Essentials = Chromium pinned tabs; Space-pinned tabs = Koan state on grouped tabs (only model upstream allows: a pinned tab can't be in a group); Zen close behaviour default reset-unload-switch. https://github.com/koan-browser/koan/issues/38, https://github.com/koan-browser/koan/pull/59
- 2026-11-05: pinned section sits above separator and "+ New Tab", like Zen. https://github.com/koan-browser/koan/issues/137, https://github.com/koan-browser/koan/pull/150
- 2026-11-10: pinned tab keeps its site: other host from URL bar -> new tab, cross-site new-tab link -> Glance. https://github.com/koan-browser/koan/issues/74, https://github.com/koan-browser/koan/pull/208
- 2026-11-10: Duplicate of a pinned tab or Essential is a normal tab (Z39). https://github.com/koan-browser/koan/pull/214
- 2026-11-10: any tab renamable (double-click, Change Label…). https://github.com/koan-browser/koan/issues/82, https://github.com/koan-browser/koan/pull/215
- 2026-11-10: Essentials promo drop zone, larger than Zen's. https://github.com/koan-browser/koan/issues/76, https://github.com/koan-browser/koan/pull/224
- 2026-11-10: same Essentials and pinned tabs in every window; one live page per tab. https://github.com/koan-browser/koan/issues/75, https://github.com/koan-browser/koan/pull/248
- 2026-11-11: no tab tear-off from the sidebar; Zen's Essentials drop rules (fixed a drop crash). https://github.com/koan-browser/koan/pull/302
- 2026-11-12: Essential keeps favicon with audio; Zen's clickable badge, Chromium's indicator hidden on tiles. https://github.com/koan-browser/koan/pull/314
- 2026-11-12: drop section under the pointer decides pin / unpin / leave Essentials. https://github.com/koan-browser/koan/issues/356, https://github.com/koan-browser/koan/pull/357
- 2026-11-13: Koan's own in-window drag; Zen's gap in the grid. https://github.com/koan-browser/koan/issues/372, https://github.com/koan-browser/koan/issues/380, https://github.com/koan-browser/koan/pull/382
- 2026-11-27: profile-specific Essentials, on by default; 12 counted per grid. https://github.com/koan-browser/koan/issues/479, https://github.com/koan-browser/koan/pull/510

## Open questions

- Sync Spaces, pinned tabs and Essentials between Macs without a Google account. https://github.com/koan-browser/koan/issues/484
- Zen's tile-count column rule not ported (no issue; unverified whether deliberate).
- Mac pass on drag, promo, gap, audio badge still marked pending in ZEN_PARITY (no issue).
