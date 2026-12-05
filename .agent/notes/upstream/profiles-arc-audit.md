# Audit: window-profile assumptions with real profiles in one window (#761, tracker #742)

Date: 2026-12-05. Chromium 158, pristine (`git show HEAD:`, chromium/src at `6449d9f9a6`). Koan at
develop `d05e4b13` (`src/`, `patches/`). Read only: nothing was built or run, so every row comes
from reading the code. The CRASH rows were each re-read at the cited line.

Design (`profiles-arc.md`, option (a2), chosen by the user on 2026-12-05): every Koan profile is a
real Chromium profile. `Default` is the **host** (H) and owns every Koan window: one `Browser`, one
`TabStripModel`. A Space of profile P keeps its tabs as WebContents of P in that tab strip. Every
profile loads at startup. Upstream never does this: much of it assumes
`Profile::FromBrowserContext(tab->GetBrowserContext()) == browser->GetProfile()`.

Scope: `browser->profile()` / `GetProfile()` on a `Browser` or `BrowserWindowInterface`,
`TabStripModel::profile()`, `Profile::FromBrowserContext(contents)`, profile and context CHECKs,
and "find the window of a profile" lookups. Areas: `chrome/browser/ui` (browser, commands,
navigator, tabs, views, toolbar, omnibox, side panel, downloads, bookmarks, tab groups and saved
groups, tab search, find, page info, sharing), `chrome/browser/extensions` (+ `api/tabs`,
`api/windows`), `chrome/browser/sessions`, tab sync, and Koan's `src/` and `patches/`. Window-level
uses that are right (theme, window prefs, layout, BrowserView chrome) are grouped, not listed one
by one.

Verdicts:
- **CRASH**: a CHECK or null dereference that fires with a P tab in an H window. Release `CHECK`
  unless marked. `CHECK(…, NotFatalUntil::M16x)` only dumps on 158 and becomes fatal at that
  milestone; `DCHECK` is debug only.
- **TAB**: must use the tab's profile. Today it uses H, so P's data leaks into H, or H's into P.
- **HOST**: must use H. Today it uses the tab's profile, or a profile that has no window.
- **ACTIVE**: window UI that must follow the active tab's (Space's) profile.
- **OK**: the window's profile is right.

## 1. Crash risks (fix first)

These fire as soon as a P tab is in an H window, so #750 (the first PR that puts P tabs there)
must land the fixes or gates for rows 1-3, and each other owner must land its row before its
feature flips on.

| # | file:line | what happens | trigger | kind | owner |
|---|---|---|---|---|---|
| 1 | `chrome/browser/resource_coordinator/tab_lifecycle_unit.cc:274` → `chrome/browser/ui/tabs/tab_model.cc:444` | `FinishDiscard` makes the empty replacement WebContents with `CreateParams(tab_strip_model_->profile())` (H). `TabModel::DiscardContents` then does `CHECK_EQ(contents_->GetBrowserContext(), contents->GetBrowserContext())` (P vs H). Koan's patch on this file also sets `site_instance = SiteInstanceForReplacement(old_contents)` (P's), so an H WebContents gets a P SiteInstance. Content's `CHECK_EQ(browser_context, …GetSiteInstance()->GetBrowserContext())` (`render_frame_host_manager.cc:2793`) is the second crash, on reload. | any discard of a P tab: Memory Saver, urgent discard, `chrome.tabs.discard`, Koan's pinned-tab unload (`koan_pinned_tabs.cc:1420`), `DiscardSpaceTabs` (`koan_workspaces.cc:1268`), `koan_tab_unload.cc` | CRASH | #750 |
| 2 | `src/browser/ui/views/koan_window_sync_items.cc:112-134` (`NewPlaceholder`, called at `:424` `TakePage` and `:525`) | A window-sync placeholder is created with `CreateParams(browser_view_->GetProfile())` (H) but `site_instance = SiteInstanceForReplacement(page)` (P). It is then swapped in with `DiscardWebContents`: the same `tab_model.cc:444` `CHECK_EQ`, plus `render_frame_host_manager.cc:2793` on its first navigation. | a synced tab whose live page is a P tab, shown in a second window | CRASH | #752 |
| 3 | `chrome/browser/ui/browser.cc:293` (keep-alive) and `chrome/browser/profiles/profile_manager.cc` `UnloadProfileIfNoKeepAlive` | Only the `Browser`'s own profile (H) gets a `kBrowserWindow` keep-alive. `kDestroyProfileOnBrowserClose` is on by default on Linux and Mac (`browser_features.cc:75`), so P, which has no window, can be unloaded and destroyed while its WebContents are in H's tab strip (use-after-free). `AddKeepAlive` also refuses a keep-alive once P's count has dropped to 0. | P's count reaching zero (no window, its last other keep-alive gone) | CRASH (UAF) | #749: hold a `ScopedProfileKeepAlive` for every Koan profile from load (as `koan_agent_containers.cc:510` does for agent profiles) |
| 4 | `chrome/browser/extensions/extension_action_runner.cc:133-137` (via `extension_action_view_model.cc:528`) | The toolbar's model is H's, so it passes H's `Extension*`. The runner is the tab's (P). `ExtensionActionManager::Get(P)->GetExtensionAction()` returns null when the extension isn't enabled in P (`extension_action_manager.cc:104-108`). The `DCHECK` (135) is debug only; `extension_action->GetIsVisible(tab_id)` (137) is a release null dereference. | clicking an H toolbar extension, or its keyboard command (`extension_keybinding_registry_views.cc:37` is also H's), while a P tab is active | CRASH | #753 |
| 5 | `chrome/browser/ui/extensions/extensions_menu_view_model.cc:676, 733, 911` | `CHECK(CanUserCustomizeExtensionSiteAccess(*extension, *profile, …, *web_contents))` with `profile` = H and `web_contents` = the P tab, so the extension and site state come from H and the page from P. | changing site access in the extensions menu on a P tab for an extension that is not the same in both profiles | CRASH (release CHECK, not reproduced) | #753 |
| 6 | `chrome/browser/ui/extensions/extension_action_view_model.cc:762` | `CHECK(extension_action_->GetIsVisible(tab_id), NotFatalUntil::M162)`. `extension_action_` is H's; per-tab state set by the P copy (`action.setPopup({tabId})`) lives on P's `ExtensionAction`. | triggering a popup when H and P both have the extension and their per-tab state differs | dump on 158, CRASH from M162 | #753 |
| 7 | `chrome/browser/ui/web_applications/web_app_launch_utils.cc:338` | `ReparentWebContentsIntoBrowserImpl` does `CHECK_EQ(source_browser->GetProfile(), target_browser->GetProfile())`. "Open in app" makes the app window in the tab's profile (P, `:564`) while the source is the H window. | "Open in <app>" on a P tab, or navigation capturing reparenting a P tab into its PWA | CRASH | #751 (P's app windows stay real P Browsers, so the reparent must go through the reopen path, or "Open in app" is hidden for P tabs) |
| 8 | `chrome/browser/extensions/api/extension_action/extension_action_api.cc:130` | `CHECK(extension_action, NotFatalUntil::M161)` then a dereference, when the context's manager lacks the extension. | `action.openPopup` with the wrong context | dump, then null deref | #753 |

