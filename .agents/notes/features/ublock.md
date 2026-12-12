# Ad blocking: built-in uBlock Origin and Manifest V2

> Status: new base: built and run on Linux (Mac unbuilt); start-up hold (#839) unbuilt · Platforms: macOS, Linux · Updated: 2026-12-10
> Code (new base): `src/browser/ublock/`, `src/third_party/ublock/`; hooks in `patches/chrome/browser/chrome_browser_main.cc.patch`, `patches/chrome/browser/profiles/pref_service_builder_utils.cc.patch`, `patches/chrome/browser/chrome_content_browser_client_navigation_throttles.cc.patch` (+ BUILD.gn deps), kill switch in `src/browser/koan_features.h`, Mac bundle in `patches/chrome/BUILD.gn.patch`; MV2: ungoogled's `extensions-manifestv2` (four patches, `docs/REBASE.md`)
> Related: [importer](importer.md), [updates](updates.md), [upstream audit](../upstream/manifest-v2-ublock.md), [decision](../decisions/2026-12-06-ublock-new-base.md)
> The "New base" section is what exists now. Everything after it is the **current (old) build, before the
> 2026-12-05 rethink: evidence of what was built and what went wrong, not the spec**. Zen parity was dropped on
> 2026-11-21.

## New base (clean M159, 2026-12-06)

What it does: every regular profile gets gorhill's uBlock Origin 1.77.4 MV2 release, unmodified, on from the first
start, as an ordinary extension under Koan's own ID `koancjiblbkecmacjenahiifpijdapjl` (the old build's key and ID, so
old profiles keep their copy and settings). Installed once per profile; off and remove stick; never downgraded; a Koan
release with a newer pin updates it, keeping its settings and on/off state; not in Incognito unless the user allows it;
no Safety Check warning; no MV2 notice.

**Why this path** (M159 checked, [upstream audit](../upstream/manifest-v2-ublock.md), "M159 options"): no upstream
mechanism installs a non-store extension once per profile with the product rules intact. Preinstalled extensions
(`preinstalled_extensions::Provider`) now has a `NullLoader`; external JSON providers need a signed CRX (Koan's ID has
no private key, by design) and their extensions are external (orphan removal when the file goes, sideload prompt on
Mac/Windows); component extensions need Helium's ~15 hunks. So Koan's code calls `CrxInstaller` itself, as the old
build did, but enters through upstream extension points instead of a patch in `ExtensionService::Init()`:

- **MV2:** ungoogled-chromium's `extensions-manifestv2`, picked unchanged
  ([finding](../findings/base-network-traffic-2026-12-06.md)); nothing uBO-specific.
- **Entry:** `koan::ublock::Start()` from the existing pinned-tabs hook in `PreMainMessageLoopRunImpl()` (one more
  line in that hunk). A `ProfileManagerObserver` covers loaded and later profiles (not Guest, system, Incognito);
  per profile it waits on `ExtensionSystem::ready()` (signalled at the end of `ExtensionService::Init()`).
  `--disable-default-apps` skips it.
- **Install:** unzips the bundled zip on the extension file thread into `Extensions/Temp`, then
  `CrxInstaller::InstallUnpackedCrx()` / `UpdateExtensionFromUnpackedCrx()` with Koan's public key, location
  `kInternal`, silent, expected version = pin, not synced (`koan_ublock.cc`).
