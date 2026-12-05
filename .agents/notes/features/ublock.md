# Ad blocking: built-in uBlock Origin and Manifest V2

> Status: built (Mac pass pending, [#485](https://github.com/koan-browser/koan/issues/485)) · Platforms: macOS, Linux · Updated: 2026-12-06
> Code: `src/browser/ublock/`, `src/third_party/ublock/`, `patches/extensions/browser/manifest_v2_util.cc.patch`, `patches/extensions/common/extension.cc.patch`, `patches/chrome/browser/extensions/extension_service.cc.patch`, `patches/chrome/browser/extensions/extension_safety_check_utils.cc.patch`
> Related: [importer](importer.md), [space-profiles](../upstream/space-containers.md), [updates](updates.md), [upstream audit](../upstream/manifest-v2-ublock.md)
> **Current build, before the 2026-12-05 rethink: evidence of what was built and what went wrong, not the spec.**
> The feature is redesigned from scratch ([roadmap](../product/roadmap.md)); Zen parity was dropped on 2026-11-21.

**New base (clean M159, 2026-12-06):** Manifest V2 comes from ungoogled-chromium's `extensions-manifestv2` patch,
picked unchanged (four files; row in `docs/REBASE.md`), not the hook below. Verified: uBlock Origin 1.77.4's MV2
release loads unpacked, enabled, no deprecation warning, and blocks
([finding](../findings/base-network-traffic-2026-12-06.md)). Not yet on the new base: bundling uBO into each profile
(everything under Tech except MV2), the kill-switch features, the browser tests.

Every Koan profile gets uBlock Origin (gorhill's full MV2 release, unmodified), on from the first start, and
Manifest V2 extensions keep installing and running. Upstream Chromium has removed MV2; Koan keeps it, as Helium
does, so the ad blocker people switch for works without setup. Not a Zen feature (Zen leaves add-ons to the user).

## Product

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

## Flow

- No setup surface. Extensions menu (the site's panel, Extensions) lists uBlock Origin; pin, dashboard, off, remove
  from there or chrome://extensions.
- Incognito: Manage Extensions, uBlock Origin details, "Allow in Incognito".
- No Settings row (optional item in [#643](https://github.com/koan-browser/koan/issues/643), not done).
- A brand-new profile's first ~seconds are unfiltered: install takes about a second, then uBO loads its lists. The
  first page is Welcome or the new tab page.
- No agent or CLI surface.

## Tech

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
- 2026-11-30: import maps Web Store and Helium uBO onto Koan's, with settings ([#645](https://github.com/koan-browser/koan/issues/645), [#652](https://github.com/koan-browser/koan/pull/652)).

## Open questions

- uBO not yet checked on a release build (no Developer ID, no Google API keys): [#485](https://github.com/koan-browser/koan/issues/485).
- Space profile browser tests fail in linux-build, extensions among them: [#718](https://github.com/koan-browser/koan/issues/718).
- Imported pending extensions installed at a later start not turned off in other Koan profiles: [#738](https://github.com/koan-browser/koan/issues/738) (importer-owned).
- Upstream may delete MV2 outright (manifest parser, `webRequestBlocking`, background pages); then this hook stops being enough. Watch per bump (`docs/REBASE.md`).