Checked, not a crash:
- **Insert, activate, move, group and close of a P tab in an H strip.** `TabStripModel` has no
  profile CHECK on these paths (`InsertWebContentsAt`, `InsertDetachedTabAt`, `DiscardWebContents`
  only through `tab_model.cc:444`).
- **Opener and SiteInstance in `CreateTargetContents`.** It would build an H WebContents with the
  opener's (P) SiteInstance (`browser_navigator.cc:578-584`). Today
  `browser_navigator.cc:942` drops the opener first, because the source profile differs from the
  browser's. **#750 must keep the two together:** if it stops dropping the opener for tabs in this
  window (which it should, see #750), `CreateTargetContents` must also create the contents in the
  opener's profile, or it hits the `render_frame_host_manager.cc:2793` CHECK.
- **CHECKs that hold.** `web_navigation_api_helpers.cc:51` and `webstore_standalone_installer.cc:339`
  are consistent, because both sides use the tab's context.

## 2. Rows by owning issue

### #749 core: profile creation and loading, Space ↔ profile

| file:line | code | verdict | note |
|---|---|---|---|
| `browser.cc:293`, `profile_manager.cc` keep-alives | `kBrowserWindow` keep-alive only for H | CRASH | crash row 3 |
| `chrome/browser/profiles/delete_profile_helper.cc:178` | closes `ProfileBrowserCollection::GetForProfile(P)`'s browsers before deleting P | CRASH (conditional) | P has no windows, so P's tabs in H windows stay alive while P is deleted. Close or move P's tabs first (the delete UI is #759) |
| `src/browser/ui/views/koan_space_profiles.cc:100-290, 339-380` | `ForEachSpacesWindow(profile)`, `GetContainerTabs(profile, container)`, `DeleteSpaceProfile` | TAB | iterate H windows but compare each tab's profile |
| `src/browser/ui/views/koan_workspaces.cc:1098, 2220-2230, 2325, 2379`, `MatchEmptyTabsToSpaceContainers` | `SpaceData.container`, `kSpaceContainerSessionKey` | TAB | the Space's profile is a serialized container id; becomes a profile (path basename) |
| `src/browser/ui/views/koan_essentials_profiles.cc:~117-135`, `patches/…/pinned_tab_container_view_vertical_layout.cc.patch` | Essentials keyed by `ContainerId` | TAB | per profile |
| `src/browser/containers/*` (`koan_container_partition.*`, `koan_containers.cc:148, 272`, `koan_user_containers.*`) | `ContainerOf(contents)`, `IsListedUserContainer(Profile::FromBrowserContext(context))` | TAB | the partition model: see section 3, "Container keys" |
| `src/browser/ui/views/koan_space_profile_menu.cc:136-183`, `koan_space_creation.cc:259, 392` | `GetUserContainers(browser_->GetProfile())` | OK | reads the list from H, which is right |

### #750 a Space's tabs open in its profile

| file:line | code | verdict | note |
|---|---|---|---|
| `tab_lifecycle_unit.cc:274` (+ Koan patch) | discard replacement in H | CRASH | crash row 1: create it in `old_contents->GetBrowserContext()` |
| `chrome/browser/ui/tabs/tab_features.cc:1508, 1567` (`WillDiscardContents`) | `tab->GetBrowserWindowInterface()->GetProfile()` | TAB | after a discard, the P tab's new contents get H's autofill client provider, content settings and other helpers. `TabFeatures::Init` (`tab_model.cc:69`) already uses the tab's profile |
| `navigator/browser_navigator.cc:578-584` (`CreateTargetContents`) + Koan C2 hunk | `CreateParams(params.browser->GetProfile(), …)` | TAB | every new tab is created in H; create it in the Space's (or opener's) profile |
| `navigator/browser_navigator.cc:674` | `initiating_profile = source_browser->GetProfile()` | TAB | overwrites a caller's P with H; the app id (`:1010`), isolation (`:912`) and incognito branch then use H |
| `navigator/browser_navigator.cc:942-948` | source profile ≠ browser profile → drop `opener`, `source_contents`, `referrer` | TAB | every link or `window.open` from a P tab loses its opener, referrer and back-to-opener, and Koan's `InheritAgentTab(source_contents)` sees null. Skip the reset when the source tab is in this window (and see section 1, "Checked, not a crash") |
| `navigator/browser_navigator_params_utils.cc:206` (+ Koan patch `IsOutsideSpaceProfile`) | singleton / switch-to-tab match `profile == browser->GetProfile()` | TAB | with H it matches tabs of every Space by URL; compare the tab's profile with the Space's |
| `src/browser/containers/koan_container_partition.cc:280` (`SiteInstanceForNewTab`) | `source->GetBrowserContext() != context` → null | TAB | `context` is always H, so a new tab from a P tab falls back to H |
| `src/browser/ui/views/koan_space_containers.cc:65, ~141` | `params.browser->GetProfile()` + `CreateSiteInstance` | TAB | new tab in a Space: the Space's profile |
| `src/browser/ui/views/koan_glance_controller.cc:780-785` | `CreateParams(browser_view_->GetProfile())` | TAB | Glance from a P tab opens in H; expand and split inherit it |
| `src/browser/ui/views/koan_quick_window_controller.cc:298-302` | `CreateParams(profile, …)`, `profile` = H | TAB | the quick window's page in the Space's profile (the window stays an H popup) |
| `src/browser/ui/views/koan_sidebar_tabs.cc:612` | `GetUserContainers(Profile::FromBrowserContext(tab))` | HOST | reads the Koan list through P: always empty |
| `bookmarks/bookmark_utils_desktop.cc:204-210` | `ProfileBrowserCollection::GetForProfile(P)->FindBrowserWithTab(tab)` | HOST | null for a P tab: use `tab->GetBrowserWindowInterface()` |
| `browser_command_controller.cc:776, 779` | `NewIncognitoWindow(profile())` | ACTIVE | incognito from the active Space's profile (decide: H or P) |

