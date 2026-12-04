# Importer

> Status: built (Mac pass pending for Arc link rules, #481) · Platforms: macOS, Linux · Updated: 2026-12-05
> Code: `src/browser/importer/*`, `src/browser/ui/views/koan_space_import.*` (import part), `src/browser/ui/views/koan_import_summary.*`, `src/browser/ui/webui/koan_switch_handler.*`, `patches/chrome/browser/importer/*.patch`, `patches/chrome/browser/chrome_browser_main.cc.patch`, `patches/chrome/browser/resources/settings/people_page/import_data_*.patch`, `patches/chrome/browser/ui/webui/settings/import_data_handler.cc.patch`, `patches/chrome/browser/extensions/api/settings_private/prefs_util.cc.patch`
> Related: [welcome](welcome.md), [settings](settings.md), [spaces](spaces.md), [space-profiles](../upstream/space-containers.md), [pinned-essentials](pinned-essentials.md), [folders](folders.md), [ublock](ublock.md), [session-restore](session-restore.md), [upstream audit](../upstream/importer.md)
> **Current build, before the 2026-12-05 rethink: evidence of what was built and what went wrong, not the spec.**
> The feature is redesigned from scratch ([roadmap](../product/roadmap.md)); Zen parity was dropped on 2026-11-21.

Brings a user's data from the browser they are leaving (Zen, Arc, Helium, Chrome and the other Chromium and Firefox-based
browsers) so they can switch in one click and keep working as before: Spaces, pinned tabs, profiles, sign-ins, open tabs,
extensions, settings. Exists because switching cost is the main barrier, and Arc shuts down 2026-12-22.

## Product

- Sources listed are the browsers actually found, most recently used first, each with its app icon; one entry per
  profile; a Chromium browser with 2+ profiles gets **All profiles** first (picked by default).
