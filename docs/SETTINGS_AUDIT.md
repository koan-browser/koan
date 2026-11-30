# Settings audit

Does every row of the one Settings page (`chrome://settings`: Koan's panes,
then Chromium's sections) do what it says in Koan? For each row: the pref and
every reader, whether a change applies at once to every window, new windows
and after a restart, whether the control shows the real value, its dependent
rows, and whether its label matches the behaviour and Zen 1.24b's
(`zen-preferences.ftl`, `prefs/*.yaml`). A row that silently did nothing was
fixed, hidden or made to say so.

## Visual rows

The e2e suite `scripts/e2e/settings_effects_visual.mjs` (in the Mac suite,
`scripts/mac/suite/e2e.list`) changes each row through the settings page's
own control, checks the effect in the window (UI DevTools) or in a page
(CDP), and puts the row back. "Skip" means the effect can't be seen from
UI DevTools or CDP on macOS. Native fullscreen for the layout rows is
#311's (`fullscreen_multiple`, `fullscreen_single`); this suite checks the
bookmarks bar there.

All profile prefs here are read from the original profile, so private
windows follow the same settings (`settings.mjs` checks compact mode in a
private window). A pref is read again whenever a window is created, so new
windows and restarts follow it. The suite checks that for tabs on the right
in a new window.

| Row | Pref | Readers | Live? | What was wrong | Fixed in | Test |
|---|---|---|---|---|---|---|
| Look | `koan.look.style` (local state) | `koan_look_controller.cc` (`LookController`, a pref observer that re-themes every profile's windows); the `look::IsShadcnStyle()` callers | Yes, every window; the font only after a restart (the description says so) | The group's description said Zen's look was the default. It is shadcn's (#296) | This PR (text) | `Look:` |
| Mode | `koan.look.mode` (local state) | `AdjustColorProviderKey()` (shadcn only, not in private windows) | Yes | Did nothing in the Zen look, but stayed enabled there | This PR: greyed out in the Zen look (`Row::look`) | `Mode:`, `...greys out the shadcn colour rows` |
| Base colour | `koan.look.base` (local state) | `LookController::Reload()` → shadcn tokens | Yes | Same as Mode | This PR | `Base colour:` |
| Accent colour | `koan.look.accent` (local state) | as Base colour | Yes | Same as Mode | This PR | `Accent colour:` |
| Paste a theme | `koan.look.custom_css` (local state) | `look::ParseThemeCss()` (the handler refuses CSS without a token) | Yes | Same as Mode | This PR | `Theme:` |
| Browser Layout | `koan.single_toolbar` | `KoanCompactModeController` (observer → `UpdateActiveSoon()`), `InitialSidebarCollapsed()`, `KoanLoadingIndicator` (on layout) | Yes; the cards follow Ctrl+Alt+B | Windowed: nothing. macOS fullscreen: the top toolbar never showed with Sidebar and Top Toolbar | Fullscreen: #311 | `Layout:` (windowed) |
| Enable compact mode | `koan.compact_mode.enabled` | compact controller, `koan_content_card.cc` (borderless fullscreen), `InitialSidebarCollapsed()` | Yes; the checkbox follows ⌘S | Nothing | | `Compact mode:` |
| What compact mode hides | `koan.compact_mode.hide` | compact controller (`PrefHidesSidebar/Toolbar()`), `InitialSidebarCollapsed()` | Yes | Windowed: nothing (with Only Sidebar every choice hides the sidebar, as the note says). macOS fullscreen: as Browser Layout | Fullscreen: #311 | `What compact mode hides:` (all three, and Only Sidebar) |
| Flash popup | `koan.compact_mode.toolbar_flash_popup` | compact controller, on each tab selection | Yes | Nothing. (Zen also skips the flash while a Glance animates; Koan doesn't: minor) | | `Flash popup:` |
| Background tab toast | `koan.compact_mode.show_background_tab_toast` | compact controller, on each inserted tab | Yes (Zen reads it once at startup) | Nothing | | `Background tab toast:` |
| Show the bookmarks bar | `koan.bookmarks_bar.show` | `bookmark_bar_controller.cc.patch` (observer; original profile); `KoanCompactModeController::docked_bookmarks_bar_height()` (Only Sidebar); `BrowserView::IsBookmarkBarVisible()` (fullscreen hook) | Yes, every window | **With Only Sidebar (the default layout) the bar never showed**: it is in the top container, which that layout kept out of the window. Zen shows it in a 34 px top bar above the page then (`vertical-tabs-topbar.inc.css`, `zen-has-bookmarks`). In macOS fullscreen upstream hid it until AppKit revealed the toolbar. ⇧⌘B did nothing (its View menu item was hidden, and its command switched Chromium's ignored pref) | This PR: with Only Sidebar (and compact mode with it) the top container stays, shifted up so only the bar shows, docked above the page beside the sidebar, the card below it; shown in macOS fullscreen in both layouts (`browser_view.cc.patch`); ⇧⌘B and View > Always Show Bookmarks Bar switch Koan's setting, the menu's check mark follows it (command policy, `browser_native_widget_mac.mm.patch`). The new tab page behaves as every page. Zen differences: in compact mode with Only Sidebar Zen hides its top bar until the top edge; Koan keeps the bar docked. While the URL bar floats (the top container is its card) the bar is out of sight | `Bookmarks bar:` (both layouts, compact, macOS fullscreen; ⇧⌘B through the menu bar) |
| Show New Tab Button on Tab List | `koan.tabs.show_newtab_vertical` | `KoanSidebarTabsController::UpdateNewTabRow()` (observer) | Yes | Nothing | | `Show New Tab Button:` |
| Move the new tab button to the top | `koan.view.show_newtab_button_top` | sidebar tabs (the row, `OpenNewTab()`), `koan_workspaces.cc` (new tab index) | Yes | Nothing. It stays enabled with the button hidden, as in Zen | | `Move the new tab button to the top:` |
| Tabs on the right | `koan.tabs.on_right` | compact controller `OnTabsOnRightChanged()` (re-activates, lays out again) | Yes, new windows too | Nothing | | `Tabs on the right:` (also a new window) |
| Translucent window | `glass_frame.enabled` (local state, Chromium's) | `GlassFrameService` (observer; `glass_frame_service.cc.patch`: every window) | Yes | Nothing found | | Skip: the blur is an NSVisualEffectView, not a view |
| Allow dragging the window from web pages | `koan.view.drag_window_from_content` | `KoanWindowDragController`, on each press | Yes | Nothing | | `Window dragging:` |
| Haptic feedback | `koan.haptic_feedback` (local state) | `koan_haptics_mac.mm`, on each tick | Yes | Nothing | | Skip: nothing to observe |
| Dark theme style | `koan.theme.dark_style` | `KoanThemeController` (observer) | Yes | **Did nothing in the shadcn look (the default)**: Space themes, and so their dark styles, are the Zen look's (`KoanThemeController::IsEnabled()`), but the row stayed enabled | This PR: greyed out in the shadcn look, with a note | `...the Zen-only Dark theme style is greyed out`; the colours: skip (need a Space theme, set from a native menu on macOS) |
| Enable Glance | `koan.glance.enabled` | renderers: the switch when a process starts, then pushed on a change (`koan_renderer_switches.cc`, `koan::UpdateRendererSettings()`); `IsGlanceOn()` (each click), `koan_pinned_glance.cc` | Yes, in open pages too (#326) | The row didn't say that turning it on needed new pages. **Mac run:** not even the next page had it: content's spare renderer process, started before the change, kept the old switches. Then (#326) open pages kept the old value | Note (#312), then the spare dropped on a change (fix/settings-visual-e2e); #326: pushed to every renderer process, no note | `Glance:`, `KoanGlanceSettingsBrowserTest.*` |
| Trigger method | `koan.glance.activation_method` | renderers, as Enable Glance; `FallbackDisposition()` | Yes, in open pages too (#326) | **Mac run:** the next page kept the old trigger (the spare renderer, as above); open pages kept it until reloaded in a new process | fix/settings-visual-e2e; #326 (pushed, no note) | `Trigger method:` |
| Open links from Essentials and pinned tabs to other sites in Glance | `koan.glance.open_essential_external_links` | `OpenNewTabInGlance()`, on each link | Yes | Nothing | | `Pinned tabs' links to other sites:` |
| Open "Search for" in Glance | `koan.glance.enable_contextmenu_search` | `OnContextMenuCommand()` | Yes | Nothing found | | Skip: the context menu is a native NSMenu on macOS |
| URL bar: Behavior | `koan.urlbar.behavior` | `KoanUrlBarController::Behavior()` (each open), compact controller (observer) | Yes | Nothing | | `URL bar Behavior:` (all three) |
| Open the URL bar instead of a new tab page | `koan.urlbar.replace_newtab` | `OpenForNewTab()`, `OpenOnStartup()`, `SuppressesDefaultUrlBarFocus()` | Yes | Nothing | | `Replace new tab:` |
| Show the copy URL button | `koan.urlbar.show_copy_url` | `KoanSidebarNavView::UpdateUrl()` | **Was not live**: the button changed only at the next navigation or tab switch | This PR: the view observes the pref | `Copy URL button:` |
| Glass URL bar | `koan.look.acrylic_urlbar` (local state) | `KoanUrlBarController::UpdateGlassCard()` (observer) | Yes | Only the floating card is glass (not the URL bar in the top toolbar, nor in the pill); the row didn't say so | This PR: note | `Glass URL bar:` (reads `KoanUrlBarCardFill`'s new `Glass` property) |
| New tab page | `koan.newtab.page` | `search.cc.patch` → `GetNewTabPageURL()`, each new tab page | New tabs | Nothing | | `New tab page:` |
| Show the active Space's theme | `koan.workspaces.tint` | `KoanThemeController` and `KoanWorkspaceController::OnTintPrefChanged()` (observers) | Yes | **Did nothing in the shadcn look**, as Dark theme style | This PR: greyed out in the shadcn look, with a note | `...where the Space theme row is greyed out` |

### Not covered here

- The window's own colours for the look rows: `look.mjs` reads frame dumps,
  which only Linux's headless Ozone makes. (`look.mjs` still expects Zen's
  look as the default, and isn't in the Mac suite.)

## Behaviour and Chromium rows

Audited 2026-11-12 (fix/settings-audit-behaviour). "e2e" is
`scripts/e2e/settings_effects_behaviour.mjs` unless named otherwise; every
row there is changed through the page's own control. "Mac only" steps need
the macOS suite's test_helper extension; "real input" steps need the Mac
bench's keypress tools (`KOAN_INPUT=real`).

### Koan's rows

| Row (pane > group) | Pref (where) | Readers | Live / new windows / restart | Was broken? | Fix | Checked by |
|---|---|---|---|---|---|---|
| Check for updates (Look and Feel > Updates) | `koan.updates.check_enabled` (local state) | `koan_updates.cc` `Updater::CanCheck`, observed (`ScheduleCheck`) | live; browser-wide | Yes: an "Update Available!" found before the check was turned off still showed at the next start | the notice waits while the check is off (`ShowPending`) | e2e round trip; effect needs a newer release (skipped; a test build reads a local manifest, USAGE "Updates"), `koan_update_logic_unittest`, `koan_update_source_unittest` |
| When a new version is out (the Mac, and the Linux Flatpak): automatically download and install, or let me choose | `koan.updates.auto_install` (local state, default on) | `UpdateInstaller::TakeUpdate` and `OnSettingsChanged` (`koan_update_installer.cc`), `FlatpakInstaller::Decide` and `OnSettingsChanged` (`koan_flatpak_installer.cc`), a `PrefChangeRegistrar` in `koan_updates.cc` | at once: "let me choose" stops a download and asks, "automatically" starts the one waiting for Update; turning Check for updates off stops a download (a staged update stays ready) | No | - | `koan_update_install_logic_unittest` (`FlowAsksFirst`, `FlowFollowsTheInstallMode`, `FlowStopsWhenChecksAreTurnedOff`); effect needs a release (Mac test plan on #550; the Flatpak: #638's test on a local repository) |
| Show a notification after Koan was updated | `koan.updates.show_update_notification` (local state) | `Updater::Start` (once per launch, as Zen's `checkForZenUpdates`) | next launch of a new build, which is when it can show | No | - | e2e round trip; effect needs a new build (skipped) |
| Close tab and switch to its owner tab ... when going back with no history (Tab Management > Workspaces) | `koan.tabs.close_on_back_with_no_history` | `koan::ShouldCloseTabOnBack` (back_to_opener patch, read each time); `KoanShortcutController` refreshes Back's enabled state on change, per window | live in every window; Zen's label and default (on) | No | - | e2e: Back enabled/disabled live, Back closes the child and shows its opener (Mac too: the sidebar's Back button); `tab_management.mjs` (Linux) |
| Ignore Pending tabs when cycling with Ctrl+Tab | `koan.tabs.ctrl_tab_skip_pending` | `KoanShortcutController::CycleTabs` (read per key) | live | **Yes, on macOS:** a real Ctrl+Tab / Ctrl+Page Down is one of Chrome's reserved commands there, which `prePerformKeyEquivalent` runs before normal-priority accelerators, so Koan never saw the key and both Ctrl+Tab rows (and Koan's recently-used walk) did nothing with a real keyboard. CDP keys take the views path, where Koan comes first, so the e2e passed | the cycling keys are registered high priority on macOS (`koan_shortcuts.cc`), guarded by `KoanShortcutTable.TabCyclingKeysAreReservedOnMac` | e2e (Mac only): skips the unloaded tab; real Ctrl+Page Down / Ctrl+Tab (real input) |
| Ctrl+Tab cycles within Essential or Workspace tabs only | `koan.tabs.ctrl_tab_within_kind` | `CycleTabs` | live | Yes, on macOS (as above) | as above | e2e (Mac only): stays among the Essentials, wraps within the Space; real keys; `tab_management.mjs` |
| Ctrl+Tab note ("Ctrl+Tab will cycle by recently used order, as it is enabled above ...") | shown while the row's pref and Chromium's `browser.ctrl_tab_mru` are on | `KoanSettingsHandler` observes both | live | No (the note's pref was named by string: now `::prefs::kCtrlTabMru`, so a rename breaks the build). #685: it named Chromium's Appearance; the row it means is now right above | symbol | e2e: Chromium's row on → Ctrl+Tab goes to the tab shown before, and the note shows; off → it goes |
| When closing a tab, switch to the most recently used tab | `koan.tabs.select_recently_used_on_close` | `koan::PickRecentlyUsedTab`, `koan::HandsOverToRecentlyUsedOnClose` (tab_strip_model patch; `KoanPinnedTabController::SelectAnotherTab`) | live | **Yes** (found by the Mac run, 2026-11-12): upstream's opener rules come first, and upstream keeps the openers while the user switches between tabs of one opener (every tab opened in a window gets its active tab as opener), so "a tab the opener opened" picked the neighbour over the tab used last. Also the tab right after the closing one could never be picked (an empty `gfx::Range` at the block's end counts as contained) | the opener rules are skipped once the closing tab was left or opened in the background (Zen's owner rule); the candidates' range check fixed; the Space's empty tab is never picked | e2e (Mac: shown by sidebar clicks, closed through test_helper): on → the tab shown before, off → the neighbour; `koan_tab_management_browsertest` (also the extension API's close) |
| Go from the last Space to the first (and back) | `koan.workspaces.wrap_around_navigation` | `KoanWorkspaceController::WrapsAround` (shortcuts, wheel, swipe, Space drag) | live | No | - | e2e: Next/Previous Space wrap on, stop off |
| Natural scrolling | `koan.workspaces.natural_scroll` | `SwipeAmount`, `OnSpaceWheel` | live | No | - | e2e (not on macOS: needs native wheel events) |
| Key to hold to switch Spaces with the mouse wheel | `koan.workspaces.scroll_modifier_key` | `IsSpaceScrollModifierDown` | live | No | - | e2e round trip (each option); effect: `koan_space_navigation_unittest` |
| Keep history apart for each profile (#474) | `koan.workspaces.separate_history` | `koan_space_history.cc`: the omnibox filter and the tab matcher (read per keystroke), the Library's profile filter (read when the History section is shown) | live; the Library on its next opening | New | - | `koan_space_history_browsertest` (on and off); Linux and Mac hand steps (`scripts/mac/steps/space_history.md`) |
| Bookmarks per Space | `koan.bookmarks.per_space` | `KoanBookmarkSpaces::FilterFor` (the bookmarks bar, bookmark menus, URL bar suggestions), `RebuildsBookmarkMenuOnOpen` (macOS Bookmarks menu), the bubble's Spaces row and the context menu's Spaces… | live: every window's bar lays out again; menus and suggestions on their next opening | No (new, #480) | - | `KoanBookmarkSpacesBrowserTest.SettingOffShowsEverything` |
| Restore pinned tabs to their originally pinned URL on startup (Pinned Tabs) | `koan.pinned_tabs.restore_to_pinned_url` | `koan_pinned_tabs.cc` (session restore of each pinned tab) | next start, as it says; with On startup other than "Continue", pinned tabs come back at their pinned URL anyway (`ZEN_PARITY.md`) | No | - | e2e (Mac only): two restarts, on and off |
| Enable profile-specific Essentials (Pinned Tabs, #479) | `koan.workspaces.separate_essentials` | `KoanWorkspaceController::ComputeEssentialsProfiles()` (pref observer → `ScheduleUpdate()`), then the grid's layout, `KoanPinnedTabController` (limit, Add to Essentials), `koan::IsHiddenTab()` | Yes, every window (Zen reads it at startup) | - | #479 | browser test `TheSettingOffShowsEveryEssential`; e2e `settings_effects_behaviour` toggles it |
| Open other sites from a pinned tab's URL bar in a new tab | `koan.tabs.open_pinned_in_new_tab` | `koan_url_bar_controller.cc` omnibox disposition (read per navigation) | live | No | - | e2e: another site from an Essential's URL bar opens a new tab; off, the Essential goes there |
| Close Tab Shortcut Behavior (all six options) | `koan.pinned_tabs.close_shortcut_behavior` | `KoanPinnedTabController::HandleCloseShortcut` / `HandleCloseRequest`, `CloseButtonUnloads` (read per press) | live | No | - | e2e: each option on a new Essential (Ctrl+W; on macOS Cmd+W is the main menu's: real input); `pinned.mjs` (Linux) |
| Freeze background tabs (Performance) | `performance_tuning.tab_freezing.enabled` (local state, Chromium's) | `UserPerformanceTuningManager` → `FreezingPolicy::SetFreezingEnabledByUser` (observed) | live | No | - | e2e round trip; effect: `power.mjs` (freezing takes minutes) |
| Agent ready (Agent Control) | `koan.agent_control.enabled` (local state) | `AgentControlService::Update` (observed: starts / stops the gateway, ends tasks) | live | No | - | e2e: the gateway's `AgentControl/agent.json` comes and goes |
| Strict | `koan.agent_control.strict` (profile) | `koan_agent_containers.cc`, approval dialog (per task) | next task, as the group says | Partly: an indented sub-option of Agent ready that stayed enabled while Agent ready was off (a row could only depend on a profile pref) | `depends_on` takes a local-state pref; Strict greys out with Agent ready | e2e: greyed out and back |
| Your logins / Saved passwords / Addresses and cards / Your extensions / History / Limit a taken-over tab to its site | `koan.agent_control.use.*`, `koan.agent_control.limit_take_over_to_site` (profile) | `koan_agent_access.cc` (next task or page, as the group says) | as described | No | - | e2e round trip; effect: `agent_cli.mjs` (needs the koan CLI) |
| Awake agent tabs at a time / Fewer in Low Power Mode / Approval requests per minute / Failed connection attempts | `koan.agent_control.max_leased_tabs`, `low_power_halves`, `max_prompts_per_minute`, `max_auth_failures` (local state) | `koan_agent_lease.cc` (observed), `AgentControlService` limits (observed) | new connections and new awake tabs, as the group says | No | - | e2e: every option of each menu; effect needs an agent |
| When you stop using a tab, the agent continues / Continues after | `koan.agent_control.auto_resume`, `auto_resume_seconds` (local state; 2 to 60 s, default on, 5 s) | `AgentForwarder` (read at each pause, and on change for the tabs paused now) | the next check of a paused tab | No | - | e2e: both ways and every option; effect: `agent_indicator.mjs` (auto-resume steps), unit `koan_agent_auto_resume_unittest.cc` |
| Profiles (Tab Management > Profiles, #477): rename, colour, Clear Data…, Delete Profile…; each row's Proxy (read only) and Extensions off (Change… opens the Space menu's Extensions…) | `koan.containers.user` (profile: `proxy`, `extensions_off`) | `KoanProfilesHandler` (observed: the list follows New Profile…, other tabs, the Extensions… dialog, `--koan-container-proxy` and extension installs and removals); `KoanWorkspaceController::OnUserContainersChanged` (colour lines repaint, a deleted profile's Spaces read as Default, `SpaceContainerIfListed`); the Set Profile menu (read when it opens); the Create-a-Space form (observed); `SiteInstanceForRestoredTab` (a deleted profile's tabs don't restore into it) | live, every window; restart | New (before, a profile could only be made) | - | browser tests `KoanSpaceProfilesBrowserTest.*`; unit `UserContainersTest.RenameAndRecolour`, `RemoveAndListedSpaceContainer`, `ContainerRestoreTest.DeletedProfilesTabsDontComeBack`; e2e `settings_profiles`; Mac steps `scripts/mac/steps/space_profiles.md` |
| Keyboard Shortcuts (rebind, conflicts, clear, reset) | `koan.shortcuts` | `KoanShortcutController::OnShortcutsChanged` (every window re-registers; macOS menu bar keys refreshed) | live | No | - | `settings.mjs` (each by what the key then does) |

### Chromium's rows that Koan's layout or behaviour overrides

| Chromium row (section) | Pref | What Koan does with it | Was broken? | Fix | Checked by |
|---|---|---|---|---|---|
| Delete browsing data: Cookies and other site data, Cached images and files (Privacy and security) | `browser.clear_data.cookies`, `browser.clear_data.cache` | the removal also runs in every Space profile for the same time range (`chrome_browsing_data_remover_delegate.cc` patch → `koan::containers::RemoveUserContainersData`, as upstream does for isolated web apps); with profiles the two labels say "…, in every profile" (`ExtendSettingsUI`) | **Yes** (#477): a profile kept its logins after "all time" | fixed; no extra checkbox (Firefox clears every container) | browser test `ClearBrowsingDataClearsProfiles` |
| Show bookmarks bar / Bookmarks bar visibility (Appearance) | `bookmark_bar.show_on_all_tabs`, `bookmark_bar.visibility_state` | ignored: the bar shows only with Koan's own row (Look and Feel > Bookmarks bar), as Zen has none (`bookmark_bar_controller.cc` patch) | **Yes**: the toggle did nothing | hidden (`appearance_page.html.ts` patch); Koan's row is found by the search | e2e: not shown |
| Show tab search button (Appearance; either variant) | `tab_search.pinned_to_tabstrip` | the sidebar's tab search / tab groups button is hidden for good (`vertical_tab_strip_top_container.cc` patch); Koan has no horizontal strip | **Yes**: did nothing | hidden | e2e: not shown |
| Automatically pin new tab groups (Appearance) | `auto_pin_new_tab_groups` | Spaces are tab groups that are never saved (`koan::SavesTabGroups()`), so there is never a new saved group to pin | **Yes**: did nothing | hidden | e2e: not shown |
| Show tab groups in bookmarks bar (Appearance) | `bookmark_bar.show_tab_groups` | default off in Koan; shows Chrome's saved groups of an old profile on the bar (when Koan's bar is on) | No | #685: Koan's row in Look and Feel > Bookmarks bar, under Show the bookmarks bar (greyed out while that is off); Chromium's hidden | `settings.mjs`: the row writes the pref and follows a change made elsewhere |
| Tab hover cards: previews / memory usage (Appearance) | `browser.hovercard.image_previews_enabled`, `browser.hovercard.memory_usage_enabled` | the sidebar shows no hover cards (Zen: `browser.tabs.hoverPreview.enabled`=false; `koan::ShowsTabHoverCards()`) | **Yes**: did nothing | hidden | e2e: not shown |
| Tab strip position, Expand tabs on hover (Appearance) | `vertical_tabs.enabled`, `vertical_tabs.expand_on_hover` | always the sidebar | No (hidden before, #154) | - | e2e: not shown |
| Mode: Light / Dark / Device (Appearance), and Koan's macOS View > Appearance menu | `browser.theme.color_scheme2` | in the shadcn style (the default) the look's mode (Look and Feel > Mode, `koan.look.mode`, default Dark) set every window's colour mode over it | **Yes**: in the default look both did nothing, and the row showed Device while the windows were dark | `KoanColorSchemeSync` keeps them in step both ways while the shadcn style is on, from the first change of either (one setting, two places); the Zen style uses Chromium's alone, as before. Nothing is written at start, because the scheme is also web pages' `prefers-color-scheme` and the look's default (Dark) would turn sites dark on a Mac in light mode (accepted, maintainer 2026-11-12). **#685: Chromium's row is hidden**: Look and Feel > Mode is the one Mode row. `KoanColorSchemeSync` stays for the macOS View > Appearance menu, which still writes Chromium's pref; in the Zen style the theme picker and the palette's "Switch to ... Appearance" set the scheme, as in Zen | e2e: Koan's Light → Chromium's Light; Chromium's Dark (the hidden menu, driven) → Koan's Dark; `settings.mjs`: Chromium's Mode not shown |
| Theme / Reset to default (Appearance) | `extensions.theme.id` (and Customize Chrome's colours) | Koan's look is its Look and Feel; a Chrome theme or Customize Chrome's colour is masked by the look's colour mixers (`themes-glass-ntp.md` T4), and Zen hides Firefox's browser theme group | Yes: it opened the Web Store or Customize Chrome, whose choices the look then hid | hidden (`page_visibility.ts` patch: `setTheme`, which also hides Reset to default; #300). An old profile's Chrome theme can't be reset from here any more (accepted: the look draws over it) | `settings.mjs`: not shown, no search hit |
| Show home button (Appearance) | `browser.show_home_button` | the single toolbar (the default) has no home button; in the multiple-toolbars layout Chromium's toolbar shows it. Zen hides its Home pane while its URL bar replaces the new tab page | did nothing in the default layout | hidden while Koan's "Open the URL bar instead of a new tab page" (`koan.urlbar.replace_newtab`, default on) is on, Zen's rule (`page_visibility.ts` patch, `koanShowHomeButtonRow` from `koan_settings_ui.cc`; read when the page loads; #300) | `settings.mjs`: not shown, no search hit |
| Cycle through the most recently used tabs with Ctrl+Tab (Appearance) | `browser.ctrl_tab_mru` | Koan walks its own recently used list (the Space's tabs and the Essentials) while it is on; Koan's Ctrl+Tab rows note it | No (the macOS key path is the Ctrl+Tab fix above) | #685: Koan's row "Ctrl+Tab cycles through tabs in recently used order" (Firefox's label, General > Tabs) in Tab Management > Workspaces, above Koan's Ctrl+Tab rows, while `features::kCtrlTabMru` is on (as Chromium showed it) | e2e; `settings.mjs`: writes, follows |
| Side panel position (Appearance) | `side_panel.is_right_aligned` | upstream lays the side panel out on either side, next to Koan's sidebar | No | #685: Koan's row (Left / Right) in Look and Feel > Side panel and toolbar. Chromium's per-panel rows (Gemini, AI Mode) list nothing in Koan: those panels are off | Mac step (below); `settings.mjs`: writes, follows |
| Font size, Customize fonts, Page zoom (Appearance) | `webkit.webprefs.*`, `partition.default_zoom_level` | untouched | No | #685: they stay in Chromium's section, now named **Fonts and zoom** (its title, menu item and route title: `appearancePageTitle`, `koan_settings_ui.cc`; "Home button, fonts and zoom" while Show home button shows), so the Customize fonts subpage and the zoom drop-down keep upstream's code. `chrome://settings/appearance` opens it, `chrome://settings/fonts` the subpage | `settings.mjs`: shown, deep links, search |
| Warn before quitting, Pressing Tab highlights links (Appearance, macOS) | `browser.confirm_to_quit`, `webkit.webprefs.tabs_to_links` | untouched | No | #685: Koan's rows in Tab Management > Browsing (Firefox: General > Tabs and Browsing); Chromium's hidden | Mac: `settings.mjs` search for "quit" |
| Use system title bar and borders (Appearance, Linux on X11 and KDE) | `browser.custom_chrome_frame` | upstream's frame | No | #685: Koan's row in Look and Feel > Title bar (Koan's own / the desktop's), shown where Chromium showed it (Ozone's `supports_server_side_window_decorations`); Chromium's hidden | - |
| Glass effect (Appearance, macOS 26) | `glass_frame.enabled` | the same pref as Look and Feel > Window material > Translucent window | duplicate | #685: hidden | - |
| Allow dragging a tab into split view (Appearance) | `browser.split_view_drag_and_drop_enabled` | upstream's drop target in the page (`multi_contents_view.cc`), which Koan's sidebar drags use | No | #685: Koan's row in Tab Management > Browsing | Mac step (below); `settings.mjs`: writes, follows |
| On startup (Continue where you left off / New Tab page / pages) | `session.restore_on_startup` | Koan defaults to Continue (Zen's `browser.startup.page`=3); with the others, Spaces (`koan.workspaces.list`) and pinned tabs still come back | No | - | `spaces_relaunch.mjs` (New Tab page start) |
| Search engine, Manage search engines | `default_search_provider*` | Koan's URL bar uses Chromium's `TemplateURLService`; the welcome page only picks the default | No | - | - |
| Memory Saver, Energy Saver, tab discard exceptions (Performance) | `performance_tuning.*` | untouched; pinned tabs and Essentials are exempt from discarding and freezing, and so are agent tabs | No | - | `power.mjs` |

Mac steps for the rows no script can drive: put the side panel on the left
and on the right with tabs on the left and on the right (it opens beside the
sidebar, on the side it says); drag a tab from the sidebar onto the page with
"Allow dragging..." on and off (a split only while on).

### Chromium's Appearance section (#685)

Look and Feel (with its Appearance group) and Chromium's Appearance section
were two menu items for one thing. Chromium's section is folded away: every
row of it that still does something is a Koan row in the pane where Zen
(Firefox) would put it, bound to the same pref (a Koan row reads the pref,
follows its changes through `KoanSettingsHandler`'s observers and is greyed
out while a policy sets it), and the Chromium element is hidden in one
block of the `appearance_page.html.ts` patch. Customize the toolbar has no
pref: it is a button row (`Control::kButton`) that runs the same command as
Chromium's. Fonts and zoom stay Chromium's (its section renamed
"Fonts and zoom", no patch: the `appearancePageTitle` string), because
the Customize fonts subpage and the default zoom (`settingsPrivate`'s
zoom levels, not a pref) would otherwise need Koan copies of upstream code.

| Was in Appearance | Now |
|---|---|
| Mode | hidden; Look and Feel > Appearance > Mode |
| Customize toolbar, Side panel position | Look and Feel > Side panel and toolbar |
| Show tab groups in bookmarks bar | Look and Feel > Bookmarks bar |
| Use system title bar and borders (Linux, X11 and KDE) | Look and Feel > Title bar |
| Glass effect (macOS 26) | hidden: Look and Feel > Window material is the same pref |
| Ctrl+Tab in recently used order | Tab Management > Workspaces, above Koan's Ctrl+Tab rows |
| Allow dragging a tab into split view; Warn before quitting, Tab highlights links (macOS) | Tab Management > Browsing |
| Font size, Customize fonts, Page zoom | Chromium's "Fonts and zoom" section |
| Show home button (while the URL bar doesn't replace the new tab page) | stays in that section, then titled "Home button, fonts and zoom" |

### Chromium's rows that Zen hides (#300, Z28)

Zen hides the Firefox preferences it replaces or doesn't want
(`zen-preferences.css` :403-432: data collection, website advertising, the
theme group, Home while its URL bar replaces the new tab page; prefs
`browser.preferences.aiControls` and `moreFromMozilla` false;
`config/aiFeatures-mjs.patch`). Their Chromium 158 equivalents, each hidden
at one upstream switch:

| Chromium row (section) | Zen's | Chromium 158 | Koan | Checked by |
|---|---|---|---|---|
| The AI section (Gemini, AI mode search, history search, help me write, tab organisation, inline cue menu, skills, dictation) and its menu item | AI controls (`browser.preferences.aiControls` false) and the deleted AI rows | `showAiPage` (`settings_ui.cc`) gates the route, the menu item, the section and the Privacy Guide's link to it | `showAiPage` false (`koan_settings_ui.cc`, no patch). Its features were off already (#96, #158: `koan_feature_overrides.cc`); `UpdateShowGlicState()` turns it back on only with Glic enabled, which Koan's overrides keep off | `settings.mjs`: no menu item, no section at chrome://settings/ai, no search hit for "Gemini" |
| Ad privacy (Privacy and security) | Website advertising | **gone upstream**: Chromium 158's Privacy section has no Privacy Sandbox / Ad privacy rows or routes | nothing to hide | `settings.mjs`: no search hit for "ad privacy" |
| Theme, Reset to default, Show home button (Appearance) | browser theme group; Home | see the table above | hidden (`page_visibility.ts` patch) | `settings.mjs` |
| Allow Chrome sign-in (People > Sync and Google services) | no browser account rows (Firefox account sync is Zen's, Koan has none) | `signinAvailable` (`settings_localized_strings_provider.cc`) shows only that switch; the sync account control and the sync rows already hide while sign-in is off (`kSigninAllowed`, off by default in Koan: Z15) | `signinAvailable` false while sign-in is off, and the row and its subpage are "Google services" (`syncAndNonPersonalizedServices`, `syncPageTitle`), not sync (`koan_settings_ui.cc`, no patch). The subpage stays: it holds "Autocomplete searches and URLs" and "Make searches and browsing better". The `SigninAllowed` / `BrowserSignin` policies still turn sign-in on | `settings.mjs`: no switch, the row's label, the subpage's other rows stay |
| Help improve Chrome's features and performance (metrics reporting) | Data collection | `<if expr="_google_chrome">` only (`personalization_options.html`): not built into Chromium or Koan | nothing to hide | `settings.mjs`: `#metricsReportingControl` absent |
| Customize toolbar (Appearance) | Customize mode's toolbar part (low) | opens Customize Chrome's toolbar editor | **kept**: Chromium's toolbar shows in the multiple-toolbars layout, where pinning actions works. #685: a button row in Look and Feel > Side panel and toolbar that runs the same command (`IDC_SHOW_CUSTOMIZE_CHROME_TOOLBAR`, `KoanSettingsHandler::HandleRunCommand`), noting the layout it applies to. Chromium's Reset to default (pinned actions) beside it goes; Customize Chrome's toolbar editor has its own. Redirecting Customize Chrome is T4's (`themes-glass-ntp.md`) | `settings.mjs`: the button shows |

## Chromium's sections in the shadcn look (#301)

In the shadcn style (the default) Chromium's sections are drawn as shadcn/ui's
components, from the look's tokens: cards as its Card (bg-card, rounded-xl,
a 1 px border, no elevation), `cr-toggle` as its Switch (on: the primary
track, the thumb at the right edge; off: the muted `--input` track, the thumb
at the left; a 150 ms ease between them, a 3 px focus ring, half opacity when
disabled), the radio buttons (`cr-radio-button`, `controlled-radio-button`,
`settings-collapse-radio-button`) as its Radio Group (a 1 px ring, an 8 px
primary dot when selected; the unselected ring is `--input` taken halfway to
the foreground, so it reaches 3:1 against the card in both modes, #419),
`md-select` drop-downs as its Select (Lucide's chevron, as Koan's panes), `cr-button` as
its outline Button (`.action-button` the default one, `.tonal-button` the
secondary one), `cr-input` as its Input, the left menu as its sidebar menu and
the toolbar's search box as an Input. At chrome://settings/ (Koan's Look and
Feel) the Look and Feel menu item is the selected one (`settings_menu.ts`
patch). In the Zen style nothing changes: Chromium's sections keep their own
look, as #297 left them.

How: one stylesheet, `src/browser/ui/webui/resources/koan_chromium.css`,
served by `koan_settings_ui.cc` in the shadcn style only (empty in Zen's).
Chromium's controls set their sizes on `:host` or inside their own shadow
roots, which the document's variables don't reach, so `koan_settings_page.js`
adopts that one sheet into every shadow root of the page (when a root is
attached, and again, last, whenever its adopted sheets are set, as Lit does).
Every rule names the element whose shadow root it styles. Colours Chromium
takes from `--cr-*` variables are mapped onto the tokens in the document
(`LookStylesheet()`); the `--color-*` ones from `chrome://theme/colors.css` are
Koan's colour mixers' (`koan_shadcn_color_mixer.cc` maps the tokens onto
`kColorSys*`), which `settings.mjs` checks in light and dark mode.
`settings.mjs` reads the computed styles of each control, so an upstream
rename (`#bar`, `#knob`, `#card`, `#input-container`, `.md-select`,
`.cr-nav-menu-item`) fails there. The switch is sized only through
`cr_toggle.css`'s own variables (`--cr-toggle-bar-width`,
`--cr-toggle-knob-diameter`, in each `:host` state that redefines them):
upstream places the knob and computes its travel from them, so a fixed width
on `#bar` leaves the knob short of the edge (#419).
`settings_controls.mjs` checks every switch on chrome://settings/performance
in both modes and both looks (thumb at the edge, the transform's travel, the
tracks) and the unselected radio rings' contrast;
`scripts/tests/test_settings_shell.py` checks the variables statically, and
against upstream's `cr_toggle.css` where a Chromium checkout is present.