### #751 lock Chromium's profile UI and windows

| file:line | code | verdict | note |
|---|---|---|---|
| `web_app_launch_utils.cc:338` | `CHECK_EQ` source/target profile | CRASH | crash row 7 |
| `navigator/browser_navigator.cc:151-163` (`GetOrCreateBrowser`), `:404, :451` | `ProfileBrowserCollection::GetForProfile(P)->FindTabbedBrowser()` else `CreateBrowserWindow(P)` | HOST | `Navigate(NavigateParams(P, …))` with no browser opens a normal P window: return an H window with a Space of P |
| `scoped_tabbed_browser_displayer.cc`, `singleton_tabs.cc:22-37`, `browser_commands.cc:1399` | `ScopedTabbedBrowserDisplayer(P)` | HOST | same: `ShowSingletonTab(P)` opens a P window |
| `chrome/browser/extensions/open_tab_helper.cc:128-143` | `GetLastActiveNormalBrowserWithProfile(P)` else `CreateAndShowBrowser(P)` | HOST | an extension of P opening a tab creates a P window (also #754) |
| `patches/chrome/browser/chrome_content_browser_client.cc.patch` (`PlaceServiceWorkerWindow`) | `NavigateParams(Profile::FromBrowserContext(browser_context), …)` | HOST | `clients.openWindow` from P's service worker: retarget to the H window |
| `chrome/browser/devtools/protocol/target_handler.cc:151` | CDP `Target.createTarget` with P's context finds no P window, makes one | HOST | also #760 for agent control |
| `extension_install_ui_desktop.cc:60-130`, `extension_error_ui_desktop.cc:224`, `external_install_error_desktop.cc:489`, `chrome_extension_host_delegate.cc:105`, `chrome_runtime_api_delegate.cc:413`, `theme_installed_infobar_delegate.cc:40`, `search_api.cc:128` | `GetLastActiveNormalBrowserWithProfile(P)` / `FindOrCreateVisibleBrowser(P)` | HOST | find nothing or create a P window. One helper, "the H window for P", fixes the class (the install-UI ones are #753's to test) |
| `browser_command_controller.cc:1615` (`IDC_CLOSE_PROFILE`) | `CloseProfileWindows(browser_->GetProfile())` | ACTIVE | would close every Koan window: disable |
| `views/profiles/avatar_toolbar_button.cc:65`, `browser_view.cc:5882` (profile menu) | H | ACTIVE | lock (hidden in Koan) |
| `unload_controller.cc:85` (`IsLastWindow`), `profile_browser_collection.cc` | per-profile window lists | OK | only H has windows; anything that asks for P's windows gets none (section 3) |

### #752 session restore, Recently Closed, window sync, tab sync

| file:line | code | verdict | note |
|---|---|---|---|
| `src/browser/ui/views/koan_window_sync_items.cc:112-134, 424, 525` | placeholder in H with a P SiteInstance | CRASH | crash row 2: create it in the page's profile |
| `chrome/browser/sessions/session_tab_helper_factory.cc:27-36` | per-tab delegate = `SessionServiceFactory::GetForProfile(tab's profile)` | HOST | P's service tracks no window (`session_service_base.cc:859`) and drops every command (`ShouldTrackChangesToWindow`). H gets P's tabs only at a rebuild. Route to the window's service (`profiles-arc.md`, "Session restore: the split") |
| `chrome/browser/extensions/app_tab_helper.cc:103` | `SessionServiceFactory::GetForProfile(tab's profile)->SetTabExtensionAppID` | HOST | dropped by P, same as above |
| `src/browser/ui/views/koan_session_data.cc:75-83` (`WriteToSession`) | Koan's per-tab data to the tab's profile's `SessionService` | HOST | Koan's pinned, Space and window-sync data for P tabs is lost on restart |
| `chrome/browser/sessions/session_service_base.cc:276-306` (`TabInserted`), `:604-683` (`BuildCommandsForTab`) | H writes P's session-storage namespace id and navigations | TAB | the restore must create the tab, and look up the namespace, in P |
| `chrome/browser/ui/browser_tabrestore.cc:74-94` (+ Koan patch) | `CreateParams(browser->GetProfile())`, `CreateMapWithDefaultSessionStorageNamespace(H)`, `ToNavigationEntries(…, H)`, `SetAppIdForWebContents(H)` | TAB | session restore, Recently Closed, `sessions.restore` and Koan's `ReopenAutoClosedTab` (`koan_tab_auto_closer.cc:~757`) all restore P tabs into H. Use the profile the extra data names for all four |
| `chrome/browser/ui/browser_tab_strip_model_delegate.cc:234-319`, `unload_controller.cc:195` | `TabRestoreServiceFactory::GetForProfile(browser_->GetProfile())` | OK | recording a P tab in H's Recently Closed is right, with its profile in the entry |
| `chrome/browser/ui/browser_live_tab_context.cc:154, 273-287, 365, 605-616` | H's tab restore and tab group services, `FindContextWithGroup(group, H)` | OK | window level; never pass P here (`CHECK(tab_group_service)`) |
| `chrome/browser/extensions/api/sessions/sessions_api.cc:238, 355, 728, 901, 1065` | `FindBrowserWindowInterfaceWithProfile(P)`, P's `TabRestoreService` | HOST | a P extension sees an empty list and no window. Decide whether P extensions see P's closed tabs from H's service |
| `chrome/browser/sessions/session_restore.cc:339, 581, 1344, 1472` | `SessionRestoreImpl(P)` creates P windows; `DeleteStaleSessionData` on H's partition only | HOST | never run startup restore for P; prune P's session storage too |
| `chrome/browser/ui/tabs/pinned_tab_codec.cc:84`, `pinned_tab_service.cc:55, 66` | H's `kPinnedTabs` gets every pinned tab of H's windows | TAB | P's pinned URLs land in H's prefs and reopen in H at startup. Koan has its own pin store: disable or filter this one |
| `chrome/browser/browsing_data/navigation_entry_remover.cc:~150, 186, 208` | prune tabs of windows whose profile is the cleared one | TAB | clearing P's history finds no windows, so P tabs keep their entries; clearing H's prunes P tabs by URL |
| `chrome/browser/sync/sessions/browser_list_router_helper.cc:22, 36`, `chrome/browser/ui/sync/browser_synced_window_delegates_getter.cc:27`, `tab_contents_synced_tab_delegate.cc:118-136` | sync walks windows of its own profile | TAB | H's session sync would upload P's tab URLs under H's account. Koan has sync off today; the test guards it |
| `saved_tab_groups/*` (`tab_group_sync_delegate_desktop.cc:127, 282, 308, 330`, `saved_tab_group_web_contents_listener.cc:202`, `local_tab_group_listener.cc:373`) | `TabGroupSyncServiceFactory::GetForProfile(window profile)` | TAB | a saved group with P tabs saves and syncs P URLs through H. Koan's `SavesTabGroups` patch covers Spaces only |
| `src/browser/ui/views/koan_window_sync_items.cc:437` (`PutPage`) | `page->GetBrowserContext() != browser_view_->GetProfile()` → delete | TAB | "can't happen" now happens: the live P page is destroyed. Compare with the placeholder's context |
| `src/browser/ui/views/koan_window_sync_items.cc:175` | `KoanWindowSync::ForProfile(tab's profile)` | HOST | would create a second sync model on P and write `kWindowSyncState` into P's prefs |
| `src/browser/window_sync/koan_window_sync_model.cc:317-417` | `.container` in Space and item records | TAB | becomes a profile id |
| `src/browser/ui/views/koan_pinned_tabs.cc:2062-2069` (`OnRestoringPinnedTab`) | pref read through the tab's profile | HOST (pref) | the entries stay in the tab's profile |
| `session_service_browser_helper.cc:36, 328-378`, `browser.cc:637-644`, `session_restore.cc:1283, 1306` | window and tab-strip commands to H | OK | the correct half of the split |

### #753 extensions toolbar, menu, popups, commands, install UI

| file:line | code | verdict | note |
|---|---|---|---|
| `extension_action_runner.cc:133-137` | null `ExtensionAction` | CRASH | crash row 4 |
| `extensions_menu_view_model.cc:676, 733, 911` | site-access CHECKs, H vs P | CRASH | crash row 5 |
| `extension_action_view_model.cc:762`, `extension_action_api.cc:130` | action CHECKs | CRASH (M162/M161) | crash rows 6 and 8 |
| `extension_action_view_model.cc:222, 247` | model from H's registry and manager | ACTIVE | badges, titles, visibility and popups for a P tab are read from H's `ExtensionAction` |
| `extensions_menu_view_model.cc:598-1043` | site access granted through H's `PermissionsManager` for a P tab | ACTIVE | grants go into H's prefs while the extension runs in P |
| `ui/views/extensions/extension_keybinding_registry_views.cc:37` | H's commands only | ACTIVE | P's shortcuts never fire; H's run on P tabs (crash row 4) |
| `extension_view_host_factory.cc:272, 288-289` | popup and side-panel hosts in the window's profile | ACTIVE | a P extension's popup must be created in P |
| `extension_side_panel_manager.cc:23-47` (window), `extension_side_panel_coordinator.cc:343, 365, 412` | `SidePanelService::Get(H)` | ACTIVE | `sidePanel.setOptions` from P is in P's service. The per-tab manager (`tab_features.cc:808`) already uses P |
| `tab_menu_model.cc:692` | `MenuManager::Get(tab_strip_->profile())` | ACTIVE | the tab context menu shows H's extension items for a P tab |
| `unload_controller.cc:376` | `ExtensionRegistry::Get(H)` for a `chrome-extension://` tab | TAB | P's extension pages look disabled, so their beforeunload is skipped |
| `browser_web_contents_delegate.cc:1069, 1103` | `CreateBackgroundContents(H, source_site_instance P)` | TAB | not traced further; must not mix contexts |
| `extension_install_ui_desktop.cc:60-130, 181` | post-install UI finds or creates a P window | HOST | the prompt itself is right (`extension_install_prompt_show_params.cc:44` uses the tab) |
| `src/browser/ui/views/koan_sidebar_extensions.cc:238-243, 399-518` | `ToolbarActionsModel::Get(H)`, drag data | ACTIVE | the URL pill's extensions follow the active tab |
| `src/browser/ui/views/koan_space_extensions.cc`, `patches/…/extensions_toolbar_desktop.cc.patch`, the ~20 `IsExtensionOffIn*` patches | container off-lists | TAB | replaced by P's own registry (removed in #762) |
| `extensions_toolbar_desktop.cc`, `toolbar_view.cc:281-1910`, `webui_toolbar_extensions_container_wrapper.cc:79` | toolbar from H | ACTIVE / OK | the extensions container follows the Space; prefs, home button and Chrome Labs stay H (#759 decides per-profile prefs) |

### #754 tabs and windows APIs

| file:line | code | verdict | note |
|---|---|---|---|
| `chrome/browser/extensions/extension_tab_util.cc:653` (`GetTabById`) | `window->profile() == profile` | TAB | P extensions can't find their own tabs: `tabs.get/update`, `scripting`, `captureVisibleTab` fail. H extensions see P tabs (today hidden only by the container patch) |
| `extension_tab_util.cc:327` (`GetControllerInProfileWithId`), `:785, 861, 1033` | same filter for windows, groups, splits, active tabs | TAB | "No window with id" for the H window holding P's tab |
| `extension_tab_util.cc:689-691` | prerender lookup by renderer profile | TAB | already per tab |
| `api/tabs/tabs_event_router.cc:238, 398` | router tracks windows of its profile; dispatch drops other profiles | TAB | `onCreated/Activated/Moved/Removed/Highlighted` for a P tab reach nobody. Track H windows from every profile's router and dispatch to the tab's profile |
| `api/tabs/windows_event_router.cc:202, 226, 246, 291` | window events only to the window's profile | TAB | P extensions get no window events |
| `api/tabs/windows_util.cc:91, 99-102`, `chrome_extension_function_details.cc:64-66, 127` | `CanOperateOnWindow`, current window by profile | TAB | P has no current window: `tabs.query({currentWindow})`, `tabs.create` without `windowId` fail |
| `api/tabs/tabs_api.cc:601, 667-669, 1058` | window by the extension's profile | TAB | as above; the fallback creates a P window (`open_tab_helper.cc:143`, #751) |
| `api/tabs/windows_api.cc:548-563, 653` | `windows.create` in the extension's profile | HOST | creates a P window: create an H window with a Space of P |
| `api/tabs/tabs_util.cc:100, 133` | `tabs.move` requires the same window profile | OK | H to H moves of P tabs pass; moves between profiles are #756 |
| `api/tab_groups/tab_groups_api.cc:140-145, 417`, `tab_groups_event_router.cc:79, 186` | groups filtered by window profile | TAB | P extensions see no groups |
| `api/tab_capture/tab_capture_api.cc:142, 243` | last active window of the extension's profile | TAB | P: "Error finding tab"; H can capture a P tab (not covered by the container patch) |
| `browser_extension_window_controller.cc:116, 207, 282, 317` | controller's profile = H; `CreateTabList` lists all tabs | HOST | a P extension sees the H window with only P's tabs |
| `api/debugger/debugger_api.cc:185-189`, `page_capture_api.cc:146` | tab's context | OK | right once `GetTabById` finds the tab |
| `src/browser/ui/views/koan_extension_history.cc:303, 329-340` | `app_id` filter | TAB | moot once history is per profile |

### #755 URL bar, downloads, side panel and other window UI that reads tab data

Done in #755 (URL bar, downloads, extension side panel) and #784 (bookmarks: Cmd+D, the star's
bubble, the bar and menus, Koan's per-Space bookmarks; Reading List; the history and bookmarks side
panels; the app menu's History; Library > History; the tab auto-closer; notifications), see
`real-profiles.md` steps 3 and 5. Still open from these rows: tab search's recently closed and
favicons, QR code and screenshot saves, the pinned tabs' favicons, the Mac menu bar's Bookmarks and
History menus.

| file:line | code | verdict | note |
|---|---|---|---|
| `views/location_bar/location_bar_view.cc:345`, `omnibox/chrome_omnibox_client.cc:248-408, 694-930, 1000-1086` | `ChromeOmniboxClient(…, browser_->GetProfile())`; classifier, `TemplateURLService`, history, bookmarks, favicons, predictor, prefetch, provider client all H | ACTIVE | suggestions, search engine and zero-suggest come from H in a P tab; the IPH link opens in H. Switch on active-tab change |
| `toolbar/chrome_location_bar_model_delegate.cc:297-301` | the model already uses the tab's profile | ACTIVE (right) | inconsistent with the omnibox (H) until that follows too |
| `autocomplete/tab_matcher_desktop.cc:100-125` (+ Koan patch), `src/browser/ui/views/koan_url_bar_controller.cc:153` | open tabs of the H windows | TAB | Switch to Tab offers other profiles' tabs: compare the tab's profile |
| `src/browser/ui/views/koan_url_bar_controller.cc:513`, `koan_sidebar_nav_view.cc:710`, `koan_blank_page.cc:23`, `koan_space_history.cc:69-477`, `patches/components/omnibox/browser/autocomplete_controller.cc.patch`, `patches/chrome/browser/history/history_tab_helper.cc.patch` | H's `TemplateURLService`, NTP check, per-Space history index | ACTIVE | follow the active tab; the `app_id` visit tags and container history filters retire |
| `download/bubble/download_bubble_ui_controller.cc:69-77` (`IsForDownload`) | download's profile vs window's | TAB | a P download matches no window |
| `download/bubble/download_bubble_update_service.cc:823, 866` (+ 919-1422) | `ProfileBrowserCollection::GetForProfile(P)` | TAB | P has no browsers: no animation, no bubble update |
| `download/bubble/download_bubble_ui_controller.cc:114-123`, `download_toolbar_ui_controller.cc:134, 755, 870`, `download_display_controller.cc:204` | H's update service and `DownloadUIController` | ACTIVE | show the active profile's downloads (or all, labelled) |
| `src/browser/ui/views/koan_library_downloads.cc:468-1163`, `koan_download_animation.cc:164` | H's `DownloadManager` | TAB (every profile) | P downloads never show in the Library |
| `src/browser/ui/views/koan_library_history.cc:166-962`, `koan_tab_auto_closer.cc:317, 425, 803, 854-880` | H's history, tab restore, favicons, `BrowsingDataRemover` | TAB (every profile) | P visits and deletions are invisible; clear data must run per profile |
| `browser_commands.cc:2064, 2111` (+ `CanBookmarkCurrentTab`), `bookmark_bubble_view.cc:313-460`, `bookmark_utils_desktop.cc:452-470` | `BookmarkModelFactory::GetForBrowserContext(H)` | TAB | Cmd+D bookmarks a P tab into H, while the star (`BookmarkTabHelper`) shows P's state |
| `browser_commands.cc:340`, `reading_list_side_panel_coordinator.cc:41` | H's reading list | TAB | |
| `views/bookmarks/bookmark_bar_view.cc:987-2297`, `bookmark_menu_delegate.cc:123-540`, `bookmark_sub_menu_model.cc:77`, `src/browser/ui/views/koan_bookmark_spaces.cc:222-559`, `koan_site_panel_actions.cc:139` | H's bookmark model | ACTIVE | the bar, menus and Koan's per-Space bookmarks follow the active Space; the site panel reads P but writes H |
| `views/side_panel/history/*:45, 85`, `history_clusters_side_panel_coordinator.cc:57`, `tabs_from_other_devices_side_panel_coordinator.cc:67`, `comments_side_panel_coordinator.cc:49-63` | coordinators fixed to H | ACTIVE | |
| `toolbar/app_menu_model.cc` (bookmarks, history, recent tabs), `recent_tabs_sub_menu_model.cc:166-964`, `browser_tab_restorer.cc:73, 106`, `browser_command_controller.cc:458-491` | H | ACTIVE | |
| `webui/tab_search/tab_search_page_handler.cc:150-153, 393, 562, 946`, `tab_search_ui.cc:142-143` | tab list from H windows (right); recently closed and favicon source from H | OK / ACTIVE | P favicons may not resolve |
| `views/qrcode_generator/qrcode_generator_bubble.cc:431`, `sharing_hub/screenshot/screenshot_captured_bubble.cc:193` | H's `DownloadManager` | TAB | saves go to H's downloads |
| `src/browser/ui/views/koan_pinned_tabs.cc:591` (`FetchPinnedIcon`) | H's favicon DB | TAB | no icon for P's pinned tabs |
| `src/browser/ui/views/koan_page_notifications.cc:192-345`, `patches/chrome/browser/notifications/*`, `patches/content/browser/notifications/*` | `FindProfileSpace(P)` vs H windows; partition in notification ids | HOST / TAB | new scope for #755: notifications name the Space from H; per-profile display services replace the partition ids |
| page info, find bar, permissions, translate, passwords, cookie controls, send-tab-to-self (`chrome_page_info_delegate.cc:161`, `find_bar_state.cc:14-50`, …) | tab's context | OK | already per tab |
| `browser_view.cc:1492-6011`, `location_bar_view.cc:226, 2251`, `side_panel.cc`, `app_menu.cc` prefs and theme | H | OK | window level; `browser_view.cc:5044` sets `Profile::kProfileKey` on the native window to H |

### #756 cross-profile tab move

| file:line | code | verdict | note |
|---|---|---|---|
| `tab_model.cc:444` | no in-place profile change | (design) | a move to a Space of another profile reopens the tab (#744's helper) |
| `views/tabs/dragging/tab_drag_controller.cc:3158` | refuses to attach to a window of another profile | OK | every Koan window is H, so P tabs drag freely between windows; Space changes need the confirm |
| `views/tabs/dragging/tab_drag_controller.cc:2895` | H's `WebAppProvider` decides tear-off into an app window for a P tab | TAB | would make an H app window holding a P tab |
| `extension_tab_util.cc:922` (`GetSharedStateOfGroup`) | H's tab group sync | HOST | |
| `src/browser/ui/views/koan_tab_drag.cc:1102`, `koan_folder_controller.cc:1786-1860` | window-level profile compares | OK | |

### #757 migration, #758 import

| file:line | code | verdict | note |
|---|---|---|---|
| `src/browser/importer/koan_import_targets.cc:40-168`, `koan_site_data_import.cc`, `koan_chromium_profile_importer.cc:418-792`, `koan_extension_import.cc` | partitions, `ExtensionRegistry::Get(H)`, `AddUserContainer` | TAB | write into the target profile (#758) |
| `src/browser/ui/webui/koan_welcome_handler.cc:173-727`, `koan_space_import.cc:75`, `koan_import_summary.cc:83, 231` | `Profile::FromWebUI`, window of the import's profile | HOST | import UI runs in H and targets a chosen profile; `GetForProfile(P)` finds no window |
| `src/browser/containers/koan_container_partition.*` and section 3's container list | partition folders, `koanuser<id>` domains | — | the migration's input (#757) |

### #759 per-profile settings, and Koan prefs read through a tab

Koan's own settings live in H's prefs. Every read through a tab's context returns P's defaults.

| file:line | code | verdict | note |
|---|---|---|---|
| `src/browser/ui/webui/koan_settings_ui.cc:244, 310-322`, `koan_profiles_handler.cc:37-198` | `Profile::FromWebUI` | HOST | a `chrome://settings` tab in a P Space edits P's copy of Koan's settings and profile list |
| `src/browser/ui/webui/koan_new_tab_ui.cc:134`, `patches/chrome/browser/search/search.cc.patch` | NTP choice via the caller's profile | HOST | |
| `src/browser/koan_tab_hooks.cc:86`, `patches/…/back_to_opener_controller.cc.patch` | `kCloseOnBackWithNoHistory` via the tab | HOST | |
| `src/browser/koan_sad_tab.cc:25` | shortcuts via the tab | HOST | |
| `src/browser/koan_renderer_switches.cc:29, 56, 67`, `koan_glance_controller.cc:179`, `koan_pinned_glance.cc:47` | Glance settings via the renderer's or tab's prefs | HOST | Alt-click Glance never fires in P tabs; P renderers are never updated |
| `src/browser/ui/views/koan_pinned_tabs.cc:488`, `:2013`, `koan_sidebar_tabs.cc:831`, `koan_pinned_tab_views.cc:112` | pinned close behaviour, throbber, rename via the tab | HOST | |
| `browser_command_controller.cc:950, 975` | `AllowDevToolsFor(H, P tab)` | TAB | the DevTools policy of the tab's profile |
| `browser_commands.cc:2938` (`ClearCache`) | H's `BrowsingDataRemover` | ACTIVE | |
| `browser_commands.cc:1197` (home page) | H | OK | unless the home page becomes per profile |
| `src/browser/ui/views/koan_space_tunnels.cc:169-760`, `koan_container_proxies.cc:107-266`, `patches/chrome/browser/net/profile_network_context_service.cc.patch` | proxy per container | TAB | becomes P's own network context's proxy |

### #760 agent tabs

| file:line | code | verdict | note |
|---|---|---|---|
| `src/browser/containers/koan_agent_access.cc:69-101`, `src/browser/agent/koan_agent_forwarder.cc:1015` | "What agents can use" and take-over limits via the tab's prefs | HOST | P's defaults replace the user's switches |
| `src/browser/containers/koan_agent_containers.cc:184-706` | `FindWindow(profile)`, strict mode's hidden profile with its own window | TAB | `GetContainerTabs` and `EndAgentContainer` assume a task's tabs are in windows of its profile; strict mode's own window contradicts "H owns every window" |
| `chrome/browser/devtools/protocol/target_handler.cc:151`, `devtools_browser_context_manager.cc:147-199` | CDP finds windows by profile | HOST | `Target.createTarget` in P's context makes a P window |
| `src/browser/agent/koan_agent_forwarder.cc:810, 974`, `koan_agent_reach_content.cc:39`, `koan_agent_upload.cc:90, 165` | profile kind and paths from the tab | OK | |

### #762 cleanup

| file:line | code | verdict | note |
|---|---|---|---|
| `patches/chrome/browser/extensions/**` (~20), `extensions/browser/renderer_startup_helper.cc`, `extension_function.cc`, `web_request_*`, `ruleset_manager`, `active_tab_permission_granter` patches | `IsExtensionOffIn*` | — | removed once real profiles are the default |
| `chrome/browser/enterprise/idle/action.cc:307` | `model->profile() != profile` | HOST | skips P's tabs on the idle "reload tabs" action (enterprise only) |

## 3. Cross-cutting patterns

- **"The windows of profile P" is always empty.** About 100 call sites look a window up by
  profile (`ProfileBrowserCollection::GetForProfile`, `GetLastActiveBrowserWithProfile`,
  `FindBrowserWindowInterfaceWithProfile`, `ScopedTabbedBrowserDisplayer`, `GetOrCreateBrowser`).
  For P they find nothing, then either skip (downloads, sync, history pruning, extension UI) or
  create a normal P window (navigator, `tabs.create`, `windows.create`, CDP, service workers,
  install UI). One Koan helper, "the H window to use for P" (the last active H window, with a
  Space of P), plus #751's lock, covers the create cases. The skip cases need the H window, with
  a per-tab profile check.
- **H windows hold everyone's tabs.** The reverse of the above: code that walks H's windows
  (Switch to Tab, tab search, `CreateTabList`, pinned-tab codec, session sync, saved groups,
  history pruning) sees P's tabs and must compare each tab's profile.
- **Koan's own settings read through a tab.** `UserPrefs::Get(contents->GetBrowserContext())` and
  `Profile::FromBrowserContext(tab)->GetPrefs()` for a Koan pref return P's defaults (the #759
  table). Rule: Koan state is read from H (`KoanHostProfile()` or the window's profile), never
  from the tab.
- **Container keys.** These are keyed by container or partition and must switch to a profile:
  - `koan_container_partition.*`, `koan_containers.cc`, `koan_user_containers.*`,
    `koan_history_profiles.*`, `koan_container_extensions.*`, `koan_extension_events.cc`,
    `koan_container_proxies.*`, `koan_container_grants.*`;
  - `koan_workspaces.cc` (about 30 sites), `koan_space_*.cc`, `koan_session_data.cc`,
    `koan_window_sync_*`, `koan_tab_auto_closer.cc`, `koan_library_history.cc`;
  - the importer;
  - patches for `browser_tabrestore.cc`, `tab_lifecycle_unit.cc`, `browser_navigator.cc`,
    `web_contents_impl.cc`, notifications, push, the omnibox and the extension gates.

  Agent containers stay partitions of H (`profiles-arc.md`), so the agent half of this code stays.

## 4. Cross-profile leak browser tests each issue must add

Each test runs with `kKoanRealProfiles` on, two profiles H and P, and a Space of P in an H window.

- **#749**
  - P stays loaded while it has tabs, even with no other keep-alive.
  - Deleting a profile with open tabs closes or moves them first (no use-after-free).
  - Create, rename, delete and reload a profile.
- **#750**
  - A test per entry point: new tab, URL bar, NTP, bookmark, Essentials, Space routing, Glance
    (and expand, split), quick window, a link from another app, `target=_blank`, `window.open`
    with and without `noopener`. Each asserts the new tab's `GetBrowserContext()` is P.
  - `window.opener`, the referrer and the tab-strip opener survive for a link from a P tab.
  - Discard a P tab (Memory Saver, `chrome.tabs.discard`, Koan's pinned-tab unload,
    `DiscardSpaceTabs`): no crash, the replacement is in P, and its autofill and content-settings
    helpers are P's.
  - Singleton tabs and `chrome://settings` never jump to another Space's tab.
- **#751**
  - None of these opens a normal window of P: `Navigate(NavigateParams(P))` with no browser,
    `ShowSingletonTab(P)`, `windows.create` and `tabs.create` from a P extension, service-worker
    `clients.openWindow`, CDP `Target.createTarget`, the post-install UI.
  - "Open in app" on a P tab: no crash, and the app window is P's.
- **#752**
  - PRE_/main: a window with tabs of H and P comes back with each tab in its profile, with
    back/forward, P's cookies and sessionStorage, and Koan's per-tab data.
  - Navigate a P tab, then crash-restore: the last URL is restored (per-tab commands reached H's
    session). P's own `Sessions/` stays empty.
  - Close a P tab, then Cmd+Shift+T, Koan's `ReopenAutoClosedTab` and `sessions.restore`: the tab
    comes back in P.
  - Pinning a P tab writes nothing to H's `kPinnedTabs`.
  - Clearing P's history prunes P tabs' entries; clearing H's leaves them.
  - Window sync with a P tab across two windows: take and put back the live page without a crash
    or a deleted page, and no `kWindowSyncState` in P.
  - With session sync on, no P URL is uploaded under H's account (guard).
- **#753**
  - A different extension in each profile: the toolbar, the URL pill, badges and the popup follow
    the active Space, and the popup runs in P.
  - Click an H-only extension's action, and press its command, on a P tab: no crash.
  - The extensions menu's site access on a P tab: no crash, and the grant lands in P.
  - A Web Store install from a P tab installs into P; the post-install UI uses the H window.
  - Window-level extension side panels follow the Space.
- **#754**
  - From a P extension, on its own tab in the H window: `tabs.get`, `tabs.query({currentWindow})`,
    `tabs.update`, `scripting.executeScript`, `tabs.captureVisibleTab`, `windows.getAll` and
    `windows.getCurrent` all work.
  - `tabs.get` with an H tab's id fails.
  - `tabs.onCreated/onActivated/onRemoved` reach P's extension for P tabs and never H's.
  - `tabCapture` from H can't capture a P tab.
  - `windows.create` and `tabs.create` from P land in a Space of P in an H window.
- **#755**
  - In a P tab, the URL bar's suggestions, search engine and Switch to Tab come only from P.
  - Switching Space switches the omnibox's profile.
  - A download in a P tab shows in the download bubble, the animation and the Library, and is
    labelled or filtered by profile.
  - Cmd+D and the star on a P tab write to P's bookmarks, and the star reflects them.
  - Move to Reading List from a P tab uses P's reading list.
  - Library > History, the history side panel and the app menu's history follow the active
    profile.
  - A P site's notification names its Space.
- **#756**
  - Each move path (drag, Move to Space, routing, Space delete, Set Profile, window sync) asks,
    then reopens the tab in the target profile with its navigation entries.
  - A tab dragged to another H window, within the same profile, keeps its WebContents.
  - Tearing off a web-app-controlled P tab: no H app window holds a P tab.
- **#757**: the migration fixture (as in the issue), plus no partition data left reachable from H.
- **#758**: two source profiles import into two Koan profiles, with the extensions only in theirs.
- **#759**
  - Koan prefs set in H apply to P tabs: Glance, close on back, the throbber, rename tabs, pinned
    close behaviour, the NTP choice, shortcuts on the sad tab.
  - `chrome://settings` (Koan sections) from a P tab edits H's Koan settings.
  - Per-profile search engine and downloads folder.
  - Clear Cache on a P tab clears P.
- **#760**
  - Agent switches and the take-over limit set in H apply in a saved-profile (P) agent tab.
  - Extensions on and off in a P agent tab.
  - A strict agent task opens no second window.

## 5. Not checked

- Whether a `SessionStorageNamespace` from P's partition restored with H's context (or the
  reverse) CHECKs in content (`dom_storage_context_wrapper.cc:404-413`,
  `WebContentsImpl::CreateWithSessionStorage`). #752 removes the mix either way.
- `SitePermissionsHelper`, `ActiveTabPermissionGranter` and `PermissionsUpdater` with an H profile
  and a P tab, beyond the menu CHECKs above.
- `AutocompleteActionPredictor::StartPrerendering` and `SearchPrefetchService` with H's services
  and a P tab (prerender into the wrong profile is possible).
- About 25 tab-scoped features that take `tab->GetBrowserWindowInterface()->GetProfile()` (Lens,
  Read Anything, Glic, permission-prompt anchors). They need the same tab-versus-window check in
  #755.
- Split view with a P tab and an H tab side by side (`koan_split_header.cc`, `multi_contents_view`):
  no profile check was found, and none was traced.
- DevTools docked to a P tab inside an H window (`devtools_window.cc`): not traced.
- Android, ChromeOS and `ash/` code.
