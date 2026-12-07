# Real profiles, step 1: a Chromium profile per Koan profile (#749)

Date: 2026-12-05. Chromium 158 (pristine `git show HEAD:`). Tracker #742, design
`profiles-arc.md` (option a2), audit `profiles-arc-audit.md` (#761). Everything
is behind `features::kKoanRealProfiles` (off by default, chrome://flags
"Koan real profiles", or `--enable-features=KoanRealProfiles`).

## What this step does

- **The list.** Koan's profiles are `prefs::kRealProfiles` in **local state**
  (`koan.profiles.real`: `[{dir, name, color}]`), because profiles belong to the
  whole "User Data", not to the host's prefs. `dir` is the folder ("Profile N")
  and is the profile's id everywhere in Koan. `Default` is the host that owns
  every Koan window and is never listed. Pure logic: `koan_profile_list.h`.
- **Create** (Settings' New Profile, the Set Profile menu's New Profile...):
  `ProfileManager::CreateMultiProfileAsync(name, placeholder avatar,
  is_hidden=false)`. Its attributes entry and folder path are made
  synchronously, so Koan finds the one new entry, lists it, omits it and
  returns its folder at once; the profile loads in the background.
- **Rename / recolour:** Koan's list; a rename also sets Chromium's
  `SetLocalProfileName()`. Colours are the containers' palette.
- **Delete:** since #759, Arc's rule ("Per-profile settings" below): refused
  while a Space uses it; then its tabs in Koan's windows go (the audit's
  conditional crash: `DeleteProfileHelper` closes only the profile's own
  windows, and it has none), it leaves the list, its keep-alive goes, then
  `DeleteProfileHelper::MaybeScheduleProfileForDeletion()`.
- **Clear Data:** `BrowsingDataRemover` on the profile, site data and cache
  (`IMPORTANT_SITES_DATA_TYPES`).
- **Startup:** a `ChromeBrowserMainExtraParts` omits every listed profile in
  `PreProfileInit()` and loads every one with `ProfileManager::GetProfile()` in
  `PostProfileInit(initial)`, before `PreBrowserStart()` and the session
  restore. A listed folder Chromium no longer has leaves the list. (Reading
  ProfileAttributesStorage in `PreProfileInit()` has upstream precedent:
  `ChromeBrowserMainPartsLinux::PreProfileInit()` does it for per-profile
  app ids.)
- **Kept loaded:** a `ScopedProfileKeepAlive` per profile from load until it is
  deleted (`kDestroyProfileOnBrowserClose` is on on Linux and Mac; the audit's
  crash row 3).
- **Spaces:** `SpaceData::profile` (folder; empty for Default) next to
  `container`. Stored in `koan.workspaces.list` entries as `"profile"` (only
  when set, so a Default Space is stored exactly as before), in each tab's
  session data as `koan.space_profile` (same rule), and in window sync's
  `SpaceRecord::profile`. The old `"container"` field is still read and written
  for the migration (#757). Picking a real profile clears the Space's container.
- **Settings > Tab Management > Profiles** lists the real profiles with the flag
  on (rename, colour, Clear Data, Delete, and a New Profile row); the
  extension row is a container's and is left out; the proxy row is the
  profile's own since #795.

## Decisions

| Upstream piece | Verdict | Why |
|---|---|---|
| `ProfileManager::CreateMultiProfileAsync` | **reuse** | the one public way to make a numbered profile with a name |
| `ProfileAttributesEntry::SetIsOmitted` | **override** (DCHECK patch) | upstream allows only ephemeral profiles to be omitted; Koan's are kept and hidden. Omitted is in-memory only, so Koan re-applies it each start |
| `ProfilePicker::GetStartupMode` profile count | **reuse** Koan's existing hook | `CountVisibleProfiles()` skips omitted entries, so Default + Koan's profiles start normally |
| `ProfileManager::GetProfile` (sync) at startup | **reuse** | as `AutoloadProfiles()`; the issue needs the profiles loaded before windows restore |
| `ScopedProfileKeepAlive` origin | **reuse** `kHeadlessCommand` | no Koan origin without patching the enum; it is upstream's origin for a profile that belongs to no window |
| `DeleteProfileHelper::MaybeScheduleProfileForDeletion` | **reuse** | Koan closes the profile's tabs in host windows first |
| Chromium's profile UI (avatar menu, picker, `last_active_profiles`) | **lock, #751** | "Windows (#751)" below |
| A Space's tabs opening in its profile | **#750**, below | |

## Step 2: a Space's tabs are its profile's (#750)

One rule, in `koan_space_containers.h` (`ProfileForNewTab()`): a new tab is
made in, in order, its opener's profile (`window.open()` shares the
BrowsingInstance); an extension page's (its links, the PDF viewer's tabs); in
a Spaces window,
the profile of the Space it lands in (the one asked for, its page's, the
active one, or a route's: `ProfileForSpaceTab()`); in a normal window without
Spaces, its page's; else the window's. `chrome.tabs.create()` names no
extension upstream, so `OpenTabHelper::OpenTab()` calls
`PlaceExtensionTab()`, which moves the tab to the first Space of the calling
extension's profile. A Space whose profile hasn't loaded yet (just made)
gives the window's until it has. chrome://settings stays the host's (#759:
Koan's sections read the host's prefs from any profile, and a profile's own
pages open from Settings > Profiles).

**The Space's empty tab stays the host's.** A tab's per-tab session commands
go to its own profile's `SessionService`, which tracks no window and drops
them (`profiles-arc.md`, "Session restore: the split"), so a Space whose only
tab was of its profile didn't come back after a restart (#749's
`CreateRenameRecolourAndReload` caught it). Until #752 routes them, the
hidden empty tab is the window's (`MatchEmptyTabsToSpaceContainers()` also
matches the window's profile), and a page loaded in it opens in a new tab of
the Space's profile instead (`ProfileForNavigation()`). A Space's other tabs
of its profile still don't come back after a restart until #752.