- **Rules:** `DecideBundledAction()` (`koan_ublock_logic.h`, unchanged from the old build) and profile pref
  `koan.ublock_origin.installed` (registered through the existing `RegisterProfilePrefs` hook; set when installed or
  found, so removal sticks; a failed install isn't marked and retries next start).
- **Safety Check:** no patch. Koan writes upstream's own "user chose Keep" record,
  `ack_safety_check_warning_reason = OFFSTORE` (`kPrefAcknowledgeSafetyCheckWarningReason`), for its uBO only, so
  the off-store warning ("Koan can't verify where this extension comes from") is silenced and malware or policy
  verdicts still show. Store-installed MV2 extensions are not covered (the old hook skipped them too); none exist
  today since the store serves no MV2 item.
- **Start-up hold (#839):** restored tabs used to load their ads: uBO's MV2 background page starts in parallel
  with session restore and filters only once its filters are read back (measured on the base: the restored tab
  requested at 0.8 to 5.5 s, uBO was ready 5 to 20 s after launch on a loaded machine, the ad got through on 19
  of 19 restarts). On Chromium uBO can't make a request wait (its blocking listener answers at once; it only
  marks the tab "not filtered"), and upstream's only start-up hold, `UserScriptListener`, waits for content
  scripts, not background pages. So `koan_ublock_startup_hold.cc` holds every http and https navigation of a
  profile at `WillStartRequest` from the moment the profile is added (before session restore's first
  navigation) until uBO registers its `webRequest.onResponseStarted` listener, which it does only in
  `webRequest.start()`, after its filters load (`js/start.js`, `js/traffic.js` of the pinned release; re-check
  on every bump). Seen through upstream's `EventRouter::Observer`, the same path `WebRequestAPI` uses. At most
  10 s per profile (`kMaxHold`, from when the profile is added), then pages load unfiltered and a WARNING is
  logged; the hold keeps watching, and when uBO's listener comes later it logs a second WARNING with the time
  since the profile was added, then stops (released page loads are never held again; reloading the tabs that
  loaded unfiltered is the owner's call, not done). No hold when uBO is off, removed or not yet installed (a new
  profile's first page is still unfiltered). Kill switch: feature `KoanUBlockStartupHold`
  (`koan::features::kKoanUBlockStartupHold`, `src/browser/koan_features.h`, on); off, there is no hold, no
  observer and no throttle. Every test but the uBO ones runs with it off (`KOAN_TEST_DISABLED_FEATURES` in
  `scripts/koan_test_env.sh`, the same list in `scripts/mac/suite.sh`); `ublock_startup_hold.flags` turns it
  on. The decisions are `StartupHold` and `IsReadyListener()` in `koan_ublock_logic.h`
  (`KoanUBlockStartupHoldTest` in `koan_ublock_unittests`). `scripts/tests/test_ublock_bundle.py` fails when the
  fetched release no longer adds `webRequest.onResponseStarted` only in `webRequest.start()` after
  `readyToFilter` (run by `scripts/build.sh` before `gn gen`; CI's unit tests have no zip and skip it). One hook
  patch:
  `chrome_content_browser_client_navigation_throttles.cc` adds the throttle after `UserScriptListener`'s. Log:
  `--enable-logging=stderr --vmodule=koan_ublock_startup_hold=1` prints how long each hold took. Test:
  `scripts/e2e/ublock_startup_hold.mjs`. **Agent decisions, owner to review:** the 10 s limit, holding
  navigations only (a page's own requests can't start before it commits; preconnects, service-worker and
  extension fetches are not held), and http/https only. The limit's value is the owner's, from the first
  build's numbers (test plan below).
- **Start-up hold, test plan for the first build** (nothing of it has run yet): (1) on an otherwise idle
  machine, `scripts/e2e/run.sh ublock_startup_hold` and again with `UBO_NO_SELFIE=1`: record each restart's
  printed first paint and uBO ready time; (2) a second profile: start twice with a window of it open, and open a
  window of it after start: its first page waits for its own uBO and loads filtered; (3) the first start after a
  build that bumps the uBO pin (a profile from the previous build): pages end filtered, and the log
  (`--enable-logging=stderr --vmodule=koan_ublock_startup_hold=1`) has `hold over (ready)` or the limit's
  WARNING followed by the late-ready one; (4) Mac: the same by hand on the Mac build (an ad page, quit, start:
  the ad is blocked without a reload, and the hold line is in the log); (5) `restored_tab_titles`,
  `spaces_relaunch` and `pinned` once with `KOAN_FLAGS=--enable-features=KoanUBlockStartupHold`.
- **Shipping:** pin in `src/third_party/ublock/ublock.gni` (1.77.4, SHA-256
  `fe5c6ed9c6edfaf0dce1cff875b2629f647be40b8ac571c1a5f8fece8d22e5c4`, still gorhill's Latest on 2026-12-06), zip not
  in git, `fetch_ublock.py` from `scripts/build.sh` before `gn gen`, `:verify_zip` in the build. Linux:
  `koan_ublock/` next to the binary (`ublock_files`, data dep of `//koan/browser/ublock`), required by
  `scripts/ci/linux_package.sh`. macOS: `ublock_bundle_data` in `chrome_framework`'s `bundle_deps`
  (`patches/chrome/BUILD.gn.patch`, one line), so only the framework gets `Resources/koan_ublock`; as a dep of
  `//koan/browser/ublock` it went into the app and all four helpers too (~30 MB). **Unbuilt** on Mac.
- **Owner, 2026-12-06:** smaller Mac app over one patch fewer: the zip goes into the framework only
  ([decision](../decisions/2026-12-06-ublock-mac-framework-only.md)).
- **Dropped from the old build:** the kill-switch features (`kKoanBuiltInUBlockOrigin`, `kKoanManifestV2Extensions`),
  the `ExtensionService::Init()` and `extension_safety_check_utils.cc` patches, the
  importer IDs (no importer on the new base yet), the browser tests (no browser test target on the new base).
- **Tests:** `koan_ublock_unittests` (`autoninja -C out/Koan koan/browser/ublock:koan_ublock_unittests`, 6 passed
  before the start-up hold's 6 were added; not built by CI, which builds `chrome` only);
  `scripts/tests/test_ublock_bundle.py`.

Verified on Linux (dev build, fresh profiles, 2026-12-06, screenshots in the session's `.tmp/ublock2/`):
installed and on at first start, icon in the shell's extensions bar; ad scripts fetched from a page
(`pagead2.googlesyndication.com/.../adsbygoogle.js`, `static.doubleclick.net/.../ad_status.js`,
`ad.doubleclick.net/ddm/ad.js`) redirected by uBO to its no-op `data:` resources; off, restart: still off; older copy
(version faked to 1.77.2) updated to 1.77.4 at the next start and stayed off; removed (`uninstallSelf`), restart: not
back; Incognito window: `incognitoAccess.isActive` false and the same ad scripts load unfiltered;
chrome://extensions: `isAffectedByMV2Deprecation` false, no warnings, no Safety Check panel (control: same profile
with the acknowledgement removed and `--disable-default-apps` shows "Review 1 extension that may be unsafe").

Open on the new base:

- **The extension updater no longer asks Google about Koan's ID** (#843, owner's suggestion): it sent a
  `update.googleapis.com/service/update2/json` request with appid `koancjiblbkecmacjenahiifpijdapjl`, OS, CPU flags,
  RAM and versions at every start but a profile's first and every ~5 h, and Google answered `error-unknownApplication`
  ([finding](../findings/base-network-traffic-2026-12-06.md)). `extension_updater.cc.patch` drops the ID in
  `EraseUnupdatableIds()`; an `update_url` in the manifest can't do it (it must be a valid URL, which is then
  fetched) and policy would show "managed". uBlock still updates with each Koan release. Check:
  `scripts/e2e/ublock_no_update_check.py <chrome>` (unbuilt when added).
- chrome://extensions shows upstream's orange "not from the Chrome Web Store" badge on its icon (upstream's source
  indicator for any non-store extension).
- Remove in chrome://extensions works (checked 2026-12-06): Chrome's Views dialog ('Remove "uBlock Origin"?',
  Cancel / Remove, Remove focused) opens over the window and Remove uninstalls. It is a native window, so a CDP
  screenshot of the shell never shows it (seen through AT-SPI instead), and it needs a real user gesture:
  `chrome.management.uninstall` with `showConfirmDialog` refuses a script `click()` ("user gesture required"),
  which is how it looked broken. Not checked: the install prompt for a CRX (needs a drag or a store), Load
  unpacked's folder chooser (xdg portal).
- Mac: unbuilt; check that `Koan Framework.framework/Resources/koan_ublock/` exists in the bundle and the install runs.

## Old build (before the 2026-12-05 rethink): not in this tree

Kept as evidence of what the old build did. **None of the code, features, patches or tests named below exists on
the new base** (checked 2026-12-10, #843): no `kKoanManifestV2Extensions` or `kKoanBuiltInUBlockOrigin` kill switch
(uBlock Origin is always installed; `--disable-default-apps` is the only way to skip it), no
`ExtensionService::Init()` hook or `koan::ublock::OnInstalledExtensionsLoaded()` (the new base's entry is
`koan::ublock::Start()`, a `ProfileWatcher` in `koan_ublock.cc` started from `ChromeBrowserMainParts`), no
`koan_extension_import.cc` (the new base's importer brings no extensions), no `manifest_v2_util.cc` or
`extension_safety_check_utils.cc` patch, no browser tests. What exists is the "New base" section above.

Every Koan profile gets uBlock Origin (gorhill's full MV2 release, unmodified), on from the first start, and
Manifest V2 extensions keep installing and running. Upstream Chromium has removed MV2; Koan keeps it, as Helium
does, so the ad blocker people switch for works without setup. Not a Zen feature (Zen leaves add-ons to the user).

### Product

- On in every profile from the first start, and in existing profiles after the update that brought it. Space
  profiles and profiles an import creates get it too. Not in Incognito unless the user allows it.
- An ordinary extension to the user: extensions menu, pin to the pill, dashboard (lists, own filters, per-site
  switches), turn off, remove.
- **The user's choice sticks:** Koan installs it once per profile. Turned off stays off across updates; removed is
  never reinstalled. Never downgraded.
- Filter lists update by themselves; a newer uBlock Origin arrives only with a Koan release, keeping its settings
  and on/off state.
- MV2 extensions: Load unpacked, `.crx`, or brought by an import; no "no longer supported" notice; ones Chrome's
  deprecation turned off come back on. The Chrome Web Store serves no MV2 items, so nothing to get there.
- Safety check never calls the built-in uBlock Origin (or a store-installed MV2 extension) "may be unsafe"; every
  other extension keeps upstream's warnings.
- An import from Chrome or Helium maps their uBlock Origin onto Koan's, with its settings (see [importer](importer.md)).

### Flow

- No setup surface. Extensions menu (the site's panel, Extensions) lists uBlock Origin; pin, dashboard, off, remove
  from there or chrome://extensions.
- Incognito: Manage Extensions, uBlock Origin details, "Allow in Incognito".
- No Settings row (optional item in [#643](https://github.com/koan-browser/koan/issues/643), not done).
- A brand-new profile's first ~seconds are unfiltered: install takes about a second, then uBO loads its lists. The
  first page is Welcome or the new tab page.
- At every later start, web pages wait (at most 10 s) until uBO can filter them: restored tabs show their titles
  at once and their pages when uBO is ready.
- No agent or CLI surface.

### Tech

Design and the upstream walk-through live in the [upstream audit](../upstream/manifest-v2-ublock.md); re-check it
on every Chromium bump (upstream keeps deleting MV2 code).

- **MV2:** one early return in `manifest_v2_util::IsExtensionAffected()`, the single function every
  `ManifestV2Handler` check goes through (install, enable, startup disable, re-enable, chrome://extensions flag).
  Upstream has no flag left (`ShouldDisableLegacyExtensions()` always true in 158).
- **uBO install:** `ExtensionService::Init()` calls `koan::ublock::OnInstalledExtensionsLoaded()` per profile,
  after installed extensions load, before the first window. Unzips the shipped zip on the extension file thread
  into `Extensions/Temp`, then `CrxInstaller::InstallUnpackedCrx()` / `UpdateExtensionFromUnpackedCrx()` with
  Koan's public key: ID `koancjiblbkecmacjenahiifpijdapjl` (`koan::kUBlockOriginId`), location `kInternal`,
  `allow_silent_install`, expected version = pinned. Private key never kept: nobody can publish under that ID.
  Not external (no sideload bubble, no orphan removal), not store (no content verification).
- **Rules:** `DecideBundledAction()` (`koan_ublock_logic.h`): `kInstall` / `kUpdate` / `kNone`; pref
  `koan.ublock_origin.installed` (`prefs::kUBlockOriginInstalled`, set once installed or found; failed install is
  not marked, retried next start).
- **Shipping:** release zip pinned in `src/third_party/ublock/ublock.gni` (1.77.4 + SHA-256), not in git.
  `fetch_ublock.py` downloads it before `gn gen` (`scripts/build.sh`, CI); `:verify_zip` re-checks in the build.
  Lands as files in `koan_ublock/`: `Koan.app/Contents/Resources/koan_ublock` (macOS, `bundle_data`), next to the
  binary on Linux (`/app/koan/koan_ublock` in the Flatpak, `scripts/ci/linux_package.sh`). Nothing linked or
  compiled. Bumping: `src/third_party/ublock/README.md`, "Updating" (also `THIRD_PARTY_NOTICES.md`).
- **Features (both on, kill switches):** `kKoanManifestV2Extensions` (off: upstream deprecation applies again),
  `kKoanBuiltInUBlockOrigin` (off: no new installs or updates, profiles keep their copy). `--disable-default-apps`
  (every browser test) also skips the install.
- **Import:** `kUBlockOriginWebStoreId` (`cjpalhdlnbpafiamejdnhcphjbkeiagm`) and `kUBlockOriginHeliumId`
  (`blockjmkbacgjkknlgpkjjiijinjdanf`) in `koan_ublock_ids.h`; `src/browser/importer/koan_extension_import.cc`
  waits up to 30 s for Koan's copy, then restores the settings into it. Owned by [importer](importer.md).

Hook patches (rows in `docs/REBASE.md`):

| Patch | Hooks |
|---|---|
| `extensions/browser/manifest_v2_util.cc` | `IsExtensionAffected()` returns false while `AreManifestV2ExtensionsAllowed()` |
| `extensions/common/extension.cc` | `IsManifestSupported()` skips the unpacked MV2 deprecation warning |
| `extensions/browser/BUILD.gn`, `extensions/common/BUILD.gn` | dep on `//koan/browser:features` |
| `chrome/browser/extensions/extension_service.cc` | one call at end of `Init()`: `koan::ublock::OnInstalledExtensionsLoaded()` |
| `chrome/browser/extensions/BUILD.gn` | dep on `//koan/browser/ublock` |
| `chrome/browser/extensions/extension_safety_check_utils.cc` | `SafetyCheckShouldShowOffstoreExtension()` returns false first for `koan::ublock::SkipsOffStoreWarning()` |
| `chrome/BUILD.gn` | `chrome_app` `bundle_deps += //koan/third_party/ublock:ublock_bundle_data` (macOS) |

Tests:

- `koan_unittests`: `KoanUBlockLogicTest.*` (install, never reinstall after removal, update, no downgrade, ID from key).
- `koan_browsertests` (`src/test/browser/koan_manifest_v2_browsertest.cc`): `KoanManifestV2BrowserTest.LoadsUnpackedAndRuns`,
  `StaysOnAfterRestart`, `TurnsOnOneTheDeprecationTurnedOff`, `OffStoreWarningSkipsOnlyWhatKoanVouchesFor`;
  guard `KoanManifestV2OffBrowserTest.UpstreamBlocksMV2` (fails if upstream stops deciding in `IsExtensionAffected()`);
  `KoanUBlockOriginBrowserTest.OnAndBlockingInANewProfile`, `OffStaysOff`, `RemovedStaysRemoved`.
- `scripts/tests/test_ublock_bundle.py` (pin, bundle, Linux package).

## Decisions

- 2026-11-30: MV2 kept via one early return in `IsExtensionAffected()`, not ungoogled-chromium's two-hunk patch ([#643](https://github.com/koan-browser/koan/issues/643), [#651](https://github.com/koan-browser/koan/pull/651)).
- 2026-11-30: uBO installed as an ordinary extension with Koan's own key/ID, not Helium's component extension (~15 hunks) nor external provider (sideload prompt, orphan removal); maintainer's choice ([#651](https://github.com/koan-browser/koan/pull/651)).
- 2026-11-30: ship gorhill's release zip unmodified, pinned by SHA-256, fetched at build time, never committed ([#651](https://github.com/koan-browser/koan/pull/651)).
- 2026-11-30: install once per profile, never reinstall after removal, updates keep "off", never downgrade ([#651](https://github.com/koan-browser/koan/pull/651)).
- 2026-11-30: Safety Hub off-store warning skipped only for Koan's uBO and store-installed MV2, not by turning `kSafetyHubExtensionsOffStoreTrigger` off globally (review on [#651](https://github.com/koan-browser/koan/pull/651)).
- 2026-11-30: not on in Incognito by default, no Settings row; left as follow-ups ([#643](https://github.com/koan-browser/koan/issues/643)).
- 2026-12-06: new base takes ungoogled-chromium's `extensions-manifestv2` unchanged instead of the one-line hook (owner, [answers](../decisions/2026-12-06-owner-answers-shell-base.md)).
- 2026-12-06: new base installs uBO through a `ProfileManagerObserver` and `ExtensionSystem::ready()` from existing hooks, silences Safety Check with upstream's acknowledgement pref, keeps the old ID and pref, drops the kill switches ([decision](../decisions/2026-12-06-ublock-new-base.md), agent decision, owner to review).
- 2026-11-30: import maps Web Store and Helium uBO onto Koan's, with settings ([#645](https://github.com/koan-browser/koan/issues/645), [#652](https://github.com/koan-browser/koan/pull/652)).

## Open questions

- uBO not yet checked on a release build (no Developer ID, no Google API keys): [#485](https://github.com/koan-browser/koan/issues/485).
- Space profile browser tests fail in linux-build, extensions among them: [#718](https://github.com/koan-browser/koan/issues/718).
- Imported pending extensions installed at a later start not turned off in other Koan profiles: [#738](https://github.com/koan-browser/koan/issues/738) (importer-owned).
- Upstream may delete MV2 outright (manifest parser, `webRequestBlocking`, background pages); then this hook stops being enough. Watch per bump (`docs/REBASE.md`).