- What comes along per source: USAGE.md "Importing from another browser" owns the table. Summary:
  - Chromium-based (Arc, Dia, Chrome, Brave, Edge, Vivaldi, Chromium, Helium): bookmarks, history, passwords, added
    search engines, form entries, settings and site permissions (default search, site exceptions, zoom, addresses,
    cards, IBANs, downloads folder, startup, languages), cookies and site data (stay signed in), extensions with their
    data, state, site access and pins, open tabs (not Arc).
  - Firefox-based (Zen, Floorp, LibreWolf, Waterfox; Firefox on Linux): bookmarks, history, form entries; passwords on
    Linux only (macOS: CSV export route).
  - Zen and Arc: Spaces (name, emoji, colours), pinned tabs, folders, Essentials / Favorites. Arc: link rules become
    Space routes.
  - Safari, Firefox (on Mac, Chromium's own importer), bookmarks HTML file: upstream's.
- Each source profile becomes the Koan profile of its name (reused if the user has one); Arc's main profile is Koan's
  Default. Per-profile: history, cookies and site storage, Spaces, tabs, extensions-off. Shared by every profile (as
  Zen's containers): bookmarks (shown per Space when Spaces come along), passwords, autofill, search engines, settings,
  permissions, extensions.
- Never overwrite the user's own choices: existing site exceptions, search engines with the same keyword, extensions
  already installed, a uBlock Origin the user changed.
- Imported tabs never load until opened; the window stays where it is (only the first imported Space may take the
  window's untouched Space).
- One keychain / keyring prompt per run, covering passwords, cards and cookies. Denied: the rest still imports.
- **Replace** (Settings > Switch to Koan) re-imports and replaces Koan's data, never merges; always recoverable until a
  good start after it.
- Zen parity: Zen's welcome import (last-used order, icons, All profiles, Spaces/Essentials as `applyArcSidebar()`).
  Beyond Zen: extensions, cookies and site storage, open tabs, settings, Arc link rules, per-profile history.
  Different: Zen's SVG Space icons and live folders are dropped (Koan Space icons are emoji). Detail:
  ZEN_PARITY.md row "Import from other browsers".

## Flow

- **Welcome import step** ([welcome](welcome.md)): pick a browser, **Import from <browser>**: everything it offers,
  nothing to tick. If the browser is open, waits ("Quit <browser> to continue"), then imports with each item's progress
  and a summary; first run into Koan's own profile ends with one automatic restart (site storage swap).
- **Settings > Import bookmarks and settings** (also Koan menu > Import Bookmarks and Settings… on Mac): Chromium's
  import dialog with Koan's extra checkboxes: Cookies and site data (stay signed in), Spaces and pinned tabs, Settings and
  site permissions, Open tabs, Extensions and their settings; each shown only for sources that offer it. The last step
  notes separate Space profiles and cookies-only for existing profiles.
- **Settings > Look and Feel > Switch to Koan** (#655): Replace with <browser>'s data (hidden once its folder is gone),
  Choose another browser…, Run setup again. Confirmation over the window (Cancel default) > Replace and restart > Koan
  restarts and imports by itself. Failure or unfinished import: welcome offers **Restore my previous Koan data** or
  **Try again**. Users who switched before extensions/sign-ins/tabs existed see a one-time "Bring the rest from
  <browser>" card.
- **Extension toast**: how many extensions came, which are still to come (retried at next starts for 14 days) or not
  brought and why, which install tabs were closed.
- Zen must be closed (it locks its profile); Chromium browsers can stay open (copies are read) except for open tabs,
  whose session files are complete only after quit.
- macOS: sources under `~/Library/Application Support`; keychain prompt "<Browser> Safe Storage" (Helium: "Helium
  Storage Key").
- Linux: native folders and Flatpak `~/.var/app/<id>` under home; Koan's Flatpak has read-only access to exactly those
  (`flatpak/dev.koan.Koan.yml`). Keys from Secret Service or KWallet, never unlocking a locked keyring; secret-portal
  ("v12") passwords/cookies of Flatpak browsers can't be read. Arc and Dia don't exist on Linux.
- No agent / CLI surface.

## Tech

Upstream audit (decisions D1–D17, formats, tests) owns the detail: [../upstream/importer.md](../upstream/importer.md).

- **Upstream reuse**: `ImporterList` lists, `ExternalProcessImporterHost` + `ProfileWriter` write. Gecko sources reuse
  `TYPE_FIREFOX` with Koan-parsed profiles.ini (`ParseProfilesIni`). Chromium sources use
  `kChromiumImporterType` (7, never over IPC) and import in the browser process through `InProcessImporterBridge`.
- **Hook patches**:
  - `patches/chrome/browser/importer/importer_list.cc.patch`: `koan::importer::AddSourceProfiles()` adds Koan's sources
    before the bookmarks file.
  - `patches/chrome/browser/importer/external_process_importer_host.cc.patch`: `LaunchImportIfReady` calls
    `koan::importer::MaybeStartKoanImport()` first (takes Koan-only items out of `items_`).
  - `patches/chrome/browser/importer/BUILD.gn.patch`: deps on `//koan/browser/importer`.
  - `patches/chrome/browser/chrome_browser_main.cc.patch` (+ `BUILD.gn.patch`): `CreateImportMainParts()`, swaps staged
    storage / profile in `PreProfileInit()`, marks a good start in `PostBrowserStart()` (#661, #655).
  - `import_data_dialog.html.ts.patch`, `import_data_browser_proxy.ts.patch`, `import_data_handler.cc.patch`,
    `prefs_util.cc.patch`: Koan checkboxes (`koan.import_dialog.*` prefs, `AddImportDialogItems` /
    `GetImportDialogItems` in `koan_settings_ui.h`) and last-step notes.
- **Koan item bits** (`koan_import_sources.h`): `kSpacesImportItem` 1<<7, `kSpaceProfilesNote` 1<<8,
  `kExtensionsImportItem` 1<<9, `kOpenTabsImportItem` 1<<10, `kSettingsImportItem` 1<<11; cookies use upstream's unused
  `COOKIES`.
- **Modules** (`src/browser/importer/`):
  - Sources and detection: `koan_import_sources.*` (`KnownBrowsers()`, `SearchRoot()`, All profiles, preferred source),
    `koan_import_platform_{mac.mm,linux.cc}` (keychain / Secret Service / KWallet, running apps), `koan_import_icons_linux.cc`.
  - Read: `koan_chromium_profile_reader.*` (Bookmarks, History, Login Data, os_crypt v10/v11), `koan_imported_spaces.*`
    (Arc `StorableSidebar.json` / `StorableLinkRouting.json`, Zen `zen-sessions.jsonlz4`), `koan_lz4.*`,
    `koan_imported_tabs.*` (`Sessions/Session_*`), `koan_chromium_settings_{reader,writer}.*`,
    `koan_chromium_site_data.*` (cookie table v24), `koan_imported_extensions.*`.
  - Write: `koan_chromium_profile_importer.*` (the in-process import), `koan_import_targets.*` (source profile to Koan
    profile, `KoanProfileOf()` in `koan_imported_spaces.h`), `koan_site_data_import.*`, `koan_extension_import.*`
    (CWS CRX via `CrxInstaller::CreateSilent()`, uBO settings restored as uBO backup format into [ublock](ublock.md)).
  - One click / replace: `koan_one_click_import.*`, `koan_source_in_use.*` (SingletonLock + History fcntl lock),
    `koan_replace_import.*`, `koan_profile_replace.*` (`<profile>.koan-replace` staged, `.replaced-<date>` kept),
    `koan_site_storage_{staging,restart}.*`, `koan_import_main_parts.*`.
  - Views: `koan_space_import.*` (`ImportSpaces()`, open tabs into Spaces), `koan_import_summary.*` (extension toast,
    `ExtensionTabCloser` for install tabs, #697).
- **Prefs** (`koan_prefs.h`): `koan.import_dialog.{spaces,settings,open_tabs,cookies,extensions}`, `koan.import.source`
  (remembered browser), `koan.import.replace_pending`, `koan.import.replace_started`, `koan.import.rest_offered`,
  `koan.import.pending_extensions` (expiry `kPendingExtensionExpiry` 14 days). uBO install wait:
  `kUBlockInstallTimeout` 30 s.
- **Test switch**: `--koan-import-test-root=<dir>` replaces the search root and keychain (`<dir>/Keychain/<item>`).
- **Tests**: unit `koan_*_unittest.cc` in `src/browser/importer/` (sources, reader, settings reader, site data, spaces,
  tabs, extensions, lz4, profile replace, storage staging, source in use); browser
  `src/test/browser/koan_import_browsertest.cc` (Zen, Chrome, Arc, Arc/Helium profiles, settings, site data, extensions,
  `SwapsInStagedStorage`); e2e `scripts/e2e/import_sources.mjs` (+ `scripts/e2e/lib/import_fixtures.mjs`); Flatpak paths
  `scripts/tests/test_flatpak_import_paths.py`; fixture `src/test/data/arc_import/`; Mac hand steps
  `scripts/mac/steps/import.md`. REBASE.md rows "Import from Zen, Arc and Chrome", "Import from Arc and Chrome: in the
  browser process", "Settings > Import", "Import: site storage swapped in" list what to re-check per milestone.

## Decisions

- 2026-11-12: Chromium-profile import in the browser process at one hook, not a utility-process importer (4 hooks).
  https://github.com/koan-browser/koan/issues/348
- 2026-11-12: Zen and Floorp/LibreWolf/Waterfox reuse Chromium's Firefox importer with Koan-parsed profiles.ini; no Zen
  passwords on Mac (NSS can't load), CSV route instead. https://github.com/koan-browser/koan/issues/348
- 2026-11-12: Arc's and Zen's Spaces, pinned tabs, folders, Essentials as Koan Spaces, made as Zen's `applyArcSidebar()`;
  12 Essentials max, rest pinned in first Space. https://github.com/koan-browser/koan/issues/363
- 2026-11-27: Arc profile per Koan profile, All profiles in one run, Arc link rules as Space routes (format assumed from
  public readers, unverified on a real Arc). https://github.com/koan-browser/koan/issues/481
- 2026-11-28: Linux: search native and Flatpak folders under home; Firefox in Koan's table; Flatpak read-only filesystem
  grants. https://github.com/koan-browser/koan/issues/493
- 2026-11-29: Helium supported; All profiles for every Chromium browser.
  https://github.com/koan-browser/koan/issues/607, https://github.com/koan-browser/koan/issues/631
- 2026-11-30: Only per-partition data is routed per Koan profile; bookmarks, passwords, autofill, settings, extensions
  stay shared. https://github.com/koan-browser/koan/issues/656
- 2026-11-30: Settings and site permissions, open tabs, cookies and site storage, extensions imported.
  https://github.com/koan-browser/koan/issues/647, https://github.com/koan-browser/koan/issues/646,
  https://github.com/koan-browser/koan/issues/644, https://github.com/koan-browser/koan/issues/645
- 2026-11-30: Extensions reinstalled from CWS silently with the same id; uBO never from the store, its settings restored
  into Koan's built-in uBO via uBO's backup format, only into an untouched uBO when deferred.
  https://github.com/koan-browser/koan/issues/645
- 2026-11-30: Site storage into Koan's open profile staged and swapped at next start, all or nothing, old kept until a
  good start. https://github.com/koan-browser/koan/issues/661
- 2026-12-01: Install tabs extensions open on import are closed, not suppressed by faking "update".
  https://github.com/koan-browser/koan/issues/697
- 2026-12-01: One-click import from welcome: everything selected, waits for the source to quit, one restart.
  https://github.com/koan-browser/koan/issues/648
- 2026-12-02: Replace re-imports and replaces, never merges; staged profile swap with restore on failure.
  https://github.com/koan-browser/koan/issues/655

## Open questions

- Arc link-rule format needs a check against a real Arc folder before Arc's 2026-12-22 shutdown (Mac pass).
  https://github.com/koan-browser/koan/issues/481
- Pending extensions installed at a later start aren't turned off in other Koan profiles.
  https://github.com/koan-browser/koan/issues/738
- Startup keychain lookups even with `--use-mock-keychain` (found in #655's Mac pass; source unknown, maybe not the
  importer). https://github.com/koan-browser/koan/issues/715