| Upstream piece | Verdict | Why |
|---|---|---|
| `CreateTargetContents` (`browser_navigator.cc`) | **override** (C2's hunk grows) | the one place a new tab's `WebContents` is made: in its first `SiteInstance`'s context, which C2 gives the Space's profile |
| `NavigateImpl`'s "link from a different profile" check (`:942`) | **override** | compared with the window's profile it dropped the source of every navigation from a Space's tab (the URL bar opened a new tab, links lost `window.opener` and the referrer); compared with the tab's profile it drops only a source of another profile than the tab |
| `NavigateImpl`'s `initiating_profile` (`:674`) | **reuse** (left the window's) | it picks windows (`GetOrCreateBrowser`, Switch to Tab's search, Incognito); setting it to a Space's profile would open real windows of that profile (#751's lock) |
| web-app navigation capturing (`MaybeHandleAppNavigation`) | **lock** for a source of another profile | the app windows are the host's (#751 owns P's apps) |
| `TabLifecycleUnit::FinishDiscard` | **override** (C3's hunk) | the replacement in `old_contents`' context: `TabModel::DiscardContents()` `CHECK_EQ`s it (the audit's crash row 1) |
| `TabFeatures::WillDiscardContents` | **override** (new patch, 2 hunks) | the replacement's autofill, content-settings and other helpers from the tab's profile, as `Init()` does |
| `GetIndexOfExistingTabMatchingURL` (Switch to Tab, singletons) | **reuse** #743's hook | `IsOutsideSpaceProfile()` also leaves out a tab of another profile than a tab for its page would open in here |
| Window sync's placeholder (`koan_window_sync_items.cc`) | Koan code | made in the live page's profile, so the swap passes `TabModel::DiscardContents()`'s check (the audit's crash row 2; restoring one with no live page into its profile is #752) |
| Glance, the quick window | Koan code | `ProfileForSpaceTab()`; Glance in its tab's profile |
| `OpenTabHelper::OpenTab()` (`chrome.tabs.create`) | **hook** (new patch, 4 lines) | `PlaceExtensionTab()`: a Space of the extension's profile |
| #744's reopen in place (`ReopenInSpaceProfile()`, its catch-all `MatchTabsToSpaceProfiles()`) | Koan code | it swaps in contents of the tab's own profile, so `MustReopenInSpaceProfile()` is false for a tab of another real profile than its Space's (`ProfileForSpaceTab()`): no swap across profiles (`TabModel::DiscardContents()`'s check), and no host container partition made inside a real profile. Containers still reopen within the host. Moving across profiles is #756's. **Since #756:** a tab of another real profile than its Space's reopens across, as a new tab in its place (insert + `DetachAndDeleteWebContentsAt()`, never a swap), also from the catch-all; see `space-containers.md`, "Arc's question, and moves across real profiles (#756)" |

Left for the other issues, with their seams: the session (P tabs restored into
the host after a restart; fixed in step 5, #752), the toolbar's extensions on a P tab (#753),
the tabs API's view of windows (a P extension's background page finds no
window, #754), and moving a tab to a Space of
another profile, also by a route or a quick window's Move (#756, done:
`space-containers.md`).

## Step 3: the window's UI follows the active Space's profile (#755)

One rule, `ActiveProfileOf(window)` (`koan_space_containers.h`): in a window
with Spaces, the active Space's profile (`ProfileForSpaceTab()`, so the
Space's, not its hidden empty tab's, which is the host's); in a window
without Spaces, its active tab's when Koan hosts that profile; else the
window's. `KoanActiveProfileController` (per window) follows it on a tab or
Space switch (a `TabStripModelObserver`, in the same task as
`Browser::OnActiveTabChanged()`, so nothing is drawn with the old profile), a
Space's profile set or loaded (`AddSpacesChangedCallback()`), and goes back
to the window's profile before a shown profile is destroyed
(`ProfileObserver::OnProfileWillBeDestroyed()`). Off, or in Incognito, it
does nothing.

| Upstream piece | Verdict | Why |
|---|---|---|
| `LocationBarView::Init()` → `ChromeOmniboxClient(…, browser_->GetProfile())` → `ChromeAutocompleteProviderClient` | **override** (new patch: `OmniboxController::SwapClientForKoan()`) | every provider takes its stores (history, `InMemoryURLIndex`, shortcuts, bookmarks, `TemplateURLService`, top sites, tab matcher, zero-suggest cache) from the provider client, and several keep them from their constructor (`KeywordProvider`, `ShortcutsProvider`), so a client that changes profile in place isn't safe. Koan makes a client and a controller per profile the URL bar shows and swaps them; the others stay on the `LocationBarView` (an owned class property) so a Space switch makes nothing and a match the edit model still holds keeps its provider. The client also brings the classifier, keyword mode, favicons and what is recorded on accept (shortcuts, the action predictor, prefetch) |
| Rebuilding the whole omnibox (controller and view) | **rejected** | `OmniboxViewViews` and the popup keep the controller; rebuilding them flickers and loses the typed text |
| The text in the box | kept | upstream saves the leaving tab's state and restores the new tab's in `LocationBarView::Update()`; the swap only clears the popup's result (`StopAutocomplete(true)`) |
| IPH rows (`show_iph_matches`) | **off** for a Space's profile | `ChromeOmniboxClient::OpenIphLink()` navigates with `NavigateParams(profile)` and no window, which would make a real window of that profile (#751's lock) |
| `SelectedKeywordView` (`GetKeywordIcon`, `SetKeyword`) | **override** (new patch, 2 lines) | it reads the window's `TemplateURLService`; a keyword only the Space's profile has would show no name |
| `TabMatcherDesktop::GetOpenWebContents()` window filter | **override** (#474's hunk grows) | it looks only at windows of its profile; a Space's profile has none. `HostsProfileTabs()` adds the host windows, and `IsOutsideOmniboxProfile()` keeps only the tabs of the URL bar's profile |
| `GetIndexOfExistingTabMatchingURL()` with `params.browser == nullptr` | **fix** (#743's hunk) | #747's review: the Space of the window looked in decides |
| Container history filters (#474, #525, #725: `FilterSpaceHistoryMatches()`, the Library's Which profile?) | **retired** with the flag on | a real profile has its own history; the Default Space's URL bar would have hidden pages its old containers visited. With the flag off they stay as they were. "Keep history apart" stays in Settings (it is #759's page) and does nothing with the flag on |
| `@gemini`/`@aimode` (`AiStarterPackFilter`) | Koan code | one for each Space profile the URL bar shows, as for the window's |
| `DownloadBubbleUIController` (`profile_`, `update_service_`, `offline_manager_`) | **override** (new patch: `SetProfileForKoan()`) | **the active profile's downloads**, not every profile's labelled: upstream's bubble and its update service are one profile's (a per-profile `KeyedService` with its caches), so following the active profile reuses them whole, where a merged list would mean a second cache and a patched model; and it is the rule the URL bar and history already follow (a profile is a separate browser, as in Arc, and the screen-sharing case of #474). A Work download in progress shows again when a Work Space is shown, and chrome://downloads in a Work tab shows Work's |
| `DownloadBubbleUpdateService`'s window notifications (8 × `GetForProfile(profile_)->ForEach`) | **override** (new patch) | `ForEachDownloadBubbleWindow()`: the windows whose bubble shows that service |
| `IsForDownload` (`GetForDownload()`: the password prompt of a scanned archive), `may_show_details` | **override** | a window that shows the profile's downloads; the window's own profile's last active window |
| `FindBrowserToShowAnimation` | **reuse** | finds the download's tab's window, any profile |
| The Library's Downloads, Zen's download animation | Koan code | the Library re-reads on a profile change; the animation watches every profile the window has shown, and plays for this window's tabs |
| `ExtensionSidePanelManager` (window-scoped) | **override** (new patch: `SetProfileForKoan()`) | it lists the window's profile's extensions; the tab-scoped managers already use the tab's profile |
| `ExtensionViewHostFactory::CreateSidePanelHost` | **override** (new patch, 1 line) | it made the page in the window's profile (also for a tab's entry); now the tab's, or the window's active profile |
| The URL pill's "blank page" check (`IsBlankPage()`) | Koan code | the tab's own profile (its search engine's new tab page) |

The bookmark star and Cmd+D, Reading List, the history side panels, the app
menu's history, Library > History, the tab auto-closer and notifications
naming their Space are step 5 (#784).

## Step 5: a profile's bookmarks, reading list and history (#784)

Two rules, as step 3's. An action on a tab (Cmd+D, Bookmark This Page, the
bookmark bubble and the editor it opens, Move to Reading List, marking a
page read) uses the **tab's own profile** (`TabDataProfile()`): the star
(`BookmarkTabHelper`) already reads the tab's, so the two agree. A list the
window shows (the bookmarks bar and the menus it opens, the app menu's
Bookmarks and History, the Reading List, bookmarks and history side panels
(by date, and Journeys),
Library > History) is the **active Space's profile's** (`ActiveProfileOf()`,
the URL bar's). They differ only on the Space's hidden empty tab (the
host's, step 2) and on a tab of another profile in a Space (#756). The tab
auto-closer and notifications use the tab's own (or the notification's)
profile.

Design. Upstream's bookmark UI (`BookmarkBarView`, `BookmarkMenuDelegate`,
`BookmarkContextMenu`, drops) takes its profile from the window it is
given, and hands that window on to every menu it opens. So Koan gives it
the window as the profile sees it (`ActiveProfileWindowOf()`: a
`KoanProfileWindow`, #753's, kept per profile by
`KoanActiveProfileController` until the profile is destroyed), and swaps the
bar's on a Space switch (`BookmarkBarView::SetBrowserForKoan()`). Opening a
bookmark goes through `Navigate()`, which unwraps the window, so the tab
lands in the Space (#750). The side panels' pages are WebUI made in a
profile when the entry's view is made: their coordinators make them in
`ActiveProfileOf()`, and the controller clears the cached views after a
switch and shows an open one again (`ReloadProfileSidePanels()`, posted).

| Upstream piece | Verdict | Why |
|---|---|---|
| `chrome::BookmarkCurrentTab`, `CanBookmarkCurrentTab` (`browser_commands.cc`) | **override** (grown patch) | the window's `BookmarkModel`; the tab's profile's now |
| `BookmarkBubbleView` (`ShowBubble`, the delegate's Remove, Edit..., `ApplyEdits`) | **override** (grown patch) | the profile is taken from the tab when the bubble opens, so a Space switch before it closes can't write another profile's node |
| `BookmarkEditor::Show` | **reuse** | the bubble passes its profile |
| `GetReadingListModel` and `MoveTabsToReadLater` (`browser_commands.cc`) | **override** (grown patch) | each tab's profile's list |
| `BookmarkBarView` (`browser_`, `bookmark_service_`, `managed_`) | **override** (new method `SetBrowserForKoan()`) | no way to give the bar another profile; `Init()`'s service part again over the new window. The saved tab group bar keeps the real window |
| `BookmarkMenuDelegate`, `BookmarkContextMenu(Controller)` | **reuse** over the profile window | made by the bar and the app menu with the window they have |
| `AppMenu::CreateBookmarkMenu()` | **override** (grown patch) | the delegate over `ActiveProfileWindowOf()`; the observation removed through the delegate's own service |
| `BookmarkSubMenuModel`, `ReadingListSubMenuModel` | **reuse** | the window's (Show bookmarks bar is the window's setting); their commands are the ones above |
| `RecentTabsSubMenuModel::BuildLocalEntries()` | **override** (new patch, 5 lines) | one recently closed list for every profile (the window's, #752 keeps the tab's profile in its data): a closed tab of another profile is left out. Windows, Spaces and splits stay. Cmd+Shift+T: the row below (#797) |
| Reading List, bookmarks (⌘B), history (`kByDateHistoryInSidePanel`, off by default) and history clusters (Journeys: the app menu's History > Show history in side panel) side panels | **override** (4 new 1-line patches + `side_panel/BUILD.gn`) | each coordinator makes its WebUI in the window's profile; their page handlers already find the window through `webui::GetBrowserWindowInterface()` |
| Tabs from other devices, comments side panels | **not done** | off in Koan (no sync, no collaboration) |
| Koan's Library > History | Koan code | follows `AddProfileChangedCallback()`: the profile's history, its auto-closed tabs and Clear history / Forget; the recently closed tabs are the window's, filtered by profile (`IsClosedTabOfProfile()`); Which profile? is gone (`Profiles()` is empty) |
| Koan's tab auto-closer | Koan code | a closed tab goes in its own profile's `koan.auto_closed_tabs`; each window watches every real profile's history for deletions (`ObserveHistoryOf()`), and a profile's deletion forgets only its closed tabs. The setting and its notice stay the host's (#759) |
| Koan's page notifications | Koan code | a real profile's page or service worker names the Space of a tab of its site, else the active Space if it uses the profile, else the first that does, else the profile's name; a click on a closed tab's notification shows its Space in the host window. A worker's `openWindow()` is #751's |
| Bookmarks per Space (#480) | Koan code | still per Space inside a profile's own `BookmarkModel`: the Spaces row and Spaces… list only the Spaces of the bookmark's profile (`SpacesFor()`), the setting and window sync are the host's, and deleting a Space strips its id from its profile's bookmarks. A bookmark in the Work model never shows in a Default Space, whatever its Spaces |
| Settings' Keep history apart for each profile | **hidden** with the flag | each real profile has its own history |
| `chrome::RestoreTab()` (Cmd+Shift+T in a window, `browser_tab_restorer.cc`) | **override** (new patch, #797) | the active Space's profile's last closed tab first (`RestoreActiveProfileTab()`: the first entry the ⋮ menu's History lists), then upstream's most recent entry of any profile, which reopens in its own profile (#781) |
| chrome://bookmarks: `BookmarksUI::BindInterface()` → the window's `BookmarksServiceFeature` (`BrowserWindowFeatures`, over the window's profile) | **override** (new patch, #803) | the page's tree and edits come from that mojo `BookmarksService`, not from `chrome.bookmarks` (which was already the tab's), so a Work tab listed Default's. A tab of another Koan profile is bound to a `BookmarksServiceFeature` of its own profile (`BookmarksServiceFeatureFor()`, profile user data with its own `UnownedUserDataHost`) |
| Bookmark All Tabs (`bookmarks::ShowBookmarkAllTabsDialog()`) | **override** (new patch, #797) | the active Space's profile's `BookmarkModel` (`BookmarkAllTabsProfile()`, the bar's) and only that profile's tabs of the window (`LeavesOutOfBookmarkAllTabs()`): Default's hidden empty tab and the other profiles' Spaces' tabs are left out |
| The Mac's menu bar Bookmarks and History menus (`BookmarkMenuBridge`, `HistoryMenuBridge`, `-[AppController setLastProfile:]`) | **override** (grown `app_controller_mac.mm`, 3 new `.mm` patches, #797) | the profile the last active window shows (`MenuBarProfile()`, the bar's): AppController keeps `_lastProfile` the host (new windows, incognito commands, prefs) and makes only the two menus over the shown profile, again when a window's shown profile changes (`AddShownProfileChangedCallback()`) or another window becomes main. The History menu's recently closed are the host's list filtered to the profile (`ClosedTabsProfileOf()`, `HidesClosedEntryOf()`), reopened from it; a bookmark of a Koan profile opens in a Koan window (`FindHostWindowForProfile()`). Compiled by CI's Mac compile; **needs a Mac pass** |

## Windows (#751)

A Koan profile P has no windows of its own: every Koan window is Default's
(the host's), and P's tabs live in it, in the Spaces that use P. Hooks and
helper: `src/browser/ui/views/koan_profile_windows.h`; REBASE rows "Real
profiles: ... (#751)". With the flag off none of it runs.

| Upstream path | Verdict | What Koan does |
|---|---|---|
| `Navigate()` with no window for P (service worker `clients.openWindow`, CDP `Target.createTarget`, notifications, downloads opened in the browser), `GetOrCreateBrowser(P)`, `kNewWindow` for P | **redirect** (`NavigateImpl` hook) | a tab of P in the last active Koan window (a new one for `kNewWindow`, or with none open), in a Space of P: the active Space if it uses P, else the first one that does, else a new Space named after P. The page is made in P (`CreateTargetContents()` would make it in the window's profile; #750 can share `koan::OpenTabInProfileSpace()`). Navigation capturing is off for it (no app of the host's takes it) |
| `ScopedTabbedBrowserDisplayer(P)` (`ShowSingletonTab()`, `chrome::ShowSettings()` and the other chrome:// pages, downloads, notification settings), `browser_window_util::GetLastActiveNormalBrowserWithProfile(P)` (`tabs.create`, `runtime.openOptionsPage`, an extension page's `window.open`, the task manager) | **redirect** | the last active Koan window; the tabs its caller opens there in the same task are P's, in a Space of P. A singleton tab is looked for among P's tabs only |
| `Browser::Create(TYPE_NORMAL, P)` (`chrome::NewEmptyWindow(P)`, `windows.create` from P's extension, `OpenInChrome()` from P's app window, the Mac's Dock New Window after P's app window was last) | **redirect** (the safety net) | a new Koan window (Default's, no session restore), whose new tabs in the same task are P's; they get a Space of P once the window has made its Spaces and joined window sync; a new tab page there becomes the Space's empty tab, the host's (#750), and the window shows a Space of P made from it |
| P's popup, app, DevTools and PiP windows | **reuse** | stay P's own windows |
| Open in App on a P tab (`ReparentWebContentsIntoBrowserImpl()`'s `CHECK_EQ`, the audit's crash row 7) | **override** | the move is allowed into P's app window, and from it back into a Koan window (Open in Koan, a link out of the app's scope), where the tab goes to a Space of P |
| `--profile-directory=P` (launch, a running Koan, the Mac) | **redirect** | the startup profile is the host; the launch's URLs (opened, or appended by a session restore) are P's tabs, in a Space of P. An app's launch (`--app-id`, `--app`) keeps P |
| `kProfileLastUsed`, `kProfilesLastActive` | **lock** | P is never the last used profile nor a last active one (read and written), so no start opens a window of P |
| Ctrl+Shift+M (avatar menu), the app menu's Profile submenu (Add, Manage profiles, Guest, Close profile), `IDC_CLOSE_PROFILE` (would close every Koan window) | **lock** (command policy rows, no patch) | do nothing, hidden |
| chrome://profile-picker, chrome://settings/manageProfile | **redirect** (BrowserURLHandler) | Koan's Profiles settings, chrome://settings/koan/tabs |
| The launch picker | **reuse** #749's count | omitted profiles don't count, so no picker with any number of Koan profiles |
| The Mac's Profiles menu and the Dock menu's profiles | **lock** | `HidesProfilesMenu()` is true with the flag: no `ProfileMenuController`, so neither lists a profile |

Not here: P's extensions seeing Koan windows' tabs, and `tabs.create` with no
window of P (both #754, "Extensions' tabs and windows" below), session restore
of P (#752). `FindNormalBrowser(P)` in navigation capturing (a link out of a P app's
scope) finds no Koan window, so it opens a new one through `Browser::Create()`.
A link's new window (`kNewWindow`) is Zen's New Blank Window while other windows
are synced (`WillOpenWindowForNavigation()`, as upstream's path): it has no
Spaces, so P's tab there has none. chrome://settings opened for P is the
host's, in P's Space, as #750 keeps it; Settings > Profiles opens P's own
pages (#759).

## Step 4: the extensions UI follows the active tab (#753)

A window's extensions are its front tab's profile's: the toolbar's
extensions container (hidden in the single toolbar, but it owns the view
models, popups, the actions' shortcuts and the extensions menu), the URL
pill's buttons, pins (each profile's `ToolbarActionsModel`), badges, popups
(made in the profile, so `chrome.storage` is its own), the menu's site
access, and the extensions' named shortcuts. The tab's profile, not the
Space's (step 3's `ActiveProfileOf()`): the Space's hidden empty tab is the
host's (step 2), and an extension of P can't run on a host tab (no
`ExtensionAction` there, no popup), so a Space of P with no page in front
shows Default's extensions until #752 makes that tab P's; then the two rules
agree. The window-level extension side panels are step 3's and follow the
Space; an action that opens its side panel reaches them through the window.

Design. Upstream's extensions UI takes its profile once, from the window it
is given (`browser->GetProfile()` in `ExtensionsToolbarDesktop`,
`ExtensionsToolbarViewModel`, `ExtensionActionViewModel::Create`,
`ExtensionsMenuViewModel`, `ExtensionPopup`, `CreatePopupHost`), and reaches
the window only through `BrowserWindowInterface` (user data, `GetWindow()`,
features). So Koan gives it a `KoanProfileWindow` (`koan_profile_window.h`):
every call forwarded to the window, except `GetProfile()`. On an active-tab
change, `KoanProfileExtensions` (per window, `koan_profile_extensions.h`)
posts a task that has `ToolbarView::ResetExtensionsContainer()` (new hook)
make the container anew over the profile's window (which the container owns);
the pill drops its buttons and menus first and rebuilds after. Posted: a
popup's link may switch the tab from inside the popup's own call stack, and
the old container closes its popups synchronously. For the one task between,
`HidesExtensionAction()` hides the old profile's buttons, and the guards
below make its actions inert. `Navigate()` unwraps the window first
(`UnwrapProfileWindow()`), so a tab the UI opens (Manage Extensions, options,
the Web Store) lands as any tab does (#750).

| Upstream piece | Verdict | Why |
|---|---|---|
| `ToolbarView`'s extensions container | **override** (new method `ResetExtensionsContainer()`) | no way to give an existing container another profile; made anew at the same index and flex order |
| `ExtensionsToolbarDesktop` and its view models, menu, popups | **reuse** over a `KoanProfileWindow` | the profile they take from the window is the tab's; no patch |
| `ExtensionKeybindingRegistryViews` (window's, `BrowserWindowFeatures`) | **reuse** + a second one of the tab's profile while its tab is in front (profile constructor); the window's passes the key on (`IsCommandOffInWindow()` in `ExecuteCommands()`) | both register the same accelerators at high priority; the active profile's runs |
| `ExtensionActionRunner::RunAction` | **guard** (the #473 hunk grows) | another profile's `Extension` has no `ExtensionAction` in the tab's profile (crash row 4) |
| `HasPopupOnActiveTab` (`chrome.action.openPopup`) | **guard** (new patch) | the container is the tab's profile's; another profile's extension would hit `ShowToolbarActionPopupForAPICall()`'s null action (crash row 8 and the CHECK behind it). A P extension's `openPopup()` still finds no window of P (#754) |
| `ExtensionsMenuViewModel` site access | **reuse** | made for the profile window: the CHECKs at `:676, 733, 911` see the tab's profile, and the grant goes into its `PermissionsManager` (crash row 5) |
| `ExtensionActionViewModel::TriggerPopup` CHECK (`:762`) | **reuse** | the action is the tab's profile's (crash row 6) |
| `ExtensionInstallUIDesktop`'s `FindOrCreateVisibleBrowser` | **hook** (new patch) | a real profile has no window; the post-install dialog goes in Koan's window with its tab. The install prompt already uses the tab (`extension_install_prompt_show_params.cc:44`); webstorePrivate installs into the Web Store tab's profile. `OnInstallFailure`'s infobar still looks for a window of P and shows nothing (#754) |
| `TabMenuModel::Build`'s extension items (`:692`) | **override** (2 lines) | the tab's profile's `MenuManager` |
| `UnloadController` (`:376`) | **override** (1 line) | a P extension page's beforeunload runs |
| chrome://extensions | **reuse** #750 | a new tab for it opens in the active Space's profile; Switch to Tab never takes another profile's |
| uBlock Origin | **reuse** | `koan::ublock::OnInstalledExtensionsLoaded()` runs per profile; a new real profile gets it on its first load |

Seams left: the tabs and windows APIs for a P extension (#754: its popup's
`tabs.query({currentWindow})`, `action.openPopup()` from P, the install
failure infobar), the Space's empty tab being the host's (#752).

## Step 5: the session keeps each tab in its profile (#752)

The host's `SessionService` records every tab of its windows, a real
profile's included, with the tab's profile in its extra data
(`koan.tab_profile`, `kTabProfileSessionKey` in `koan_session_data.h`; only
for a real profile's tab, so Default's tabs are stored as before). Every
restore creates the tab in that profile.

| Upstream piece | Verdict | Why |
|---|---|---|
| `GetSessionTabHelperDelegate` (`session_tab_helper_factory.cc`) | **override** (new patch, 1 line) | per-tab commands went to the tab's profile's `SessionService`, which tracks no Koan window and drops them (`ShouldTrackChangesToWindow`); `koan::SessionProfileOfTab()` gives the window's profile. So do Koan's own per-tab data (`WriteToSession()`) and `AppTabHelper` (new patch, 1 line) |
| `CreateRestoredTab` (`browser_tabrestore.cc`) | **override** (the existing patch grows) | one `Profile* const profile = koan::ProfileOfRestoredTab(...)` replaces the window's profile for the session storage map, `CreateParams`, the container `SiteInstance`, the app id and the entries. Covers startup and crash restore, Recently Closed, `sessions.restore` and Koan's `ReopenAutoClosedTab` |
| `SessionRestoreImpl::RestoreTab` (`session_restore.cc`) | **override** (the existing patch grows) | the session storage namespace is recreated in the tab's profile's partition (`NavigationControllerImpl` `DCHECK`s a namespace is its partition's) |
| `StoragePartition::DeleteStaleSessionData` | **reuse** | upstream prunes only the restored profile's; Koan runs it for every loaded Koan profile once the host's session is restored (`DeleteStaleProfileSessionData()`) |
| `BrowserTabStripModelDelegate::CreateHistoricalTab`, `BrowserLiveTabContext` | **reuse** | a closed tab already goes into the host's Recently Closed; its Koan data (with the profile) comes from `GetExtraDataForTab` |
| Window sync (`koan_window_sync_items.cc`) | Koan code | an item records its profile (`ItemRecord::profile`, saved only when set); a placeholder with no live page is made in it, and none is made for a profile that is gone |

A tab whose profile is gone (deleted between runs; a Recently Closed entry
of a deleted profile) is created in the window's profile with one
about:blank entry and its session storage dropped, and closes once it is in
its window (`containers::BlankRestoredTab()`, as a deleted container's tab).
With the flag off nothing changes: per-tab commands go to the tab's profile
(the window's) and a recorded profile is ignored.

Left for later, with their seams: the pinned-tab startup list
(`PinnedTabCodec`, read only when the startup setting isn't "continue where
you left off"; done in #808, see "Essentials per real profile"), history deletion's tab pruning (`navigation_entry_remover.cc`),
session sync and saved groups under the host (sync is off in Koan), dropping a deleted profile's Recently Closed entries at deletion (they
restore as dropped tabs), and `kPinnedTabRestoreToPinnedUrl` read through the
tab's profile (#759's per-profile settings).

## Extensions' tabs and windows (#754)

An extension belongs to one profile, as in Arc. The tabs and windows APIs show
an extension of a Koan profile P the Koan windows (normal windows of Default)
as its own windows, and only P's tabs in them are listed, addressable and
evented; the host's extensions see the same windows with only the host's tabs.
A tab of another profile is to an extension what a missing tab is upstream
("No tab with id", "No tab at index", "No selected tab" for the active-tab
defaults). One header, `koan_profile_extension_tabs.h`; REBASE rows "Real
profiles: a Koan profile's extensions see the Koan windows..." and "...events
per profile". With the flag off every helper says no.

| Upstream piece | Verdict | What Koan does |
|---|---|---|
| `windows_util::CanOperateOnWindow`, `GetCurrentWindowController`, `ExtensionTabUtil::GetControllerFromWindowID` (a window id), `TabsQueryFunction::MatchesWindow`, `GetLastActiveBrowserWithProfile` in `tabs.query({lastFocusedWindow})` and `tabCapture` | **override** | a Koan window is also P's (`ShowsWindowToExtensionsOf()`, `FindWindowForExtensionsOf()`, `LastActiveWindowForExtensionsOf()`): windows.get/getAll/getCurrent/getLastFocused, `currentWindow`, `windowId` work for P. This is #775's noted gap: `tabs.create` from P's background found no current window |
| `GetControllerInProfileWithId()`, `GetLastActiveBrowserWithProfile()` themselves | **reuse** | their other callers (the side panel API, the CRX prompt) are #753's |
| `action.openPopup()` from P (#753's seam) | **override** (#753's patch grows) | its two window lookups also take a Koan window; #753's `HasPopupOnActiveTab` guard refuses while another profile's tab is in front. P's popup's own `tabs.query({currentWindow})` already works: its window controller is the Koan window's, which `CanOperateOnWindow()` now accepts |
| `ExtensionTabUtil::GetTabById` | **override** (B3's hunk grows) | also looks in a Koan window, and refuses another profile's tab (by the original profiles), for every caller but a WebUI page's function (it sees every tab, as in the listings): the extension functions, and the lookups by a tab's own context (webNavigation's cached `onBeforeNavigate`, messaging), which now find P's tabs |
| `TabsQueryFunction::BuildTabList`, `CreateTabList`, `GetScrubTabBehavior` | **override** (#473's hunks grow) | another profile's tab isn't listed (scrubbed fully in any other tab object). `CreateTabList` and the scrub know only the `Extension`: its profile is the one whose `ExtensionRegistry` holds that object (each profile loads its own copy of an extension installed in several, same id) |
| The active-tab defaults (`tabs.update/reload/getZoom/detectLanguage` with no id), `captureVisibleTab`, `tabs.highlight` by index, `tabCapture` | **override** (#473's hunks grow) | "No selected tab" / `kOtherProfileTabError` / "No tab at index" for another profile's tab |
| `windows.remove` of a Koan window from P | **lock** | `kSharedWindowError`: the window holds the host's and other profiles' tabs. The host's extensions can still close it (it is the host's window) |
| `windows.create` from P | **reuse** #751 | `Browser::Create()` makes it a Koan window whose new tabs are P's, in a Space of P; its result lists P's tabs |
| `tabs.create` from P with no Space of P in the window (or no Spaces), or pinned | **Koan code** | `PlaceExtensionTab()` marks the window as hosting P's tabs until `OpenTab()` has navigated (`HostProfileTabsInScope()`), so `NavigateInHostWindow()` makes the tab in P and a new Space named after P (an Essential: in P, in no Space) |
| `TabsEventRouter`, `WindowsEventRouter`, `TabGroupsEventRouter`, `WebNavigationEventRouter` | **override** | each is one profile's and tracked only its profile's windows, so P's tracked none. Each now tracks the Koan windows too and sends only its own profile's tabs (and Spaces), to its own `EventRouter`; before, P's `onCreated/onUpdated` came from the host's router only when a host extension listened, and nothing else reached P |
| `tabGroups` (Spaces) | **override** | a Space is shown to the extensions of its profile (`SpaceInfo::profile`, Default's for a Space without one); `tabGroups.get/query`, `tabs.group({groupId})`, the events. A Space's profile is read from its tabs, so an empty group (upstream's `kCreated` and `kClosed` come with none) has the one Koan last saw with tabs, else the window's |
| #473/#544's off-lists (containers) | **kept** | with the flag on a tab of P is in P's default partition, so a container's off-list never applies to it; the hooks ask both questions at the same places |
| webRequest, DNR, content scripts, the debugger, history, downloads, top sites | **reuse** | per `BrowserContext` upstream: P's tabs reach P's extensions only |

`chrome.sessions`: #752 records each closed tab's profile
(`koan.tab_profile`), and #544's `HidesClosedEntry()`, which every sessions
function already asks, also hides another profile's closed tab
(`containers::IsOtherProfilesClosedTab()`, by the folder; no patch grows), so
the host's extensions no longer list P's closed tabs, nor restore them by id.

Left out: `GetSplitById()` (P can't address a split view by id), and
`tabs.discard()` with no id (upstream picks the least important tab of any
profile; the result is scrubbed for another profile's tab). The rest of
what #754 left out is #796's, below.

### Indexes, moves, a new Space's onCreated, closed tabs (#796)

| Upstream piece | Verdict | What Koan does |
|---|---|---|
| A tab's `index` (`ExtensionTabUtil::CreateTabObject`, so every tab object; `onMoved`, `onAttached`, `onDetached`) | **override** (B3's and the tabs event router's hunks grow) | its place among the tabs the extension sees (its profile's, never Zen's empty tab, nor an agent's tab hidden from it by #798's `HidesTabFromExtensionsOf()`): no gaps (`ExtensionTabIndex()`). With only the `Extension` known, its profile is the one whose registry holds that object, as for the scrub. A move that changes no index for the router's profile (only past other profiles' tabs) sends no `onMoved` |
| Indexes an extension passes: `tabs.query({index})`, `tabs.highlight` | **override** (#473's hunks grow) | read among the tabs it sees (`ModelTabIndex()`, `ToModelTabIndices()`); one it sees no tab at fails as upstream ("No tab at index") |
| `tabs.move` with an index, in the window | **override** | right before the tab the extension sees at that index (or right after its last), of the same pinned state, into that tab's Space, with `TabStripModel::MoveWebContentsAt(…, group)` (`MoveTabForExtension()`): upstream's `GetGroupToAssign()` would put a tab at a Space's edge in no Space, and Koan's heal back into its old one; inside another profile's Space it would join it, and #789's catch-all would reopen it there with a new id. Clamped, not refused: an index always names a place among P's own tabs. Never into or out of an agent's Space (`IsAgentSpace()`, nor as "the first Space of P"): a tab is never placed next to a hidden agent tab, and the agent's Space keeps only its tabs |
| `tabs.move` to another window | **override** | refused (`kNoProfileSpaceError`) when that window has Spaces and none of the tab's profile; else upstream moves it to the end and `MoveTabForExtension()` puts it in place (upstream refuses an index inside a group, and a tab between Spaces would go into the shown one) |
| `tabs.create({index})`, `tabGroups.move({index})` | **reuse** | not mapped: `tabs.create` from P goes into a Space of P (`PlaceExtensionTab()`, #750) whatever the index; a Space's index is a window index |
| A new Space's `tabGroups.onCreated` | **override** (the tab groups event router's hunk) | upstream reports a new group inside `AddToNewGroup()` (`kCreated`, then an empty `kVisualsChanged`), before `KoanWorkspaceController::WriteSpace()` gives its tabs the Space's profile. `RouteGroupChange()` holds every event of a group Koan is making (`IsCreatingSpace()`) and sends `onCreated` with the visuals change `WriteSpace()` makes, now after it writes the tabs (`IsWritingSpace()`), to the Space's profile's extensions only. An agent's Space whose tabs #798 hides gets none: `HidesGroupFromExtensionsOf()` decides that from its tabs, since `IsAgentSpace()` is set only after `WriteSpace()` |
| `chrome.sessions` (`getRecentlyClosed`, `restore`, `onChanged`) | **override** (`sessions_api.cc`'s patch grows) | P's extensions read the host's `TabRestoreService` (`ClosedTabsProfileFor()`), where P's closed tabs are (#752), and see only P's (#754's `HidesClosedEntry()`); `restore` finds the Koan window (`LastActiveWindowForExtensionsOf()`), and #752's `CreateRestoredTab` hook makes the tab in P. With no id it restores the most recent entry it may (`MostRecentClosedIdFor()`). A window or group entry that also holds another profile's tab is not restored whole by an extension (it would bring that tab back); its own tabs are restored one by one. P's `onChanged` fires for any change of the host's list (it carries no data) |

## Agent tabs in a real profile (#760)

Agent containers (throwaway, saved, strict) stay partitions of the host, B3
unchanged. What is new is an agent task in one of the user's real profiles P
(`AgentMode::kProfile`, `koan_agent_containers.h`): `koan open --saved Work`
by an agent the user ticked for "Work (your profile)" in Settings > Agent
Control > Saved containers (`ProfileGrantId()` in `ContainerGrants`, the
saved containers' grants), only with Your logins on and strict mode off
(`ChooseTaskPlace()`; a profile holds the user's own logins). A saved
container wins a name it shares with a profile. The task's tabs are
`WebContents` of P, marked as the agent's (`SetAgentTab()`, as Your logins'
tabs in Default), in a temporary agent Space whose profile is P in the host's
window (`CreateBackgroundSpace(..., dir)`; `IsAgentSpace()` keeps #751's
redirects and `chrome.tabs.create()` from putting the user's P tabs there).
`FindWindow()`, `EnsureAgentWindow()` and `GetContainerTabs()` look in the
host's windows for P (the audit's #760 row on `koan_agent_containers.cc`).

**The switches are the host's.** Every agent block reads "What agents can use"
and the take-over limit through `AgentAccessPrefsOf(context)`
(`koan_agent_access.h`); `koan_real_profiles.cc` sets its source: a listed
profile reads Default's prefs (what Settings shows), not its own (its
defaults, every switch on). Without the host, null: every block applies.
So passwords, autofill, history, the extensions' per-tab blocks (tab ids,
debugger, webRequest by frame, webNavigation) and the take-over limit hold in
P's agent tabs as in Default's; the blocks without a switch (pickers,
passkeys, downloads, open-tab sync, `@tabs`, search engines, ...) key on the
mark and already did.

**Processes of their own.** In Default, an agent tab with Your logins shares
the user's processes, so content scripts still run there (documented). In P,
the tab's `BrowsingInstance`s are marked (`koan_agent_processes.h`) and
content keeps marked and unmarked ones out of each other's processes:

| Upstream piece | Verdict | Why |
|---|---|---|
| `RenderProcessHostImpl::IsSuitableHost` | **hook** (new patch) | every reuse path (sole process per site, subframe/worker reuse, empty hosts, over the process limit, `ReuseExistingProcessIfPossible`) asks it; `ContentBrowserClient::IsSuitableHost()` gets no `IsolationContext` |
| `GetProcessHostForSiteInstance`'s new process | **hook** (same patch) | marked when made for a marked `BrowsingInstance`, before `Init()` |
| `SpareRenderProcessHostManagerImpl::MaybeTakeSpare` | **hook** (new patch) | the spare was initialised with the profile's extensions; taking and then refusing it would `NOTREACHED` |
| `RenderFrameHostManager::ConvertToSiteInstance` | **hook** (new patch) | a cross-site navigation (proactive swap, COOP) makes a new `BrowsingInstance` here: it inherits the mark, as the fixed partition is copied |
| `WebContentsImpl::CreateNewWindow` (noopener) | **hook** (C1's hunk grows) | the new window's new `BrowsingInstance` |
| `CreateTargetContents` (Cmd-click, the context menu) | Koan code | `koan::SiteInstanceForNewTab()` gives a new marked `SiteInstance` of P for a marked source |
| `TabLifecycleUnit::FinishDiscard` | Koan code (C3) | `SiteInstanceForReplacement()` gives a new marked one |
| Prerender (`IsPrerender2Supported`) | Koan code (C4) | `AllowsPrerender()` is false: the prerendered page's `BrowsingInstance` would be the user's |
| `RendererStartupHelper`, `WebRequestAPI` (B3) | **reuse** | `BlocksAgentProcess()` is also true for a marked process with Your extensions off: no extension is loaded there (content scripts, APIs, `externally_connectable`), no worker request is proxied |

**Workers and the tabs API (#798).** With Your extensions off (the tab's
group, `kAgentGroupWithoutExtensions`), P's extensions see nothing of the tab:

| Upstream piece | Verdict | Why |
|---|---|---|
| Service workers: `NavigationRequest`'s `skip_service_worker` (via `WebContentsImpl::DoesWebContentsDisallowServiceWorkerControl()`), `ServiceWorkerClient` (window client at commit, worker client when made), `ServiceWorkerContainerHostForClient::AllowServiceWorker()` | **hook** (one `if` beside upstream's `PrivilegedParams::disallow_service_worker_control` check each, plus the worker client constructor) | a service worker runs in a `BrowsingInstance` of its own, unmarked, one running version per registration, serving the user's tabs of its origin too: in the user's processes, where P's webRequest/DNR see its fetches, and a fetch it makes for a client names no client. So neither "keep it in the agent's processes" (content runs one version per registration) nor "filter webRequest by the agent's frame" (no attribution) works. The agent's documents and dedicated workers are never controlled, invisible to `Clients.matchAll()`, and reach no registration (`register()`, `getRegistration(s)()` fail) |
| Shared workers: `SharedWorkerServiceImpl::ConnectToWorker()` | **hook** (beside upstream's `disallow_shared_workers` check) | matching ignores `SiteInstance` (upstream's own comment), so an agent's shared worker would be the user's, or the user's the agent's; the script load fails |
| Dedicated workers | **reuse** | they run in their page's (marked) process: `BlocksAgentProcess()` already keeps them from webRequest (B3); the worker client hook keeps them from the user's service worker |
| `koan::HidesTabFromExtensionsOf()` (#754's tabs/windows/webNavigation hooks), `HidesGroupFromExtensionsOf()`, `ScopedEventSkip` / `SkipExtensionsOffIn()` (#473's per-tab event skip: `onRemoved`, `onActivated`, `onMoved`, ...) | Koan code | the tab is hidden from its own profile's extensions as another profile's is (listings, `windows.getAll({populate})`, events, the active-tab defaults), and so is its agent Space (`HiddenAgentSpaces()`, remembered for its empty moments); a WebUI caller still sees it |

Why not upstream's `PrivilegedParams` itself: a privileged `WebContents` is
also `IsPrivileged()`, which the tab strip CHECKs against and extensions'
debugger refuses, and its `feature_id` makes another process model. Default's
agent tabs (Your logins) share the user's processes and keep both (content
scripts run there too); a leased user tab is the user's. The page's site can
still wake the user's own service worker by its own means (a
`BroadcastChannel`, storage events), as any page of the origin can; what that
worker then fetches is the profile's.

**Your extensions changed during a task** applies to the agent's tabs made
after the change. The mark has a group, decided when the tab is made (with
or without the profile's extensions, `CreateAgentProcessSiteInstance()`),
which its later BrowsingInstances inherit and its processes take, and
processes are shared only within a group. So a new tab never reuses a
same-site process an earlier agent tab started under the other choice (the
PR's hands-on test caught that: content's same-site process reuse gave the
"on" tab the "off" tab's renderer, and the reverse would have run the user's
extensions after they turned them off). A tab already open keeps what its
processes started with, as an agent container's do (B3). Leases of the user's own P tabs follow the lease
rules: per-tab blocks apply, the process stays the user's.

Guards: `KoanAgentProfileBrowserTest.*`, `KoanAgentProfileFlagOffBrowserTest.NothingChanges`,
`KoanAgentProfileWorkersBrowserTest.*` (`TabIndexesLeaveOutTheAgentsTabsWithExtensionsOff`: #796's indexes and moves skip the hidden tab), `KoanAgentProfileWorkersFlagOffBrowserTest.NothingChanges` (#798),
`AgentProcessesTest.*`, `ContainerGrantsTest.AProfile*` (koan_unittests).

## Step 6: Migration of containers (#757)

With the flag on, the first start turns each saved user container (#318)
into a real profile, once (`prefs::kProfileMigration`, local state:
`version`, the `containers` it made, `failed_attempts`). Code:
`koan_profile_migration.h` (browser side, called from
`RealProfilesMainParts`), `koan_profile_migration_logic.h` (pure: the host's
Preferences, the journal, the rewrites) and `koan_profile_migration_files.h`
(the file moves). No patch.

**Step 1, `PreProfileInit()`, before any profile loads** (so nothing has a
file open, and the UI thread may block):

1. Read the host's `Preferences` and `Secure Preferences` from disk: its
   containers (`koan.containers.user`), their extension off-lists (#473),
   its Chrome Web Store extensions that are on (#645's `ReadExtensions()`)
   and whether Koan's uBlock Origin is on. A container with a proxy of its
   own (#445, an SSH tunnel #470) was **kept** as a container by version 1;
   from version 2 (#795) it moves with its proxy ("A proxy per profile"
   below).
2. Pick a folder per container with `ProfileManager::
   GenerateNextProfileDirectoryPath()` (as `CreateMultiProfileAsync()`;
   never one with an attributes entry, a folder or a pending deletion) and
   write the journal (`User Data/Koan Profile Migration`, atomically)
   **before anything moves**.
3. Per container: rename `Default/Storage/ext/koanuser<id>/def` to
   `User Data/Profile N` (across volumes: a copy into `Profile N.koan-moving`
   renamed into place, then the source deleted); move its cache folder
   (`chrome::GetUserCacheDirectory()` of each; best effort, else deleted);
   copy the host's `Login Data`, `Web Data` (its `token_service` rows
   deleted) and `Bookmarks` (each through a temporary name, a database's
   journal/WAL played back into the copy); copy the storage of the
   extensions on in it (`importer::CopyExtensionStorage()`: chrome.storage
   local and sync, the default IndexedDB bucket) and of Koan's uBO if on.
4. Journal stage `moved`; register: an attributes entry with the name
   (`ProfileAttributesStorage::AddProfile()`, as `CreateMultiProfileAsync()`
   does before the profile is made), Koan's list with the container's
   colour, and the container → profile record. Then #749's
   `OmitListedProfiles()` omits them and `PostProfileInit()` loads them.

A crash anywhere in 1-4 resumes at the next start from the journal: every
step can run again (a moved folder is left as it is; a copy only if the
profile has none). A **failure** (a move or copy that fails) rolls every
container back: the copied files and extension storage are deleted from
each `Profile N`, which is renamed back to its partition; the journal goes
and `failed_attempts` grows (3 at most). Containers keep working. If a
folder can't go back, the journal stays and the next start carries the
migration on instead, so no data is left in a folder nothing names.

**Step 2, `PostProfileInit()`, every profile loaded, before the windows
restore**, at each start until done:

- The host's prefs: the containers leave `koan.containers.user`; Spaces
  (`koan.workspaces.list`, their pinned tabs' data), window sync's Spaces
  and items, and the auto-closed tabs' data name the profile instead.
- In the background: the host's visits tagged with the container's app_id
  (#474) are added to the profile's history with `HistoryBackend::AddPage()`
  (time, transition, title, hidden; tagged as before, which also marks them
  as copied: a profile with a visit of the tag is never copied into again).
  A history database writes a change some seconds later (and everything as
  it shuts down), so the host's visits go only at a later start: if the run
  that copied ended as it should (`ExitTypeService`, not crashed), the
  container joins the host's `koan.containers.deleted_history` before the
  windows open; after a crash, once the copy is found in the profile. #477's
  deletion then removes them from Default from a window once the session is
  restored, again at each start until none is left. (So the migration is
  done at the second start with the flag.) The extensions on in it go
  through #645's `WriteExtensions()` (Chrome Web Store download, silent
  store install, its state and pin as the host has them); one the store
  couldn't serve stays pending in the profile and is tried at each start
  (`ResumeExtensionInstalls()`). Where uBO was off, the profile's own uBO is
  turned off once Koan installs it.
- Once all of it is done, the host's and the profiles' prefs are written,
  then `version` is set and the journal deleted.

**The session needs no rewrite:** a restored tab (session restore,
Recently Closed, auto-closed tabs, stored pinned tabs, folders) whose
`koan.container` is a migrated container is created in its profile
(`ProfileOfRestoredTab()` reads `MigratedContainerProfiles()`), and its
data is rewritten as it is restored (`koan.tab_profile`, and its Space's
`koan.space_container` → `koan.space_profile`). Essentials are pinned tabs:
they come back in their profile and so in its grid (#780 keys grids by a
tab's profile, PR #791; nothing else stored).

A migrated Space's hidden empty tab comes back in the new profile, and the
first update after the restore swaps it for a new empty tab of the host
(`MatchEmptyTabsToSpaceContainers()`, "The Space's empty tab stays the
host's"). Until that new tab's New Tab page commits, the session has no
navigation for it, and upstream's restore skips a tab with none
(`session_service_commands.cc`), so a quit in those few milliseconds would
lose a Space that has only that tab. That is what #818's browser test hit
(#819): it quit right after its checks, and its empty "Tunnel" Space was
gone at the third start. A user can't quit that fast. The tests now end
each start with `QuitLikeAUser()` (CONTRIBUTING.md), and an empty Space
survives three starts migrated
(`KoanProfileMigrationEmptySpaceBrowserTest.EmptySpaceSurvivesThreeStarts`),
made with the flag on
(`KoanRealProfileSessionBrowserTest.EmptySpaceSurvivesThreeStarts`) and with
the flag off
(`KoanRealProfileSessionOffEmptySpaceBrowserTest.EmptySpaceSurvivesThreeStarts`).

| Upstream piece | Verdict | Why |
|---|---|---|
| A partition's folder layout = a profile folder's | **reuse** | `StoragePartitionImplMap` puts a partition at `<profile>/Storage/ext/<domain>/def` and a profile's default partition at the profile folder, and every partition file is relative to that path: `Network/` (`Cookies`, `Network Persistent State`, `Trust Tokens`, `Reporting and NEL`, `TransportSecurity`, `Device Bound Sessions`; `ProfileNetworkContextService::ConfigureNetworkContextParamsInternal`), `Local Storage`, `Session Storage`, `IndexedDB`, `Service Worker`, `File System`, `WebStorage`, `blob_storage`, `Shared Dictionary`, `Platform Notifications`, `CdmStorage.db`. The HTTP cache and the code cache are under `GetUserCacheDirectory()` of each path (`GetGeneratedCodeCacheSettings`, `StoragePartitionImpl::Initialize`). Session cookies aren't persisted in a partition (`persist_session_cookies` false) |
| os_crypt | **reuse** | one key per app (the keyring / Keychain entry), so cookies and passwords decrypt in the new profile |
| `ProfileAttributesStorage::AddProfile()` before the profile exists | **reuse** | `CreateMultiProfileAsync()`'s own order: the profile's prefs take the entry's name when it first loads |
| `GenerateNextProfileDirectoryPath()` | **reuse** | the numbering every new profile uses |
| `HistoryBackend::AddPage()` in a `HistoryDBTask` | **reuse** | keeps time, transition, title and the app_id tag; the profile's in-memory index and visited links follow its notices |
| Per-partition zoom levels (`partition.per_host_zoom_levels.<hash>`) | **not moved** | keyed by the partition path's hash in the host's prefs; a container's zoom levels start over |
| An extension's `localStorage`, its DNR dynamic rules | **not moved** | as #645: one LevelDB for every origin; per extension folders the importer doesn't copy either |
| A container tab's session storage | **not kept** (as before) | its `Session Storage` folder moves, but the session records the namespace of the tab's default partition (`GetDefaultSessionStorageNamespace()`), not its container's, so a container tab never got its session storage back after a restart; the migrated tab doesn't either. Found by the browser test (a Default tab's comes back) |
| Where the cookie jar is | **reuse** | `Network/Cookies`, or `Cookies` at the folder's root where the network data migration hasn't run (seen in the Flatpak): the same layout in a partition and a profile, whichever it is |

**Rollback (manual, flag off).** Nothing moves back by itself. With Koan
closed, for each `"<container>": "Profile N"` in Local State's
`koan.profiles.migration.containers`: move `Profile N`'s partition files
(everything but `Preferences`, `Secure Preferences`, `Login Data*`,
`Web Data*`, `Bookmarks*`, `History*`, `Extensions`, `Local Extension
Settings`, `Sync Extension Settings`) back to
`Default/Storage/ext/koanuser<id>/def`; put the container back in
`Default/Preferences` `koan.containers.user` (`{"id": "<id>", "name":
..., "color": ...}`, with the `"proxy"` of the profile's
`koan.profiles.real` entry, #795); then delete `koan.profiles.migration` and the
profile's entries in `koan.profiles.real` and `profile.info_cache`. The
moved history stays in `Profile N/History` (tagged with the container's
app_id).

## Step 7: Import, one source profile into one Koan profile (#758)

With the flag on, a Chromium-format import (`MaybeStartKoanImport()`,
`koan_chromium_profile_importer.cc`) sends each source profile wholly into
one real profile. Containers, D17's routing (visit tags, bookmarks per
Space across profiles, `TurnOffMissingExtensions()`, the shared-store
merges) and `kOwnProfile` are the flag-off path and stay as they were.

- **Mapping.** `KoanProfileOf()` with `MainProfile::kToKoanDefault` for every
  browser (not only Arc): the source's `Default` folder goes to the host;
  each other source profile to the real profile of its name. A single
  profile picked (not "All profiles", not Arc) goes to the host. With the
  flag, every item routes (shared items too), so "All profiles" with only
  bookmarks still makes the profiles. `ChromiumProfileSpaces(…, main)`
  names the main profile's Space after it, in Default.
- **Targets** (`PlanRealProfileTargets()`, `koan_import_targets.h`): a
  listed profile of the name (`FindProfileNamed()`) is reused; else a folder
  from `NextProfileDirCandidate()` (as `CreateMultiProfileAsync()` numbers
  them; the migration now uses it too). Its folder is filled on the thread
  pool before the profile exists (`PrepareNewRealProfile()`: the site
  storage, the pre-open hook's observer); a folder already on disk (a
  leftover) gets another candidate, three times, then Default. Then
  `real_profiles::CreateProfileAt()` registers it as the migration does
  (attributes entry with the name, Koan's list, omitted) and loads it with
  `ProfileManager::CreateProfileAsync()` (not `CreateMultiProfileAsync()`,
  which nukes the folder first) and keeps it loaded. One that can't be made
  sends its source profile to Default. Then the import waits for every
  target's bookmarks and search engines (`ProfileModelsWaiter`;
  `ExternalProcessImporterHost` waits for the host's only).
- **Writes.** Upstream's `ProfileWriter` is per `Profile`: each item step
  writes each source profile through an `InProcessImporterBridge` over a
  `ProfileWriter` of its target (`WithTargetBridge()`; the import's own
  bridge for Default), so history, bookmarks (on that profile's own bar, as
  Chromium's importer puts them), passwords, search engines and form
  entries land there and nowhere else. Settings (#647) are read per source
  profile and written into its target (`WriteBrowserSettings()` is
  per-profile: default search engine, content settings, zoom, prefs,
  autofill). Cookies go to the target's default partition.
- **Site storage.** A new profile's is copied into its folder before it
  loads. An open one (Default, a reused profile) gets its cookies now; the
  import records `(source profile, profile folder)` for them
  (`SetSiteStorageTargetsForRestart()`), and the welcome's first-run
  restart (#661) stages each into its own folder; startup swaps every
  profile folder's staging (`ImportMainParts` already walks every folder).
- **Extensions** go into each source profile's target with their storage
  (#645's `WriteExtensions()`, which copies `chrome.storage` and the default
  IndexedDB bucket into the profile before the install), one uBO restore
  per target, nothing turned off. The pages they open on install close:
  `ExtensionTabCloser` now watches every window and matches a tab by its own
  profile (a real profile's tabs are in the host's windows).
- **Spaces, tabs, Essentials** (`koan_space_import.h`, `RealProfileDirs`):
  the Spaces store the profile's folder (`SpaceData::profile`; the window's
  untouched Space takes it with `SetSpaceProfile()`, which reopens its empty
  tab there) and their tabs and Favorites restore into it
  (`kTabProfileSessionKey`, `ProfileOfRestoredTab()`). Essentials count
  per profile grid (#780).
- **Replace (#655)** with real profiles stages a fresh folder for each
  listed profile beside the host's (`<dir>.koan-replace`, with the site
  storage of the source profile of its name) and swaps them all in one
  all-or-nothing step at the next start; the profiles stay listed (fresh
  ones load in their folders) and the import reuses them by name. **Restore
  my previous Koan data** brings every replaced folder back
  (`koan_profile_replace.h`, `others` / `others_restore` in the manifest).
- **#799.** Installs Koan makes for the user without asking (the
  migration's, and the pending ones resumed at startup) close the pages
  they open: `importer::CloseTabsOpenedOnInstallSoon()`, declared in
  `koan_install_tabs.h` (header-only, below the views layer) and defined
  in `koan_import_summary.cc`, linked through `//koan/browser/ui/views:impl`
  as `koan_real_profiles_main_parts.h` is.

No patch. Tests: `KoanHeliumRealProfilesImportBrowserTest`,
`KoanRealProfilesChromeImportBrowserTest`,
`KoanArcRealProfilesImportBrowserTest` (macOS),
`KoanRealProfileSiteDataImportBrowserTest`,
`KoanRealProfileStagedSiteStorageBrowserTest`,
`KoanRealProfileReplaceBrowserTest`,
`KoanRealProfileExtensionsImportBrowserTest`,
`KoanProfileMigrationWelcomeBrowserTest`; unit
`KoanProfileReplaceTest.*EveryKoanProfile*`,
`KoanImportedSpacesTest.ChromiumProfileSpacesMainToDefault`.

## Essentials per real profile (#780)

Arc keeps Favorites per profile (`profiles-arc.md`, 1.2). With the flag on,
Zen's container-specific Essentials (#479, `koan_essentials_profiles.h`)
key their grids by real profile instead of container: a grid's key
(`containers::EssentialsProfiles`) is a profile folder (empty for Default),
from `EssentialsProfileKey()` for a Space (`SpaceData::profile`) and
`EssentialsProfileOf()` for a tab (`real_profiles::DirOf()` of its
`WebContents`' profile). Off, the keys are the user containers'
`Serialize()`d ids, so nothing changes. The setting
(`koan.workspaces.separate_essentials`) still applies: off, one grid.

| Piece | Verdict | Why |
|---|---|---|
| Pinning (`AddToEssentials`, a drop, `chrome.tabs.update`) | **reuse** | the tab's `WebContents` stays; its profile is its grid. Zen's `canEssentialBeAdded()` keeps a tab of another profile out of the grid shown |
| Unpinning (`RemoveFromEssentials`) | **reuse** | the tab joins the active Space as it is. That Space shows the tab's grid, so it has the tab's profile, and #756's reopen (`MustReopenInSpaceProfile()`) leaves it alone. Only an Essential of a profile no Space has (shown in Default's grid) would be reopened as Default's, by #756's rule |
| A new pinned tab (`ADD_PINNED` through `Navigate()`) | **reuse** #750 | `ProfileForNewTab()` makes it in the active Space's profile, the grid shown |
| Window sync | **reuse** #750, #752 | a placeholder is made in the live page's profile, or with none in the item's (`ItemRecord::profile`, #752), so its grid is the page's |
| Restart | **reuse** #752 | an Essential is restored into its profile from its `koan.tab_profile`, so into its grid (`KoanRealProfileEssentialsBrowserTest.EssentialsComeBackInTheirProfile`) |
| Chromium's pinned list (`PinnedTabCodec`, a start without session restore) | **override** (#808: new patches `pinned_tab_codec.cc`, 6 lines, and `startup_tab.h`, 5 lines; `startup_browser_creator_impl.cc` grows by 7) | each entry stores its Koan profile folder (`koan.tab_profile`, only for a Koan profile's tab, so the host's entries are stored as before) and `OpenTabsInBrowser()` opens it in that profile (`OpenStartupTabInProfile()` → `HostProfileTabsInScope()` → `NavigateInHostWindow()`), so in its grid. An entry of a profile gone since is left out, not opened in Default (as #752 drops such a tab). Off: the key is neither written nor read (`KoanRealProfileEssentialsBrowserTest.PinnedListEssentialsOpenInTheirProfile`). Since #811 the list is read only while window sync holds no Essential (or is off): window sync makes each Essential in its item's profile instead (`koan::WindowSyncRestoresEssentials()`, `KoanWindowSyncStartupRealBrowserTest.SameEssentialInTwoProfilesComesBackOnceEach`) |
| The pinned URL's favicon (`FetchPinnedIcon()`) | Koan code | from the tab's profile's favicon database |
| Close behaviour and Change Label (`CloseButtonUnloads()`, `RenameTabsEnabled()`) | Koan code | read from the host's prefs (`KoanPrefsOf()`, #759); they read the tab's profile's defaults before |
| An agent's Space of a real profile (#760) | Koan code | shows the default grid and gives its profile none (`IsAgentSpace()`), as an agent container's Space does: it is the agent's, not the user's |
| Import (#758) | Koan code | an imported Essential is made in its Koan profile, so its grid is that profile's, and Zen's 12 are counted per profile folder (`koan_space_import.cc`) |
| Migration of container Essentials | **reuse** #757 | the migration restores a migrated container's Essentials into its new profile, so into that profile's grid (`KoanProfileMigrationAllBrowserTest`'s Essential) |

## Per-profile settings and Arc's delete rule (#759)

Arc keeps a profile's search engine, downloads location, extensions,
logins and autofill per profile, and its app settings once
(`profiles-arc.md`, 1.2). Chromium already keeps the first five per
`Profile`; what was missing was a way to reach them for a profile with no
window, and Koan's own settings being read through a tab of the profile
(the audit's #759 table: every read got the profile's defaults).

**Koan state is read from the host.** `koan::KoanPrefsOf(context)` /
`KoanPrefsFor(prefs)` (`koan_host_prefs.h`, a tiny target with a function
pointer set by `RealProfilesMainParts::PreProfileInit()`, so nothing below
the views layer depends on `ProfileManager`): a listed profile's prefs map to
the host's. Used by Glance (the renderer switch and its updates, the
controller's and the pinned Glance's checks), close on back and Select
recently used on close (`koan_tab_hooks.cc`), the sad tab's shortcut, the NTP
choice (`GetNewTabPageURL()`, so `search.cc.patch` is unchanged), the
throbber, Change Label, the pinned close behaviour and
`kPinnedTabRestoreToPinnedUrl` (#781's finding). Settings' Koan handlers
(`ExtendSettingsUI()`) are given the host for a settings page of a Koan
profile; the page's Chromium sections stay its own profile's (Clear
browsing data's "in every profile" strings and the sign-in rows read the
page's profile).

| Upstream piece | Verdict | Why |
|---|---|---|
| `TemplateURLService` per profile | **reuse** | Settings > Profiles lists `ShowInDefaultList()` engines and sets `SetUserSelectedDefaultSearchProvider(..., kSearchSettings)`, as Chromium's search page; a managed default is read only |
| `DownloadPrefs::SetDownloadPath()` + `ChromeSelectFilePolicy` folder dialog | **reuse** | as `settings::DownloadsHandler` (Save Page As follows) |
| chrome://extensions, chrome://password-manager, chrome://settings/autofill of a profile | **reuse** | opened with `OpenTabInProfileSpace()` (#751) as a tab of the profile; chrome://settings normally opens in the host whatever Space it is in, so `NavigateInHostWindow()` keeps the named profile when `OpenTabInProfileSpace()` asks (`g_in_named_profile`); `MustReopenInSpaceProfile()` never reopens a chrome:// page, so it stays. Default's open in a Default Space of the settings window |
| `DevToolsWindow::AllowDevToolsFor(profile(), ...)` (`browser_command_controller.cc:950, 975`; on the action route Koan runs, `browser_actions.cc:3836, 5013`, #816) | **override** (grown patch; new patch) | the tab's profile's policy (`TabDataProfile()`); DevTools themselves already take the page's profile (`KoanProfileSettingsBrowserTest.DevToolsPolicyIsTheTabsProfiles`) |
| `chrome::ClearCache()` (`browser_commands.cc:2938`) | **override** (grown patch) | the active tab's profile's remover |
| `DeleteProfileHelper` (`delete_profile_helper.cc:178`) | **reuse**, after Koan's step | Arc's rule: refused while a Space (not an agent's, #760) uses the profile; Settings' dialog lists the Spaces and moves each through `ChangeSpaceProfile()` (#756's question). Then the profile's tabs left in Koan's windows go with `DetachAndDeleteWebContentsAt()` (no beforeunload: no page may outlive the profile), its Recently Closed entries go (`DeleteNavigationEntries()` with the entries matched by address, which also takes them out of closed windows, groups and splits and rewrites the list on disk; `RemoveEntryById()` would not persist), then `MaybeScheduleProfileForDeletion()` |
| `TabRestoreService::DeleteNavigationEntries()` needs a loaded list | **reuse** | the prune waits for `LoadTabsFromLastSession()` when it isn't |

Flag off: Koan's settings are each profile's own as before, Profiles shows
no per-profile rows, delete keeps the containers' behaviour and its
`confirm()`. Tests: `KoanProfileSettingsBrowserTest.*`,
`KoanProfileSettingsFlagOffBrowserTest.NothingChanges`, and the updated
delete steps of `KoanRealProfilesBrowserTest.DeleteClosesItsTabsAndStaysGone`,
`KoanRealProfileSessionBrowserTest.RecentlyClosedDropsADeletedProfilesTab`,
`KoanActiveProfileBrowserTest.DeletingTheShownProfileGoesBackToTheHost`.

The per-profile proxy is #795's, "A proxy per profile" below.

**#816.** Settings > Import from a settings page of a Koan profile P (its
Addresses and cards, or chrome://settings typed in its tab) imports into P:
`MaybeStartKoanImport()` runs the import in the host and gives P Koan's
Default's place among #758's targets (`PlanRealProfileTargets(...,
default_dir)`), so the one profile picked, or the main one of "All
profiles", goes into P, every other source profile to its own, and the
Spaces (the host's) take P (`KoanHeliumRealProfilesImportBrowserTest.
FromAProfilesSettingsIntoIt`, `AllProfilesFromAProfilesSettings`). A
Firefox-format import there (Firefox, Zen) runs in upstream's utility
process with the page's ProfileWriter, so into P already; Zen's Spaces go to
the host with Default. Settings > Profiles watches each shown profile's
`download.default_directory` (`KoanProfilesHandler::DownloadsWatcher`, a
`ProfileObserver` that stops with the profile), so a folder changed in P's
own chrome://settings shows at once (`DownloadFolderChangedInItsSettingsShowsLive`).

## A proxy per profile (#795)

Date: 2026-12-07. A Koan profile has a proxy of its own with a container's
rules (#445, `space-proxy.md`), so that #757's migration can move a
container with a proxy (version 2). Code: `koan_profile_proxy_setting.h`
(pure: the setting in Koan's list), `koan_profile_proxy.h` (the browser
side), `koan/browser/containers/koan_proxy_relay.h` (the relay, shared with
the containers). No new patch: the containers' hook in
`profile_network_context_service.cc.patch` already runs for every
partition of every profile.

**The setting** is in the profile's `koan.profiles.real` entry (local
state): `{"dir", "name", "color", "proxy": {"server": ...} or {"ssh":
...}}`, read and validated as a container's (`ProxySettingFromValue()`). In
local state, not the profile's prefs, so that the migration can give a
container's proxy to its profile in `PreProfileInit()` (`Register()`, in the
same write that lists it), before the profile loads: its first network
context already goes through it.

**The relay.** `InterposeContainerProxy()` (the hook) sends every partition
of a profile that isn't the host (`ProfileProxy::For()`: flag on,
`IsProfileDir()` of its original profile's folder, regular) to its
`ProfileProxy`, which puts a `ProxyRelay` between upstream's
`ProxyConfigMonitor` and the context, as `ContainerProxies` does for a user
container's partition. So the default partition (tabs, service and shared
workers, extensions' pages and service workers, the loading predictor's
preconnects, search prefetch, the extension updater and downloads, which
all use the profile's default partition), any other partition of the
profile (an agent's container in it, #760; a `<webview>`'s), and its OTR
profile's go through it. A profile that isn't listed yet gets a relay too
(it passes upstream's config on), so a proxy set later reaches it. One
listed with a proxy that leaves the list (deleted) is disconnected until it
goes.

| Upstream piece | Verdict | Why |
|---|---|---|
| A profile's `proxy` pref (`ProxyConfigDictionary`, `PrefProxyConfigTracker`) | **not used** | it ranks below an extension's `chrome.proxy` and the ProxySettings policy, so either could take the profile off its proxy; it has no "disconnected" (a PAC or `fixed_servers` config bypasses loopback or falls back), and an SSH tunnel's port is only known at runtime. Koan's relay holds while the profile has a proxy, as for a container |
| `ProxyConfigMonitor` per profile | **reuse** through the relay | upstream's config still reaches a profile without a proxy |
| `ProfileNetworkContextService::ConfigureNetworkContextParamsInternal()` for each partition | **reuse** (the #445 hook) | `profile_` is the partition's profile; nothing returns before the hook |
| Loading predictor, search prefetch, `<link rel=prefetch>`, preconnect | **reuse** | unlike a container's tab (which needed "no default-partition preconnects" and "no search prefetch"), a profile's own predictor and prefetch service use its own default partition, so its proxy; the preconnect manager skips DNS when a proxy is set (disconnected too) |
| Speculation rules prefetch (`PrefetchService`) | **reuse** | upstream doesn't start one while a proxy applies (`kPrefetchIneligibleExistingProxy`); never direct |
| WebRTC UDP | **not covered** (as a container's) | `webrtc.ip_handling_policy` is per profile here, so a follow-up could set `disable_non_proxied_udp` while the profile has a proxy |
| Safe Browsing real-time lookups, SCT auditing | **not covered; metadata only** (as a container's) | Safe Browsing's own network contexts (`safe_browsing::NetworkContextService`, the service's, each with its own `ProxyConfigMonitor`) and the system one, not the profile's partitions |

**SSH tunnels.** A profile's tabs are in the host's windows, so the host's
`KoanSpaceTunnels` runs them, keyed by the profile's folder (a container's
key is its `Serialize()`d id, which has a `:`): it counts each tab by its
container or else its listed profile (`TunnelKeyOf()`), in the host's
windows and each profile's own (popups, app windows), watches the list in
local state, and sets the runtime state on the profile's `ProfileProxy`.
ssh's questions show in the host's window. The Space header's dot and
Connect over SSH… follow a Space's profile; Settings' row has the kind
(Direct, Proxy server, SSH tunnel), the server or host, Save, the tunnel's
state and Reconnect (`SetSpaceProfileProxy()`,
`ReconnectSpaceProfileProxy()`).

**Migration version 2.** `ReadHostContainers()` moves every container, each
with its proxy. `kVersion` is 2: a start whose migration was done at 1 runs
again, and the host's list then has only the containers 1 kept (plus any
made since with the flag off), which move now. The journal has versions of
its own: 1 as #757 wrote it (still written when no entry has a proxy), 2
once one has; a build before this one reads only 1, so it leaves a journal
with a proxy alone ("unreadable journal; nothing done") instead of moving a
container without its proxy. A journal entry whose proxy doesn't read, or a
proxy in a version 1 journal, makes the journal unreadable: never guessed.
The journal also names the migration version that planned it
(`"migration"`, none in #757's): a version 1 journal finished by this build
marks the migration done at 1 only, so the next start plans the
containers with a proxy.
A build before this one started on a profile with a proxy doesn't know the
setting (the profile's tabs go direct there): downgrades aren't supported.

The `--koan-container-proxy` switch names containers only.

Tests: `KoanRealProfileProxyBrowserTest.*` (a local HTTP proxy that answers
everything: the profile's tab, a host name only the proxy knows, a service
worker's script and fetch, a `<link rel=prefetch>`, an extension service
worker's fetch, all through it, none direct; disconnected is
`ERR_NO_SUPPORTED_PROXIES`, a stopped proxy `ERR_PROXY_CONNECTION_FAILED`;
`FakeSshTunnelPlatform`'s tunnel port picked up when it connects and
dropped when ssh exits; Settings' validation),
`KoanRealProfileProxyFlagOffBrowserTest.NothingChanges`,
`KoanProfileMigrationProxyBrowserTest.MovesAContainerWithItsProxy` (version
1 done with a proxied container kept → moved with its proxy at 2; the next
start changes nothing), `KoanProfileProxySettingTest.*`,
`KoanProfileMigrationTest.ReadsTheHostsContainersWithTheirProxies`,
`KoanProfileMigrationTest.JournalKeepsProxiesInItsOwnVersion`.

## Not in this step

`ForceEphemeralProfiles` doesn't apply to Koan's profiles
(`UpdateIsEphemeralInStorage()` skips omitted entries).
