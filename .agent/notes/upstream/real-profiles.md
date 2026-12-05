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
- **Delete:** the Spaces that use it go to Default, its tabs in Koan's windows
  close (the audit's conditional crash: `DeleteProfileHelper` closes only the
  profile's own windows, and it has none), it leaves the list, its keep-alive
  goes, then `DeleteProfileHelper::MaybeScheduleProfileForDeletion()`.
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
  on (rename, colour, Clear Data, Delete, and a New Profile row); proxy and
  extension rows are a container's and are left out.

## Decisions

| Upstream piece | Verdict | Why |
|---|---|---|
| `ProfileManager::CreateMultiProfileAsync` | **reuse** | the one public way to make a numbered profile with a name |
| `ProfileAttributesEntry::SetIsOmitted` | **override** (DCHECK patch) | upstream allows only ephemeral profiles to be omitted; Koan's are kept and hidden. Omitted is in-memory only, so Koan re-applies it each start |
| `ProfilePicker::GetStartupMode` profile count | **reuse** Koan's existing hook | `CountVisibleProfiles()` skips omitted entries, so Default + Koan's profiles start normally |
| `ProfileManager::GetProfile` (sync) at startup | **reuse** | as `AutoloadProfiles()`; the issue needs the profiles loaded before windows restore |
| `ScopedProfileKeepAlive` origin | **reuse** `kHeadlessCommand` | no Koan origin without patching the enum; it is upstream's origin for a profile that belongs to no window |
| `DeleteProfileHelper::MaybeScheduleProfileForDeletion` | **reuse** | Koan closes the profile's tabs in host windows first |
| Chromium's profile UI (avatar menu, picker, `last_active_profiles`) | **later, #751** | omitted entries already keep them out of the lists; the full lock is #751 |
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
gives the window's until it has. chrome://settings stays the host's until
#759 (Koan's settings sections read the host's prefs).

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
| #744's reopen in place (`ReopenInSpaceProfile()`, its catch-all `MatchTabsToSpaceProfiles()`) | Koan code | it swaps in contents of the tab's own profile, so `MustReopenInSpaceProfile()` is false for a tab of another real profile than its Space's (`ProfileForSpaceTab()`): no swap across profiles (`TabModel::DiscardContents()`'s check), and no host container partition made inside a real profile. Containers still reopen within the host. Moving across profiles is #756's |

Left for the other issues, with their seams: the session (P tabs restore into
the host after a restart, #752), the toolbar's extensions on a P tab (#753),
the tabs API's view of windows (a P extension's background page finds no
window, #754), the omnibox's provider (#755), and moving a tab to a Space of
another profile, also by a route or a quick window's Move (#756).

## Not in this step

Chromium profile UI lock (#751), session per
profile (#752), extensions UI (#753), migration of containers (#757), per-profile
settings (#759). `ForceEphemeralProfiles` doesn't apply to Koan's profiles
(`UpdateIsEphemeralInStorage()` skips omitted entries).
