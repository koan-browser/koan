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
| A Space's tabs opening in its profile | **later, #750** | this step only stores the profile |

## Not in this step

Tabs in the profile (#750), Chromium profile UI lock (#751), session per
profile (#752), extensions UI (#753), migration of containers (#757), per-profile
settings (#759). `ForceEphemeralProfiles` doesn't apply to Koan's profiles
(`UpdateIsEphemeralInStorage()` skips omitted entries).
