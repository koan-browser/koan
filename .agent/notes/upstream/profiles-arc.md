# Profiles as in Arc: separate extensions per profile (#745, tracker #742)

Date: 2026-12-05. Chromium 158 (pristine `git show HEAD:`), Arc 1.173.1 for macOS (Chromium 157.0.8103.79).
Research only. No product code changed. Updated 2026-12-05 with the user's decisions and the
session split found in the review.

The user decided on 2026-12-05 that Koan profiles get separate extensions per profile, as Arc does.
This note covers how Arc does it, the options Koan has, and the recommended plan. It builds on
`containers.md` and `space-containers.md` (a Koan profile today is a container: a StoragePartition
in the one Chromium profile), `space-extensions.md` (#473: per-container off-lists),
`importer.md` (#642/#656: source profiles mapped onto containers) and `agent-control.md` (#180).

## Decisions (user, 2026-12-05)

- **Option (a2)** (section 3): every Koan profile is a real Chromium profile (`User Data/Profile N`).
  `Default` is also the host profile that owns every Koan window: one `Browser`, one
  `TabStripModel`. A Space has a profile, and its tabs are WebContents of that profile in the
  window's tab strip. Everything lands behind `kKoanRealProfiles` until tracker #742 is done.
- **Every profile loads at startup**, as in Arc (no lazy loading of idle profiles).
- **Migrated profiles get a copy of today's shared passwords, autofill and bookmarks** (section 4,
  migration step 5).
- **Implementation issues #749–#762** (section 4, "Implementation issues", in the order in
  #742). The audit of window-profile assumptions (#761) is
  [`profiles-arc-audit.md`](profiles-arc-audit.md).
- Not in the plan: Dia's "share logins and history with another profile" (section 5).

## Sources

- **Arc on the user's Mac, read-only.** The installed bundle: its layout, `otool -L`, and the
  symbol and string tables of `Contents/MacOS/Arc` and `ArcCore.framework`. Also the keys (never
  the values) of `User Data/Local State`, `Default/Preferences` and `StorableSidebar.json`. No
  cookies, history, passwords or URLs were read. The install has one profile (`Default`) and no
  extensions. Arc wasn't driven: the user was active (idle under 3 minutes). Seeing its
  multi-profile UI would have meant creating profiles in the user's Arc, and a throwaway copy
  needs an Arc account sign-in at onboarding. Both are off limits. So the behaviour below comes
  from Arc's own code and strings, plus its public release notes.
- **Arc's help center**, through its public Zendesk API. The old "Profiles" article (id
  19227964556183) is gone (404). What remains: the release notes for
  [2022](https://resources.arc.net/hc/en-us/articles/20498417809815-Arc-for-macOS-2022-Release-Notes),
  [2023](https://resources.arc.net/hc/en-us/articles/20498377604887-Arc-for-macOS-2023-Release-Notes)
  and [2024-2026](https://resources.arc.net/hc/en-us/articles/20498293324823-Arc-for-macOS-2024-2026-Release-Notes),
  and the [sunset FAQ](https://resources.arc.net/hc/en-us/articles/44413577819159-Arc-Sunset-Frequently-Asked-Questions).
- **Chromium 158 source**, for what binds a `Browser`, a tab and an extension to a `Profile`.

## 1. How Arc does it

### 1.1 Arc profiles are real Chromium profiles

- `User Data/Local State` has Chromium's `profile.info_cache`, `profiles_order` and
  `last_active_profiles`. The profile folder is Chromium's (`Default/`, with `Preferences`,
  `Secure Preferences`, `Cookies`, `History`, `Login Data`, `Extension State`, `Extension Rules`,
  and so on). A second Arc profile is `User Data/Profile N`.
- Arc's strings describe a profile as holding "history, logins, cookies, and extensions. You can
  use any Profile across one or more Spaces." Deleting one "will permanently remove any cookies,
  history, preferences, and logins that belong to this Profile."
- The 2022 release notes say: "Profiles allow you to scope Logins, Cookies, Browsing History, and
  more to one or multiple Spaces."
- When a Space changes profile, Arc warns: "Each Profile has different browser data, so you might
  get logged out of some websites, see different Favorites up top, or need to re-install
  extensions." A new profile means "you'll have to log back in to websites, re-save your
  passwords, add extensions, etc."
- A crashing extension "has been disabled in all profiles", so each profile installs its own copy.
- `ADKClient.allProfiles`, `_createBrowserContext`, `_dropBrowserContext`, `deleteProfile` and
  `downloadPathForProfile` are Arc's Swift side calling into Chromium, one `BrowserContext` per
  profile.

### 1.2 Spaces map to profiles; Favorites are per profile

- In `StorableSidebar.json`, each Space has `"profile": {"default": true}` (seen on the user's
  Mac) or `{"custom": {"_0": {"directoryBasename": "Profile N"}}}` (Koan's import fixture; it
  follows public readers of the format).
- The global container's `topAppsContainerIDs` pairs a profile with a container id. Favorites,
  Arc's Essentials, are **per profile**: the user's file holds one `{"default": true}` entry, and
  a 2023 release note says "The max number of Favorites in any Profile is now 12."
- Several Spaces can share a profile, and with it its extensions, logins and history.

### 1.3 One window shows Spaces of different profiles

Arc's window isn't a Chromium window:

- `Contents/MacOS/Arc` is a Swift/AppKit app.
- Chromium is `ArcCore.framework`, which has `arc/browser/browser_impl.cc`,
  `arc/browser/ui/window.cc`, `location_bar.cc`, `extensions_container.cc`,
  `extension_install_prompt.cc` and others. These are Arc's own versions of Chromium's UI
  delegates. `chrome/browser/ui/views/frame/browser_view.cc` isn't in the binary at all.
- Arc's Swift side drives Chromium through "ADK" (`ADKClient`). Its calls include
  `browsersForWindowID`, `focusedBrowserContextForWindowID`, `_createBrowserIfNeeded`,
  `_browserForBrowserID`, `createWebContentWithBrowser(browserID:)`,
  `_extensionToolbarActionDetailsPublisher`, `browser:didUpdateExtensionToolbarActions:`,
  `browserContext:didChangePinnedExtensionOrder:`, `_browserExtensionPopupWebContents`,
  `_subscribeToBrowserContextExtensionsEffects`, `_showInstallExtensionPrompt` and
  `_reassignWebContent`.

So for each Arc window, Arc keeps **one Chromium `Browser` per profile that the window shows**.
Each holds that profile's tabs, and Arc's own UI draws whichever one is focused. On a Space
switch, the focused `Browser`/`BrowserContext` of the window changes. With it change the toolbar's
extension actions and pinned extensions (per `BrowserContext`), the extension popups (opened in
that profile), the command bar's suggestions ("we'll reset your search suggestions to ensure you
don't accidentally navigate to something meant for your previous profile") and the Favorites
shown.

### 1.4 Installs and extension storage

An install from the Web Store runs in the tab's `BrowserContext`, so it goes to the profile of the
Space it was started in. Arc logs `newExtensionCount` per `profileID`. Each profile has its own
extension service, so an extension installed in two profiles is two installs. Each has its own
`chrome.storage`, its own background page or service worker, and its own cookies: an extension
signed in to account A in one profile and account B in another works. This follows from how
Chromium works, and Arc's "need to re-install extensions" text is consistent with it. Arc also
asks for an ad blocker **per profile** ("Choose an ad blocker to use for your %@ profile").

### 1.5 Tab moves, Little Arc, links from other apps

- **Moving a tab to a Space of another profile:** Arc shows a confirmation
  (`ConfirmInterProfileMoveDialog`: "… is using a different Profile, so you might get logged out
  or lose your progress in …"; there is a bypass setting). It then calls
  `cloneWebContent(from:to:)`, which makes a new WebContents in the destination profile. Page
  state isn't kept, only the URL (and probably the navigation entries).
- **Little Arc**, Arc's quick window, has a profile picker (`changeProfileInLittleBrowser`).
  Arc "will now remember the profile you select for a given domain" (2023). A 2024 fix covers
  "Little Arc … suggesting the wrong Profile".
- **Links from other apps** go where Air Traffic Control's rules send them (a Space, and with it
  its profile), otherwise to Little Arc. Dia's Link Rules "open links in the Profile you choose".
- **Incognito** uses a hidden profile's OTR context (`incognitoBrowserContextInHiddenProfile_`;
  "Hidden profile incognito should never have preexisting cookies").

### 1.6 Per profile vs shared

| Per profile (Arc) | Shared |
|---|---|
| Cookies and site data, logins, history, passwords and autofill (Chromium's per-profile stores), extensions (install, storage, pins), Favorites, search engine, Auto-Archive timing, downloads location, ad blocker | The window(s), the Spaces list and sidebar, themes, Arc's app settings, the Arc account and sync, Air Traffic Control rules |

Bookmarks are Chromium's per profile, but Arc barely shows them. Dia, Arc's successor, makes
sharing configurable: "A Profile can also share logins and history with another Profile or stay
separate."

## 2. Chromium 158: what binds what

- **A `Browser` has one `Profile`.** `TabStripModel(…, Profile*)`, `BrowserView` and the toolbar
  all use `browser->profile()`; 618 files under `chrome/browser/ui/views`, `browser*.cc` and
  `chrome/browser/extensions` call it.
- **A tab is bound to its WebContents' profile.** `TabModel` gives
  `TabFeatures::Init()` `Profile::FromBrowserContext(contents->GetBrowserContext())`
  (`tab_model.cc:68`). Tab helpers, history, passwords, autofill, permissions, downloads, find,
  translate and page info all follow the WebContents. Swapping a tab's contents
  `CHECK_EQ`s that the profile is the same (`tab_model.cc:444`), so a tab can't be moved into
  another profile in place.
- **Extensions are per `BrowserContext`.** Each has its own `ExtensionSystem`,
  `ExtensionRegistry`, `ExtensionService`, `EventRouter`, `MenuManager` and `RulesetManager`.
  Content scripts load per renderer process, by its context. webRequest and declarativeNetRequest
  are per context. Context menus use the page's context. All of these follow the **tab's**
  profile without Koan doing anything.
- **What follows the window's profile instead:**
  - the extensions toolbar and menu (`ToolbarActionsModel::Get(browser->profile())`) and extension
    popups (`ExtensionViewHost` made with the browser);
  - extension commands (`ExtensionKeybindingRegistry` per window);
  - the tabs and windows APIs' view of windows: `WindowController` visibility,
    `ExtensionTabUtil::GetTabById()` walking browsers of the extension's profile, and the
    `TabsEventRouter`'s `BrowserTabStripTracker`;
  - `chrome::Navigate()`, which sets `initiating_profile = source_browser->GetProfile()`
    (`browser_navigator.cc:674`). Upstream already handles "a link from a different profile"
    (`:943`);
  - the omnibox's provider client and the downloads bubble.
- **`TabDragController` refuses to attach** a tab to a window of another profile
  (`tab_drag_controller.cc:3158`).

## 3. Options for Koan

### (a1) Real profiles, one native window per profile per Koan window, swapped on a Space switch

This is Arc's model done with Chromium's windows: each Koan window is a group of per-profile
`Browser` windows at the same bounds, and only the active Space's profile's window is shown.

- **Linux Wayland can't do it.** `xdg_toplevel` has no position, so Chromium can't put the second
  window where the first was. The compositor places it.
- **Fullscreen breaks it on the Mac.** Each NSWindow gets its own fullscreen macOS Space, so a
  swap plays macOS's Space animation.
- **The rest:** Mission Control, the Dock and taskbars show several windows. Focus and activation
  flicker on every swap. Koan's Space slide animation can't cross two windows. Window sync,
  Glance, split view and the sidebar would have to be mirrored across hidden windows.
- **Verdict: rejected**, because the platform blockers come first.

### (a2) Real profiles, one Koan window hosting tabs of several profiles (recommended)

Each Koan profile becomes a real Chromium profile (`User Data/Profile N`), and Koan's existing
`Default` profile stays both the user's Default profile and the **host**. Every Koan window is a
`Browser` of the host profile. A Space has a profile, and its tabs are WebContents of that
profile, in the window's one `TabStripModel`. This is Arc's "one Browser per profile per window",
folded into one tab strip. It matches what Koan already does with containers, but with a real
`BrowserContext` in place of a partition.

**What comes free, from the tab's profile:**
- cookies and storage, history, passwords, autofill, permissions, downloads;
- content scripts, webRequest/DNR, webNavigation and context menus, which reach only that
  profile's extensions;
- a Web Store install from a tab, which goes to that tab's profile;
- `chrome://settings`, `chrome://extensions` and `chrome://history` opened in a Space's tab, which
  show that profile.

**What Koan hooks so it follows the active tab's profile** (the window's own profile stays the
host's):

| Surface | Upstream point | Hook |
|---|---|---|
| New tabs, Navigate from the UI (omnibox, bookmarks, history, Essentials) | `CreateTargetContents` / `NavigateImpl`'s `initiating_profile` | reuse C2 (containers): create the WebContents in the Space's profile |
| Session commands | `GetSessionTabHelperDelegate()` (`session_tab_helper_factory.cc:27-36`), `BrowserTabStripModelDelegate::CreateHistoricalTab` | route every tab in a Koan window to the **window's** (host) `SessionService`, with the tab's profile in its extra data (see "Session restore" below) |
| Restore | `CreateRestoredTab`, `BrowserLiveTabContext::AddRestoredTab` | create the WebContents in the profile the extra data names (today's container override creates it in `browser->GetProfile()` and only swaps the SiteInstance); all profiles are loaded before windows restore; drop tabs whose profile is gone |
| Extensions toolbar/menu, Koan's URL-pill extensions view | `ExtensionsToolbarDesktop`, `KoanSidebarExtensionsView` | rebuild against `ToolbarActionsModel::Get(active profile)` on Space/tab switch |
| Extension popup | `ExtensionPopup::ShowPopup` → `ExtensionViewHostFactory::CreatePopupHost(url, browser)` | host made in the extension's profile, anchored in the host window |
| Commands | `ExtensionKeybindingRegistry` | one registry per loaded profile in each window, active only while that profile's tab is active (replaces #473's `CommandExecuted` hook) |
| tabs/windows APIs | `WindowController::IsVisibleToTabsAPIForExtension`, `windows_util`, `ExtensionTabUtil::GetTabById`, `TabsQuery::BuildTabList`, `CreateTabList`, `TabsEventRouter::ShouldTrackBrowser` | a host window is visible to an extension of profile P; only P's tabs are listed, addressable and evented. These are #473/#544's hook sites, with the predicate "off in this container" replaced by "not this tab's profile" |
| `chrome.tabs.create` / `windows.create` (normal) from P | `ExtensionTabUtil::OpenTab`, `WindowsCreateFunction` | into the host window's active Space of P (or a new Koan window with a Space of P). P's popup and app windows stay real P Browsers |
| Side panel extension entries, actions per tab | `ExtensionSidePanelManager` (per browser) | per active tab's profile |
| Omnibox | `ChromeAutocompleteProviderClient(profile)` in `LocationBarView` | rebuild the provider client for the active tab's profile (history, shortcuts, search engine): also fixes #742's "new tab uses the other profile" class |
| Downloads bubble | `DownloadBubbleUIController` (browser profile) | follow the active profile, or show every profile's |
| Chromium's profile UI | profile picker at launch, avatar menu, `last_active_profiles` startup | **lock**: no Chromium profile picker or per-profile normal windows. Secondary profiles are omitted (`ProfileAttributesEntry::SetIsOmitted`) and only the host is in `last_active_profiles` |
| Tab move across profiles (#744) | `TabModel` CHECK (no in-place swap) | Arc's way: confirm, then reopen in the target profile with the serialized navigation entries, and close the source |

**Session restore: the split (found in the review of PR #746).** Session commands go to two
profiles today:

- Window and tab-strip commands go to the window's profile: `Browser` writes to
  `SessionServiceFactory::GetForProfile(profile_)` (`browser.cc:644`), and the full rebuild
  (`SessionServiceBase::BuildCommandsFromBrowsers`) walks the host's windows and all of their
  tabs.
- Per-tab commands (navigations, title, pinned, user agent, extra data, tab closed) go to the
  **tab's** profile: `GetSessionTabHelperDelegate()` returns
  `SessionServiceFactory::GetForProfile(Profile::FromBrowserContext(web_contents->GetBrowserContext()))`
  (`chrome/browser/sessions/session_tab_helper_factory.cc:27-36`).
- Profile P's `SessionService` tracks no Koan window, so it **drops** every one of those
  commands (`ShouldTrackChangesToWindow`, `session_service_base.cc:855`). The host's file gets
  P's tabs' navigations only when it rebuilds its commands, so a restore can bring P's tabs back
  at stale URLs or without their latest navigations.
- Recently Closed is the reverse: `BrowserTabStripModelDelegate::CreateHistoricalTab` records a
  closed P tab in the **host's** `TabRestoreService` (`browser_tab_strip_model_delegate.cc:234`),
  which is right, but `chrome::AddRestoredTab` / `CreateRestoredTab` reopen it in
  `browser->GetProfile()` (the host), with the session storage namespace looked up in the host.

So #752 adds a hook: the session delegate for a tab in a Koan window is the window's (host)
`SessionService`, the tab's profile goes into its extra data, and both restore paths create the
tab in that profile. Crash restore, startup restore, Recently Closed (Cmd+Shift+T, the
`chrome.sessions` API) and window sync (`koan_window_sync_items.cc`) are covered by it.

- **Patch cost.** About 25-35 hunks. Roughly half are #473's existing extension hook sites with a
  new predicate, so the per-container off-list code (19 patch files that use it) goes away as
  this lands. The new ones are the toolbar, popup host, omnibox client, `windows.create` and the
  lock on Chromium's profile UI.
- **Risk: medium-high.** Upstream never puts another profile's WebContents in a `Browser`, and
  any `browser->profile()` used for a tab's own data is a cross-profile leak. Mitigation: an
  audit list of `browser->profile()` uses in `chrome/browser/ui/views` and `browser_commands.cc`
  (one issue), and a browser test per surface. Memory: every Koan profile is loaded at startup,
  with its KeyedServices and its own extension background pages, which is the same as Arc.
- **Koan state stays in the host profile's prefs:** the Spaces list, folders, window sync,
  themes and Koan settings. **Per profile:** Essentials (Arc's Favorites), extensions and their
  pins, search engine, downloads folder, history, passwords, autofill, bookmarks (Chromium's
  `BookmarkModel` is per profile; Koan's bookmark UI follows the active Space).

### (b) Keep containers, with per-container extension lists including Default

- **What it adds.** A Default list next to the user containers' (`koan_import_targets.h:103-108`
  has none today), and "on-list" semantics: an install from a Space turns the extension on only
  in that Space's profile (an `ExtensionRegistryObserver::OnExtensionInstalled` plus the install's
  WebContents from `WebstorePrivate`). Plus per-profile pins.
- **Cost: small.** About 3-5 hunks, on top of #473's.
- **Not Arc's model.**
  - One install per extension, with one background page, one `chrome.storage` and one set of
    extension logins, shared by every profile that has it on.
  - Extension pages run in the default partition, so an extension that uses a site's cookies
    (clippers, password managers, Grammarly-type sign-ins) uses the **Default profile's** login
    in every profile.
  - The same extension can't be signed in to different accounts per profile.
  - History, passwords, bookmarks and settings stay shared.
- **Verdict: a fallback** if (a2) is too risky. It doesn't meet "as Arc does".

### (c) Other ideas, rejected

| Idea | Why not |
|---|---|
| One extension installed twice in one profile | Impossible: one id per `ExtensionRegistry` |
| OTR profiles per container | Not persistent; they share the original profile's extensions |
| Rebinding a `BrowserView` to another `Browser` on a Space switch | Not supported; `BrowserView` is built for one `Browser` |
| Arc's own way (no Chromium window UI, a native app drawing several `Browser`s) | A rewrite of Koan's Views UI |

### Comparison

| | (a1) window swap | (a2) multi-profile window | (b) container lists |
|---|---|---|---|
| Separate extension storage and logins | yes | yes | no |
| Per-profile history, passwords, settings | yes | yes | no (shared) |
| Patches | many (window group, sync, restore) | ~25-35 hunks, about half replacing #473's | ~3-5 |
| Risk | high; blocked on Wayland and Mac fullscreen | medium-high (cross-profile assumptions) | low |
| Migration of containers | needed | needed (below) | none |
| Import (#642) | one source profile → one profile | same, and simpler than today's routing (D17) | as today, plus on-lists |
| Agent control (#180) | unchanged | agent containers stay partitions of the host profile; "saved profile" agent tabs need a per-tab extension block (below) | unchanged |
| Session restore | one session per window group | host profile's session, with the profile in each tab's extra data; needs a hook, because per-tab commands go to the tab's profile's `SessionService` today (#752) | unchanged |
| Window sync | mirror across hidden windows | unchanged (same host profile) | unchanged |
| Essentials | per profile | per profile (Arc's Favorites) | per container (today) |
| Mac + Linux | Wayland can't; Mac fullscreen breaks | same code on both | same code on both |

## 4. Recommendation: (a2), chosen by the user on 2026-12-05

(a2) gives Arc's semantics: separate extension installs, storage and logins, and per-profile
history, passwords and settings. It keeps Koan's one-window UI, Space animations, window sync and
Wayland support. The tab-level isolation comes from Chromium itself, and the browser-level parts
reuse #473's hook sites. Land it behind a flag (`kKoanRealProfiles`), migrate on first run with
the flag on, and remove the container off-lists once it is the default.

### Migration of existing containers (first run, before any profile loads)

1. **Create profiles.** For each saved user container: create `Profile N` with its name and
   colour, omitted from Chromium's picker. Spaces' `container` becomes `profile` (path
   basename), and Essentials move with their profile.
2. **Move cookies and storage.** Move the container's partition folder
   (`Default/Storage/ext/<koan domain>/…`) into `Profile N`. The partition's layout (`Network/`,
   `Local Storage`, `IndexedDB`, `Service Worker`, `Session Storage`, …) is the profile root's.
   os_crypt's key is per app, so cookies stay readable. This must be verified file by file in the
   issue, with a fixture test.
3. **Split history.** Visits tagged with the container's app_id (`koan_history_profiles.h`) are
   written into `Profile N`'s History (`AddPagesWithDetails`, as the importer does) and deleted
   from Default.
4. **Extensions.** Every extension on in the container is installed into `Profile N` through
   #645's installer path, with its `chrome.storage` copied from Default. Extensions off in
   Default stay off there.
5. **Passwords, autofill and bookmarks** are copied from Default into each migrated profile
   (user decision, 2026-12-05; Arc starts a new profile empty, but Koan's users have them shared
   today). Default keeps its own.
6. **Open tabs.** The session's container key is mapped to the profile.

### Import (#642)

One source profile becomes one Koan profile, and everything goes into that profile: bookmarks,
passwords, history, cookies, extensions with their storage, Spaces and Favorites. Upstream's
`ProfileWriter` already writes per `Profile`, which replaces D17's routing and the shared-store
merges. The main source profile goes to Default.
Done in #758: `real-profiles.md`, "Step 7".

### Agent control (#180)

- **Agent containers** (ephemeral) stay partitions of the host profile, with B3 unchanged.
- **Saved-profile agent tabs** (`koan open --saved`) become tabs of profile P. P's extensions
  apply there through its renderers. Today "What agents can use: extensions" is decided by
  partition (B3), so it needs a per-tab decision: agent tabs get their own process (a separate
  BrowsingInstance with process isolation), and `RendererStartupHelper` skips P's extensions for
  it. This is its own issue.
  Done in #760: `real-profiles.md`, "Agent tabs in a real profile".

### Implementation issues (filed 2026-12-05)

Filed as #749–#762; #742 lists the order (#749 first, #761 in parallel with it, #762 last).

1. #749 **Profiles: real Chromium profile per Koan profile (core, flag).** `kKoanRealProfiles`; create,
   rename, delete and colour profiles through `ProfileManager` with entries omitted from the
   picker; Spaces store a profile; load every Koan profile at startup.
2. #750 **Profiles: tabs of a Space open in its profile.** C2 and `NavigateImpl` create contents in
   the Space's profile, covering the omnibox, NTP, bookmarks, Essentials, links from other apps,
   the quick window and Air Traffic Control.
3. #751 **Profiles: lock Chromium's own profile UI and windows.** No picker at launch, no avatar
   menu, only the host in `last_active_profiles`; normal `Browser`s of a secondary profile go into
   a Koan window.
4. #752 **Profiles: session restore of tabs in their profile.** Route every tab in a Koan window
   to the host's `SessionService` (per-tab commands go to the tab's profile's today, which drops
   them: "Session restore: the split" above), with the tab's profile in its extra data. Restore
   into profile P from the extra data (session restore and Recently Closed), and drop tabs whose
   profile is gone (as containers do).
5. #753 **Profiles: extensions toolbar, menu, popups and commands follow the active Space's
   profile.** `ExtensionsToolbarDesktop`, `KoanSidebarExtensionsView`, the popup host and the
   keybinding registries.
6. #754 **Profiles: tabs and windows APIs see only their profile's tabs in Koan windows.** Re-point
   #473/#544's hook sites to the tab's profile; `windows.create` / `tabs.create` from P land in a
   Space of P.
7. #755 **Profiles: omnibox, downloads bubble and side panel follow the active Space's profile.**
   Provider client per profile, downloads per profile, and the extension side panel.
8. #756 **Profiles: move a tab to a Space of another profile (#744 on the new model).** Arc's confirm
   dialog with a "don't ask again" bypass for every cross-profile move (not only Set Profile),
   then reopen in the target with its navigation entries, reusing #744's reopen helper; drag,
   Space menu, routing, Space delete and window sync.
9. #757 **Profiles: migrate existing containers to real profiles.** Partition folders, tagged
   history, Spaces and Essentials, and extension installs with storage. Idempotent, with a
   fixture test and a rollback note.
10. #758 **Import: one source profile into one Koan profile (#642 on the new model).** Everything
    into the target profile; retire D17's routing and the "Default gets the main profile's
    extensions" special case.
11. #759 **Settings: per-profile settings page.** Search engine, downloads folder, extensions
    ("Extensions…" opens the profile's `chrome://extensions`), passwords and autofill, and
    delete-profile (Arc's rules: Default can't be deleted, and only a profile no Space uses).
12. #760 **Agent control: extensions for agent tabs in a saved profile (#180).** A per-tab extension
    block for agent tabs of profile P.
13. #761 **Audit: `browser->profile()` uses that should be the tab's profile.** A list with a verdict
    each, and browser tests for cross-profile leaks: [`profiles-arc-audit.md`](profiles-arc-audit.md).
14. #762 **Cleanup: remove the container extension off-lists (#473, #544) once the flag is default.**

## 5. Questions for the user

- ~~Should passwords, autofill and bookmarks be copied into each migrated profile?~~ **Answered
  2026-12-05: yes, copied** (migration step 5, #757).
- ~~Memory: should idle profiles load lazily?~~ **Answered 2026-12-05: no, every profile loads at
  startup, as in Arc** (#749).
- Open: should Dia's "share logins and history with another profile" be offered later (as a
  container inside a profile)? It isn't in this plan.
